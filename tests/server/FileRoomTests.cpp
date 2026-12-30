// How much room files take: the most those of a database may have, what is left free of the disk, and pieces that are not too small.
#include "server/ServerFiles.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "base/models/ir_attachment.h"
#include "records/Files.h"
#include "worlds/LoginWorld.h"
#include "worlds/SentFiles.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <thread>

using namespace Strata;

namespace
{
	constexpr uint64_t Megabyte = uint64_t{1} << 20U;

	struct FRoomWorld : FLoginWorld
	{
		const FKeptFiles Files{};
		const Server::FHeaders AsSal = LogIn("sal", SalPw);
		FRoomWorld() = default;
		// A file that no person adds.
		static st_id AddMade(size_t Size)
		{
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{
				Id = Base::AddFile(Env, "made.txt", std::string(Size, 'x')).Id();
				Env.Commit();
			});
			return Id;
		}
		~FRoomWorld()
		{
			TakeDown("giving files their room back", []() noexcept
			{ Core::SetRoomForFiles(0, 0); });
		}
		FRoomWorld(const FRoomWorld&) = delete;
		FRoomWorld& operator=(const FRoomWorld&) = delete;
		FRoomWorld(FRoomWorld&&) = delete;
		FRoomWorld& operator=(FRoomWorld&&) = delete;
	};
	void Delete(st_id File)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Unlink(Env["ir.attachment"].Browse({File}));
			Env.Commit();
		});
	}

	void ServerFileRoomTestsEach()
	{
		Run("files: those of a database have as much room together as was said, and not one byte more (550)", []
		{
			const FRoomWorld World;
			Core::SetRoomForFiles(Megabyte, 0);
			const st_id Made = FRoomWorld::AddMade(Megabyte - 2);
			CHECK_EQ(Begin(World.AsSal, "too large", 3).Status, 507);
			const st_id Last = Add(World.AsSal, "xy");
			CHECK_EQ(Get(World.AsSal, Last).Body, "xy");
			const FRemote More = Begin(World.AsSal, "one byte", 1);
			CHECK(More.Status == 507 && Has(More.Error(), "no room left"));
			AsSystem([](FEnv& Env)
			{ CHECK_ERROR("no room left", Base::AddFile(Env, "made.txt", "x")); }); // what an app makes too
			CHECK_EQ(World.Files.Count(), 2);
			Delete(Made);
			CHECK_EQ(Get(World.AsSal, Add(World.AsSal, "x")).Body, "x"); // there is room again
		});
		Run("files: what one person has not saved takes a quarter of the room at the most, and the others go on adding", []
		{
			const FRoomWorld World;
			const Server::FHeaders AsEva = LogIn("eva", EvaPw);
			Core::SetRoomForFiles(Megabyte, 0);
			const FRemote Whole = Begin(World.AsSal, "all there is", Megabyte);
			CHECK(Whole.Status == 429 && Has(Whole.Error(), "without saving them"));
			CHECK_EQ(Begin(World.AsSal, "too large", (Megabyte / 4) + 1).Status, 429);
			CHECK_EQ(Begin(World.AsSal, "a quarter", Megabyte / 4).Status, 200);
			CHECK_EQ(Begin(World.AsSal, "one byte", 1).Status, 429);
			CHECK_EQ(Begin(AsEva, "a quarter", Megabyte / 4).Status, 200);
			Core::SetRoomForFiles(0, 0); // no limit: only the settings' own
			CHECK_EQ(Begin(World.AsSal, "large", Megabyte).Status, 200);
		});
		Run("files: of two begun at the same moment that do not fit together the second is refused, and the first gets its pieces", []
		{
			const FRoomWorld World;
			FRoomWorld::AddMade(90);
			Core::SetRoomForFiles(100, 0);
			std::atomic<int> Second{0};
			std::thread Asking;
			AsSystem([&](FEnv& Env) { // one that has counted and is not there yet
				Env.LockKey(Server::FileRoomKey);
				Asking = std::thread([&]
				{ Second = Begin(World.AsSal, "second", 5).Status; });
				CHECK(Becomes([&]
				{ return SomeoneWaitsForALock() || Second != 0; }));
				CHECK_EQ(Second.load(), 0);
				Base::AddFile(Env, "first.txt", "123456");
				Env.Commit();
			});
			Asking.join();
			CHECK_EQ(Second.load(), 507);
			AsSystem([&](FEnv& Env) { // where there is no limit nobody waits
				Core::SetRoomForFiles(0, 0);
				Env.LockKey(Server::FileRoomKey);
				CHECK_EQ(Begin(World.AsSal, "third", 5).Status, 200);
			});
		});
		Run("files: a piece finds the room gone that there was when its file was begun, and small copies count (550)", []
		{
			const FRoomWorld World;
			const std::string Picture = "\x89PNG\r\n\x1a\n picture";
			const st_id Photo = Add(World.AsSal, Picture, "p.png");
			const st_id Begun = Begin(World.AsSal, "begun", 5).Body.at("id");
			Core::SetRoomForFiles(Picture.size() + 4, 0);
			CHECK_EQ(Send(World.AsSal, Begun, "0", "hello"), 507);
			CHECK_EQ(World.Files.Count(), 1);
			Core::SetRoomForFiles(Picture.size() + 5, 0);
			CHECK_EQ(Send(World.AsSal, Begun, "0", "hello"), 200);
			Core::SetRoomForFiles(Picture.size() + 5 + Core::MostSmallBytes - 1, 0);
			CHECK_EQ(Send(World.AsSal, Photo, "small", Picture), 507);
			Core::SetRoomForFiles(Picture.size() + 5 + Core::MostSmallBytes, 0);
			CHECK_EQ(Send(World.AsSal, Photo, "small", Picture), 200);
			CHECK_EQ(Begin(World.AsSal, "one byte", 1).Status, 507);
		});
		Run("files: where the disk has less free than is to stay none is added, and all else goes on (550)", []
		{
			const FRoomWorld World;
			const st_id Early = Add(World.AsSal, "early");
			const st_id Begun = Begin(World.AsSal, "begun", 5).Body.at("id");
			Core::SetRoomForFiles(0, std::numeric_limits<uint64_t>::max() / 2);
			CHECK_EQ(Send(World.AsSal, Begun, "0", "hello"), 507);
			CHECK_EQ(Get(World.AsSal, Early).Body, "early");
			Delete(Early);
			CHECK_EQ(World.Files.Count(), 0);
			Core::SetRoomForFiles(0, 1);
			CHECK_EQ(Send(World.AsSal, Begun, "0", "hello"), 200);
		});
		Run("files: a piece is 256 KB at the least, unless it is the last (551)", []
		{
			const FRoomWorld World;
			const std::string Piece(Core::LeastPieceBytes, 'x');
			const st_id File = Begin(World.AsSal, "pieces", Piece.size() + 2).Body.at("id");
			const std::string Path = "/api/files/" + std::to_string(File) + "/0";
			const Server::FReply Small = Server::Handle("POST", Path, "x", World.AsSal);
			CHECK(Small.Status == 400 && Has(Small.Body, "a piece is at least 262144 bytes"));
			CHECK_EQ(Send(World.AsSal, File, "0", Piece.substr(1)), 400);
			CHECK_EQ(World.Files.Count(), 0);
			CHECK_EQ(Send(World.AsSal, File, "0", Piece), 200);
			CHECK_EQ(Send(World.AsSal, File, std::to_string(Piece.size()), "x"), 400); // one is still missing
			CHECK_EQ(Send(World.AsSal, File, std::to_string(Piece.size()), "xx"), 200);
			CHECK(Get(World.AsSal, File).Body == Piece + "xx");
		});
	}
} // namespace

extern const FArea ServerFileRoomTests;
constinit const FArea ServerFileRoomTests("files room", {}, ServerFileRoomTestsEach);
