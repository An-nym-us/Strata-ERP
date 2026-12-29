// The hash of a new password is made before the transaction that keeps it (Crypto::FHashedAhead, 647), and one login that waits
// keeps nobody else's waiting (594).
#include "basics/Crypto.h"
#include "Harness.h"
#include "Strata/Sdk.h"
#include "login/Auth.h"
#include "login/AuthParts.h"
#include "login/PasswordLine.h"
#include "login/PasswordLinks.h"
#include "login/Passwords.h"
#include "mounting/Runtime.h"
#include "records/Connections.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"

#include <atomic>
#include <cstddef>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace Strata;
using Core::Auth::EResult;

namespace
{
	std::mutex GMutex;
	constinit TOfTest<std::vector<int>> GHeldWhileHashing; // how many turns at the database were held as each new password was hashed

	void NoteHash()
	{
		const std::scoped_lock<std::mutex> Lock(GMutex);
		GHeldWhileHashing->push_back(Core::TheRuntime().OwningDatabase().Connections.TurnsHeld());
	}

	// Every new password hashed is noted while this lives.
	struct FHashesNoted
	{
		FHashesNoted() noexcept(false)
		{
			Core::Auth::MakeNobodysPassword(); // once in the process, whenever that is
			GHeldWhileHashing->clear();
			Core::Crypto::SetWhenHashing(&NoteHash);
		}
		~FHashesNoted()
		{
			TakeDown("noting no more hashes", []() noexcept
			{ Core::Crypto::SetWhenHashing(nullptr); });
		}
		FHashesNoted(const FHashesNoted&) = delete;
		FHashesNoted& operator=(const FHashesNoted&) = delete;
		FHashesNoted(FHashesNoted&&) = delete;
		FHashesNoted& operator=(FHashesNoted&&) = delete;
	};

	// How many turns were held at each hash `Work` made.
	std::vector<int> HeldWhile(const std::function<void()>& Work)
	{
		const FHashesNoted Noted;
		Work();
		return *GHeldWhileHashing;
	}

	std::vector<int> OnceWithNothingOpen()
	{
		return {0};
	}

	std::string LinkFor(const FLoginWorld& World, st_id Whose)
	{
		return Core::Auth::MakePasswordLink({.Uid = World.Eva, .Token = TokenOf(LogIn("eva", EvaPw))}, EvaPw, Whose).Key;
	}

	bool MayLogIn(const char* Login, const char* Password)
	{
		return !LogIn(Login, Password).empty();
	}

	void HashTests()
	{
		Run("hashed ahead: the very same text gets the hash once on the same thread, and everything else one of its own", []
		{
			const FLoginWorld World;
			bool bReplace = false;
			std::string First;
			const auto Runs = HeldWhile([&]
			{
				const Core::Crypto::FHashedAhead Ahead("a new password");
				const std::string Other = Core::Crypto::HashPassword("a new passwore");
				CHECK(Core::Crypto::CheckPassword("a new passwore", Other, bReplace));
				std::string Elsewhere;
				std::thread([&]
				{ Elsewhere = Core::Crypto::HashPassword("a new password"); })
					.join();
				CHECK_EQ(GHeldWhileHashing->size(), size_t{3});
				{
					const Core::Crypto::FHashedAhead Inner("another"); // the one made last is asked, and gone the first is again
					CHECK_EQ(GHeldWhileHashing->size(), size_t{4});
				}
				First = Core::Crypto::HashPassword("a new password");
				CHECK_EQ(GHeldWhileHashing->size(), size_t{4});
				CHECK(Core::Crypto::CheckPassword("a new password", First, bReplace) && Elsewhere != First);
				CHECK(Core::Crypto::HashPassword("a new password") != First); // two users with one password never share a salt
			});
			CHECK_EQ(Runs.size(), size_t{5});
			CHECK(Core::Crypto::HashPassword("a new password") != First);
		});

		Run("hashed ahead: whichever way a password is chosen or given, it is hashed once, with no transaction open, and counts", []
		{
			const FLoginWorld World;
			std::string Why;
			CHECK(HeldWhile([&]
			{ CHECK(Core::Auth::ChangePassword({World.Sal, TokenOf(LogIn("sal", SalPw))}, SalPw, "sal's next one").Result == EResult::Ok); }) == OnceWithNothingOpen());
			CHECK(MayLogIn("sal", "sal's next one") && !MayLogIn("sal", SalPw));

			CHECK(HeldWhile([&]
			{ CHECK(Core::Auth::GivePassword({World.Eva, TokenOf(LogIn("eva", EvaPw))}, EvaPw, World.Nia, "given to nia").Result == EResult::Ok); }) == OnceWithNothingOpen());
			CHECK(HeldWhile([&]
			{ CHECK(Core::Auth::ChooseFirstPassword(World.Nia, TokenOf(LogIn("nia", "given to nia")), "nia's own choice").Result == EResult::Ok); }) == OnceWithNothingOpen());
			CHECK(MayLogIn("nia", "nia's own choice") && !MayLogIn("nia", "given to nia"));

			const std::string Key = LinkFor(World, World.Nia);
			CHECK(HeldWhile([&]
			{ CHECK(Core::Auth::ChooseWithLink(Key, "chosen with a link").Result == EResult::Ok); }) == OnceWithNothingOpen());
			CHECK(MayLogIn("nia", "chosen with a link"));

			CHECK(HeldWhile([&]
			{ CHECK(Core::Auth::SetPassword("nia", "set at the console", Why)); }) == OnceWithNothingOpen());
			CHECK(MayLogIn("nia", "set at the console"));
		});

		Run("hashed ahead: what is refused before is not hashed: a wrong password, a link that opens nothing, one too short", []
		{
			const FLoginWorld World;
			const std::string Token = TokenOf(LogIn("sal", SalPw));
			const std::string Key = LinkFor(World, World.Nia);
			CHECK(HeldWhile([&]
			{
				std::string Why;
				CHECK(Core::Auth::ChangePassword({World.Sal, Token}, "a guess", "sal's next one").Result == EResult::Wrong);
				CHECK(Core::Auth::ChooseWithLink("no such key", "a good new one").Result == EResult::Wrong);
				CHECK(Core::Auth::ChooseWithLink(Key, "short").Result == EResult::Refused);
				CHECK(Core::Auth::ChooseFirstPassword(World.Sal, Token, "a good new one").Result == EResult::Refused); // who need not choose one
				CHECK(!Core::Auth::SetPassword("nobody-here", "a good new one", Why) && !Core::Auth::SetPassword("nia", "short", Why));
			}).empty());
			CHECK(MayLogIn("sal", SalPw) && MayLogIn("nia", NiaPw));
		});

		Run("hashed ahead: a link used, and a first password chosen, while another waits for the hash is found out when it is kept", []
		{
			const FLoginWorld World;
			auto& Line = Core::Auth::PasswordLine();
			const std::string Key = LinkFor(World, World.Nia);
			Line.SetSize({.Turns = 0});
			EResult Late = EResult::Ok;
			std::thread Second([&]
			{ Late = Core::Auth::ChooseWithLink(Key, "chosen too late").Result; });
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 1; }));
			PutRaw("res_users", World.Nia, "active", FValue(false)); // archived meanwhile
			Line.SetSize();
			Second.join();
			CHECK(Late == EResult::Wrong);
			PutRaw("res_users", World.Nia, "active", FValue(true));
			CHECK(MayLogIn("nia", NiaPw));

			CHECK(Core::Auth::GivePassword({World.Eva, TokenOf(LogIn("eva", EvaPw))}, EvaPw, World.Sal, "given to sal").Result == EResult::Ok);
			const std::string Token = TokenOf(LogIn("sal", "given to sal"));
			Line.SetSize({.Turns = 0});
			std::thread Choosing([&]
			{ Late = Core::Auth::ChooseFirstPassword(World.Sal, Token, "chosen too late").Result; });
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 1; }));
			PutRaw("res_users", World.Sal, "password", FValue(std::string_view(Core::Crypto::HashPassword("another horse"))));
			Line.SetSize();
			Choosing.join();
			CHECK(Late == EResult::Refused);
			CHECK(MayLogIn("sal", "another horse"));
		});

		Run("hashed ahead: when the line for the hash is full, choosing a password is told that the server is busy, and nothing changes", []
		{
			const FLoginWorld World;
			const std::string Key = LinkFor(World, World.Nia);
			CHECK(Core::Auth::GivePassword({World.Eva, TokenOf(LogIn("eva", EvaPw))}, EvaPw, World.Sal, "given to sal").Result == EResult::Ok);
			const std::string Token = TokenOf(LogIn("sal", "given to sal"));
			auto& Line = Core::Auth::PasswordLine();
			Line.SetSize({.Turns = 0, .Places = 0});
			const EResult ByLink = Core::Auth::ChooseWithLink(Key, "chosen in a crowd").Result;
			const EResult First = Core::Auth::ChooseFirstPassword(World.Sal, Token, "chosen in a crowd").Result;
			Line.SetSize();
			CHECK(ByLink == EResult::Busy && First == EResult::Busy);
			CHECK(Core::Auth::ChooseWithLink(Key, "chosen after it").Result == EResult::Ok);
			CHECK(Core::Auth::ChooseFirstPassword(World.Sal, Token, "chosen after it").Result == EResult::Ok);
		});
	}

	void ManyLoginsTests()
	{
		Run("logins: one that waits for its user's row keeps nobody else from logging in (594)", []
		{
			const FLoginWorld World;
			Core::Auth::GLongestWaitForUser = 3'600'000; // an hour: it waits until it is let go, however slow the computer is
			std::atomic<int> Waiting{0};
			std::atomic<int> Right{0};
			std::atomic<int> Wrong{0};
			std::thread Sal;
			std::thread Others;
			AsSystem([&](FEnv& Env)
			{
				Core::Auth::LockUser(Env, World.Sal);
				Sal = std::thread([&]
				{ Waiting = In("sal", SalPw).Status; });
				CHECK(Becomes([]
				{ return SomeoneWaitsForALock(); }));
				Others = std::thread([&]
				{
					Right = In("nia", NiaPw).Status;
					Wrong = In("eva", "not hers").Status;
				});
				CHECK(Becomes([&]() noexcept
				{ return Wrong != 0; }));
				CHECK(Right == 200 && Wrong == 401 && Waiting == 0);
			});
			Sal.join();
			Others.join();
			Core::Auth::GLongestWaitForUser = 10'000;
			CHECK_EQ(Waiting.load(), 200);
		});
	}

	void LoginHashedAheadTestsEach()
	{
		HashTests();
		ManyLoginsTests();
	}
} // namespace

extern const FArea LoginHashedAheadTests;
constinit const FArea LoginHashedAheadTests("hashed ahead", {}, LoginHashedAheadTestsEach);
