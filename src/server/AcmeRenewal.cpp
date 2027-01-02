// Certificates by themselves, for every server of a database. See AcmeRenewal.h.
#include "wire/HttpLibrary.h"

#include "Strata/Base.h"
#include "Strata/Host.h"
#include "basics/Secrets.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"
#include "jobs/RunningJobs.h"
#include "records/Environment.h"
#include "server/Acme.h"
#include "server/AcmeRenewal.h"
#include "server/Certificate.h"
#include "server/Gate.h"
#include "server/HttpEdge.h"
#include "server/ServerCertificate.h"
#include <base/models/ir_secret.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace Strata::Server
{
	namespace
	{
		using Core::Jobs::FSystemEnv;

		// What a sealed account key opens for: nothing else that is sealed opens as one, nor this as anything else.
		constexpr std::string_view AccountKeyPurpose = "certificate authority account key";
		// How long one server has the turn to ask, and how long an answer to a challenge is shown at the most.
		constexpr int64_t AskingMinutes = 15, ChallengeMinutes = 15;
		// Of the server that shows the answers: the threads it always has, and how many it makes when that many are slow.
		constexpr size_t MostUsualThreads = 4, MostSlowThreads = 256;
		// After a failure none asks again for an hour, two after the second in a row, and so on up to a day: the authority
		// counts failures. When it says itself how long to wait, that counts, up to a month.
		constexpr int64_t FirstWaitMinutes = 60, LongestWaitMinutes = int64_t{24} * 60, LongestAskedWaitMinutes = int64_t{30} * 24 * 60;

		constexpr FDatetimeValue Later(FDatetimeValue From, int64_t Minutes) noexcept
		{
			return FDatetimeValue{From.Micros + (Minutes * 60 * int64_t{1000000})};
		}

		// Whether the certificate kept does for every name, and for long enough. Its key is not asked for: a server that cannot
		// open it, as its key file is another one, is to be given that file, and not to put a certificate of its own in the
		// place of the one the others show (606).
		bool KeptStillDoes(const Strata::FEnv& Env, const Acme::FAcmePlace& Place)
		{
			const std::optional<std::string> Kept = StoredCertificateText(Env);
			// a new one when a third of its days is left, as Let's Encrypt advises: 30 of 90
			return Kept && !Core::IsOwnCertificate(*Kept) && Core::CertificateDaysLeft(*Kept) * 3 >= Core::CertificateLifetimeDays(*Kept) &&
			       std::ranges::all_of(Place.Names, [&](const std::string& Name)
			{ return Core::IsCertificateFor(*Kept, Name); });
		}

		// The account record of the authority, made when there is none. Two servers that made one at the same time both
		// go on with the first.
		st_id AccountRecord(const FSystemEnv& System, const Acme::FAcmePlace& Place)
		{
			// access: Strata's own records, which only the server reads and writes
			const FRecordset Model = System.Env["ir.acme.account"];
			const FDomain Which{{.Field = "directory", .OperatorCode = ST_EQ, .Value = Place.Directory}};
			if (Base::Search(Model, Which).IsEmpty())
			{
				Base::Create(Model, System.Env.Vals({{"directory", Place.Directory}, {"sealed_key", Base::SealSecret(System.Env, AccountKeyPurpose, Acme::NewAcmeKey())}}));
				// untested: only makes short the moment in which two servers that start together both make one
				System.Env.Commit();
			}
			return Base::Search(Model, FDomain(Which).Limit(1)).Id();
		}

		// This server's turn to ask, with the account's key opened; none when the kept certificate still does, or another
		// server has the turn, or the last one failed within the hour.
		std::optional<Acme::FAccount> TakeTurn(const Acme::FAcmePlace& Place)
		{
			const FInside Inside(Gate());
			FSystemEnv System; // access: the server's own work, asked for by nobody
			if (KeptStillDoes(System.Env, Place))
			{
				return std::nullopt;
			}
			const st_id Id = AccountRecord(System, Place);
			Core::Owner(System.Env.Raw())->Store().LockRow("ir_acme_account", Id);        // another server that asks waits here
			const FRecordset Account = System.Env["ir.acme.account"].Browse({Id}).Sudo(); // access: as above
			const FDatetimeValue Now = System.DatabaseNow();
			// untested (> as >=): the same microsecond
			if (Account.Get("asking_until").AsDatetime().Micros > Now.Micros)
			{
				return std::nullopt;
			}
			Base::Write(Account, System.Env.Vals({{"asking_until", Later(Now, AskingMinutes)}}));
			Acme::FAccount Out{.Key = Core::OpenSecret(AccountKeyPurpose, Account.Get("sealed_key").AsStr()), .Address = std::string(Account.Get("address").AsStr())};
			System.Env.Commit();
			return Out;
		}

		// Gives the turn back: with the certificate kept for every server, or with the reason it was not, and a rest.
		void EndTurn(const Acme::FAcmePlace& Place, const Acme::FAccount& Account, const std::optional<Core::FCertificate>& Got, const std::string& Problem, int64_t AskedSeconds)
		{
			const FInside Inside(Gate());
			// access: the server's own work, asked for by nobody. With any classes, as what follows it: the authority gave its answer once
			FSystemEnv System(FSystemEnv::EClasses::Any);
			const FRecordset Record = Base::Search(System.Env["ir.acme.account"], FDomain{{.Field = "directory", .OperatorCode = ST_EQ, .Value = Place.Directory}}.Limit(1)).Sudo();
			const int64_t Failures = Got ? 0 : Record.Get("failures").AsInt() + 1;
			const FValue Until = Got ? FValue() : FValue(Later(System.DatabaseNow(), MinutesToWaitAfter(Failures, AskedSeconds)));
			Base::Write(Record, System.Env.Vals({{"address", Account.Address}, {"asking_until", Until}, {"last_problem", Problem}, {"failures", Failures}}));
			if (Got)
			{
				KeepCertificate(System.Env, *Got);
			}
			System.Env.Commit();
		}

		// The answers to the authority's challenges, where every server of the database finds them.
		class FChallengesInDatabase final : public Acme::IChallenges
		{
		public:
			FChallengesInDatabase() = default;
			FChallengesInDatabase(const FChallengesInDatabase&) = delete;
			FChallengesInDatabase& operator=(const FChallengesInDatabase&) = delete;
			FChallengesInDatabase(FChallengesInDatabase&&) = delete;
			FChallengesInDatabase& operator=(FChallengesInDatabase&&) = delete;
			~FChallengesInDatabase() override = default;
			void Publish(const std::string& Token, const std::string& Answer) override
			{
				const FInside Inside(Gate());
				FSystemEnv System(FSystemEnv::EClasses::Any); // access: Strata's own records, which only the server reads and writes
				Base::Create(System.Env["ir.acme.challenge"], System.Env.Vals({{"token", Token}, {"answer", Answer}, {"until", Later(System.DatabaseNow(), ChallengeMinutes)}}));
				System.Env.Commit();
			}

			// Takes away this one, and any left over from a server that stopped while the authority checked.
			void Withdraw(const std::string& Token) override
			{
				const FInside Inside(Gate());
				FSystemEnv System(FSystemEnv::EClasses::Any); // access: Strata's own records, as above
				Base::Unlink(Base::Search(System.Env["ir.acme.challenge"], FDomain{{.Field = "token", .OperatorCode = ST_EQ, .Value = Token}} || FDomain{{.Field = "until", .OperatorCode = ST_LT, .Value = System.DatabaseNow()}}));
				System.Env.Commit();
			}
		};

		// The name a request was sent to, without its port, lowercase.
		std::string NameAskedFor(const httplib::Request& Request)
		{
			const std::string Host = Request.get_header_value("Host");
			return Core::Lower(Host.substr(0, Host.find(':')));
		}
	} // namespace

	int64_t MinutesToWaitAfter(int64_t Failures, int64_t AskedSeconds)
	{
		const auto Times = NumberCutTo<int64_t>(uint64_t{1} << NumberCutTo<uint32_t>(std::clamp<int64_t>(Failures, 1, 11) - 1)); // twice as long after each
		const int64_t Doubled = std::min(FirstWaitMinutes * Times, LongestWaitMinutes);
		return std::max(Doubled, (std::clamp<int64_t>(AskedSeconds, 0, LongestAskedWaitMinutes * 60) + 59) / 60);
	}

	bool RenewByAcme(const Acme::FAcmePlace& Place)
	{
		std::optional<Acme::FAccount> Account = TakeTurn(Place);
		if (!Account)
		{
			return false;
		}
		FChallengesInDatabase Challenges;
		try
		{
			const Core::FCertificate Got = Acme::AskForCertificate(Place, *Account, Challenges);
			EndTurn(Place, *Account, Got, "", 0);
			std::cout << "a certificate for " << Core::NamesOfCertificateText(Got.Certificate) << " was given out by " << Place.Directory << "; its fingerprint (SHA-256) is\n  "
					  << Core::CertificateFingerprint(Got.Certificate) << "\n"
					  << std::flush;
			return true;
		}
		catch (const FError& Problem)
		{
			// untested: Pebble never says how long to wait; MinutesToWaitAfter is tested by itself
			const auto* const Refusal = dynamic_cast<const Acme::FAcmeRefusal*>(&Problem);
			EndTurn(Place, *Account, std::nullopt, Problem.what(), (Refusal != nullptr) ? Refusal->Seconds : 0);
			Host::NoteForOperator("certificate", "acme", FLocText::Format(NSLOCTEXT("Server", "NoticeAcmeFailed", "No certificate could be had from {0}: {1}. Strata asks again later, after a longer wait each time."), Place.Directory, Problem.what()));
			throw;
		}
	}

	namespace
	{
		using FAnswersByToken = std::map<std::string, std::string, std::less<>>;

		// What the authority is to be shown, by the token it names, while it checks.
		FAnswersByToken AnswersKept()
		{
			const FInside Inside(Gate());
			// access: what the authority is shown, which is no secret; only for a token asked about, and not after its time. With any
			// classes: the authority asks once, and no app has a part in it
			const FSystemEnv System(FSystemEnv::EClasses::Any);
			FAnswersByToken Out;
			for (const FRecordset&& One : Base::Search(System.Env["ir.acme.challenge"], FDomain{{.Field = "until", .OperatorCode = ST_GE, .Value = System.DatabaseNow()}}))
			{
				Out.insert_or_assign(std::string(One.Get("token").AsStr()), std::string(One.Get("answer").AsStr()));
			}
			return Out;
		}

		// Finds a token's answer for whoever asks, who may be anybody. The database is asked by one of them at a time, ten times
		// in a second at the most, for all who came before it was: so none is told that an answer is not there which another
		// server kept just before the authority came.
		class FAnswersShown
		{
		public:
			FAnswersShown() = default;
			FAnswersShown(const FAnswersShown&) = delete;
			FAnswersShown& operator=(const FAnswersShown&) = delete;
			FAnswersShown(FAnswersShown&&) = delete;
			FAnswersShown& operator=(FAnswersShown&&) = delete;
			~FAnswersShown() = default;

			// None for a token nobody asked about. Throws when the database could not be asked.
			std::optional<std::string> Of(const std::string& Token)
			{
				std::unique_lock<std::mutex> Lock(Mutex);
				const uint64_t Wanted = Begun + 1; // the first reading that begins from now on
				while (Ended < Wanted)
				{
					if (Ended == Begun)
					{
						++Begun;
						const FClock::time_point At = Next;
						Lock.unlock(); // the others wait for it below
						FReading New = ReadAt(At);
						Lock.lock();
						Take(New);
					}
					else
					{
						HasEnded.wait(Lock);
					}
				}
				if (Failure)
				{
					std::rethrow_exception(Failure);
				}
				const auto Found = Answers.find(Token);
				return Found == Answers.end() ? std::nullopt : std::optional(Found->second);
			}

		private:
			using FClock = std::chrono::steady_clock;

			struct FReading
			{
				FAnswersByToken Answers{};
				std::exception_ptr Why{}; // it could not be done
			};
			static FReading ReadAt(FClock::time_point At)
			{
				FReading Out;
				try
				{
					std::this_thread::sleep_until(At);
					Out.Answers = AnswersKept();
				}
				catch (...)
				{
					Out.Why = std::current_exception();
				}
				return Out;
			}
			// Under the lock.
			void Take(FReading& New) noexcept
			{
				Answers.swap(New.Answers);
				Failure = New.Why;
				Next = FClock::now() + std::chrono::milliseconds(100); // untested: only how often a crowd has the database asked
				Ended = Begun;
				HasEnded.notify_all();
			}

			std::mutex Mutex{};
			std::condition_variable HasEnded{};
			uint64_t Begun = 0, Ended = 0; // readings: one is under way while they differ
			FAnswersByToken Answers{};
			std::exception_ptr Failure{}; // of the last one
			FClock::time_point Next{};    // when it may be read again
		};
	} // namespace

	struct FChallengeServer::FImpl
	{
		FImpl() = default;
		FImpl(const FImpl&) = delete;
		FImpl& operator=(const FImpl&) = delete;
		FImpl(FImpl&&) = delete;
		FImpl& operator=(FImpl&&) = delete;
		~FImpl() = default;

		FAnswersShown Shown{}; // goes after the server, whose threads ask it
		httplib::Server Http{};
		std::thread Thread{};
		int Port = 0;
	};

	FChallengeServer::FChallengeServer() noexcept = default;

	FChallengeServer::~FChallengeServer()
	{
		Core::WithoutThrowing("ending the answers to the certificate authority", [this]
		{ Stop(); });
	}

	bool FChallengeServer::Start(const std::string& Address, const Acme::FAcmePlace& Place, int HttpsPort, std::string& ErrorText)
	{
		Impl = std::make_unique<FImpl>();
		httplib::Server& Http = Impl->Http;
		ListenAloneOn(Http);
		// untested (always so): httplib's own is the same; said so that it never depends on that
		Http.set_read_timeout(std::chrono::seconds(5));
		// One request for a connection, and all of it in that time, so that nobody holds a thread by sending slowly (560).
		Http.set_plain_reading_time(std::chrono::seconds(5));
		Http.set_keep_alive_max_count(1);
		Http.new_task_queue = [] // the library's own, with room for more who are slow and an end to how many wait
		{ return std::make_unique<httplib::ThreadPool>(MostUsualThreads, MostSlowThreads, MostSlowThreads).release(); };
		// Anybody may connect to it. Only the way that keeps connections goes on when there is no memory for one more (836).
		Http.set_keep_alive_parking(true);
		// No route takes a body: one of more than a byte is refused before it is read (0 would mean no limit at all).
		Http.set_payload_max_length(1);
		Http.Get(R"(/\.well-known/acme-challenge/([A-Za-z0-9_-]{1,128}))", [&Shown = Impl->Shown](const httplib::Request& Request, httplib::Response& Response)
		{
			const std::optional<std::string> Answer = Shown.Of(Request.matches.str(1));
			Response.status = Answer ? 200 : 404;
			Response.set_content(Answer.value_or(""), "text/plain");
		});
		Http.Get(".*", [Names = Place.Names, HttpsPort](const httplib::Request& Request, httplib::Response& Response)
		{
			const std::string Name = NameAskedFor(Request);
			if (std::ranges::find(Names, Name) == Names.end())
			{ // only to where the certificate is for: this server sends nobody anywhere else
				Response.status = 404;
				return;
			}
			Response.set_redirect("https://" + Name + (HttpsPort == 443 ? "" : ":" + std::to_string(HttpsPort)) + "/", 301);
		});
		Http.set_exception_handler([](const httplib::Request&, httplib::Response& Response, const std::exception_ptr&) noexcept { // the database cannot be reached: the authority asks again later
			// untested: the database went away while the authority asked
			Response.status = 503;
		});
		const int Port = Place.ChallengePort;
		const int Bound = TakePort(Http, Address, Port);
		if (Bound == -1)
		{
			ErrorText = "could not listen on " + Address + ":" + std::to_string(Port) + " for the certificate authority (acme_http_port): is another program using that port?";
			return false;
		}
		Impl->Port = Bound;
		// untested (always so): nothing a test can do makes httplib throw when it begins to listen; ForVitalThread is tested by itself
		Impl->Thread = std::thread(Core::ForVitalThread("answering the certificate authority", [this]
		{ Impl->Http.listen_after_bind(); }));
		return true;
	}

	int FChallengeServer::Port() const noexcept
	{
		return Impl ? Impl->Port : 0;
	}

	void FChallengeServer::Stop()
	{
		if (!Impl)
		{
			return; // it was never started
		}
		Impl->Http.stop();
		if (Impl->Thread.joinable())
		{
			Impl->Thread.join();
		}
	}
} // namespace Strata::Server
