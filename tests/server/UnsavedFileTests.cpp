// Files nobody has saved yet: counted one request at a time (500).
#include "access/PublicDemo.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "basics/Crypto.h"
#include "login/Auth.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "server/Gate.h"
#include "server/ServerFiles.h"
#include "server/ServerRequest.h"
#include "server/Session.h"
#include "worlds/LoginWorld.h"

#include <atomic>
#include <cstdint>
#include <thread>

using namespace Strata;

namespace
{
	FRemote Begin(const Server::FHeaders& Who, int64_t Size)
	{
		return AskAs(Who, "POST", "/api/files", {{"name", "plan.bin"}, {"size", Size}});
	}

	void ServerUnsavedFileTestsEach()
	{
		Run("unsaved files: requests at once are counted one after the other, so that no more fit than one after the other would", []
		{
			const FLoginWorld World;
			const FKeptFiles Files;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			std::atomic<int> Second{0};
			std::thread Asking;
			{ // one of sal's that has counted and not saved yet
				const auto Handle = Host::NewEnvAs(World.Sal);
				const FEnv First(Handle.get());
				const FEnv System = First.Sudo();
				System.LockKey(Server::UnsavedFilesKey(World.Sal));
				Asking = std::thread([&]
				{ Second = Begin(Sal, 1).Status; });
				CHECK(Becomes([&]
				{ return SomeoneWaitsForALock() || Second != 0; }));
				CHECK_EQ(Second.load(), 0);
				CHECK_EQ(Begin(Eva, 1).Status, 200); // somebody else's are counted by themselves
				const std::string Key = Core::Crypto::Hex(Core::Crypto::RandomBytes(32));
				Core::NoteBytesStored(Core::Owner(System.Raw()), Key);
				Base::Create(System["ir.attachment"], System.Vals({{"name", "all there is room for"}, {"file_size", int64_t{10240} * 1024 * 1024}, {"store_key", Key}}));
				First.Commit();
			}
			Asking.join();
			CHECK_EQ(Second.load(), 429);
		});

		Run("unsaved files: in a public demo everybody's are counted together, one request at a time", []
		{
			const FLoginWorld World;
			const FKeptFiles Files;
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Core::Auth::FWho Who = Server::Session::Identify(Nia, false);
			std::atomic<bool> bCounted{false};
			std::thread Asking;
			Core::GPublicDemo = true;
			AsSystem([&](FEnv& Env)
			{
				Env.LockKey(Server::UnsavedFilesKey(0));
				Asking = std::thread([&]
				{
					const Server::FInside Inside(Server::Gate());
					const Server::FRequest Request(Who);
					Server::RefuseTooManyUnsaved(Request, 1);
					bCounted = true;
				});
				CHECK(Becomes([&]
				{ return SomeoneWaitsForALock() || bCounted; }));
				CHECK(!bCounted);
			});
			Asking.join();
			Core::GPublicDemo = false;
			CHECK(bCounted);
		});
		Run("requests: the sum an app was given last is gone from the thread when the request ends", []
		{
			const FLoginWorld World;
			const Core::Auth::FWho Who = Server::Session::Identify(LogIn("nia", NiaPw), false);
			const Server::FInside Inside(Server::Gate());
			const char* Given = nullptr;
			{
				const Server::FRequest Request(Who);
				Given = Host::Api()->sha256_hex("abc", 3).ptr;
				CHECK_EQ(std::string(&RequirePointed(Given), 8), "ba7816bf");
			}
			CHECK_EQ(std::string(&RequirePointed(Given), 8), std::string(8, '\0')); // the thread's own room for it, which stays
		});
	}
} // namespace

extern const FArea ServerUnsavedFileTests;
constinit const FArea ServerUnsavedFileTests("unsaved files", {}, ServerUnsavedFileTestsEach);
