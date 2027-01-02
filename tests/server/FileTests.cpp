// Files on records: adding one piece by piece, whose it is, who may see it, and that its bytes go with it.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "access/AgentLimits.h"
#include "base/models/ir_attachment.h"
#include "basics/Crypto.h"
#include "basics/OpenFile.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include "records/FilePlace.h"
#include "records/Files.h"
#include "storage/Clashes.h"
#include "worlds/FileWorld.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"
#include "worlds/SentFiles.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <ios>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;
using std::string_view_literals::operator""sv;

// Papers everybody inside may see and salespeople may change, with files of each kind: a picture, one file, several,
// and one only a sales manager sees.
struct FPaper : TModel<FPaper>
{
	STRATA_MODEL_CLASS(FPaper)
	static constexpr auto _name = "tpaper.paper";
	static constexpr auto _description = "Paper";
	FChar Name = Char("name");
	FMany2one Photo = Image("photo");
	FMany2one Contract = File("contract");
	FMany2many Papers = Files("papers");
	FMany2many Drafts = Files("drafts");
	FMany2one Hidden = File("hidden").Groups("sale.group_sale_manager");
	FMany2one Once = File("once").Copy(false);
};

STRATA_STATIC_APP(AppTpaper, "tpaper", "1.0", "sale")
{
	App.Register<FPaper>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "paper_user,paper,model_tpaper_paper,base.group_user,1,0,0,0\n"
	                                         "paper_sales,paper,model_tpaper_paper,sale.group_sale_salesman,1,1,1,1\n");
}

namespace
{
	constexpr FFixedText PngStart = "\x89PNG\r\n\x1a\n picture";

	// A store in front of the one the server keeps: what a test changes of it, and the rest passed on.
	struct FStoreInFront : Core::IFileStore
	{
		FStoreInFront() = default;
		FStoreInFront(const FStoreInFront&) = delete;
		FStoreInFront& operator=(const FStoreInFront&) = delete;
		FStoreInFront(FStoreInFront&&) = delete;
		FStoreInFront& operator=(FStoreInFront&&) = delete;
		~FStoreInFront() override = default;
		std::shared_ptr<Core::IFileStore> Real = Core::FileStore();
		void Put(const std::string& Key, uint64_t At, std::string_view Bytes) override
		{
			Real->Put(Key, At, Bytes);
		}
		[[nodiscard]] std::string Read(const std::string& Key, uint64_t At, size_t Most) const override
		{
			return Real->Read(Key, At, Most);
		}
		void Remove(const std::string& Key) override
		{
			Real->Remove(Key);
		}
	};

	// The group of the bytes of files a key is held in (Core::HoldBytes).
	int GroupOf(const std::string& Key)
	{
		return static_cast<unsigned char>(Core::Crypto::Sha256(Key).at(0));
	}

	// Bytes put in the store as an upload puts them, under a key of the group asked for (any: -1), noted as this work's.
	std::string StoreBytes(const FEnv& Env, int Group = -1)
	{
		std::string Key = Core::Crypto::Hex(Core::Crypto::RandomBytes(32));
		while (Group >= 0 && GroupOf(Key) != Group)
		{
			Key = Core::Crypto::Hex(Core::Crypto::RandomBytes(32));
		}
		Core::FileStore()->Put(Key, 0, "bytes");
		Core::NoteBytesStored(Core::Owner(Env.Raw()), Key);
		return Key;
	}

	// A file nobody has saved on a record, whose bytes are under a key of that group (any: -1); saved.
	st_id FileInGroup(int Group = -1)
	{
		st_id File = 0;
		AsSystem([&](FEnv& Env)
		{
			File = Base::Create(Env["ir.attachment"], Env.Vals({{"name", "grouped"}, {"store_key", StoreBytes(Env, Group)}})).Id();
			Env.Commit();
		});
		return File;
	}

	// The sales world with papers, files kept in a folder of the test's own, and a login for each kind of person.
	struct FPaperWorld : FLoginWorld
	{
		const FKeptFiles Files{};
		const std::filesystem::path& Folder = Files.Folder;
		Server::FHeaders AsSal{}, AsNia{}, AsEva{}, AsAdmin{};
		st_id Paper = 0;
		FPaperWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "tpaper"})
		{
			AsSal = LogIn("sal", SalPw);
			AsNia = LogIn("nia", NiaPw);
			AsEva = LogIn("eva", EvaPw);
			AsAdmin = LogIn("admin", AdminPw);
			Paper = NewPaper({{"name", "one"}});
		}
		FPaperWorld(const FPaperWorld&) = delete;
		FPaperWorld& operator=(const FPaperWorld&) = delete;
		FPaperWorld(FPaperWorld&&) = delete;
		FPaperWorld& operator=(FPaperWorld&&) = delete;
		~FPaperWorld() = default;

		[[nodiscard]] st_id NewPaper(const FJsonDoc& Values) const
		{
			return On(AsSal, "tpaper.paper", "create", {{"values", Values}}).Body.value("id", st_id{0});
		}
		[[nodiscard]] FRemote Change(const Server::FHeaders& Who, const FJsonDoc& Values) const
		{
			return On(Who, "tpaper.paper", "write", {{"ids", {Paper}}, {"values", Values}});
		}
		FJsonDoc Held(const char* Field) const
		{
			return On(AsAdmin, "tpaper.paper", "read", {{"ids", {Paper}}, {"fields", {Field}}}).Body.at("records").at(0).at(Field);
		}
		// How many files the store holds.
		[[nodiscard]] int Kept() const
		{
			return Files.Count();
		}
	};

	// One change of a list: 4 puts a record in, 3 takes it out.
	FJsonDoc Command(int What, st_id Id)
	{
		return FJsonDoc::array({What, Id});
	}
	int64_t Rows(const char* Model)
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env[Model], FDomain()); });
		return Count;
	}

	void AddingTests()
	{
		Run("files: one arrives in pieces, goes on where it stopped, and is read as it was sent", []
		{
			const FPaperWorld World;
			const std::string First(Core::LeastPieceBytes, 'h');
			const std::string Whole = First + "world";
			const FRemote Begun = Begin(World.AsSal, "Plan \u00e9 1.txt", Whole.size());
			const st_id Id = Begun.Body["id"];
			const std::string Next = std::to_string(First.size());
			CHECK_EQ(Begun.Body["piece"], FJsonDoc(8 * 1024 * 1024));
			CHECK_EQ(Send(World.AsSal, Id, "0", First), 200);
			CHECK_EQ(Get(World.AsSal, Id).Status, 404); // half a file is not shown to anybody
			CHECK_EQ(World.Change(World.AsSal, {{"contract", Id}}).Status, 422);
			CHECK_EQ(Send(World.AsSal, Id, "0", First), 409);
			CHECK_EQ(Send(World.AsSal, Id, std::to_string(First.size() + 1), "orld"), 409);
			CHECK_EQ(Send(World.AsSal, Id, Next, "world!"), 400); // one byte more than was said
			CHECK_EQ(Send(World.AsSal, Id, Next, ""), 400);
			CHECK_EQ(AskAs(World.AsSal, "GET", "/api/files/" + std::to_string(Id)).Body.at("received"), FJsonDoc(First.size()));
			CHECK_EQ(Send(World.AsSal, Id, Next, "world"), 200);
			CHECK_EQ(AskAs(World.AsSal, "GET", "/api/files/" + std::to_string(Id)).Body, (FJsonDoc{{"id", Id}, {"name", "Plan \u00e9 1.txt"}, {"kind", "text/plain; charset=utf-8"}, {"size", Whole.size()}, {"small", false}, {"received", Whole.size()}, {"ready", true}}));
			const FGot Got = Get(World.AsSal, Id);
			CHECK(Got.Body == Whole);
			CHECK_EQ(Got.Reply.Read(First.size(), 3), std::string("wor"));
			CHECK_EQ(Got.Reply.Header("Content-Disposition"), std::string("attachment; filename*=UTF-8''Plan%20%c3%a9%201.txt"));
		});
		Run("files: an app makes one and reads it in pieces; it belongs to nobody's record until it is given to one", []
		{
			const FPaperWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Made = Base::AddFile(Env, "a.png", PngStart);
				CHECK(Made.Get("mimetype").AsStr() == "image/png" && Made.Get("file_size").AsInt() == 16 && Made.Get("res_model").IsNull());
				CHECK_EQ(Base::BytesOf(Made, 0, 100), PngStart);
				CHECK_EQ(Base::BytesOf(Made, 8, 4), PngStart.substr(8, 4));
				CHECK(Base::BytesOf(Made, 15, 5) == "e" && Base::BytesOf(Made, 16, 5).empty() && Base::BytesOf(Made, 99, 5).empty() && Base::BytesOf(Made, 0, 0).empty());
				Base::Write(Env["tpaper.paper"].Browse({World.Paper}), Env.Vals({{"photo", FValue::Ref(Made.Id())}}));
				CHECK_EQ(Made.Get("res_model").AsStr(), "tpaper.paper");
				CHECK_ERROR("a file's name is 1024 bytes at the most", Base::AddFile(Env, std::string(1025, 'n'), "b"));
				CHECK_EQ(Base::AddFile(Env, std::string(1024, 'n'), "b").Get("name").AsStr().size(), size_t{1024});
				const FRecordset Nothing = Base::AddFile(Env, "", "");
				CHECK(Base::BytesOf(Nothing, 0, 10).empty() && Nothing.Get("file_size").AsInt() == 0);
				Core::SetFileStore(nullptr);
				CHECK_ERROR("keeps no files", Base::AddFile(Env, "a", "b"));
				CHECK_ERROR("keeps no files", Base::BytesOf(Made, 0, 1));
				Core::SetFileStore(Core::OpenFolderStore(World.Folder.string()));
			});
		});
		Run("files: a picture for people who are not logged in comes without its notes, whole or not at all (1072)", []
		{
			const FPaperWorld World;
			AsSystem([](FEnv& Env)
			{
				const FRecordset Made = Base::AddFile(Env, "a.gif", "GIF89a\1\0\1\0\0\0\0!\xfe\4home\0;"sv);
				CHECK_EQ(Base::PictureToShow(Made, 22), "GIF89a\1\0\1\0\0\0\0;"sv);
				CHECK_ERROR("too large to be shown", Base::PictureToShow(Made, 21));
			});
		});
		Run("files: a store that cannot keep or find a file says so, and an app reads one file at a time", []
		{
			const FPaperWorld World;
			std::ofstream(World.Folder / "plain") << "not a folder";
			CHECK_ERROR("cannot be used", Core::OpenFolderStore((World.Folder / "plain").string()));
			const std::string Key(64, 'a');
			for (const std::string& NotKey : {Key.substr(1), Key + "a", Key.substr(2) + "..", "../" + Key.substr(3), Key.substr(1) + "A"})
			{ // only keys the store made, which name no other place
				CHECK_ERROR("not the key", Core::FileStore()->Read(NotKey, 0, 1));
			}
			AsSystem([&](FEnv& Env)
			{
				const FRecordset One = Base::AddFile(Env, "a.txt", "one");
				const FRecordset Two = Base::AddFile(Env, "b.txt", "two");
				CHECK_ERROR("expected one record", Base::BytesOf(One | Two, 0, 3));
				for (const auto& Entry : std::filesystem::directory_iterator(World.Folder))
				{
					std::filesystem::remove_all(Entry.path());
				}
				CHECK_ERROR("cannot be read", Base::BytesOf(One, 0, 3));
				for (int Nth = 0; Nth < 256; ++Nth)
				{ // where every folder of the store would go there is a file
					std::ofstream(World.Folder / std::format("{:02x}", Nth)) << "in the way";
				}
				CHECK_ERROR("cannot be kept", Base::AddFile(Env, "c.txt", "three"));
			});
		});
		Run("files: what is asked for wrongly is refused, and a server without a store keeps none", []
		{
			const FPaperWorld World;
			CHECK_EQ(AskAs(World.AsSal, "POST", "/api/files", {{"name", ""}, {"size", 1}}).Status, 400);
			CHECK_EQ(AskAs(World.AsSal, "POST", "/api/files", {{"name", "a"}}).Status, 400);
			CHECK_EQ(AskAs(World.AsSal, "POST", "/api/files", {{"name", "a"}, {"size", -1}}).Status, 400);
			CHECK_EQ(AskAs(World.AsSal, "POST", "/api/files", {{"size", 1}}).Status, 400);
			CHECK_EQ(AskAs(World.AsSal, "POST", "/api/files", {{"name", 5}, {"size", 1}}).Status, 400);
			CHECK_EQ(Begin(World.AsSal, "big", Core::MostFileBytes + 1).Status, 413);
			CHECK_EQ(Begin(World.AsSal, "big", Core::MostFileBytes).Status, 200);
			CHECK_EQ(AskAs({}, "POST", "/api/files", {{"name", "a"}, {"size", 1}}).Status, 401);
			const st_id Id = Add(World.AsSal, "text");
			CHECK_EQ(Get(World.AsSal, Id, "other").Status, 404);
			CHECK_EQ(Send(World.AsSal, Id, "other", "x"), 404);
			CHECK_EQ(Get(World.AsSal, Id + 1000).Status, 404);
			const st_id Empty = Add(World.AsSal, "");
			CHECK_EQ(Get(World.AsSal, Empty).Status, 200);
			Core::SetFileStore(nullptr);
			CHECK_EQ(Begin(World.AsSal, "a", 1).Status, 503);
			CHECK_EQ(Get(World.AsSal, Id).Status, 503);
			CHECK_EQ(World.Change(World.AsSal, {{"name", "saved all the same"}}).Status, 200);
		});
		Run("files: what is asked for at the edges of its sizes, or at no place a file has, is told so", []
		{
			const FPaperWorld World;
			for (const char* Wrong : {R"({"size": 1})", R"({"name": 5, "size": 1})", R"({"name": "a"})", R"({"name": "a", "size": "1"})"})
			{
				const Server::FReply Got = Server::Handle("POST", "/api/files", Wrong, World.AsSal);
				CHECK(Got.Status == 400 && Has(Got.Body, "say what the file is"));
			}
			const FRemote LongName = Begin(World.AsSal, std::string(1025, 'n'), 1);
			CHECK(LongName.Status == 400 && Has(LongName.Error(), "a file's name is 1024 bytes at the most"));
			CHECK_EQ(Begin(World.AsSal, std::string(1024, 'n'), 1).Status, 200);
			const st_id Big = Begin(World.AsSal, "big.bin", Core::FilePieceBytes + 1).Body.at("id");
			CHECK_EQ(Send(World.AsSal, Big, "0", std::string(Core::FilePieceBytes + 1, 'x')), 400); // more than a piece
			CHECK_EQ(Send(World.AsSal, Big, "0", std::string(Core::FilePieceBytes, 'x')), 200);
			CHECK_EQ(Send(World.AsSal, Big, std::to_string(Core::FilePieceBytes), "y"), 200);
			const FGot Whole = Get(World.AsSal, Big);
			CHECK(Whole.Reply.Size == Core::FilePieceBytes + 1 && Whole.Body.size() == Core::FilePieceBytes + 1 && Whole.Body.back() == 'y'); // larger than any small copy
			const std::string Nested(Core::DeepestJson + 10, '[');                                                                            // bytes, however much they look like JSON
			const st_id Brackets = Add(World.AsSal, Nested, "brackets.txt");
			CHECK_EQ(Get(World.AsSal, Brackets).Body, Nested);

			const std::string Picture = PngStart + std::string(Core::MostSmallBytes - PngStart.size(), 'x');
			const st_id Photo = Add(World.AsSal, PngStart + " the large one", "p.png");
			CHECK_EQ(Send(World.AsSal, Photo, "small", Picture + "x"), 400);
			CHECK_EQ(Send(World.AsSal, Photo, "small", Picture), 200); // as large as a small copy may be
			const FGot Small = Get(World.AsSal, Photo, "small");
			CHECK(Small.Reply.Size == Core::MostSmallBytes && Small.Body == Picture);

			const std::string Number = std::to_string(Big);
			for (const auto& [Method, Path] : std::vector<std::pair<const char*, std::string>>{{"GET", "/api/files"}, {"POST", "/api/files/" + Number}, {"POST", "/api/files/" + Number + "/content"}, {"GET", "/api/files/" + Number + "/0"}, {"POST", "/api/files/" + Number + "/0x"}, {"GET", "/api/files/99999999999999999999"}, {"POST", "/api/files/" + Number + "/99999999999999999999"}})
			{
				const Server::FReply Got = Server::Handle(Method, Path, "x", World.AsSal);
				CHECK_EQ(Got.Status == 404 ? std::string() : Path + " answered " + std::to_string(Got.Status), std::string());
			}
			CHECK_EQ(Server::Handle("PUT", "/api/files/" + Number, "", World.AsSal).Status, 405);
			// A file whose bytes went away between two pieces is not made again with zeros in front
			const st_id Lost = Begin(World.AsSal, "lost.bin", Core::FilePieceBytes + 1).Body.at("id");
			CHECK_EQ(Send(World.AsSal, Lost, "0", std::string(Core::FilePieceBytes, 'x')), 200);
			const int Before = World.Kept();
			for (const auto& One : std::filesystem::recursive_directory_iterator(World.Folder))
			{
				if (One.is_regular_file() && One.file_size() == Core::FilePieceBytes)
				{
					std::filesystem::remove(One.path());
				}
			}
			CHECK_EQ(World.Kept(), Before - 1);
			CHECK(Send(World.AsSal, Lost, std::to_string(Core::FilePieceBytes), "y") >= 400);
			CHECK_EQ(World.Kept(), Before - 1);
			const st_id Far = Begin(World.AsSal, "far.bin", 2).Body.at("id");
			CHECK_EQ(Send(World.AsSal, Far, std::to_string(std::numeric_limits<int64_t>::max()), "y"), 400); // a place past the end, as far as a number goes
			CHECK_EQ(Send(World.AsSal, Far, "1", "yy"), 400);
			AsSystem([&](FEnv& Env) { // on a record, but in none of its fields
				Base::Write(Env["ir.attachment"].Browse({Brackets}), Env.Vals({{"res_model", "tpaper.paper"}, {"res_id", World.Paper}}));
				Env.Commit();
			});
			CHECK_EQ(Get(World.AsSal, Brackets).Status, 404);
		});
		Run("files: a name in any language reaches the browser written so that nothing in it is taken for more", []
		{
			const FPaperWorld World;
			const st_id Id = Add(World.AsSal, "text", "0189AZaz_.-/:@[`{ \u00e9\"");
			CHECK_EQ(Get(World.AsSal, Id).Reply.Header("Content-Disposition"), std::string("attachment; filename*=UTF-8''0189AZaz_.-%2f%3a%40%5b%60%7b%20%c3%a9%22"));
			const st_id Paper = Add(World.AsSal, "%PDF-1.7", "a.pdf");
			CHECK_EQ(Get(World.AsSal, Paper, "small").Reply.Header("Content-Disposition").substr(0, 6), std::string("attach")); // no small copy: what is sent is no picture
			CHECK_EQ(Get(World.AsSal, Paper, "show").Reply.Header("Content-Disposition").substr(0, 6), std::string("inline"));
		});
		Run("files: in a folder whose path is as long as a folder's may be a file is kept, read, taken home and deleted like any other (648)", []
		{
			const FKeptFiles Kept;
			CHECK(Core::OfAnyLength(Kept.Folder / "short") == Kept.Folder / "short");
			const std::filesystem::path Long = LongFolderIn(Kept.Folder);
			const std::string Folder = Core::Utf8Of(Long);
			const std::string Key(64, 'a');
			const std::string Later(64, 'b');
			const std::string First = "11111111-1111-4111-8111-111111111111";
			const std::string Second = "22222222-2222-4222-8222-222222222222";
			const std::shared_ptr<Core::IFileStore> Store = Core::OpenFolderStore(Folder, First);
			Store->Put(Key, 0, "first ");
			Store->Put(Key, 6, "second");
			Store->Put(Later, 0, "another");
			CHECK_EQ(Store->Read(Key, 0, 100), std::string("first second"));
			CHECK(Store->SizeOf(Key) == uint64_t{12});
			CHECK_EQ(Store->KeysWritten({}, Core::IFileStore::FTime::max(), 10).size(), size_t{2});
			const std::shared_ptr<Core::IFileStore> Copy = Core::OpenFolderStore(Folder, Second, {First});
			CHECK(Copy->TakeHome(Key) && Copy->Read(Key, 0, 100) == "first second");
			const std::shared_ptr<Core::IPlaceNotes> Notes = Core::NotesInFolder(Folder);
			CHECK(Notes->Make(First, "note", "whose it is") && Notes->Read(First, "note") == "whose it is");
			Store->Remove(Key);
			CHECK(!Store->SizeOf(Key) && Store->SizeOf(Later) && Copy->SizeOf(Key));
			std::error_code Problem;
			std::filesystem::remove_all(Core::OfAnyLength(Long), Problem);
			CHECK(!Problem);
		});

		Run("files: a store that cannot be written to is the server's trouble, said so", []
		{
			const FPaperWorld World;
			// A store whose disk is away.
			struct FAwayStore : Core::IFileStore
			{
				FAwayStore() = default;
				FAwayStore(const FAwayStore&) = delete;
				FAwayStore& operator=(const FAwayStore&) = delete;
				FAwayStore(FAwayStore&&) = delete;
				FAwayStore& operator=(FAwayStore&&) = delete;
				~FAwayStore() override = default;
				[[noreturn]] void Put(const std::string& /*Key*/, uint64_t /*At*/, std::string_view /*Bytes*/) override
				{
					throw FError("the disk is away");
				}
				[[nodiscard]] std::string Read(const std::string& /*Key*/, uint64_t /*At*/, size_t /*Most*/) const noexcept override
				{
					return {};
				}
				void Remove(const std::string& /*Key*/) noexcept override
				{
				}
			};
			const st_id Started = Begin(World.AsSal, "later.txt", 4).Body.at("id");
			Core::SetFileStore(std::make_shared<FAwayStore>());
			const FRemote Empty = Begin(World.AsSal, "empty.txt", 0);
			CHECK(Empty.Status == 503 && Has(Empty.Error(), "the disk is away"));
			CHECK_EQ(Send(World.AsSal, Started, "0", "text"), 503);
			Core::SetFileStore(Core::OpenFolderStore(World.Folder.string()));
			CHECK_EQ(Send(World.AsSal, Started, "0", "text"), 200); // nothing was noted as received
		});
		Run("files: over the network, bytes go both ways as they are, and a download whose bytes are lost breaks off", []
		{
			const FPaperWorld World;
			std::string ErrorText;
			Server::FServer Server;
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const int Port = Server.Port();
			std::string Bytes;
			for (int Index = 0; Index < 600 * 1024; ++Index)
			{
				Bytes += NumberCutTo<char>(Index * 7 % 251);
			}
			const st_id Id = Begin(World.AsSal, "noise.bin", Bytes.size()).Body.at("id");
			const std::string Place = "/api/files/" + std::to_string(Id);
			CHECK_EQ(Server::Request("127.0.0.1", Port, "POST", Place + "/0", Bytes, World.AsSal, "text/plain").Status, 415);
			CHECK_EQ(Server::Request("127.0.0.1", Port, "POST", "/api/models/tpaper.paper/search", "{}", World.AsSal, "application/octet-stream").Status, 415); // bytes go to files only
			CHECK_EQ(Server::Request("127.0.0.1", Port, "POST", Place + "/0", Bytes, World.AsSal, "application/octet-stream").Status, 200);
			const Server::FReply Down = Server::Request("127.0.0.1", Port, "GET", Place + "/content", "", World.AsSal);
			CHECK(Down.Status == 200 && Down.Body == Bytes);
			CHECK_EQ(Down.Header("Content-Type"), std::string("application/octet-stream"));

			const st_id Short = Add(World.AsSal, "ten bytes!", "short.txt");
			for (const auto& One : std::filesystem::recursive_directory_iterator(World.Folder))
			{ // the store lost the end of it
				if (One.is_regular_file() && One.file_size() == 10)
				{
					std::filesystem::resize_file(One.path(), 4);
				}
			}
			const std::chrono::steady_clock::time_point From = std::chrono::steady_clock::now();
			const Server::FReply Lost = Server::Request("127.0.0.1", Port, "GET", "/api/files/" + std::to_string(Short) + "/content", "", World.AsSal);
			CHECK(Lost.Status != 200 || Lost.Body != "ten bytes!");
			CHECK(std::chrono::steady_clock::now() - From < std::chrono::seconds(10)); // it is not waited for
			Server.Stop();
		});
		Run("files: nobody fills the store with files they never save", []
		{
			const FPaperWorld World;
			constexpr int64_t Most = int64_t{2} * 1024 * 1024 * 1024;
			for (int Nth = 0; Nth < 5; ++Nth)
			{
				CHECK_EQ(Begin(World.AsSal, "big", static_cast<size_t>(Most)).Status, 200);
			}
			CHECK_EQ(Begin(World.AsSal, "small", 1).Status, 429);
			CHECK_EQ(Begin(World.AsSal, "empty", 0).Status, 200);
			CHECK_EQ(Begin(World.AsEva, "small", 1).Status, 200);
			AsSystem([](FEnv& Env) { // the administrator gives each person more room
				Env.SetSetting("unsaved_files_mb", int64_t{10240 + 1});
				Env.Commit();
			});
			CHECK_EQ(Begin(World.AsSal, "small", 1).Status, 200);
			for (int Nth = 0; Nth < 193; ++Nth)
			{
				Begin(World.AsSal, "empty", 0);
			}
			CHECK_EQ(Begin(World.AsSal, "the 201st", 0).Status, 429);
		});
		Run("files: one nobody saved goes after a day, with its bytes", []
		{
			const FPaperWorld World;
			const st_id Old = Add(World.AsSal, "old");
			const st_id Young = Add(World.AsSal, "young");
			const st_id Saved = Add(World.AsSal, "saved");
			CHECK_EQ(World.Change(World.AsSal, {{"contract", Saved}}).Status, 200);
			for (const st_id Id : {Old, Saved})
			{
				PutRaw("ir_attachment", Id, "write_date", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (int64_t{25} * 3600 * 1000000)}));
			}
			AsSystem([](FEnv& Env)
			{
				Env["ir.attachment"].CallDynamic("_cron_clear");
				Env.Commit();
			});
			CHECK_EQ(Get(World.AsSal, Old).Status, 404);
			CHECK_EQ(Get(World.AsSal, Young).Status, 200);
			CHECK_EQ(Get(World.AsSal, Saved).Status, 200);
			CHECK_EQ(World.Kept(), 2);
		});
		Run("files: the hourly clean-up passes over a file nobody saved for a day that somebody is saving now, and it stays (413)", []
		{
			const FPaperWorld World;
			const st_id File = Add(World.AsSal, "saving");
			PutRaw("ir_attachment", File, "write_date", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (int64_t{25} * 3600 * 1000000)}));
			const auto Handle = Host::NewEnvAs(World.Sal);
			const FEnv Saving(Handle.get());
			Base::Write(Saving["tpaper.paper"].Browse({World.Paper}), Saving.Vals({{"contract", FValue::Ref(File)}})); // not saved yet
			std::atomic<bool> bCleared = false;
			std::thread Clearing([&]
			{
				AsSystem([](FEnv& Env)
				{
					Env["ir.attachment"].CallDynamic("_cron_clear");
					Env.Commit();
				});
				bCleared = true;
			});
			CHECK(Becomes([&]
			{ return bCleared || SomeoneWaitsForALock(); }));
			CHECK(bCleared); // it did not wait for the save
			Saving.Commit();
			Clearing.join();
			CHECK_EQ(World.Held("contract")["id"], FJsonDoc(File));
			CHECK_EQ(Get(World.AsSal, File).Body, std::string("saving"));
		});
	}

	void OwnerTests()
	{
		Run("files: whoever may see the record may open its files, and nobody else", []
		{
			const FPaperWorld World;
			const st_id Mine = Add(World.AsSal, "mine");
			CHECK_EQ(Get(World.AsAdmin, Mine).Status, 404); // on no record yet: only who adds it
			CHECK_EQ(Send(World.AsAdmin, Mine, "small", PngStart), 404);
			CHECK_EQ(World.Change(World.AsAdmin, {{"contract", Mine}}).Status, 422);
			CHECK_EQ(World.Change(World.AsSal, {{"contract", Mine}}).Status, 200);
			CHECK_EQ(World.Held("contract")["id"], FJsonDoc(Mine));
			CHECK_EQ(Get(World.AsEva, Mine).Body, std::string("mine")); // she may look at papers
			CHECK_EQ(Get(World.AsNia, Mine).Status, 404);               // she has no role, and may see no paper
			const st_id Evas = Add(World.AsEva, "hers");
			CHECK_EQ(World.Change(World.AsEva, {{"contract", Evas}}).Status, 403); // but not change them
			CHECK_EQ(Send(World.AsSal, Mine, "small", PngStart), 409);             // saved is saved
			CHECK_EQ(Send(World.AsSal, Mine, "4", "more"), 409);
		});
		Run("files: a field some roles do not see keeps its file from them", []
		{
			const FPaperWorld World;
			const st_id Hidden = Add(World.AsAdmin, "for managers");
			CHECK_EQ(World.Change(World.AsAdmin, {{"hidden", Hidden}}).Status, 200);
			CHECK_EQ(Get(World.AsAdmin, Hidden).Status, 200);
			CHECK_EQ(Get(World.AsSal, Hidden).Status, 404);
		});
		Run("files: one belongs to one record, and goes when another takes its place or the record is deleted", []
		{
			const FPaperWorld World;
			const st_id First = Add(World.AsSal, "first");
			const st_id Second = Add(World.AsSal, "second");
			const st_id Photo = Add(World.AsSal, PngStart, "p.png");
			CHECK_EQ(World.Change(World.AsSal, {{"contract", First}, {"photo", Photo}}).Status, 200);
			CHECK_EQ(World.NewPaper({{"name", "two"}, {"contract", First}}), st_id{0}); // another record's
			CHECK_EQ(World.Change(World.AsSal, {{"photo", First}}).Status, 422);        // another field's
			CHECK_EQ(World.Change(World.AsSal, {{"contract", First}}).Status, 200);     // its own again
			const st_id Two = World.NewPaper({{"name", "two"}});
			CHECK_EQ(On(World.AsSal, "tpaper.paper", "write", {{"ids", {World.Paper, Two}}, {"values", {{"contract", First}}}}).Status, 422); // two records at once
			const FRemote Typed = On(World.AsSal, "tpaper.paper", "onchange", {{"values", {{"name", "two"}, {"contract", First}}}, {"field", "name"}});
			CHECK_EQ(Typed.Status, 200); // a form being filled in owns nothing yet: it is asked when it is saved
			CHECK_EQ(World.Kept(), 3);
			CHECK_EQ(World.Change(World.AsSal, {{"contract", Second}}).Status, 200);
			CHECK_EQ(Get(World.AsSal, First).Status, 404);
			CHECK_EQ(Get(World.AsSal, Photo).Status, 200);
			CHECK_EQ(World.Kept(), 2);
			CHECK_EQ(World.Change(World.AsSal, {{"contract", nullptr}}).Status, 200);
			CHECK_EQ(World.Kept(), 1);
			CHECK_EQ(On(World.AsSal, "tpaper.paper", "unlink", {{"ids", {World.Paper}}}).Status, 200);
			CHECK_EQ(World.Kept(), 0);
			CHECK_EQ(Rows("ir.attachment") + Rows("ir.attachment.going"), int64_t{0});
		});
		Run("files: an AI agent hands on no file, not even one its person added", []
		{
			const FPaperWorld World;
			const FRemote Made = AskAs(World.AsSal, "POST", "/api/session/agents", {{"name", "Helper"}, {"password", SalPw}, {"apps", FJsonDoc::array({{{"app", "tpaper"}, {"look", true}, {"change", true}}})}});
			CHECK_EQ(Made.Status, 200);
			const Server::FHeaders Agent{{"Authorization", "Bearer " + Made.Body["key"].get<std::string>()}};
			const st_id File = Add(World.AsSal, "theirs");
			const FRemote Handed = AskAs(Agent, "POST", "/api/mcp", {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", "change_records"}, {"arguments", {{"model", "tpaper.paper"}, {"ids", {World.Paper}}, {"values", {{"contract", File}}}}}}}});
			CHECK(Handed.Body["result"]["isError"] == true && Has(Handed.Body["result"]["content"][0]["text"].get<std::string>(), "An AI agent does not hand on files"));
			CHECK_EQ(World.Change(World.AsSal, {{"contract", File}}).Status, 200); // the person does
		});
		Run("files: bytes stored for a file that is not saved go again with it, also with a step taken back", []
		{
			const FPaperWorld World;
			const int Before = World.Kept();
			AsSystem([&](FEnv& Env)
			{
				Base::AddFile(Env, "gone.txt", "gone");
				CHECK_EQ(World.Kept(), Before + 1);
				Env.Rollback();
				CHECK_EQ(World.Kept(), Before);
				const FRecordset Kept = Base::AddFile(Env, "kept.txt", "kept");
				CHECK_ERROR("not this one", Env.Atomic([&]
				{
					Base::AddFile(Env, "step.txt", "step");
					CHECK_EQ(World.Kept(), Before + 2);
					throw FError("not this one");
				}));
				CHECK_EQ(World.Kept(), Before + 1);
				Env.Commit();
				CHECK_EQ(Base::BytesOf(Kept, 0, 10), "kept");
			});
			CHECK_EQ(World.Kept(), Before + 1);
		});
		Run("files: of two small copies sent at once for one file, one is kept and the other refused", []
		{
			const FPaperWorld World;
			const st_id File = Add(World.AsSal, PngStart, "p.png");
			const int Before = World.Kept();
			const auto First = Host::NewEnvAs(World.Sal);
			const auto Second = Host::NewEnvAs(World.Sal);
			const FEnv One(First.get());
			const FEnv Two(Second.get());
			CHECK(Core::AddSmallCopy(One["ir.attachment"].Sudo().Browse({File}), PngStart + " one")); // kept, not saved yet
			bool bSecondAdded = true;
			std::thread Later([&]
			{
				bSecondAdded = Core::AddSmallCopy(Two["ir.attachment"].Sudo().Browse({File}), PngStart + " two");
				Two.Commit();
			});
			CHECK(Becomes([]
			{ return SomeoneWaitsForALock(); })); // the second waits for the first, at the file's row
			One.Commit();
			Later.join();
			CHECK(!bSecondAdded);
			CHECK_EQ(World.Kept(), Before + 1);
			CHECK_EQ(Get(World.AsSal, File, "small").Body, PngStart + " one");
		});
		Run("files: a small copy for a file that has one is refused before its bytes are stored (415)", []
		{
			const FPaperWorld World;
			const st_id File = Add(World.AsSal, PngStart, "p.png");
			AsSystem([&](FEnv& Env)
			{
				CHECK(Core::AddSmallCopy(Env["ir.attachment"].Sudo().Browse({File}), PngStart + " one"));
				Env.Commit();
			});
			struct FCountingStore : FStoreInFront
			{
				FCountingStore() = default;
				FCountingStore(const FCountingStore&) = delete;
				FCountingStore& operator=(const FCountingStore&) = delete;
				FCountingStore(FCountingStore&&) = delete;
				FCountingStore& operator=(FCountingStore&&) = delete;
				~FCountingStore() override = default;

				std::atomic<int> Puts = 0;
				void Put(const std::string& Key, uint64_t At, std::string_view Bytes) override
				{
					++Puts;
					FStoreInFront::Put(Key, At, Bytes);
				}
			};
			const auto Counting = std::make_shared<FCountingStore>();
			Core::SetFileStore(Counting);
			AsSystem([&](FEnv& Env)
			{ CHECK(!Core::AddSmallCopy(Env["ir.attachment"].Sudo().Browse({File}), PngStart + " two")); });
			Core::SetFileStore(Counting->Real);
			CHECK_EQ(Counting->Puts.load(), 0);
			CHECK_EQ(Get(World.AsSal, File, "small").Body, PngStart + " one");
		});
		Run("files: a small copy is in the store before its file is held, so a slow store holds up nobody else (415)", []
		{
			const FPaperWorld World;
			const st_id File = Add(World.AsSal, PngStart, "p.png");
			// A store that keeps a file only once somebody has changed the row of the one it is for, or after the longest wait.
			struct FWaitingStore : FStoreInFront
			{
				FWaitingStore() = default;
				FWaitingStore(const FWaitingStore&) = delete;
				FWaitingStore& operator=(const FWaitingStore&) = delete;
				FWaitingStore(FWaitingStore&&) = delete;
				FWaitingStore& operator=(FWaitingStore&&) = delete;
				~FWaitingStore() override = default;

				std::atomic<bool> bPutting = false, bChanged = false, bWaitedInVain = false;
				void Put(const std::string& Key, uint64_t At, std::string_view Bytes) override
				{
					bPutting = true;
					bWaitedInVain = !Becomes([&]() noexcept
					{ return bChanged.load(); });
					FStoreInFront::Put(Key, At, Bytes);
				}
			};
			const auto Slow = std::make_shared<FWaitingStore>();
			Core::SetFileStore(Slow);
			const auto Handle = Host::NewEnvAs(World.Sal);
			FEnv One(Handle.get());
			bool bAdded = false;
			std::thread Small([&]
			{
				bAdded = Core::AddSmallCopy(One["ir.attachment"].Sudo().Browse({File}), PngStart + " small");
				One.Commit();
			});
			CHECK(Becomes([&]() noexcept
			{ return Slow->bPutting.load(); }));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["ir.attachment"].Browse({File}), Env.Vals({{"name", "renamed.png"}}));
				Env.Commit();
			});
			Slow->bChanged = true;
			Small.join();
			Core::SetFileStore(Slow->Real);
			CHECK(bAdded && !Slow->bWaitedInVain);
			CHECK_EQ(Get(World.AsSal, File, "small").Body, PngStart + " small");
		});
		Run("files: a copy made while its file is deleted waits for the delete and is refused, or is waited for and keeps the bytes (413)", []
		{
			const FPaperWorld World;
			const auto Meanwhile = [&](bool bDeleteFirst)
			{
				const st_id Original = Add(World.AsSal, "shared");
				const auto First = Host::NewEnv();
				const auto Second = Host::NewEnv();
				FEnv Deleting(First.get());
				FEnv Copying(Second.get());
				std::string CopySaid = "not done";
				st_id Copied = 0;
				const auto Copy = [&]
				{
					try
					{
						Copied = Base::Copy(Copying["ir.attachment"].Browse({Original}), Copying.Vals({})).Id();
						Copying.Commit();
						CopySaid.clear();
					}
					catch (const std::exception& Problem)
					{
						CopySaid = Problem.what();
						Copying.Rollback();
					}
				};
				std::string DeleteSaid;
				const auto Delete = [&]
				{
					try
					{
						Base::Unlink(Deleting["ir.attachment"].Browse({Original}));
						Deleting.Commit();
					}
					catch (const std::exception& Problem)
					{
						DeleteSaid = Problem.what();
						Deleting.Rollback();
					}
				};
				if (bDeleteFirst)
				{
					Base::Unlink(Deleting["ir.attachment"].Browse({Original})); // not saved yet
				}
				else
				{
					Copied = Base::Copy(Copying["ir.attachment"].Browse({Original}), Copying.Vals({})).Id();
				}
				std::thread Later(bDeleteFirst ? std::function<void()>(Copy) : std::function<void()>(Delete));
				CHECK(Becomes([]
				{ return SomeoneWaitsForALock(); })); // the second waits for the first
				bDeleteFirst ? Deleting.Commit() : Copying.Commit();
				Later.join();
				CHECK_EQ(DeleteSaid, std::string());
				AsSystem([](FEnv& Env)
				{
					Env["ir.attachment"].CallDynamic("_cron_clear");
					Env.Commit();
				});
				std::string Bytes;
				AsSystem([&](FEnv& Env)
				{ Bytes = Copied ? std::string(Base::BytesOf(Env["ir.attachment"].Browse({Copied}), 0, 10)) : CopySaid; });
				return Bytes;
			};
			CHECK(Has(Meanwhile(true), "The file is not there any more"));
			CHECK_EQ(World.Kept(), 0);
			CHECK_EQ(Meanwhile(false), std::string("shared"));
			CHECK_EQ(World.Kept(), 1);
		});
		Run("files: whoever may not copy a file is refused before it is held, and is told nothing of whether it is there (413)", []
		{
			const FPaperWorld World;
			const st_id File = Add(World.AsSal, "held");
			const auto Handle = Host::NewEnvAs(Administrator()); // may read files, as Settings does, and make none
			FEnv Admin(Handle.get());
			const auto Said = [&](st_id Id)
			{
				try
				{
					Base::Copy(Admin["ir.attachment"].Browse({Id}), Admin.Vals({}));
					return std::string("copied");
				}
				catch (const std::exception& Problem)
				{
					return std::string(Problem.what());
				}
			};
			const std::string There = Said(File);
			CHECK(Has(There, "may not create"));
			CHECK_EQ(Said(File + 1000), There);
			AsSystem([&](FEnv& Env) { // while the refused work goes on, nobody waits for it
				CHECK_EQ(Env["ir.attachment"].TakeFree(FDomain{{"id", ST_EQ, FValue(File)}}).Ids(), std::vector<st_id>{File});
			});
		});
		Run("files: of two that name the same bytes deleted at the same time, the second counts the first gone, and the bytes go (413)", []
		{
			const FPaperWorld World;
			const st_id Original = Add(World.AsSal, "twice");
			st_id Copied = 0;
			AsSystem([&](FEnv& Env)
			{
				Copied = Base::Copy(Env["ir.attachment"].Browse({Original}), Env.Vals({})).Id();
				Env.Commit();
			});
			const int Before = World.Kept();
			const auto First = Host::NewEnv();
			const auto Second = Host::NewEnv();
			const FEnv One(First.get());
			const FEnv Two(Second.get());
			Base::Unlink(One["ir.attachment"].Browse({Original})); // not saved yet
			std::thread Later([&]
			{
				Base::Unlink(Two["ir.attachment"].Browse({Copied}));
				Two.Commit();
			});
			CHECK(Becomes([]
			{ return SomeoneWaitsForALock(); })); // the second waits for the first, at the bytes
			One.Commit();
			Later.join();
			AsSystem([](FEnv& Env)
			{
				Env["ir.attachment"].CallDynamic("_cron_clear");
				Env.Commit();
			});
			CHECK_EQ(World.Kept(), Before - 1);
		});
		Run("files: a row made or changed to name the bytes of a file being deleted waits for the deletion and is refused (413)", []
		{
			const FPaperWorld World;
			using FNaming = std::function<void(const FEnv&, const std::string&, st_id)>;
			const auto Meanwhile = [&](const FNaming& Name)
			{
				const st_id Going = Add(World.AsSal, "going");
				const st_id Other = Add(World.AsSal, "other");
				std::string Key;
				AsSystem([&](FEnv& Env)
				{ Key = std::string(Env["ir.attachment"].Browse({Going}).Get("store_key").AsStr()); });
				const auto First = Host::NewEnv();
				const auto Second = Host::NewEnv();
				const FEnv Deleting(First.get());
				const FEnv Naming(Second.get());
				Base::Unlink(Deleting["ir.attachment"].Browse({Going})); // not saved yet
				std::string Said = "not refused";
				std::thread Later([&]
				{
					try
					{
						Name(Naming, Key, Other);
						Naming.Commit();
					}
					catch (const std::exception& Problem)
					{
						Said = Problem.what();
						Naming.Rollback();
					}
				});
				CHECK(Becomes([]
				{ return SomeoneWaitsForALock(); })); // the second waits for the first, at the bytes
				Deleting.Commit();
				Later.join();
				return Said;
			};
			CHECK(Has(Meanwhile([](const FEnv& Env, const std::string& Key, st_id Other)
			{ Base::Copy(Env["ir.attachment"].Browse({Other}), Env.Vals({{"store_key", Key}})); }),
			          "The file is not there any more"));
			CHECK(Has(Meanwhile([](const FEnv& Env, const std::string& Key, st_id)
			{ Base::Create(Env["ir.attachment"], Env.Vals({{"name", "named"}, {"store_key", Key}})); }),
			          "The file is not there any more"));
			CHECK(Has(Meanwhile([](const FEnv& Env, const std::string& Key, st_id Other)
			{ Base::Write(Env["ir.attachment"].Browse({Other}), Env.Vals({{"small_key", Key}})); }),
			          "The file is not there any more"));
		});
		Run("files: a row changed back to name the bytes another change is taking it from waits for that change, and is refused (413)", []
		{
			const FPaperWorld World;
			const st_id File = Add(World.AsSal, "kept");
			const st_id Spare = Add(World.AsSal, "spare");
			std::string Key;
			std::string SpareKey;
			AsSystem([&](FEnv& Env)
			{
				Key = std::string(Env["ir.attachment"].Browse({File}).Get("store_key").AsStr());
				SpareKey = std::string(Env["ir.attachment"].Browse({Spare}).Get("store_key").AsStr());
			});
			const auto First = Host::NewEnv();
			const auto Second = Host::NewEnv();
			const FEnv Changing(First.get());
			const FEnv Back(Second.get());
			Base::Write(Changing["ir.attachment"].Browse({File}), Changing.Vals({{"store_key", SpareKey}})); // nobody names Key after it
			std::string Said = "not refused";
			std::thread Later([&]
			{
				try
				{
					Base::Write(Back["ir.attachment"].Browse({File}), Back.Vals({{"store_key", Key}}));
					Back.Commit();
				}
				catch (const std::exception& Problem)
				{
					Said = Problem.what();
					Back.Rollback();
				}
			});
			CHECK(Becomes([]
			{ return SomeoneWaitsForALock(); })); // at the row: what it named before is read once it is held
			Changing.Commit();
			Later.join();
			CHECK(Has(Said, "The file is not there any more"));
		});
		Run("files: a row names only bytes the same work stored and has not given up, that another row names, or that it named already (413)", []
		{
			const FPaperWorld World;
			const st_id File = Add(World.AsSal, "kept");
			AsSystem([&](FEnv& Env)
			{
				const std::string Key(Env["ir.attachment"].Browse({File}).Get("store_key").AsStr());
				Base::Write(Env["ir.attachment"].Browse({File}), Env.Vals({{"store_key", Key}, {"name", "kept again"}})); // its own
				const std::string Stored = StoreBytes(Env);
				const std::string GivenUp = StoreBytes(Env);
				Base::Create(Env["ir.attachment"], Env.Vals({{"name", "made"}, {"store_key", Stored}}));
				Base::Unlink(Base::Create(Env["ir.attachment"], Env.Vals({{"name", "made and deleted"}, {"store_key", GivenUp}}))); // its bytes are going
				const int64_t Before = Base::SearchCount(Env["ir.attachment"], FDomain{});
				CHECK_ERROR("The file is not there any more", Base::Create(Env["ir.attachment"], Env.Vals({{"name", "again"}, {"store_key", GivenUp}})));
				CHECK_ERROR("The file is not there any more", Base::Create(Env["ir.attachment"], Env.Vals({{"name", "nobody's"}, {"store_key", Core::Crypto::Hex(Core::Crypto::RandomBytes(32))}})));
				CHECK_EQ(Base::SearchCount(Env["ir.attachment"], FDomain{}), Before); // a refused one leaves no row
				Env.Commit();
			});
			CHECK_EQ(Get(World.AsSal, File).Body, std::string("kept"));
		});
		Run("files: a file made with bytes the same work stored waits for no deletion of files (413)", []
		{
			const FPaperWorld World;
			const st_id Going = FileInGroup();
			int Group = 0;
			AsSystem([&](FEnv& Env)
			{ Group = GroupOf(std::string(Env["ir.attachment"].Browse({Going}).Get("store_key").AsStr())); });
			const auto First = Host::NewEnv();
			const auto Second = Host::NewEnv();
			const FEnv Deleting(First.get());
			const FEnv Making(Second.get());
			Base::Unlink(Deleting["ir.attachment"].Browse({Going})); // holds its group, not saved
			std::atomic<bool> bMade = false;
			std::thread Make([&]
			{
				Base::Create(Making["ir.attachment"], Making.Vals({{"name", "made"}, {"store_key", StoreBytes(Making, Group)}}));
				bMade = true;
				Making.Commit();
			});
			CHECK(Becomes([&]
			{ return bMade || SomeoneWaitsForALock(); }));
			CHECK(bMade.load());
			Deleting.Commit();
			Make.join();
		});
		Run("files: a work holds the groups of bytes in their order, and one below a group it holds that another holds ends it as a clash, not in a wait", []
		{
			const FPaperWorld World;
			const st_id Low = FileInGroup(10);
			const st_id AlsoLow = FileInGroup(10);
			const st_id High = FileInGroup(200);
			const auto First = Host::NewEnv();
			const auto Second = Host::NewEnv();
			const FEnv Other(First.get());
			const FEnv Mine(Second.get());
			Base::Unlink(Other["ir.attachment"].Browse({Low})); // holds group 10
			std::atomic<bool> bDone = false;
			std::string Said;
			std::thread Delete([&]
			{
				try
				{
					Base::Unlink(Mine["ir.attachment"].Browse({High}));    // group 200
					Base::Unlink(Mine["ir.attachment"].Browse({AlsoLow})); // group 10, below it
				}
				catch (const std::exception& Problem)
				{
					Said = Problem.what();
				}
				Mine.Rollback();
				bDone = true;
			});
			CHECK(Becomes([&]
			{ return bDone || SomeoneWaitsForALock(); }));
			CHECK(bDone.load());
			Other.Rollback();
			Delete.join();
			CHECK(Has(Said, "try again"));
		});
		Run("files: work refused a group of bytes that other work still holds waits for it when it is done again, instead of using up its tries at once (413)", []
		{
			const FPaperWorld World;
			const st_id Low = FileInGroup(10);
			const st_id AlsoLow = FileInGroup(10);
			const st_id High = FileInGroup(200);
			const auto First = Host::NewEnv();
			const FEnv Other(First.get());
			Base::Unlink(Other["ir.attachment"].Browse({Low})); // holds group 10
			std::atomic<bool> bDone = false;
			std::atomic<int> Tries = 0;
			std::string Said;
			std::thread Delete([&]
			{
				try
				{
					Core::DoAgainOnClash([&]
					{
						++Tries;
						const auto Second = Host::NewEnv();
						const FEnv Mine(Second.get());
						Base::Unlink(Mine["ir.attachment"].Browse({High}));    // group 200
						Base::Unlink(Mine["ir.attachment"].Browse({AlsoLow})); // group 10, below it
						Mine.Commit();
					});
				}
				catch (const std::exception& Problem)
				{
					Said = Problem.what();
				}
				bDone = true;
			});
			CHECK(Becomes([&]
			{ return bDone || SomeoneWaitsForALock(); }));
			CHECK(!bDone.load());
			CHECK(Core::Owner(Other.Raw())->Store().TakeKeyIfFree("the bytes of files, group 200")); // it waits with nothing held out of order
			Other.Rollback();
			Delete.join();
			CHECK_EQ(Said, std::string());
			CHECK_EQ(Tries.load(), 2);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["ir.attachment"].Browse({Low, AlsoLow, High}).Exists().Ids(), std::vector<st_id>{Low}); });
		});
		Run("files: a try that clashed over a group of bytes leaves the next one all it had and wanted, told once, and nothing where nobody tries again (413)", []
		{
			const FPaperWorld World;
			const auto First = Host::NewEnv();
			const auto Second = Host::NewEnv();
			const FEnv Other(First.get());
			const FEnv Mine(Second.get());
			const auto Hold = [](const FEnv& Env, std::initializer_list<int> Groups)
			{
				std::vector<std::string> Keys;
				for (const int Group : Groups)
				{
					Keys.push_back(StoreBytes(Env, Group));
				}
				Core::HoldBytes(Core::Owner(Env.Raw()), Keys);
			};
			Hold(Other, {10});
			{
				const Core::FNextTry NextTry;
				CHECK(Core::FNextTry::ToHoldFirst().empty());
				Hold(Mine, {200});
				Hold(Mine, {150}); // free
				CHECK_ERROR("try again", Hold(Mine, {5, 10}));
				CHECK(Core::FNextTry::ToHoldFirst() == (std::set<int>{5, 10, 150, 200}));
				CHECK(Core::FNextTry::ToHoldFirst().empty());
			}
			CHECK_ERROR("try again", Hold(Mine, {10}));
			CHECK(Core::FNextTry::ToHoldFirst().empty());
			Mine.Rollback();
			Hold(Mine, {150}); // nothing is held any more: in order again
			Mine.Rollback();
			Other.Rollback();
		});
		Run("files: of two deletions of the same file at once, the second waits for the first and is told the file is gone (413)", []
		{
			const FPaperWorld World;
			const st_id File = FileInGroup();
			const auto First = Host::NewEnv();
			const auto Second = Host::NewEnv();
			const FEnv One(First.get());
			const FEnv Two(Second.get());
			Base::Unlink(One["ir.attachment"].Browse({File})); // not saved yet
			std::string Said;
			std::thread Later([&]
			{
				try
				{
					Base::Unlink(Two["ir.attachment"].Browse({File}));
				}
				catch (const std::exception& Problem)
				{
					Said = Problem.what();
				}
				Two.Rollback();
			});
			CHECK(Becomes([]
			{ return SomeoneWaitsForALock(); }));
			One.Commit();
			Later.join();
			CHECK(Has(Said, "The file is not there any more"));
		});
		Run("files: a deletion of more files than there are groups of bytes to hold holds each group once (413)", []
		{
			const FPaperWorld World;
			std::vector<st_id> Ids;
			AsSystem([&](FEnv& Env)
			{
				for (int Nth = 0; Nth < 200; ++Nth)
				{ // two keys each: more than the groups
					Ids.push_back(Base::Create(Env["ir.attachment"], Env.Vals({{"name", "many"}, {"store_key", StoreBytes(Env)}, {"small_key", StoreBytes(Env)}})).Id());
				}
				Env.Commit();
			});
			const int Before = World.Kept();
			const auto Handle = Host::NewEnv();
			const FEnv Deleting(Handle.get());
			Base::Unlink(Deleting["ir.attachment"].Browse(Ids.data(), NumberAs<uint32_t>(Ids.size())));
			std::optional<int64_t> Told;
			CHECK(Becomes([&]
			{ return (Told = NamesKept()).has_value(); }));
			const int64_t Kept = MustBeThere(Told);
			CHECK(OnPostgres() ? Kept > 0 && Kept <= Core::BytesLockGroups : Kept == 0);
			Deleting.Commit();
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Base::SearchCount(Env["ir.attachment"], FDomain{{"name", ST_EQ, "many"}}), int64_t{0});
				Env["ir.attachment"].CallDynamic("_cron_clear"); // what could not go at once
				Env.Commit();
			});
			CHECK_EQ(World.Kept(), Before - 400); // and their bytes are gone
		});
		Run("files: one read before a small copy was added to it is deleted with both its bytes, and without a clash (413)", []
		{
			const FPaperWorld World;
			const st_id File = Add(World.AsSal, PngStart, "p.png");
			const int Before = World.Kept();
			const auto Handle = Host::NewEnv();
			const FEnv Deleting(Handle.get());
			CHECK_EQ(std::string(Deleting["ir.attachment"].Browse({File}).Get("name").AsStr()), std::string("p.png")); // read before
			AsSystem([&](FEnv& Env)
			{
				CHECK(Core::AddSmallCopy(Env["ir.attachment"].Sudo().Browse({File}), PngStart + " small"));
				Env.Commit();
			});
			CHECK_EQ(World.Kept(), Before + 1);
			Base::Unlink(Deleting["ir.attachment"].Browse({File}));
			Deleting.Commit();
			AsSystem([](FEnv& Env)
			{
				Env["ir.attachment"].CallDynamic("_cron_clear");
				Env.Commit();
			});
			CHECK_EQ(World.Kept(), Before - 1);
		});
		Run("files: of one piece that is sent twice at once, one is kept and the other told where the next one starts", []
		{
			// Lets another request come between the bytes and the row that says they are there.
			struct FMeetingStore : FStoreInFront
			{
				FMeetingStore() = default;
				FMeetingStore(const FMeetingStore&) = delete;
				FMeetingStore& operator=(const FMeetingStore&) = delete;
				FMeetingStore(FMeetingStore&&) = delete;
				FMeetingStore& operator=(FMeetingStore&&) = delete;
				~FMeetingStore() override = default;
				std::function<void()> Meanwhile{};
				void Put(const std::string& Key, uint64_t At, std::string_view Bytes) override
				{
					FStoreInFront::Put(Key, At, Bytes);
					if (const auto Once = std::exchange(Meanwhile, nullptr))
					{
						Once();
					}
				}
			};
			const FPaperWorld World;
			const st_id File = Begin(World.AsSal, "plan.txt", 4).Body.at("id");
			int Second = 0;
			std::thread Later;
			const auto Store = std::make_shared<FMeetingStore>();
			Store->Meanwhile = [&]
			{
				Later = std::thread([&]
				{ Second = Send(World.AsSal, File, "0", "late"); });
				std::this_thread::sleep_for(std::chrono::seconds(2)); // the second may get as far as it can: it waits for the first
			};
			Core::SetFileStore(Store);
			CHECK_EQ(Send(World.AsSal, File, "0", "kept"), 200);
			Later.join();
			CHECK_EQ(Second, 409);
			CHECK_EQ(Get(World.AsSal, File).Body, "kept");
		});
		Run("files: of two saves at once that name one new file, one takes it and the other is refused", []
		{
			const FPaperWorld World;
			const st_id File = Add(World.AsSal, "one");
			const st_id Other = World.NewPaper({{"name", "two"}});
			const auto First = Host::NewEnvAs(World.Sal);
			const auto Second = Host::NewEnvAs(World.Sal);
			const FEnv One(First.get());
			const FEnv Two(Second.get());
			Base::Write(One["tpaper.paper"].Browse({World.Paper}), One.Vals({{"contract", FValue::Ref(File)}})); // taken, not saved yet
			std::string SecondSaid = "not done";
			std::thread Later([&]
			{
				try
				{
					Base::Write(Two["tpaper.paper"].Browse({Other}), Two.Vals({{"contract", FValue::Ref(File)}}));
					Two.Commit();
					SecondSaid.clear();
				}
				catch (const std::exception& Problem)
				{
					SecondSaid = Problem.what();
					Two.Rollback();
				}
			});
			CHECK(Becomes([]
			{ return SomeoneWaitsForALock(); })); // the second waits for the first, at the file's row
			One.Commit();
			Later.join();
			CHECK(Has(SecondSaid, "belongs to another record"));
			CHECK_EQ(World.Held("contract")["id"], FJsonDoc(File));
		});
		Run("files: a copied record has files of its own with the same bytes, which stay when the first is deleted (1068)", []
		{
			const FPaperWorld World;
			const auto New = [&](const char* Bytes)
			{ return Add(World.AsSal, Bytes, std::string(Bytes) + ".txt"); };
			const st_id Photo = Add(World.AsSal, std::string(PngStart), "p.png");
			const st_id One = New("1");
			const st_id Two = New("2");
			const st_id Kept = New("4");
			CHECK_EQ(World.Change(World.AsSal, {{"photo", Photo}, {"contract", New("3")}, {"once", New("5")}, {"papers", {Command(4, One), Command(4, Two)}}}).Error(), std::string());
			const st_id Hidden = Add(World.AsAdmin, "secret", "h.txt");
			CHECK_EQ(World.Change(World.AsAdmin, {{"hidden", Hidden}}).Error(), std::string());
			const int Before = World.Kept();
			Core::SetRoomForFiles(PngStart.size() * 2, 0); // the photo has room once more, the others then have none
			const FRemote Full = On(World.AsSal, "tpaper.paper", "copy", {{"ids", {World.Paper}}, {"values", FJsonDoc::object()}});
			CHECK_EQ(Full.Status, 422);
			CHECK_EQ(Full.Error(), std::string(Core::FStoreFull().what()));
			Core::SetRoomForFiles(0, 0);
			const FRemote Copied = On(World.AsSal, "tpaper.paper", "copy", {{"ids", {World.Paper}}, {"values", {{"contract", Kept}}}});
			CHECK_EQ(Copied.Error(), std::string());
			CHECK_EQ(World.Kept(), Before);                                                                                          // no bytes are stored twice
			CHECK_EQ(On(World.AsNia, "tpaper.paper", "copy", {{"ids", {World.Paper}}, {"values", FJsonDoc::object()}}).Status, 404); // not there, for somebody who may not read it
			AsSystem([&](FEnv& Env)
			{
				const FRecordset All = Base::Search(Env["tpaper.paper"], FDomain().OrderBy("id"));
				CHECK_EQ(All.Num(), 2U);
				const FRecordset First = All[0];
				const FRecordset Copy = All[1];
				CHECK(Copy.Related("photo").Id() != Photo && Base::BytesOf(Copy.Related("photo"), 0, 100) == PngStart);
				CHECK_EQ(Copy.Related("photo").Get("res_id").AsInt(), Copy.Id());
				CHECK_EQ(First.Related("photo").Id(), Photo);
				CHECK_EQ(Copy.Related("contract").Id(), Kept); // what the copy is given goes before
				CHECK_EQ(Copy.Related("papers").Num(), 2U);
				CHECK_EQ((Copy.Related("papers") - First.Related("papers")).Num(), 2U);
				CHECK(Copy.Related("once").IsEmpty() && Copy.Related("hidden").IsEmpty()); // whoever copied does not see the second
				CHECK_EQ(Base::Copy(First, Env.Vals()).Related("hidden").Get("name").AsStr(), std::string_view("h.txt"));
				const auto Limits = std::make_shared<Core::FAgentLimits>();
				Limits->Apps["tpaper"] = ST_PERM_ALL;
				Core::Owner(Env.Raw())->Who.Agent = Limits;
				const FRecordset OfAgent = Base::Copy(First, Env.Vals()); // an AI agent hands on no files
				CHECK(OfAgent.Related("photo").IsEmpty() && OfAgent.Related("papers").IsEmpty());
				Core::Owner(Env.Raw())->Who.Agent = nullptr;
			});
			CHECK_EQ(On(World.AsSal, "tpaper.paper", "unlink", {{"ids", {World.Paper}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Copy = Base::Search(Env["tpaper.paper"], FDomain());
				CHECK_EQ(Base::BytesOf(Copy.Related("photo"), 0, 100), PngStart);
			});
		});
		Run("files: a field with several adds to them and takes away one by one; two fields keep theirs apart", []
		{
			const FPaperWorld World;
			const st_id One = Add(World.AsSal, "1", "1.txt");
			const st_id Two = Add(World.AsSal, "2", "2.txt");
			const st_id Draft = Add(World.AsSal, "3", "3.txt");
			CHECK_EQ(World.Change(World.AsSal, {{"papers", {Command(4, One), Command(4, Two)}}, {"drafts", FJsonDoc::array({Command(4, Draft)})}}).Error(), std::string());
			CHECK_EQ(World.Held("papers").size(), size_t{2});
			for (const FJsonDoc& Other : {FJsonDoc::array({0, 0, FJsonDoc{{"name", "made"}}}), FJsonDoc::array({1, Two, FJsonDoc{{"name", "renamed"}}}), Command(2, Two)})
			{ // a file is added and read at /api/files, never made or changed through a record
				CHECK_EQ(World.Change(World.AsAdmin, {{"papers", FJsonDoc::array({Other})}}).Status, 400);
			}
			CHECK_EQ(World.Held("drafts")[0]["name"], FJsonDoc("3.txt"));
			CHECK_EQ(World.Change(World.AsSal, {{"papers", FJsonDoc::array({Command(3, One)})}}).Status, 200);
			CHECK_EQ(World.Held("papers")[0], (FJsonDoc{{"id", Two}, {"name", "2.txt"}, {"kind", "text/plain; charset=utf-8"}, {"size", 1}, {"small", false}}));
			CHECK_EQ(World.Kept(), 2);
			CHECK_EQ(On(World.AsSal, "tpaper.paper", "unlink", {{"ids", {World.Paper}}}).Status, 200);
			CHECK_EQ(World.Kept(), 0);
		});
		Run("files: bytes go only once the change is saved, and later when the store was away", []
		{
			const FPaperWorld World;
			const st_id Id = Add(World.AsSal, "kept");
			CHECK_EQ(World.Change(World.AsSal, {{"contract", Id}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["tpaper.paper"].Browse({World.Paper}));
				Env.Rollback();
				Env.Commit();
			});
			CHECK_EQ(Get(World.AsSal, Id).Body, std::string("kept"));
			const auto Store = Core::FileStore();
			Core::SetFileStore(nullptr);
			CHECK_EQ(On(World.AsSal, "tpaper.paper", "unlink", {{"ids", {World.Paper}}}).Status, 200);
			CHECK_EQ(World.Kept(), 1);
			CHECK_EQ(Rows("ir.attachment.going"), int64_t{1});
			Core::SetFileStore(Store);
			AsSystem([](FEnv& Env)
			{
				Env["ir.attachment"].CallDynamic("_cron_clear");
				Env.Commit();
			});
			CHECK_EQ(World.Kept(), 0);
			CHECK_EQ(Rows("ir.attachment.going"), int64_t{0});
			// A copy of a file holds the same bytes: they go with the last of the two (F10).
			const st_id Original = Add(World.AsSal, "shared");
			st_id Copied = 0;
			AsSystem([&](FEnv& Env)
			{
				Copied = Base::Copy(Env["ir.attachment"].Browse({Original}), Env.Vals({})).Id();
				Env.Commit();
			});
			const auto Clear = [](st_id Attachment)
			{
				AsSystem([Attachment](FEnv& Env)
				{
					Base::Unlink(Env["ir.attachment"].Browse({Attachment}));
					Env.Commit();
					Env["ir.attachment"].CallDynamic("_cron_clear");
					Env.Commit();
				});
			};
			Clear(Original);
			CHECK_EQ(World.Kept(), 1);
			Clear(Copied);
			CHECK_EQ(World.Kept(), 0);
		});
	}

	void ShowingTests()
	{
		Run("files: only what cannot run anything is shown in the browser, whatever its name says", []
		{
			const FPaperWorld World;
			const auto Shown = [&](const std::string& Bytes, const char* Name)
			{
				const Server::FReply Reply = Get(World.AsSal, Add(World.AsSal, Bytes, Name), "show").Reply;
				return Reply.Header("Content-Type") + " " + Reply.Header("Content-Disposition").substr(0, 6);
			};
			CHECK_EQ(Shown(PngStart, "a.html"), std::string("image/png inline"));
			CHECK_EQ(Shown("<html><script>alert(1)</script>", "a.png"), std::string("text/plain; charset=utf-8 inline"));
			CHECK_EQ(Shown(std::string("MZ\x90\0\x03", 5), "a.pdf"), std::string("application/octet-stream attach"));
			CHECK_EQ(Shown("%PDF-1.7", "a"), std::string("application/pdf inline"));
			CHECK_EQ(Core::KindOfBytes(std::string("RIFF1234WEBPVP8 ", 16)).Mime, std::string("image/webp"));
			CHECK_EQ(Core::KindOfBytes(std::string("\0\0\0\x18"
			                                       "ftypisom",
			                                       12))
			             .Mime,
			         std::string("video/mp4"));
			CHECK_EQ(Core::KindOfBytes("\xff\xd8\xff\xe0").Mime, std::string("image/jpeg"));
			CHECK_EQ(Core::KindOfBytes("caf\xc3\xa9 \xe2\x82").Mime, std::string("text/plain; charset=utf-8")); // cut off within a character
			CHECK_EQ(Core::KindOfBytes("\xe2\x82 caf").Mime, std::string("application/octet-stream"));
			CHECK_EQ(Core::KindOfBytes("tab\tline\r\n").Mime, std::string("text/plain; charset=utf-8"));
			CHECK_EQ(Core::KindOfBytes("bell\x07").Mime, std::string("application/octet-stream"));
			CHECK_EQ(Core::KindOfBytes("a\x80\x80\x80\x80").Mime, std::string("application/octet-stream")); // more than a character holds
			for (const char* NotWebp : {"RIFF1234WAVEfmt ", "RIFX1234WEBPVP8 "})
			{
				CHECK_EQ(Core::KindOfBytes(NotWebp).Mime, std::string("text/plain; charset=utf-8"));
			}
			for (const char* Brand : {"isom", "mp42", "avc1"})
			{
				CHECK_EQ(Core::KindOfBytes(std::string("\0\0\0\x18"
				                                       "ftyp",
				                                       8) +
				                           Brand)
				             .Mime,
				         std::string("video/mp4"));
			}
			CHECK_EQ(Core::KindOfBytes(std::string("\0\0\0\x18"
			                                       "ftypqt  ",
			                                       12))
			             .Mime,
			         std::string("application/octet-stream"));
			CHECK_EQ(Core::KindOfBytes(std::string("\0\0\0\x18"
			                                       "fxyzisom",
			                                       12))
			             .Mime,
			         std::string("application/octet-stream"));
			const FGot Got = Get(World.AsSal, Add(World.AsSal, PngStart), "content");
			CHECK_EQ(Got.Reply.Header("Content-Type"), std::string("application/octet-stream"));
			CHECK(Has(Got.Reply.Header("Content-Security-Policy"), "sandbox"));
		});
		Run("files: a picture has a small copy, and a browser that has it is told so", []
		{
			const FPaperWorld World;
			const st_id Id = Add(World.AsSal, PngStart + " the large one", "p.png");
			CHECK_EQ(Send(World.AsSal, Id, "small", "no picture"), 400);
			CHECK_EQ(Send(World.AsSal, Id, "small", PngStart + std::string(Core::MostSmallBytes, 'x')), 400);
			CHECK_EQ(Get(World.AsSal, Id, "small").Body, PngStart + " the large one"); // none yet
			CHECK_EQ(Send(World.AsSal, Id, "small", PngStart), 200);
			CHECK_EQ(Send(World.AsSal, Id, "small", PngStart), 409);
			const FGot Small = Get(World.AsSal, Id, "small");
			CHECK_EQ(Small.Body, PngStart);
			CHECK_EQ(Small.Reply.Header("Content-Type"), std::string("image/png"));
			CHECK_EQ(Get(World.AsSal, Id, "small", {{"If-None-Match", Small.Reply.Header("ETag")}}).Status, 304);
			CHECK_EQ(Get(World.AsSal, Id, "show", {{"If-None-Match", Small.Reply.Header("ETag")}}).Status, 200);
			CHECK_EQ(Get(World.AsAdmin, Id, "small", {{"If-None-Match", Small.Reply.Header("ETag")}}).Status, 404);
			CHECK_EQ(World.Change(World.AsSal, {{"photo", Id}}).Status, 200);
			CHECK_EQ(World.Held("photo")["small"], FJsonDoc(true));
			CHECK_EQ(World.Change(World.AsSal, {{"photo", nullptr}}).Status, 200);
			CHECK_EQ(World.Kept(), 0); // both copies
			const FJsonDoc Fields = On(World.AsSal, "tpaper.paper", "fields_get").Body.at("fields");
			const auto KindOf = [&](const char* Name)
			{
				for (const FJsonDoc& Field : Fields)
				{
					if (Field["name"] == Name)
					{
						return Field.value("file", std::string());
					}
				}
				return std::string("no such field");
			};
			CHECK_EQ((FStrings{KindOf("photo"), KindOf("contract"), KindOf("papers"), KindOf("name")}), (FStrings{"image", "file", "files", ""}));
		});
		Run("files: what a browser keeps of a file is known by its bytes, not by a number that a database brought back gives again", []
		{
			const FPaperWorld World;
			const st_id File = Add(World.AsSal, "before");
			const st_id Other = Add(World.AsSal, "after!");
			const std::string Mark = Get(World.AsSal, File).Reply.Header("ETag");
			CHECK(!Mark.empty() && Get(World.AsSal, File, "content", {{"If-None-Match", Mark}}).Status == 304);
			PutRaw("ir_attachment", File, "store_key", FValue(std::string_view(KeyOf(Other)))); // the same number, another file
			const FGot Now = Get(World.AsSal, File, "content", {{"If-None-Match", Mark}});
			CHECK(Now.Status == 200 && Now.Body == "after!" && Now.Reply.Header("ETag") != Mark);
		});
		Run("files: a person gives themselves a picture, and nobody else", []
		{
			const FPaperWorld World;
			const st_id Face = Add(World.AsEva, PngStart, "me.png");
			const st_id Other = Add(World.AsSal, PngStart, "other.png");
			CHECK_EQ(On(World.AsEva, "res.users", "call/change_own_picture", {{"ids", FJsonDoc::array()}, {"args", {Face}}}).Error(), std::string());
			const auto Shown = [&](st_id User)
			{ return On(World.AsSal, "res.users", "read", {{"ids", {User}}, {"fields", {"image_1920"}}}).Body.at("records").at(0).at("image_1920"); };
			CHECK_EQ(Shown(World.Eva)["id"], FJsonDoc(Face));
			CHECK_EQ(Get(World.AsSal, Face).Status, 200); // colleagues see it
			CHECK(On(World.AsEva, "res.users", "call/change_own_picture", {{"ids", FJsonDoc::array()}, {"args", {Other}}}).Status >= 400);
			CHECK_EQ(Shown(World.Eva)["id"], FJsonDoc(Face));
			CHECK_EQ(On(World.AsEva, "res.users", "call/change_own_picture", {{"ids", FJsonDoc::array()}, {"args", {nullptr}}}).Status, 200);
			CHECK_EQ(Shown(World.Eva), FJsonDoc(nullptr));
		});
	}
} // namespace

// The folders of databases: each keeps its files in one of its own, and only ever clears away what is there.
namespace
{
	std::filesystem::path Place(const std::filesystem::path& Folder, const std::string& Key)
	{
		return Folder / Key.substr(0, 2) / Key;
	}
	// Bytes nobody named, written at a place two days ago or now.
	std::string Stray(const std::filesystem::path& Folder, bool bOld)
	{
		const std::string Key = Core::Crypto::Hex(Core::Crypto::RandomBytes(32));
		std::filesystem::create_directories(Place(Folder, Key).parent_path());
		std::ofstream(Place(Folder, Key), std::ios::binary) << "stray";
		if (bOld)
		{
			std::filesystem::last_write_time(Place(Folder, Key), std::filesystem::file_time_type::clock::now() - std::chrono::hours(48));
		}
		return Key;
	}
} // namespace

// What an app adds to contacts, which stay when it goes: a picture, and a list of files.
STRATA_STATIC_APP(AppTbadge, "tbadge", "1.0", "")
{
	App.Extend("res.partner").Field("badge", Image()).Field("letters", Files());
}

namespace
{
	void LeavingTests()
	{
		Run("files: those in fields an app added to records that stay go when it is uninstalled, and are counted before", []
		{
			const FLoginWorld World(true, {"sale", "tbadge"});
			const FKeptFiles Files;
			st_id Kept = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Partner = Env["res.partner"].Browse({World.Partner});
				const std::vector<st_id> Letters{Base::AddFile(Env, "1.txt", "one").Id(), Base::AddFile(Env, "2.txt", "two").Id()};
				const st_id Badge = Base::AddFile(Env, "b.png", PngStart).Id();
				const st_id Picture = Base::AddFile(Env, "own.png", PngStart).Id();
				Base::Write(Partner, Env.Vals({{"badge", FValue::Ref(Badge)}, {"letters", FValue::Ids(Letters)}, {"image_1920", FValue::Ref(Picture)}}));
				Kept = Partner.Related("image_1920").Id();
				Env.Commit();
			});
			CHECK(Kept != 0 && Files.Count() == 4);
			std::vector<Host::FDeletedRecords> Goes;
			std::string Why;
			CHECK(Host::WhatUninstallDeletes("tbadge", Goes, Why));
			const auto Counted = [&](const std::string& Field)
			{
				const auto Found = std::ranges::find_if(Goes, [&](const Host::FDeletedRecords& One)
				{ return One.Model == "res.partner." + Field; });
				return Found == Goes.end() ? int64_t{0} : Found->Count;
			};
			CHECK(Counted("badge") == 1 && Counted("letters") == 2 && Counted("image_1920") == 0);
			CHECK(Host::Uninstall("tbadge", Why));
			CHECK_EQ(Why, std::string());
			CHECK(Rows("ir.attachment") == 1 && !KeyOf(Kept).empty());
			ClearDaily();
			CHECK_EQ(Files.Count(), 1);
		});
	}

	void PartTests()
	{
		Run("files: the part that is asked for is sent, so that a film can be wound forward and a download goes on", []
		{
			const FPaperWorld World;
			const std::string Whole = std::string(300000, 'a') + "0123456789" + std::string(300000, 'b');
			const std::string Address = "/api/files/" + std::to_string(Add(World.AsSal, Whole)) + "/content";
			std::string Problem;
			Server::FServer Server;
			CHECK(Server.Start("127.0.0.1", 0, Problem));
			const auto Part = [&](const char* Range)
			{
				Server::FHeaders Sent = World.AsSal;
				Sent.emplace_back("Range", Range);
				return Server::Request("127.0.0.1", Server.Port(), "GET", Address, "", std::string_view(Range).empty() ? World.AsSal : Sent);
			};
			CHECK(Part("").Status == 200 && Part("").Body == Whole);
			const Server::FReply Middle = Part("bytes=300000-300009");
			CHECK_EQ(Middle.Status, 206);
			CHECK_EQ(Middle.Body, "0123456789");
			CHECK_EQ(Middle.Header("Content-Range"), "bytes 300000-300009/600010");
			CHECK(Part("bytes=10-").Body == Whole.substr(10) && Part("bytes=-5").Body == "bbbbb");
			const Server::FReply Beyond = Part("bytes=700000-700009");
			CHECK(Beyond.Status == 416 && !Strata::HasPart(Beyond.Body, "bbb"));
			// Asked for in very many pieces at once, all of it is sent instead: each piece would be read by itself.
			std::string Pieces = "bytes=0-0";
			for (int Index = 1; Index < 16; ++Index)
			{
				Pieces += "," + std::to_string(Index * 10'000) + "-" + std::to_string(Index * 10'000);
			}
			CHECK_EQ(Part(Pieces.c_str()).Status, 206);
			const Server::FReply Many = Part((Pieces + ",200000-200000").c_str());
			CHECK(Many.Status == 200 && Many.Body == Whole);
			Server.Stop();
		});
	}

	void FolderTests()
	{
		Run("files: a database keeps its files in a folder of its own, and brings there once those kept where all were before", []
		{
			const FPaperWorld World;
			const st_id Early = Add(World.AsSal, "from before");
			const st_id Later = Add(World.AsSal, "also from before");
			const std::string EarlyKey = KeyOf(Early);
			const std::string LaterKey = KeyOf(Later);
			CHECK(std::filesystem::exists(Place(World.Folder, EarlyKey)));
			Core::SetFileStore(Core::OpenDatabaseFiles(World.Folder.string()));
			const std::string Own = SettingOf("database.uuid");
			CHECK(Own.size() == 36 && std::filesystem::exists(World.Folder / Own / "database"));
			CHECK_EQ(Get(World.AsSal, Early).Body, "from before"); // read, and brought home
			CHECK(std::filesystem::exists(Place(World.Folder / Own, EarlyKey)) && !std::filesystem::exists(Place(World.Folder, EarlyKey)));
			const st_id New = Add(World.AsSal, "new");
			CHECK(std::filesystem::exists(Place(World.Folder / Own, KeyOf(New))));
			Core::SetFileStore(Core::OpenDatabaseFiles(World.Folder.string()));
			CHECK_EQ(SettingOf("database.uuid"), Own); // the same folder, the next time
			CHECK(std::filesystem::exists(Place(World.Folder, LaterKey)) && SettingOf("database.files_home").empty());
			LookAfterFiles();
			CHECK(std::filesystem::exists(Place(World.Folder / Own, LaterKey)) && !std::filesystem::exists(Place(World.Folder, LaterKey)));
			CHECK_EQ(SettingOf("database.files_home"), "yes");
			CHECK_EQ(Get(World.AsSal, Later).Body, "also from before");
		});
		Run("files: bytes no row names are never taken for ones that may go: the operator is told of those of the last days, once", []
		{
			const FPaperWorld World;
			Core::SetFileStore(Core::OpenDatabaseFiles(World.Folder.string()));
			const std::filesystem::path Home = World.Folder / SettingOf("database.uuid");
			const st_id Saved = Add(World.AsSal, "saved");
			const st_id Unsaved = Add(World.AsSal, "not saved yet");
			CHECK_EQ(World.Change(World.AsSal, {{"contract", Saved}}).Status, 200);
			for (const st_id File : {Saved, Unsaved})
			{
				std::filesystem::last_write_time(Place(Home, KeyOf(File)), std::filesystem::file_time_type::clock::now() - std::chrono::hours(48));
			}
			const std::string Old = Stray(Home, true);
			const std::string Young = Stray(Home, false);
			const std::string Shared = Stray(World.Folder, true);
			const std::string Other = Stray(World.Folder / "0b8a3a52-0000-4000-8000-000000000001", true);
			ClearDaily();
			CHECK(FileNotices().size() == 1 && Has(FileNotices().at(0), "1 files that were written since the last look"));
			CHECK(std::filesystem::exists(Place(Home, Old)) && std::filesystem::exists(Place(Home, Young)) && std::filesystem::exists(Place(World.Folder, Shared)));
			CHECK(std::filesystem::exists(Place(World.Folder / "0b8a3a52-0000-4000-8000-000000000001", Other)));
			CHECK(Get(World.AsSal, Saved).Body == "saved" && Get(World.AsSal, Unsaved).Body == "not saved yet");
			ClearDaily(); // of those it told before it says nothing again
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::Search(Env["ir.notice"], FDomain{{"key", ST_EQ, "files unnamed"}}).Get("times").AsInt(), int64_t{1}); });
		});
		Run("files: a copy of a database takes a folder of its own, and only reads the one it came from", []
		{
			const FPaperWorld World;
			Core::SetFileStore(Core::OpenDatabaseFiles(World.Folder.string()));
			const std::string First = SettingOf("database.uuid");
			const st_id Kept = Add(World.AsSal, "the original's");
			CHECK_EQ(World.Change(World.AsSal, {{"contract", Kept}}).Status, 200);
			std::ofstream(World.Folder / First / "database", std::ios::binary) << "another database"; // as the folder of the database this one was copied from
			Core::SetFileStore(Core::OpenDatabaseFiles(World.Folder.string()));
			const std::string Second = SettingOf("database.uuid");
			CHECK(Second.size() == 36 && Second != First && SettingOf("database.files_before") == First);
			CHECK_EQ(Get(World.AsSal, Kept).Body, "the original's");
			CHECK(std::filesystem::exists(Place(World.Folder / First, KeyOf(Kept))) && !std::filesystem::exists(Place(World.Folder / Second, KeyOf(Kept))));
			const std::string KeptKey = KeyOf(Kept);
			const st_id Own = Add(World.AsSal, "the copy's");
			CHECK(std::filesystem::exists(Place(World.Folder / Second, KeyOf(Own))));
			CHECK_EQ(World.Change(World.AsSal, {{"contract", Own}}).Status, 200); // the copy lets the old one go
			CHECK(std::filesystem::exists(Place(World.Folder / First, KeptKey))); // and the original keeps it
			const std::string Old = Stray(World.Folder / First, true);
			ClearDaily();
			CHECK(std::filesystem::exists(Place(World.Folder / First, Old)));
			// A second name of the same bytes where the disk has them: what is written to one of the two never reaches the other.
			const st_id Half = Begin(World.AsSal, "half.txt", 8).Body.at("id");
			const std::string HalfKey = KeyOf(Half);
			Core::OpenFolderStore(World.Folder.string(), First)->Put(HalfKey, 0, "half");
			CHECK(Core::FileStore()->TakeHome(HalfKey));
			Core::FileStore()->Put(HalfKey, 4, "mine");
			CHECK_EQ(Core::OpenFolderStore(World.Folder.string(), First)->Read(HalfKey, 0, 100), "half");
			CHECK_EQ(Core::FileStore()->Read(HalfKey, 0, 100), "halfmine");
			CHECK(!Core::FileStore()->TakeHome(std::string(64, 'c'))); // it is nowhere
		});
	}

	void SharedTests()
	{
		Run("files: a copy of a database takes no file from where all were before: the first still reads each of them (566)", []
		{
			const FPaperWorld World;
			const st_id Read = Add(World.AsSal, "read");
			const st_id Brought = Add(World.AsSal, "brought");
			const st_id Deleted = Add(World.AsSal, "deleted");
			const FStrings Keys{KeyOf(Read), KeyOf(Brought), KeyOf(Deleted)};
			const std::string First = "0b8a3a52-0000-4000-8000-000000000001";
			const std::string Second = "0b8a3a52-0000-4000-8000-000000000002";
			const auto Copy = Core::OpenFolderStore(World.Folder.string(), Second, {First});
			const auto Original = Core::OpenFolderStore(World.Folder.string(), First);
			CHECK_EQ(Copy->Read(Keys.at(0), 0, 100), "read"); // before the first ever did
			CHECK(Copy->TakeHome(Keys.at(1)) && std::filesystem::exists(Place(World.Folder / Second, Keys.at(1))));
			Copy->Remove(Keys.at(2));
			Copy->Remove(Keys.at(1)); // its own of it goes
			CHECK(!std::filesystem::exists(Place(World.Folder / Second, Keys.at(1))));
			for (const std::string& Key : Keys)
			{
				CHECK(std::filesystem::exists(Place(World.Folder, Key)));
			}
			CHECK(Original->Read(Keys.at(0), 0, 100) == "read" && Original->Read(Keys.at(1), 0, 100) == "brought" && Original->Read(Keys.at(2), 0, 100) == "deleted");
			CHECK(!std::filesystem::exists(Place(World.Folder, Keys.at(0))) && std::filesystem::exists(Place(World.Folder / First, Keys.at(0)))); // and moves them home
			Original->Remove(Keys.at(0));
			CHECK(!std::filesystem::exists(Place(World.Folder / First, Keys.at(0))));
		});
	}

	void ServerFileTestsEach()
	{
		AddingTests();
		OwnerTests();
		ShowingTests();
		PartTests();
		FolderTests();
		SharedTests();
		LeavingTests();
	}
} // namespace

extern const FArea ServerFileTests;
constinit const FArea ServerFileTests("files", {&AppTpaper, &AppTbadge}, ServerFileTestsEach);
