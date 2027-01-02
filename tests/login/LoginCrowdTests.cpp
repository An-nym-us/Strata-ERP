// Logins under a crowd: the line for the password hash, attempts whose asker went away, one user logging in from several
// places at once, and the hourly vacuum of logins that ended.
#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <WinSock2.h>
#else
#	include <sys/socket.h>
#endif

#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/HeldMemory.h"
#include "login/Auth.h"
#include "login/AuthParts.h"
#include "login/LoginSlowdown.h"
#include "login/PasswordLine.h"
#include "login/Passwords.h"
#include "login/Sessions.h"
#include "worlds/LoginWorld.h"
#include "worlds/PretendMail.h"
#include "worlds/SmallMemory.h"

#include "basics/Crypto.h"
#include "server/Certificate.h"

#include <base/models/ir_config_parameter.h>

#include <openssl/ssl.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <openssl/bio.h>
#include <openssl/crypto.h>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace Strata;
using Core::Auth::ETurn;

namespace
{
#ifdef _WIN32
	constexpr int StopSending = SD_SEND;
	SOCKET SocketOf(const SSL* Encrypted) noexcept
	{
		return static_cast<SOCKET>(SSL_get_fd(Encrypted));
	}
#else
	constexpr int StopSending = SHUT_WR;
	int SocketOf(const SSL* Encrypted) noexcept
	{
		return SSL_get_fd(Encrypted);
	}
#endif

	// Does this again and again until it is refused memory. It says nothing itself: there is no memory for words then.
	template <typename WorkType>
	void RepeatUntilRefused(const WorkType& Work)
	{
		try
		{
			for (int Times = 0; Times < 100000; ++Times)
			{
				Work();
			}
		}
		catch (const Core::FMemoryRefused&)
		{
			return; // as wanted
		}
	}

	// A login as a browser sends it over the network, the connection to be closed after the answer.
	std::string LoginRequest(const std::string& Login, const std::string& Password)
	{
		const std::string Body = FJsonDoc{{"login", Login}, {"password", Password}}.dump();
		return "POST /api/session/login HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(Body.size()) + "\r\n\r\n" + Body;
	}

	using FConnection = std::unique_ptr<BIO, decltype(&BIO_free_all)>;

	// How an asker leaves an encrypted connection: saying so (close_notify), as a browser or a proxy does; without a word, as
	// a program that was ended does; after something that is no record of the connection's, which ends it as well; or by
	// cutting it (a reset), as a network between them may, once it is let go.
	enum class ELeaving : uint8_t
	{
		SayingSo,
		WithoutAWord,
		Garbled,
		Cut,
	};

	// Sends a request over an encrypted connection and leaves without reading the answer, as `How` says. It only stops
	// sending: closed with what the server sent unread, the connection would be cut (a reset), and the server lose the
	// request; it is closed when let go.
	FConnection SentEncryptedAndLeft(int Port, const std::string& Request, ELeaving How)
	{
		const std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> Context(SSL_CTX_new(TLS_client_method()), &SSL_CTX_free);
		SSL_CTX_set_verify(Context.get(), SSL_VERIFY_NONE, nullptr); // whose certificate it is does not matter here
		FConnection Connection(BIO_new_ssl_connect(Context.get()), &BIO_free_all);
		std::string Address = "127.0.0.1:" + std::to_string(Port);
		BIO_set_conn_hostname(Connection.get(), Address.data());
		CHECK(BIO_do_connect(Connection.get()) == 1 && BIO_do_handshake(Connection.get()) == 1);
		CHECK_EQ(BIO_write(Connection.get(), Request.data(), NumberAs<int>(Request.size())), NumberAs<int>(Request.size()));
		SSL* Encrypted = nullptr;
		BIO_get_ssl(Connection.get(), &Encrypted);
		if (How == ELeaving::SayingSo)
		{
			SSL_shutdown(Encrypted);
		}
		if (How == ELeaving::Garbled)
		{ // a record of data whose seal cannot be right: written past the encryption
			std::string Record("\x17\x03\x03\x00\x20", 5);
			Record.append(32, '\0');
			CHECK_EQ(BIO_write(SSL_get_wbio(Encrypted), Record.data(), NumberAs<int>(Record.size())), NumberAs<int>(Record.size()));
		}
		SSL_set_quiet_shutdown(Encrypted, 1); // letting it go says nothing more
		if (How == ELeaving::Cut)
		{
			const linger AtOnce{.l_onoff = 1, .l_linger = 0}; // closed with nothing waited for: a reset
			const void* const Leaves = &AtOnce;
			CHECK_EQ(setsockopt(SocketOf(Encrypted), SOL_SOCKET, SO_LINGER, static_cast<const char*>(Leaves), sizeof(AtOnce)), 0);
			return Connection;
		}
		shutdown(SocketOf(Encrypted), StopSending);
		return Connection;
	}

	// A line where whoever comes first waits first, as long as there are places: none kept for a kind, all for anybody.
	constexpr Core::Auth::FLineSize FirstComeOnly(int Turns, size_t Places) noexcept
	{
		return {.Turns = Turns, .Places = Places, .ForKnown = 0, .ForStrangers = 0, .Each = Places};
	}

	// Waits until the login sent last has left the line for the hash, its asker seen to have gone.
	void AwaitLeftUnchecked(Core::Auth::FPasswordLine& Line)
	{
		uint64_t Left = 0;
		CHECK(Becomes([&]
		{ return (Left += Line.LeftUnchecked()) >= 1; }));
		CHECK_EQ(Left, uint64_t{1});
		CHECK_EQ(Line.WaitingNow(), size_t{0});
	}

	// Asks for a login that waits in the line for the hash, its asker still there, until the line has a turn for it: it
	// stays in the line all the while, and is answered then.
	void AwaitStayingAsker(Core::Auth::FPasswordLine& Line, const std::function<bool()>& Ask)
	{
		Line.SetSize({.Turns = 0});
		bool bAnswered = false;
		std::thread Asking([&]
		{ bAnswered = Ask(); });
		CHECK(Becomes([&]
		{ return Line.WaitingNow() == 1; }));
		std::this_thread::sleep_for(std::chrono::milliseconds(500)); // it is asked whether its asker went, and stays
		CHECK_EQ(Line.LeftUnchecked(), uint64_t{0});
		Line.SetSize();
		Asking.join();
		CHECK(bAnswered);
	}

	void LineTests()
	{
		Run("logins: the line for the hash lets the first come go first, a turn at a time, and turns away one more than it holds", []
		{
			Core::Auth::FPasswordLine Line;
			Line.SetSize(FirstComeOnly(0, 2));
			std::mutex Mutex;
			std::condition_variable Let;
			bool bLet = false;
			std::atomic<bool> bAsked = false;
			std::atomic<int> First = 0;
			std::atomic<int> Second = 0; // 1: it got a turn
			// The first is slow to hear whether its asker went: meanwhile a turn comes free, which is still the first's.
			const auto SlowToHear = [&]
			{
				bAsked = true;
				std::unique_lock<std::mutex> Lock(Mutex);
				Let.wait(Lock, [&]
				{ return bLet; });
				return false;
			};
			std::thread One([&]
			{ First = Line.Take({.Known = 1}, SlowToHear) == ETurn::Mine ? 1 : 2; });
			CHECK(Becomes([&]() noexcept
			{ return bAsked.load(); }));
			Line.SetSize(FirstComeOnly(1, 2));
			std::thread Two([&]
			{ Second = Line.Take({.Known = 2}, nullptr) == ETurn::Mine ? 1 : 2; });
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 2; }));
			std::this_thread::sleep_for(std::chrono::milliseconds(200)); // the second, come after, takes nothing meanwhile
			CHECK_EQ(Second.load(), 0);
			CHECK(Line.Take({3}, []() noexcept
			{ return true; }) == ETurn::Full); // one more than the line holds, even one that would leave
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				bLet = true;
			}
			Let.notify_all();
			One.join();
			CHECK_EQ(First.load(), 1);
			std::this_thread::sleep_for(std::chrono::milliseconds(200)); // one turn, and it is taken
			CHECK_EQ(Second.load(), 0);
			Line.Give();
			Two.join();
			CHECK_EQ(Second.load(), 1);
			Line.Give();
			CHECK(Line.Take({2}, nullptr) == ETurn::Mine); // nobody waits, and a turn is free
			CHECK_EQ(Line.LeftUnchecked(), uint64_t{0});
		});

		Run("logins: who takes a turn at the hash tells the next in line, which takes the turn left for it at once", []
		{
			Core::Auth::FPasswordLine Line;
			Line.SetSize(FirstComeOnly(0, 2));
			std::mutex Mutex;
			std::condition_variable Let;
			bool bLet = false;
			std::atomic<bool> bAsked = false;
			std::atomic<int> First = 0;
			std::atomic<int> Second = 0; // 1: it got a turn
			// The first is hearing whether its asker went when the turns come: it is first still, and takes one once it heard.
			const auto SlowToHear = [&]
			{
				bAsked = true;
				std::unique_lock<std::mutex> Lock(Mutex);
				Let.wait(Lock, [&]
				{ return bLet; });
				return false;
			};
			std::thread One([&]
			{ First = Line.Take({.Known = 1}, SlowToHear) == ETurn::Mine ? 1 : 2; });
			CHECK(Becomes([&]() noexcept
			{ return bAsked.load(); }));
			std::thread Two([&]
			{ Second = Line.Take({.Known = 2}, nullptr) == ETurn::Mine ? 1 : 2; });
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 2; }));
			Line.SetSize(FirstComeOnly(2, 2)); // the second hears of two turns, and waits for the first, which is first
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				bLet = true;
			}
			Let.notify_all();
			One.join();
			CHECK_EQ(First.load(), 1);
			CHECK(Becomes([&]() noexcept
			{ return Second.load() != 0; }));  // nothing but the first, going on, tells the second
			Line.SetSize(FirstComeOnly(2, 2)); // and else this would, for the test to end
			Two.join();
			CHECK_EQ(Second.load(), 1);
		});

		Run("logins: who leaves the line for the hash because their asker went makes way for the next, and is counted as gone", []
		{
			Core::Auth::FPasswordLine Line;
			Line.SetSize(FirstComeOnly(0, 2));
			std::atomic<bool> bGoes = false;
			std::atomic<int> Second = 0;
			ETurn FirstGot = ETurn::Mine;
			std::thread One([&]
			{ FirstGot = Line.Take({.Known = 1}, [&]() noexcept
			  { return bGoes.load(); }); });
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 1; }));
			std::thread Two([&]
			{ Second = Line.Take({.Known = 2}, nullptr) == ETurn::Mine ? 1 : 2; });
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 2; }));
			bGoes = true;
			One.join();
			CHECK(FirstGot == ETurn::Gone);
			CHECK_EQ(Line.LeftUnchecked(), uint64_t{1});
			CHECK_EQ(Line.LeftUnchecked(), uint64_t{0}); // counted again from nothing
			CHECK_EQ(Line.WaitingNow(), size_t{1});
			Line.SetSize(FirstComeOnly(1, 2)); // the one that never asks is let go by the turn itself
			Two.join();
			CHECK_EQ(Second.load(), 1);
		});

		Run("logins: the line for the hash keeps half its places for known browsers, and one network or one person holds a quarter at the most", []
		{
			Core::Auth::FPasswordLine Line;
			Line.SetSize({.Turns = 0}); // sixteen places, eight kept for known people and four for strangers, four each
			std::vector<std::thread> Waiting;
			const auto Wait = [&](const Core::Auth::FWaiter& Who, size_t Then)
			{
				Waiting.emplace_back([&Line, Waiter = Core::Auth::FWaiter(Who)]
				{ CHECK(Line.Take(Waiter, nullptr) == ETurn::Mine); });
				CHECK(Becomes([&]
				{ return Line.WaitingNow() == Then; }));
			};
			const auto Leaves = []() noexcept
			{ return true; }; // were it let in, it would leave again rather than wait for ever
			size_t Count = 0;
			for (const char* Address : {"2001:db8::1", "2001:db8::2", "2001:db8::ffff:1", "2001:db8:0:0:1::1"})
			{
				++Count;
				Wait({.Known = 0, .From = Address}, Count); // four addresses of one computer's /64
			}
			CHECK(Line.Take({0, "2001:db8::9"}, Leaves) == ETurn::Full); // one network, one too many
			for (const char* Address : {"2001:db8:0:1::1", "2001:db8:0:1::1", "10.0.0.2", "::ffff:10.0.0.2"})
			{
				++Count;
				Wait({.Known = 0, .From = Address}, Count); // the next /64 is another network, as is an IPv4 address
			}
			CHECK(Line.Take({0, "10.0.0.3"}, Leaves) == ETurn::Full); // the strangers' half is taken
			CHECK_EQ(Line.HoldersOfPlaces(), size_t{3});              // two /64s, and 10.0.0.2 written two ways
			for (int Each = 0; Each < 4; ++Each)
			{
				++Count;
				Wait({.Known = 7, .From = "2001:db8::1"}, Count); // a known browser behind a full network still has a place
			}
			CHECK(Line.Take({7, "10.0.0.4"}, Leaves) == ETurn::Full); // one person, one too many, and no stranger's place left
			for (int Each = 0; Each < 4; ++Each)
			{
				++Count;
				Wait({.Known = 8, .From = "10.0.0.2"}, Count);
			}
			CHECK(Line.Take({9, "10.0.0.5"}, Leaves) == ETurn::Full); // the line is full
			Line.SetSize({.Turns = 16});
			for (std::thread& One : Waiting)
			{
				One.join();
			}
			CHECK_EQ(Line.WaitingNow(), size_t{0});
			CHECK_EQ(Line.LeftUnchecked(), uint64_t{0});
		});

		Run("logins: known people hold three quarters of the line for the hash at most, and one whose own places are taken waits as anybody from their network would", []
		{
			Core::Auth::FPasswordLine Line;
			Line.SetSize({.Turns = 0}); // sixteen places, four kept for strangers, four each
			std::vector<std::thread> Waiting;
			const auto Wait = [&](const Core::Auth::FWaiter& Who, size_t Then)
			{
				Waiting.emplace_back([&Line, Waiter = Core::Auth::FWaiter(Who)]
				{ CHECK(Line.Take(Waiter, nullptr) == ETurn::Mine); });
				CHECK(Becomes([&]
				{ return Line.WaitingNow() == Then; }));
			};
			Wait({.Known = 0, .From = "10.0.0.8"}, 1);
			size_t Count = 1;
			for (const st_id Person : {1, 2, 3})
			{
				for (int Each = 0; Each < 4; ++Each)
				{
					++Count;
					Wait({.Known = Person, .From = "10.0.0.1"}, Count);
				}
			}
			Wait({.Known = 4, .From = "10.0.0.8"}, 14); // twelve known: the thirteenth waits in a place of its network's
			CHECK_EQ(Line.HoldersOfPlaces(), size_t{4});
			Wait({.Known = 1, .From = "10.0.0.9"}, 15); // four of their own: the fifth waits in one of its network's too
			Wait({.Known = 1, .From = "10.0.0.8"}, 16);
			CHECK_EQ(Line.HoldersOfPlaces(), size_t{5});
			CHECK(Line.Take({5, "10.0.0.10"}, []() noexcept
			{ return true; }) == ETurn::Full); // the line is full
			Line.SetSize({.Turns = 16});
			for (std::thread& One : Waiting)
			{
				One.join();
			}
			CHECK_EQ(Line.HoldersOfPlaces(), size_t{0});
		});

		Run("logins: one whose asker went by the time its turn came is not checked; an asker who cannot be asked leaves no place or turn behind", []
		{
			Core::Auth::FPasswordLine Line;
			Line.SetSize(FirstComeOnly(1, 2));
			const auto GoesWhenAskedAgain = [] // given a turn at once it is asked once; kept waiting, again and again
			{
				auto Asked = std::make_shared<int>(0);
				return [Asked]() noexcept
				{ return ++*Asked > 1; };
			};
			const auto Throws = Throwing<bool>(std::runtime_error("the connection cannot be asked"));
			const auto Threw = [&](const std::function<void()>& Ask)
			{
				try
				{
					Ask();
				}
				catch (const std::runtime_error&)
				{
					return true;
				}
				return false;
			};
			CHECK(Line.Take({}, []() noexcept
			{ return true; }) == ETurn::Gone); // a turn was free: it is asked once more, with the turn
			CHECK_EQ(Line.LeftUnchecked(), uint64_t{1});
			CHECK(Threw([&]
			{ Line.Take({}, Throws); }));
			CHECK(Line.Take({}, GoesWhenAskedAgain()) == ETurn::Mine); // neither kept its turn
			bool bThrewWaiting = false;
			std::thread Second([&]
			{ bThrewWaiting = Threw([&]
			  { Line.Take({}, Throws); }); });
			Second.join(); // it waited for the turn taken above, and was asked whether its asker went
			CHECK(bThrewWaiting);
			CHECK_EQ(Line.WaitingNow(), size_t{0});
			Line.Give();
			CHECK(Line.Take({}, GoesWhenAskedAgain()) == ETurn::Mine); // nobody stands before it in the line
			CHECK_EQ(Line.LeftUnchecked(), uint64_t{0});
			ETurn Got = ETurn::Mine;
			std::thread Third([&] // waits for the turn taken above, asked all the while; gone once it has left its place
			{ Got = Line.Take({}, [&]
			  { return Line.WaitingNow() == 0; }); });
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 1; }));
			Line.Give();
			Third.join();
			CHECK(Got == ETurn::Gone); // looked at once more as its turn came
			CHECK_EQ(Line.LeftUnchecked(), uint64_t{1});
			CHECK(Line.Take({}, GoesWhenAskedAgain()) == ETurn::Mine); // and gave its turn back
		});

		Run("logins: a place left in the line for the hash is free again, for the same address and for strangers, and nobody is kept as holding one", []
		{
			Core::Auth::FPasswordLine Line;
			Line.SetSize({.Turns = 0, .Places = 7, .ForKnown = 2, .ForStrangers = 0, .Each = 2}); // five for strangers, two each
			std::vector<std::thread> Waiting;
			std::atomic<bool> bFirstGoes = false;
			std::atomic<bool> bThirdGoes = false;
			const auto Wait = [&](const Core::Auth::FWaiter& Who, const std::function<bool()>& HasGone, size_t Then)
			{
				Waiting.emplace_back([&Line, Waiter = Core::Auth::FWaiter(Who), HasLeft = std::function<bool()>(HasGone)]
				{ Line.Take(Waiter, HasLeft); });
				CHECK(Becomes([&]
				{ return Line.WaitingNow() == Then; }));
			};
			const auto Leaves = []() noexcept
			{ return true; };
			Wait({.Known = 0, .From = "10.0.0.1"}, [&]() noexcept
			{ return bFirstGoes.load(); }, 1);
			Wait({.Known = 0, .From = "10.0.0.1"}, nullptr, 2);
			CHECK(Line.Take({0, "10.0.0.1"}, Leaves) == ETurn::Full); // two each
			Wait({.Known = 0, .From = "10.0.0.2"}, nullptr, 3);
			Wait({.Known = 0, .From = "10.0.0.2"}, nullptr, 4);
			Wait({.Known = 0, .From = "10.0.0.3"}, [&]() noexcept
			{ return bThirdGoes.load(); }, 5);
			CHECK(Line.Take({0, "10.0.0.4"}, Leaves) == ETurn::Full); // five for strangers
			bFirstGoes = true;
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 4; }));
			Wait({.Known = 0, .From = "10.0.0.1"}, nullptr, 5); // its place is the address's, and the strangers', again
			bThirdGoes = true;
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 4; }));
			CHECK(Line.Take({0, "10.0.0.1"}, Leaves) == ETurn::Full); // a stranger's place is free, but the address holds its two
			CHECK_EQ(Line.HoldersOfPlaces(), size_t{2});              // and the address that left holds none
			Line.SetSize({.Turns = 7});
			for (std::thread& One : Waiting)
			{
				One.join();
			}
			CHECK_EQ(Line.HoldersOfPlaces(), size_t{0});
			CHECK_EQ(Line.LeftUnchecked(), uint64_t{2});
		});

		Run("logins: a place to wait in that there was no memory for is not kept as taken: once there is memory again, all are free", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			// Asks for one so often that all would be gone if each were counted, and tells how many were refused.
			const auto AskWithoutMemory = [](Core::Auth::FWaitingPlaces& Places, st_id Known)
			{
				const FSmallMemory Small(Megabyte);
				const Core::FHeldMemory Work;
				std::list<std::string> Many;
				std::list<char> Few; // smaller than what a place is remembered in, so that nothing is left for one
				RepeatUntilRefused([&Many]
				{ Many.emplace_back(size_t{1000}, 'x'); });
				for (int Given = 0; Given <= Core::FHeldMemory::MostGrants; ++Given) // a little is given after each refusal, so often
				{
					RepeatUntilRefused([&Few]
					{ Few.push_back('x'); });
				}
				int Refused = 0;
				for (int Try = 0; Try < 2 * Core::Auth::MostWaiting; ++Try)
				{
					try
					{
						Places.Take(Known, "");
					}
					catch (const Core::FMemoryRefused&)
					{
						++Refused;
					}
				}
				Few.clear();
				Many.clear();
				return Refused;
			};
			for (const st_id Known : {st_id{7}, st_id{0}}) // somebody known, and a network
			{
				Core::Auth::FWaitingPlaces Places;
				CHECK_EQ(AskWithoutMemory(Places, Known), 2 * Core::Auth::MostWaiting);
				CHECK_EQ(Places.Holders(), size_t{0});
				CHECK(Places.Take(Known, ""));
			}
		});
	}

	void CrowdTests()
	{
		Run("logins: when the line for the hash is full one more is told the server is busy, and counted neither way", [&]
		{
			FLoginWorld const World;
			auto& Line = Core::Auth::PasswordLine();
			Line.SetSize({.Turns = 0, .Places = 0});
			for (const char* Password : {"a guess", SalPw})
			{
				const Server::FReply Busy = In("sal", Password);
				CHECK(Busy.Status == 503 && Busy.Header("Retry-After") == "1" && CookieSet(Busy, "session_id").empty());
			}
			CHECK_EQ(SlowedKeys({}), size_t{0});                    // what ran no hash leaves nothing to remember
			Line.SetSize({.Turns = 0, .Places = 1, .ForKnown = 0}); // room for one, and no turn
			std::thread Waiting([&]
			{ CHECK_EQ(In("nia", NiaPw).Status, 200); });
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 1; }));
			CHECK_EQ(In("eva", EvaPw).Status, 503);
			Line.SetSize();
			Waiting.join();
			CHECK_EQ(SlowedKeys({}), size_t{0}); // nor does a right one without wrong ones before it
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK(World.Waits.empty()); // the guesses turned away were no guesses: this first one waits for nothing
		});

		Run("logins: one's own password, asked again before a change, waits for a turn of the line for the hash too: busy when it is full, and counted neither way", [&]
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			auto& Line = Core::Auth::PasswordLine();
			Line.SetSize({.Turns = 0, .Places = 0});
			const auto Change = [&](const char* Old)
			{ return AskAs(Sal, "POST", "/api/session/password", FJsonDoc{{"old", Old}, {"new", "a new one of sal's"}}).Status; };
			CHECK_EQ(Change("a guess"), 503);
			CHECK_EQ(Change(SalPw), 503);
			Line.SetSize();
			CHECK_EQ(Change(SalPw), 200);
			CHECK(World.Waits.empty()); // had the busy ones counted as wrong, this would have waited
			CHECK(!LogIn("sal", "a new one of sal's").empty());
		});

		Run("logins: one's own password that became another while its check waited for the hash is the old one, and changes nothing", [&]
		{
			FLoginWorld World;
			const std::string Token = TokenOf(LogIn("sal", SalPw));
			auto& Line = Core::Auth::PasswordLine();
			Line.SetSize({.Turns = 0});
			Core::Auth::EResult Got = Core::Auth::EResult::Ok;
			FBeside Changing([&]
			{ Got = Core::Auth::ChangePassword({.Uid = World.Sal, .Token = Token}, SalPw, "a new one of sal's").Result; },
			                 [&]
			{ Line.SetSize(); });
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 1; })); // what it is checked against was read before it waits
			// Past the model, so that the login stays open: the password alone says that it is too late.
			PutRaw("res_users", World.Sal, "password", FValue(std::string_view(Core::Crypto::HashPassword("another horse"))));
			Line.SetSize();
			Changing.Join();
			CHECK(Got == Core::Auth::EResult::Wrong);
			CHECK(LogIn("sal", "a new one of sal's").empty() && !LogIn("sal", "another horse").empty());
		});

		Run("logins: one whose asker went away while it waited for the hash is not checked and counts neither way; one still asked is", [&]
		{
			FLoginWorld const World;
			std::string ErrorText;
			Server::FServer Started;
			CHECK(Started.Start("127.0.0.1", 0, ErrorText));
			auto& Line = Core::Auth::PasswordLine();
			Line.SetSize({.Turns = 0});
			Core::Crypto::Argon2idRuns();
			Pretend::SentAsWritten(Started.Port(), {LoginRequest("sal", "a guess")}, {}, true);
			AwaitLeftUnchecked(Line);
			CHECK_EQ(Core::Crypto::Argon2idRuns(), uint64_t{0});
			CHECK(Becomes([]
			{ return Core::Auth::Slowdown().KeysUnderWay() == 0; }));
			CHECK_EQ(SlowedKeys({}), size_t{0}); // nor does it leave anything to remember
			Line.SetSize();
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK(World.Waits.empty()); // the one that went was no guess: this first one waits for nothing
			AwaitStayingAsker(Line, [&]
			{ return Has(Pretend::SentAsWritten(Started.Port(), {LoginRequest("sal", SalPw)}), " 200 "); });
		});

		Run("logins: over an encrypted connection, an asker who went away saying so, without a word, after a garbled record or by a cut, is seen to have gone; one still there is not", [&]
		{
			FLoginWorld const World;
			const Core::FCertificate Own = Core::MakeCertificate({"127.0.0.1"});
			std::string ErrorText;
			Server::FServer Started;
			CHECK(Started.Encrypt(Own.Certificate, Own.Key, ErrorText));
			CHECK(Started.Start("127.0.0.1", 0, ErrorText));
			auto& Line = Core::Auth::PasswordLine();
			Line.SetSize({.Turns = 0});
			for (const ELeaving How : {ELeaving::SayingSo, ELeaving::WithoutAWord, ELeaving::Garbled, ELeaving::Cut})
			{
				FConnection Left = SentEncryptedAndLeft(Started.Port(), LoginRequest("sal", SalPw), How);
				if (How == ELeaving::Cut)
				{ // cut once the request is read, as a reset may lose what was not
					CHECK(Becomes([&]
					{ return Line.WaitingNow() == 1; }));
					Left.reset();
				}
				AwaitLeftUnchecked(Line);
			}
			const auto LogsIn = [&](const char* Login, const char* Password)
			{ return Server::Request("127.0.0.1", Started.Port(), "POST", "/api/session/login", FJsonDoc{{"login", Login}, {"password", Password}}.dump(), {}, "application/json", Own.Certificate).Status == 200; };
			AwaitStayingAsker(Line, [&]
			{ return LogsIn("sal", SalPw); });
			// Links in mails lead to the address an administrator logged in at last, and only an administrator.
			const auto Address = [&]
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{ Out = Cast<FIrConfigParameter>(Env["ir.config_parameter"]).GetParam("web.base.url", ""); });
				return Out;
			};
			const std::string Before = Address();
			CHECK(!Strata::HasPart(Before, "127.0.0.1"));
			CHECK(LogsIn("admin", AdminPw));
			CHECK_EQ(Address(), "https://127.0.0.1:" + std::to_string(Started.Port()));
		});

		Run("logins: one user logging in from two browsers at once, twice from each, gets in every time, and nothing of theirs is kept while the hash is waited for", [&]
		{
			FLoginWorld World;
			const std::string Device = CookieSet(In("sal", SalPw), "strata_device");
			auto& Line = Core::Auth::PasswordLine();
			Line.SetSize({.Turns = 0});
			std::vector<Server::FReply> Replies(4);
			std::vector<std::thread> Threads;
			Threads.reserve(Replies.size());
			for (size_t Index = 0; Index < Replies.size(); ++Index)
			{
				Threads.emplace_back([&, Index]
				{ Replies.at(Index) = In("sal", SalPw, Index % 2 != 0 ? Server::FHeaders{{"Cookie", "strata_device=" + Device}} : Server::FHeaders{}); });
			}
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 2; })); // one from each browser: the other two wait behind them, one login at a time
			AsSystem([&](FEnv& Env)               // the user's row is free to be kept and changed meanwhile
			{
				Core::Auth::LockUser(Env, World.Sal);
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"name", "Sal"}}));
				Env.Commit();
			});
			Line.SetSize();
			std::set<std::string> Sessions;
			std::set<std::string> Devices;
			for (size_t Index = 0; Index < Replies.size(); ++Index)
			{
				Threads.at(Index).join();
				CHECK_EQ(Replies.at(Index).Status, 200);
				Sessions.insert(CookieSet(Replies.at(Index), "session_id"));
				Devices.insert(CookieSet(Replies.at(Index), "strata_device"));
			}
			CHECK(Sessions.size() == 4 && Devices.size() == 4 && !Devices.contains(Device)); // a browser's token is used once
		});

		Run("logins: a password kept anew or changed between the hash and letting its user in is checked again, on a second try at the most; a user archived then is not let in", [&]
		{
			FLoginWorld World;
			std::vector<std::function<void()>> Meanwhile; // what happens after each try's hash, in order; past them nothing
			std::atomic<int> LastTry = 0;
			Core::Auth::RunBetweenHashAndLetIn([&](int Try)
			{
				LastTry = Try;
				if (Try <= NumberAs<int>(Meanwhile.size()))
				{
					Meanwhile.at(NumberAs<size_t>(Try) - 1)();
				}
			});
			const auto Sals = [&](const char* Field, const FValue& Value) -> std::function<void()>
			{
				return [&World, Field, Value]
				{
					AsSystem([&](FEnv& Env)
					{
						Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{Field, Value}}));
						Env.Commit();
					});
				};
			};
			const auto Opened = [&]
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = "session"}}); });
				return Count;
			};
			const auto SamePassword = Sals("password", FValue(SalPw));
			Meanwhile = {SamePassword}; // kept anew, as another login of the user does: the second try lets in
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK_EQ(LastTry.load(), 2);
			Meanwhile = {SamePassword, SamePassword}; // and again: there is no third
			CHECK_EQ(In("sal", SalPw).Status, 401);
			CHECK_EQ(LastTry.load(), 2);
			Meanwhile = {Sals("password", FValue("another good one"))}; // whoever knew the old one is too late
			CHECK_EQ(In("sal", SalPw).Status, 401);
			CHECK_EQ(LastTry.load(), 1); // the second try found the password wrong, and went no further
			Meanwhile = {Sals("active", FValue(false))};
			CHECK_EQ(Opened(), int64_t{0}); // changing the password ended every login
			CHECK_EQ(In("sal", "another good one").Status, 401);
			CHECK_EQ(Opened(), int64_t{0});
			Core::Auth::RunBetweenHashAndLetIn(nullptr);
		});

		Run("logins: one whose password was right waits while its user is kept, and is not let in when the password was changed by then", [&]
		{
			FLoginWorld World;
			std::atomic<bool> bHashed = false;
			std::atomic<bool> bAnswered = false;
			Core::Auth::RunBetweenHashAndLetIn([&](int) noexcept
			{ bHashed = true; });
			Server::FReply Late;
			std::jthread Trying; // waited for also when what follows fails, which lets go of the login first
			AsSystem([&](FEnv& Env)
			{
				Core::Auth::LockUser(Env, World.Sal);
				Trying = std::jthread([&]
				{
					Late = In("sal", SalPw);
					bAnswered = true;
				});
				CHECK(Becomes([&]() noexcept
				{ return bHashed.load(); }));
				std::this_thread::sleep_for(std::chrono::milliseconds(500)); // it is not answered, however long this takes
				CHECK(!bAnswered);
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"password", "another good one"}}));
				Env.Commit();
			});
			Trying.join();
			Core::Auth::RunBetweenHashAndLetIn(nullptr);
			CHECK_EQ(Late.Status, 401);
			CHECK(CookieSet(Late, "session_id").empty());
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["res.users.session"], FDomain{{"user_id", ST_EQ, FValue::Ref(World.Sal)}}), int64_t{0}); });
			CHECK_EQ(In("sal", "another good one").Status, 200);
		});

		Run("logins: strangers who fill their places in the line for the hash, from one address or several, keep nobody out at a browser they logged in from", [&]
		{
			FLoginWorld const World;
			const std::string Sals = CookieSet(In("sal", SalPw), "strata_device");
			auto& Line = Core::Auth::PasswordLine();
			Line.SetSize({.Turns = 0});
			std::vector<std::thread> Asking;
			const auto Guess = [](const std::string& From, int Number)
			{
				Core::Auth::FAttempt Attempt;
				Attempt.Login = "nobody" + std::to_string(Number);
				Attempt.Password = "a guess";
				Attempt.From = From;
				return Core::Auth::Login(Attempt).Result;
			};
			for (int Number = 0; Number < 8; ++Number)
			{
				const std::string From = Number < 4 ? "10.0.0.1" : "10.0.0.2";
				Asking.emplace_back([Guess, Number, Address = std::string(From)]
				{ CHECK(Guess(Address, Number) == Core::Auth::EResult::Wrong); });
				CHECK(Becomes([&]
				{ return Line.WaitingNow() == NumberAs<size_t>(Number) + 1; }));
				CHECK(Number != 3 || Guess(From, 100) == Core::Auth::EResult::Busy); // one address, one too many
			}
			CHECK(Guess("10.0.0.3", 101) == Core::Auth::EResult::Busy); // the strangers' places are taken
			int Status = 0;
			Asking.emplace_back([&]
			{ Status = In("sal", SalPw, {{"Cookie", "strata_device=" + Sals}}).Status; });
			CHECK(Becomes([&]
			{ return Line.WaitingNow() == 9; }));
			Line.SetSize();
			for (std::thread& One : Asking)
			{
				One.join();
			}
			CHECK_EQ(Status, 200);
		});

		Run("logins: the hourly vacuum removes logins and browsers whose end has come, a thousand at a time, and nothing else", [&]
		{
			FLoginWorld World;
			const std::string Live = TokenOf(LogIn("sal", SalPw));
			const std::string Other = TokenOf(LogIn("nia", NiaPw));
			const int64_t Now = FDatetimeValue::Now().Micros;
			std::vector<st_id> Ended;
			AsSystem([&](FEnv& Env)
			{
				constexpr int64_t Second = 1000000;
				const auto Row = [&](st_id Uid, const char* Kind, int64_t Expires)
				{ return Core::Auth::MakeKeyRow(Env, "res.users.session", Env.Vals({{"user_id", FValue::Ref(Uid)}, {"kind", Kind}, {"token_hash", Core::Crypto::Sha256Hex(Core::Crypto::NewToken())}, {"expires", FValue(FDatetimeValue{Expires})}})).Id(); };
				for (int64_t Index = 0; Index <= Core::Auth::EndedAtOnce; ++Index) // one more than a transaction takes
				{
					Ended.push_back(Row(Index % 2 != 0 ? World.Sal : World.Nia, Index % 3 != 0 ? "session" : "device", Now - Second - Index));
				}
				Row(World.Sal, "device", Now + (60 * Second)); // ends in a minute
				Env.Commit();
			});
			std::vector<st_id> Lasting;
			AsSystem([&](FEnv& Env)
			{ Lasting = Base::Search(Env["res.users.session"], FDomain{{.Field = "expires", .OperatorCode = ST_GT, .Value = FValue(FDatetimeValue{Now})}}).Ids(); });
			CHECK_EQ(Lasting.size(), size_t{5}); // two logins, their two browsers, and the one of a minute
			Server::FServer Http;                // not started: one of several that share a database does the hour's work too
			Http.DoHourlyWork();
			AsSystem([&](FEnv& Env)
			{
				CHECK(Env["res.users.session"].Browse(Ended).Exists().IsEmpty());
				CHECK_EQ(size_t(Env["res.users.session"].Browse(Lasting).Exists().Num()), Lasting.size());
			});
			for (const std::string& Token : {Live, Other})
			{
				CHECK_EQ(AskAs(With(Token), "GET", "/api").Status, 200);
			}
		});
	}

	void LoginLoginCrowdTestsEach()
	{
		LineTests();
		CrowdTests();
	}
} // namespace

extern const FArea LoginLoginCrowdTests;
constinit const FArea LoginLoginCrowdTests("logins under a crowd", {}, LoginLoginCrowdTestsEach);
