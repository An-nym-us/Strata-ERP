// Files kept in an object store (S3): the signature on each request, pieces and what is read of them, files brought over from
// the folder, two databases in one bucket, and a store that is busy, full or away.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Server.h"
#include "basics/Crypto.h"
#include "records/Files.h"
#include "server/BucketRequest.h"
#include "worlds/FileWorld.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"
#include "worlds/PretendBucket.h"

#include "records/FilePlace.h"
#include "server/BucketStore.h"
#include "storage/PostgresDatabases.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace Strata;

namespace
{
	constexpr FFixedText GKey = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", GOtherKey = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

	std::string Piece(const std::string& Own, const std::string& Key, uint64_t At)
	{
		return Own + "/" + Key + "/" + std::format("{:012}", At);
	}

	// Bytes of which each place is known by what is there.
	std::string Pattern(size_t Count)
	{
		std::string Out(Count, '\0');
		for (size_t At = 0; At < Count; ++At)
		{
			Out.at(At) = NumberCutTo<char>(((At * 31) + (At / 251)) % 256);
		}
		return Out;
	}

	struct FBucketWorld
	{
		FBucketWorld() = default;
		FBucketWorld(const FBucketWorld&) = delete;
		FBucketWorld& operator=(const FBucketWorld&) = delete;
		FBucketWorld(FBucketWorld&&) = delete;
		FBucketWorld& operator=(FBucketWorld&&) = delete;
		~FBucketWorld() = default;

		Pretend::FBucketHouse House{};
		std::shared_ptr<const Server::FBucket> Bucket = std::make_shared<const Server::FBucket>(House.Place());
		const FKeptFiles Files{}; // the folder the files were in before
		std::shared_ptr<Core::IFileStore> Folder = Core::OpenFolderStore(Files.Folder.string());

		std::shared_ptr<Core::IFileStore> Open(const std::string& Own = "one", const std::vector<std::string>& Before = {}, bool bFolder = false) const
		{
			return Server::OpenBucketStore(Bucket, Own, Before, bFolder ? Folder : nullptr);
		}
	};

	// How many requests asked for bytes under a name.
	size_t ReadsUnder(const Pretend::FBucketHouse& House, const std::string& Own)
	{
		const std::vector<std::string> Asked = House.Asked();
		return static_cast<size_t>(std::ranges::count_if(Asked, [&](const std::string& One)
		{ return One.starts_with("GET " + Own + "/"); }));
	}
	// The objects under a name, and their bytes.
	std::map<std::string, std::string> Under(const Pretend::FBucketHouse& House, const std::string& Own)
	{
		std::map<std::string, std::string> Out;
		for (const auto& [Name, Object] : House.All())
		{
			if (Name.starts_with(Own + "/"))
			{
				Out[Name] = Object.Bytes;
			}
		}
		return Out;
	}
	// The schema the tests' storage is in on PostgreSQL.
	std::string OpenedSchema()
	{
		return Program().Opened.substr(Program().Opened.find('[') + 1, Program().Opened.find(']') - Program().Opened.find('[') - 1);
	}

	void RequestTests()
	{
		Run("bucket: a request is signed as Amazon's own examples are", [] { // "Signature Calculations for the Authorization Header", examples 1 and 4, with the keys printed there
			Server::FBucketPlace Place;
			Place.AccessKey = "AKIAIOSFODNN7EXAMPLE";
			Place.SecretKey = "wJalrXUtnFEMI/K7MDENG/bPxRfiCYEXAMPLEKEY";
			const std::string OfNothing = Core::Crypto::Sha256Hex("");
			std::map<std::string, std::string> Signed = {{"host", "examplebucket.s3.amazonaws.com"}, {"x-amz-content-sha256", OfNothing}, {"x-amz-date", "20130524T000000Z"}};
			Server::FBucketRequest List;
			List.Query = {{"prefix", "J"}, {"max-keys", "2"}};
			CHECK_EQ(Server::SignBucketRequest(Place, List, "/", Signed, "20130524T000000Z"),
			         "AWS4-HMAC-SHA256 Credential=AKIAIOSFODNN7EXAMPLE/20130524/us-east-1/s3/aws4_request,SignedHeaders=host;x-amz-content-sha256;x-amz-date,"
			         "Signature=34b48302e7b5fa45bde8084f4b7868a86f0a534bc59db6670ed5711ef69dc6f7");
			Signed["range"] = "bytes=0-9";
			CHECK_EQ(Server::SignBucketRequest(Place, {}, "/test.txt", Signed, "20130524T000000Z"),
			         "AWS4-HMAC-SHA256 Credential=AKIAIOSFODNN7EXAMPLE/20130524/us-east-1/s3/aws4_request,SignedHeaders=host;range;x-amz-content-sha256;x-amz-date,"
			         "Signature=f0e8bdb87c964420e857bd35b5d6ed310bd44f0170aba48dd91039c6036bdb41");
		});
		Run("bucket: an address is encrypted or on this computer, and names the computer only", []
		{
			for (const char* Good : {"https://s3.eu-central-1.amazonaws.com", "https://store.example:9000", "http://127.0.0.1:9000", "http://localhost", "http://[::1]:9000"})
			{
				CHECK_EQ(Server::WhyNoBucketAddress(Good), "");
			}
			for (const char* Open : {"http://store.example", "http://store.example:9000", "http://127.0.0.1.example", "http://localhost.example:80"})
			{
				CHECK(Strata::HasPart(Server::WhyNoBucketAddress(Open), "without encryption"));
			}
			for (const char* Bad : {"https://", "https://store.example/", "https://store.example/bucket", "https://me@store.example", "https://store.example?a", "https://store.example#a", "https://a b"})
			{
				CHECK(Strata::HasPart(Server::WhyNoBucketAddress(Bad), "s3_bucket"));
			}
			CHECK(Strata::HasPart(Server::WhyNoBucketAddress("store.example"), "an address that begins with https://"));
			for (const std::string& Good : {std::string("abc"), std::string("az.09-az"), std::string(63, 'a')})
			{
				CHECK_EQ(Server::WhyNoBucketName(Good), "");
			}
			for (const std::string& Bad : {std::string("ab"), std::string(64, 'a'), std::string("Files"), std::string("a{b"), std::string("a:b"), std::string("a/b"), std::string("a?b"), std::string("a b c")})
			{
				CHECK(!Server::WhyNoBucketName(Bad).empty());
			}
		});
		Run("bucket: a list is read with when each was written, and anything else is refused", []
		{
			const Server::FBucketList List = Server::ReadBucketList("<ListBucketResult><IsTruncated>true</IsTruncated><NextContinuationToken>on</NextContinuationToken><Contents><Key>a</Key>"
			                                                        "<LastModified>2009-10-12T17:50:30.000Z</LastModified><Size>7</Size></Contents><Contents><Key>b</Key><LastModified>soon</LastModified></Contents></ListBucketResult>");
			CHECK_EQ(List.Objects.size(), size_t{2});
			CHECK(List.Objects.at(0).Name == "a" && List.Objects.at(0).Size == 7 && List.Objects.at(0).Written == 1255369830);
			CHECK(List.Objects.at(1).Name == "b" && List.Objects.at(1).Written == 0);
			CHECK_EQ(List.More, "on");
			CHECK_EQ(Server::ReadBucketList("<ListBucketResult><IsTruncated>false</IsTruncated><NextContinuationToken>on</NextContinuationToken></ListBucketResult>").More, "");
			CHECK_ERROR("no list", Server::ReadBucketList("<Error/>"));
			CHECK_ERROR("no list", Server::ReadBucketList("not a list"));
		});
		Run("bucket: a busy store is asked again, one that is away is given up, and a wrong key is told", []
		{
			FBucketWorld World;
			Pretend::FBucketHouse& House = World.House;
			const auto Store = World.Open();
			House.BusyTimes = 2;
			Store->Put(GKey, 0, "kept");
			CHECK_EQ(Store->Read(GKey, 0, 4), "kept");
			House.HangUpTimes = 1; // it kept the bytes and did not say so: they are sent again, over themselves
			Store->Put(GOtherKey, 0, "kept too");
			CHECK_EQ(Store->Read(GOtherKey, 0, 8), "kept too");
			House.BusyTimes = 3;
			CHECK_ERROR("does not answer", Store->Read(GKey, 0, 4));
			CHECK_EQ(House.BusyTimes.load(), 0);
			CHECK_EQ(House.Unsigned(), 0);
			Server::FBucketPlace Wrong = House.Place();
			Wrong.SecretKey = "another";
			const auto Stranger = Server::OpenBucketStore(std::make_shared<const Server::FBucket>(Wrong), "one", {}, nullptr);
			CHECK_ERROR("cannot be read", Stranger->Read(GKey, 0, 4));
			CHECK_ERROR("cannot be kept", Stranger->Put(GKey, 0, "mine"));
			CHECK_ERROR("cannot be reached", Stranger->Put(GKey, 4, "mine"));
			CHECK_ERROR("refuses to list", Stranger->Remove(GKey));
			CHECK_EQ(Store->Read(GKey, 0, 4), "kept");
		});
		Run("bucket: an encrypted store is trusted only when who signed its certificate is known", []
		{
			Pretend::FBucketHouse const House(true);
			Server::FBucketPlace Place = House.Place();
			Place.Address = "https" + Place.Address.substr(4);
			CHECK_ERROR("does not answer", Server::OpenBucketStore(std::make_shared<const Server::FBucket>(Place), "one", {}, nullptr)->Put(GKey, 0, "kept"));
			CHECK(House.All().empty());
			const FKeptFiles Folder;
			std::filesystem::create_directories(Folder.Folder);
			Place.Certificates = (Folder.Folder / "who.pem").string();
			std::ofstream(Place.Certificates, std::ios::binary) << House.Certificate();
			const auto Store = Server::OpenBucketStore(std::make_shared<const Server::FBucket>(Place), "one", {}, nullptr);
			Store->Put(GKey, 0, "kept");
			CHECK_EQ(Store->Read(GKey, 0, 4), "kept");
		});
	}

	void PieceTests()
	{
		Run("bucket: a file is read across its pieces, from any place, whatever the pieces' lengths", []
		{
			FBucketWorld World;
			const auto Store = World.Open();
			const std::string Whole = Pattern(Core::FilePieceBytes + 1000);
			Store->Put(GKey, 0, std::string_view(Whole).substr(0, 10));
			Store->Put(GKey, 0, std::string_view(Whole).substr(0, Core::FilePieceBytes)); // sent again: the first is gone
			Store->Put(GKey, Core::FilePieceBytes, std::string_view(Whole).substr(Core::FilePieceBytes));
			CHECK_EQ(World.House.All().size(), size_t{2});
			CHECK(Store->Read(GKey, 0, Whole.size()) == Whole);
			CHECK(Store->Read(GKey, 0, Whole.size() + 5000) == Whole);
			CHECK(Store->Read(GKey, 0, 5) == Whole.substr(0, 5));
			CHECK(Store->Read(GKey, Core::FilePieceBytes - 3, 6) == Whole.substr(Core::FilePieceBytes - 3, 6));
			CHECK(Store->Read(GKey, Core::FilePieceBytes + 990, 100) == Whole.substr(Core::FilePieceBytes + 990));
			CHECK_EQ(Store->Read(GKey, Whole.size(), 10), "");
			for (const int At : {0, 3, 6, 9})
			{
				Store->Put(GOtherKey, static_cast<uint64_t>(At), std::string_view("abcdefghij").substr(static_cast<size_t>(At), 3));
			}
			for (size_t At = 0; At <= 10; ++At)
			{
				CHECK_EQ(Store->Read(GOtherKey, At, 4), std::string("abcdefghij").substr(At, 4));
			}
			CHECK_EQ(Store->Read(GOtherKey, 50, 4), "");
			World.House.Set("one/" + GOtherKey + "/odd", {.Bytes = "somebody else's", .Written = 100}); // no piece
			CHECK_EQ(Store->Read(GOtherKey, 7, 4), "hij");
			const std::vector<std::string> Asked = World.House.Asked();
			Store->Put(GOtherKey, 10, "k");
			const std::vector<std::string> Now = World.House.Asked();
			CHECK(std::ranges::count_if(Now, [](const std::string& One) noexcept
			{ return One.starts_with("GET "); }) == std::ranges::count_if(Asked, [](const std::string& One) noexcept
			{ return One.starts_with("GET "); })); // a piece is added without fetching the first
			CHECK_EQ(World.House.Unsigned(), 0);
		});
		Run("bucket: an empty file is there, a missing one is not, and a name is never made of anything but a key", []
		{
			FBucketWorld const World;
			const auto Store = World.Open();
			Store->Put(GKey, 0, "");
			CHECK_EQ(Store->Read(GKey, 0, 10), "");
			CHECK_EQ(Store->Read(GKey, 0, 0), "");
			CHECK_ERROR("cannot be read", Store->Read(GOtherKey, 0, 10));
			CHECK_ERROR("not there any more", Store->Put(GOtherKey, 10, "more"));
			const size_t Before = World.House.Asked().size();
			for (const std::string& Bad : {std::string("../database"), std::string(63, 'a'), std::string(64, 'A'), std::string()})
			{
				CHECK_ERROR("not the key", Store->Read(Bad, 0, 1));
				CHECK_ERROR("not the key", Store->Put(Bad, 0, "x"));
				CHECK_ERROR("not the key", Store->Remove(Bad)); // else every file would go with an empty one
			}
			CHECK_EQ(World.House.Asked().size(), Before);
		});
		Run("bucket: a store that answers a range of nothing with nothing is not asked for ever, and one that gives more than asked is not believed", []
		{
			FBucketWorld World;
			const auto Store = World.Open();
			World.House.bNothingIsPart = true;
			Store->Put(GKey, 0, "");
			CHECK_EQ(Store->Read(GKey, 0, 10), "");
			Store->Put(GOtherKey, 0, "small");
			CHECK_EQ(Store->Read(GOtherKey, 0, 10), "small");
			CHECK_EQ(Store->Read(GOtherKey, 5, 10), "");
			World.House.bNothingIsPart = false;
			World.House.bGivesAll = true;
			CHECK_EQ(Store->Read(GOtherKey, 0, 5), "small");
			CHECK_ERROR("cannot be read", Store->Read(GOtherKey, 0, 4));
		});
		Run("bucket: a file goes with all its pieces, and no other", []
		{
			FBucketWorld World;
			const auto Store = World.Open();
			for (const int At : {0, 1, 2, 3, 4})
			{
				Store->Put(GKey, static_cast<uint64_t>(At), "x");
			}
			Store->Put(GOtherKey, 0, "stays");
			World.Open("two")->Put(GKey, 0, "stays too");
			Store->Remove(GKey);
			CHECK_EQ(World.House.All().size(), size_t{2});
			CHECK(Store->Read(GOtherKey, 0, 5) == "stays" && World.Open("two")->Read(GKey, 0, 9) == "stays too");
			Store->Remove(GKey); // it is gone already
			Pretend::FBucketHouse& House = World.House;
			House.RefusedMethod = "PUT";
			House.Refuses = 507;
			CHECK_ERROR("no room left", Store->Put(GKey, 0, "x"));
			House.Refuses = 403;
			CHECK_ERROR("cannot be kept", Store->Put(GKey, 0, "x"));
			House.RefusedMethod = "DELETE";
			CHECK_ERROR("refuses to delete", Store->Remove(GOtherKey));
		});
		Run("bucket: what was written in a time is found by its newest piece, and only this database's", []
		{
			FBucketWorld World;
			Pretend::FBucketHouse& House = World.House;
			const auto Store = World.Open();
			House.Set("one/database", {.Bytes = "mark", .Written = 150});
			House.Set("one/" + GKey, {.Bytes = "no piece", .Written = 210});
			House.Set("one/odd/000000000001", {.Bytes = "no key", .Written = 150});
			House.Set(Piece("one", GKey, 0), {.Bytes = "x", .Written = 150});
			House.Set(Piece("one", GKey, 1), {.Bytes = "x", .Written = 200});
			House.Set(Piece("one", GOtherKey, 0), {.Bytes = "x", .Written = 120});
			House.Set(Piece("two", std::string(64, 'c'), 0), {.Bytes = "x", .Written = 150});
			const auto Written = [&](int From, int Upto, size_t Most)
			{ return Store->KeysWritten(Core::IFileStore::FTime(std::chrono::seconds(From)), Core::IFileStore::FTime(std::chrono::seconds(Upto)), Most); };
			CHECK(Written(100, 300, 10) == std::vector<std::string>({GKey, GOtherKey}));
			CHECK(Written(120, 200, 10) == std::vector<std::string>({GOtherKey}));
			CHECK(Written(121, 201, 10) == std::vector<std::string>({GKey}));
			CHECK_EQ(Written(100, 300, 1).size(), size_t{1});
		});
	}

	void MovingTests()
	{
		Run("bucket: files are brought over from the folder, and one half brought over is still whole", []
		{
			FBucketWorld World;
			const std::string Whole = Pattern((2 * Core::FilePieceBytes) + 7);
			for (size_t At = 0; At < Whole.size(); At += Core::FilePieceBytes)
			{
				World.Folder->Put(GKey, At, std::string_view(Whole).substr(At, Core::FilePieceBytes));
			}
			World.Folder->Put(GOtherKey, 0, "small");
			const auto Store = World.Open("one", {}, true);
			CHECK(Store->Read(GKey, 5, 100) == Whole.substr(5, 100));
			World.House.Set(Piece("one", GKey, Core::FilePieceBytes), {.Bytes = Whole.substr(Core::FilePieceBytes, Core::FilePieceBytes), .Written = 100}); // as far as another server came
			CHECK(Store->Read(GKey, 0, Whole.size()) == Whole);
			CHECK(Store->Read(GKey, Core::FilePieceBytes + 1, Whole.size()) == Whole.substr(Core::FilePieceBytes + 1));
			Store->TakeHome(GKey);
			Store->TakeHome(GOtherKey);
			CHECK_EQ(World.House.All().size(), size_t{4});
			CHECK_ERROR("cannot be read", World.Folder->Read(GKey, 0, 1));
			CHECK(Store->Read(GKey, 0, Whole.size()) == Whole && Store->Read(GOtherKey, 0, 100) == "small");
			const size_t Before = World.House.Asked().size();
			Store->TakeHome(GKey);                 // it is home
			Store->TakeHome(std::string(64, 'c')); // it is nowhere
			CHECK_EQ(World.House.Asked().size(), Before + 2);
			World.Folder->Put(GKey, 0, "as it was");
			Store->Remove(GKey);
			CHECK_ERROR("cannot be read", World.Folder->Read(GKey, 0, 1));
		});
		Run("bucket: without a folder there is nothing to bring over", []
		{
			FBucketWorld const World;
			const auto Store = World.Open();
			Store->TakeHome(GKey);
			CHECK(World.House.All().empty());
		});
		Run("bucket: a file of exactly some pieces is brought over whole, and a store that is full loses none", []
		{
			FBucketWorld World;
			const std::string Whole = Pattern(Core::FilePieceBytes);
			World.Folder->Put(GKey, 0, Whole);
			const auto Store = World.Open("one", {}, true);
			World.House.RefusedMethod = "PUT";
			World.House.Refuses = 507;
			CHECK_ERROR("no room left", Store->TakeHome(GKey));
			CHECK(Store->Read(GKey, 0, Whole.size()) == Whole);
			World.House.Refuses = 0;
			Store->TakeHome(GKey);
			CHECK(World.House.All().size() == 1 && Store->Read(GKey, 0, Whole.size()) == Whole);
		});
		Run("bucket: a file that cannot be read whole, or that the bucket does not hold whole, stays in the folder", []
		{
			// A folder on a share that is gone for one read: it gives half of what is asked.
			struct FShortStore : Core::IFileStore
			{
				FShortStore() = default;
				FShortStore(const FShortStore&) = delete;
				FShortStore& operator=(const FShortStore&) = delete;
				FShortStore(FShortStore&&) = delete;
				FShortStore& operator=(FShortStore&&) = delete;
				~FShortStore() override = default;
				std::shared_ptr<Core::IFileStore> Below{};
				mutable int Short = 1;
				void Put(const std::string& Key, uint64_t At, std::string_view Bytes) override
				{
					Below->Put(Key, At, Bytes);
				}
				std::string Read(const std::string& Key, uint64_t At, size_t Most) const override
				{
					std::string const Out = Below->Read(Key, At, Most);
					return Short-- > 0 ? Out.substr(0, Out.size() / 2) : Out;
				}
				std::optional<uint64_t> SizeOf(const std::string& Key) const override
				{
					return Below->SizeOf(Key);
				}
				void Remove(const std::string& Key) override
				{
					Below->Remove(Key);
				}
			};
			FBucketWorld World;
			const std::string Whole = Pattern(Core::FilePieceBytes + 9);
			World.Folder->Put(GKey, 0, std::string_view(Whole).substr(0, Core::FilePieceBytes));
			World.Folder->Put(GKey, Core::FilePieceBytes, std::string_view(Whole).substr(Core::FilePieceBytes));
			const auto Share = std::make_shared<FShortStore>();
			Share->Below = World.Folder;
			const auto Store = Server::OpenBucketStore(World.Bucket, "one", {}, Share);
			CHECK_ERROR("cannot be read", Store->TakeHome(GKey));
			CHECK(World.Folder->SizeOf(GKey) == Whole.size() && Store->Read(GKey, 0, Whole.size()) == Whole);
			CHECK(Store->TakeHome(GKey) && !World.Folder->SizeOf(GKey) && Store->Read(GKey, 0, Whole.size()) == Whole);
			// As a server left it that was stopped before the folder's went, and as a bucket has it that lost some.
			World.Folder->Put(GOtherKey, 0, "small");
			World.House.Set(Piece("one", GOtherKey, 0), {.Bytes = "sma", .Written = 100});
			CHECK(Store->TakeHome(GOtherKey) && World.Folder->SizeOf(GOtherKey));
			World.House.Set(Piece("one", GOtherKey, 0), {.Bytes = "small", .Written = 100});
			CHECK(Store->TakeHome(GOtherKey) && !World.Folder->SizeOf(GOtherKey));
		});
		Run("bucket: a copy of a database reads what is under the name of the one it came from, and deletes nothing there", []
		{
			FBucketWorld const World;
			World.Open("first")->Put(GKey, 0, "the original's");
			const auto Copy = World.Open("second", {"first"});
			CHECK_EQ(Copy->Read(GKey, 0, 14), "the original's");
			Copy->Remove(GKey);
			CHECK_EQ(World.Open("first")->Read(GKey, 0, 14), "the original's");
		});
		Run("bucket: a copy brings the files of the one it came from over inside the store, first piece last, and then reads none there", []
		{
			FBucketWorld World;
			Pretend::FBucketHouse& House = World.House;
			const std::string Whole = Pattern((2 * Core::FilePieceBytes) + 7);
			const auto Original = World.Open("first");
			for (size_t At = 0; At < Whole.size(); At += Core::FilePieceBytes)
			{
				Original->Put(GKey, At, std::string_view(Whole).substr(At, Core::FilePieceBytes));
			}
			Original->Put(GOtherKey, 0, "small");
			House.Set("first/" + GKey + "/odd", {.Bytes = "no piece", .Written = 100});
			const auto Kept = Under(House, "first");
			const auto Copy = World.Open("second", {"first"});
			CHECK(Copy->HomeName() == "bucket the-bucket second" && Original->HomeName() == "bucket the-bucket");
			// As far as another server came: a later piece is there, the first is not. What it lacks is read where it was.
			House.Set(Piece("second", GKey, Core::FilePieceBytes), {.Bytes = Whole.substr(Core::FilePieceBytes, Core::FilePieceBytes), .Written = 100});
			CHECK(Copy->Read(GKey, 0, Whole.size()) == Whole);
			CHECK(Copy->Read(GKey, Core::FilePieceBytes + 1, Whole.size()) == Whole.substr(Core::FilePieceBytes + 1));
			House.CopyErrorsInside = 1;
			CHECK_ERROR("cannot be kept", Copy->TakeHome(GKey));
			CHECK(!House.All().contains(Piece("second", GKey, 0)) && Copy->Read(GKey, 0, Whole.size()) == Whole);
			House.RefusedMethod = "PUT";
			House.Refuses = 507;
			CHECK_ERROR("no room left", Copy->TakeHome(GKey));
			House.Refuses = 0;
			const size_t Reads = ReadsUnder(House, "first");
			const size_t Before = House.Asked().size();
			Copy->TakeHome(GKey);
			const std::vector<std::string> Asked = House.Asked();
			const auto Firsts = std::count(Asked.begin() + NumberAs<std::ptrdiff_t>(Before), Asked.end(), "PUT " + Piece("second", GKey, 0));
			CHECK(Firsts == 1 && Asked.back() == "PUT " + Piece("second", GKey, 0)); // the first piece once, and last
			Copy->TakeHome(GOtherKey);
			Copy->TakeHome(std::string(64, 'c')); // it is nowhere
			CHECK(ReadsUnder(House, "first") == Reads && Under(House, "first") == Kept);
			CHECK_EQ(Under(House, "second").size(), size_t{4});
			for (const auto& [Name, Bytes] : Kept)
			{
				House.Forget(Name);
			}
			CHECK(Copy->Read(GKey, 0, Whole.size()) == Whole && Copy->Read(GOtherKey, 0, 100) == "small");
			// What is not whole under a name of before is brought from the folder; what is, from there: as it is read.
			World.Folder->Put(GKey, 0, "in the folder");
			World.Open("fourth")->Put(GOtherKey, 0, "from before");
			World.Folder->Put(GOtherKey, 0, "in the folder too");
			const auto Later = World.Open("third", {"first", "fourth"}, true);
			Later->TakeHome(GKey);
			Later->TakeHome(GOtherKey);
			CHECK(Later->Read(GKey, 0, 100) == "in the folder" && House.All().contains(Piece("third", GKey, 0)));
			CHECK_EQ(House.All().at(Piece("third", GOtherKey, 0)).Bytes, "from before");
			CHECK_EQ(House.Unsigned(), 0);
		});
		Run("bucket: a database's name goes whole, its mark last, and nothing that only begins the same", []
		{
			FBucketWorld World;
			Pretend::FBucketHouse& House = World.House;
			const std::string Own = std::format("{:036}", 1);
			const std::string Other = std::format("{:036}", 2);
			House.Set(Own + "/database", {.Bytes = "mark of one", .Written = 100});
			const auto Store = World.Open(Own);
			for (const std::string& Key : FStrings{GKey, std::string(64, 'f')}) // one after the mark in the list, one before
			{
				Store->Put(Key, 0, "x");
				Store->Put(Key, 1, "y");
			}
			World.Open(Other)->Put(GKey, 0, "stays");
			House.Set(Own + "-more/" + GKey, {.Bytes = "stays too", .Written = 100});
			const auto Notes = Server::NotesInBucket(World.Bucket);
			const auto Marked = [&](const std::string& Name, const std::string& Fingerprint)
			{ return Core::IsMarkedLike(*Notes, {.Own = Name, .Fingerprint = Fingerprint, .Running = "", .Claim = {}}); };
			CHECK(Marked(Own, "mark of one") && !Marked(Own, "mark of another") && !Marked(Other, "mark of one")); // the last was never marked
			House.Refuses = 403;
			CHECK_ERROR("cannot be read", Marked(Own, "mark of one"));
			House.RefusedMethod = "DELETE";
			CHECK_ERROR("refuses to delete", Server::DeleteDatabaseName(*World.Bucket, Own));
			CHECK(House.All().contains(Own + "/database"));
			House.Refuses = 0;
			for (const std::string& Bad : {std::string(), std::string("first"), Own + "/"})
			{
				CHECK_ERROR("not the name", Server::DeleteDatabaseName(*World.Bucket, Bad));
			}
			Server::DeleteDatabaseName(*World.Bucket, Own);
			CHECK(Under(House, Own).empty() && House.All().size() == 2);
			CHECK_EQ(House.Asked().back(), "DELETE " + Own + "/database");
			Server::DeleteDatabaseName(*World.Bucket, Own); // it is gone already
		});
		Run("bucket: a database marks its name in the bucket, and takes another when it is a copy", []
		{
			const FLoginWorld World;
			Pretend::FBucketHouse House;
			const FKeptFiles Files;
			Core::SetFileStore(Server::OpenDatabaseBucket(House.Place(), Files.Folder.string()));
			const std::string Own = SettingOf("database.uuid");
			CHECK(Own.size() == 36 && House.All().contains(Own + "/database"));
			CHECK_EQ(SettingOf("database.files_place"), "bucket the-bucket");
			if (OnPostgres())
			{ // what the database manager reads from outside is what the database marked its name with
				const Core::FFilesPlace Place = MustBeThere(Core::ReadFilesPlace(Program().Postgres, OpenedSchema()));
				CHECK(Place.Own == Own && House.All().at(Own + "/database").Bytes == Place.Fingerprint + "\n" + Core::FPlaceClaim::Read(Place.Claim).Word && Place.Before.empty() && Place.Home.empty());
				CHECK(!Place.Running.empty() && Core::FPlaceClaim::Read(Place.Claim).Run == Place.Running);
				CHECK(!Core::ReadFilesPlace(Program().Postgres, "no such schema"));
			}
			else
			{
				CHECK_ERROR("PostgreSQL", Core::ReadFilesPlace("host=127.0.0.1 port=1 dbname=none"));
			}
			Core::SetFileStore(Server::OpenDatabaseBucket(House.Place(), Files.Folder.string()));
			CHECK_EQ(SettingOf("database.uuid"), Own);
			House.Set(Own + "/database", {.Bytes = "another database", .Written = 100});
			Core::SetFileStore(Server::OpenDatabaseBucket(House.Place(), Files.Folder.string()));
			CHECK(SettingOf("database.uuid") != Own && SettingOf("database.files_before") == Own);
			if (OnPostgres())
			{
				const Core::FFilesPlace Place = MustBeThere(Core::ReadFilesPlace(Program().Postgres, OpenedSchema()));
				CHECK(Place.Own == SettingOf("database.uuid") && Place.Before == Own);
			}
			const std::string Nowhere = (Files.Folder / "not there").string();
			(void)Server::OpenDatabaseBucket(House.Place(), Nowhere);
			CHECK(!std::filesystem::exists(Nowhere));
			House.Refuses = 403;
			CHECK_ERROR("cannot be read", Server::OpenDatabaseBucket(House.Place(), Files.Folder.string()));
			House.RefusedMethod = "PUT";
			CHECK_ERROR("cannot be written to", Server::OpenDatabaseBucket(House.Place(), Files.Folder.string()));
		});
		Run("bucket: a server started without the bucket its files are in is told, and not left to find them missing", []
		{
			const FLoginWorld World;
			const Pretend::FBucketHouse House;
			const FKeptFiles Files;
			(void)Core::OpenDatabaseFiles(Files.Folder.string());
			(void)Server::OpenDatabaseBucket(House.Place(), Files.Folder.string());
			CHECK_ERROR("bucket the-bucket", Core::OpenDatabaseFiles(Files.Folder.string()));
			Server::FBucketPlace Elsewhere = House.Place();
			Elsewhere.Bucket = "the-bucket-2";
			CHECK_ERROR("", Server::OpenDatabaseBucket(Elsewhere, Files.Folder.string()));
		});
		Run("bucket: files people added are brought over by the hour, once for each place", []
		{
			const FLoginWorld World;
			const Pretend::FBucketHouse House;
			const FKeptFiles Files;
			Core::SetFileStore(Core::OpenDatabaseFiles(Files.Folder.string()));
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const st_id File = AskAs(Sal, "POST", "/api/files", {{"name", "plan.txt"}, {"size", 5}}).Body.at("id");
			CHECK_EQ(Server::Handle("POST", "/api/files/" + std::to_string(File) + "/0", "hello", Sal).Status, 200);
			LookAfterFiles();
			CHECK_EQ(SettingOf("database.files_home"), "yes");
			Core::SetFileStore(Server::OpenDatabaseBucket(House.Place(), Files.Folder.string()));
			CHECK_EQ(House.All().size(), size_t{1}); // the mark
			LookAfterFiles();
			CHECK_EQ(SettingOf("database.files_home"), "bucket the-bucket");
			CHECK_EQ(House.All().size(), size_t{2});
			std::filesystem::remove_all(Files.Folder);
			const Server::FReply Reply = Server::Handle("GET", "/api/files/" + std::to_string(File) + "/content", "", Sal);
			CHECK_EQ(Reply.Read ? Reply.Read(0, 5) : Reply.Body, "hello");
		});
		Run("bucket: a copy of a database brings its files over by the hour, once, though it was told they are home", []
		{
			const FLoginWorld World;
			Pretend::FBucketHouse House;
			const FKeptFiles Files;
			Core::SetFileStore(Server::OpenDatabaseBucket(House.Place(), Files.Folder.string()));
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const st_id File = AskAs(Sal, "POST", "/api/files", {{"name", "plan.txt"}, {"size", 5}}).Body.at("id");
			CHECK_EQ(Server::Handle("POST", "/api/files/" + std::to_string(File) + "/0", "hello", Sal).Status, 200);
			LookAfterFiles();
			const std::string First = SettingOf("database.uuid");
			CHECK_EQ(SettingOf("database.files_home"), "bucket the-bucket");
			House.Set(First + "/database", {.Bytes = "another database", .Written = 100}); // as a copy finds it: it came with the records
			Core::SetFileStore(Server::OpenDatabaseBucket(House.Place(), Files.Folder.string()));
			const std::string Second = SettingOf("database.uuid");
			CHECK(Second != First && Under(House, Second).size() == 1); // the mark
			HasHadItsPlace(std::chrono::hours(2));
			LookAfterFiles();
			CHECK_EQ(SettingOf("database.files_home"), "bucket the-bucket " + Second);
			CHECK_EQ(Under(House, Second).size(), size_t{2});
			for (const auto& [Name, Bytes] : Under(House, First))
			{
				House.Forget(Name);
			}
			const Server::FReply Reply = Server::Handle("GET", "/api/files/" + std::to_string(File) + "/content", "", Sal);
			CHECK_EQ(Reply.Read ? Reply.Read(0, 5) : Reply.Body, "hello");
			const size_t Before = House.Asked().size();
			LookAfterFiles();
			const std::vector<std::string> Asked = House.Asked();
			CHECK(std::none_of(Asked.begin() + static_cast<std::ptrdiff_t>(Before), Asked.end(), [](const std::string& One)
			{ return One.starts_with("HEAD "); })); // once: no file is looked for again
		});
	}

	void ServerBucketTestsEach()
	{
		RequestTests();
		PieceTests();
		MovingTests();
	}
} // namespace

extern const FArea ServerBucketTests;
constinit const FArea ServerBucketTests("bucket", {}, ServerBucketTestsEach);
