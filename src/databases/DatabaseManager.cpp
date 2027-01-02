// The database manager's answers (DatabaseManager.h).
#include "databases/DatabaseManager.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "databases/DatabaseServers.h"
#include "databases/DatabaseWork.h"
#include "records/Files.h"
#include "server/ServerSettings.h"

#include "basics/Addresses.h"
#include "basics/ConfigFile.h"
#include "basics/Crypto.h"
#include "basics/OutsideText.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "basics/WithoutThrowing.h"
#include "databases/DatabaseNames.h"
#include "databases/DatabasesTurn.h"
#include "databases/ManagerState.h"
#include "login/LoginSlowdown.h"
#include "login/Sessions.h"
#include "server/HttpEdge.h"
#include "server/ServerInput.h"
#include "server/ServerReply.h"
#include "server/Session.h"
#include "server/SessionHeaders.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresDatabases.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace Strata::Databases
{

	const char* FSettingsFileClosed::what() const noexcept
	{
		return FError::what();
	}

	namespace
	{
		namespace FileSystem = std::filesystem;
		using Server::FJson;

		constexpr const char* OpeningPath = "/databases"; // what FDatabaseManager::LetIn answers
		constexpr std::string_view OpeningWord = "key=";

		std::string ValueOf(const Server::FHeaders& In, const std::string& Name)
		{
			const auto Found = std::ranges::find(In, Name, &std::pair<std::string, std::string>::first);
			return Found == In.end() ? "" : Found->second;
		}

		std::string TextUnder(const FJson& In, const char* Key)
		{
			const auto Found = In.find(Key);
			if (Found == In.end() || !Found->is_string())
			{
				Server::RefuseRequest(400, std::string("\"") + Key + "\" has to be a text");
			}
			return Found->get<std::string>();
		}

		bool ChoiceUnder(const FJson& In, const char* Key)
		{
			const auto Found = In.find(Key);
			if (Found == In.end() || !Found->is_boolean())
			{
				Server::RefuseRequest(400, std::string("\"") + Key + "\" has to be true or false");
			}
			return Found->get<bool>();
		}

		// What anybody is told while what the manager keeps cannot be reached; why is in the log.
		constexpr const char* Unreachable = "the database manager cannot reach what it keeps: try again in a moment, or ask whoever runs the server";

		// review: what a browser that gave the master password once is known by, in a cookie no script reads: a made-up name
		// and when that ends, sealed with the sealed master password, which no database and no client ever has. It opens
		// nothing. It ends when the master password is changed, and tells its guesses from those of strangers (AskerOf).
		std::string SealOfBrowser(const std::string& Name, const std::string& Until, const std::string& Master)
		{
			return Core::Crypto::Sealed(Master, "a browser of the database manager " + Name + " until " + Until);
		}
		int64_t SecondsNow() noexcept
		{
			return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		}
		std::string NewBrowser(const std::string& Master)
		{
			const std::string Name = Core::Crypto::Hex(Core::Crypto::RandomBytes(16));
			const std::string Until = std::to_string(SecondsNow() + Core::Auth::DeviceSeconds);
			return Name + "." + Until + "." + SealOfBrowser(Name, Until, Master);
		}
		// The name a browser was given, when what it sent is whole and not over; else empty.
		std::string KnownBrowser(const std::string& Sent, const std::string& Master)
		{
			const std::vector<std::string> Parts = Core::Split(Sent, '.');
			const bool bWhole = Parts.size() == 3 && Core::Crypto::SameSecret(Parts.at(2), SealOfBrowser(Parts.at(0), Parts.at(1), Master));
			return bWhole && Core::WholeNumber(Parts.at(1)).value_or(0) > SecondsNow() ? Parts.at(0) : ""; // untested (> as >=): the very second it is over
		}

		// How often the sizes of the databases are asked again.
		constexpr std::chrono::minutes SizesAskedEvery{1};

		// The sizes of databases, as last found. On Windows PostgreSQL may take minutes to say one, as it waits for every file
		// of the database that is being deleted, so no request waits for them: they are asked by a thread of their own, again
		// when a database is new to it or a minute went by. A server that stops stops the asking and does not wait for it.
		class FDatabaseSizes
		{
		public:
			~FDatabaseSizes()
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				bStopping = true;
				if (Stop)
				{
					Core::WithoutThrowing("stopping the question for the sizes of the databases", Stop); // untested (never so): a server that stops while sizes are asked
				}
			}
			FDatabaseSizes() = default;
			FDatabaseSizes(const FDatabaseSizes&) = delete;
			FDatabaseSizes& operator=(const FDatabaseSizes&) = delete;
			FDatabaseSizes(FDatabaseSizes&&) = delete;
			FDatabaseSizes& operator=(FDatabaseSizes&&) = delete;
			// Gives each the size found last, or -1 while none was; asks again as said above.
			void Fill(const std::string& Server, std::vector<Core::FKeptDatabase>& Shown)
			{
				std::jthread Before; // the one that asked last, which has ended or is about to: let go of outside the lock
				const std::scoped_lock<std::mutex> Lock(Mutex);
				bool bNew = false;
				for (Core::FKeptDatabase& One : Shown)
				{
					const auto Size = Sizes.find(One.Number);
					bNew = bNew || Size == Sizes.end();
					One.Size = Size == Sizes.end() ? -1 : Size->second;
				}
				// untested (never so; left out): only how often PostgreSQL is asked, which nothing else shows
				if (Shown.empty() || bAsking || (!bNew && std::chrono::steady_clock::now() - Asked < SizesAskedEvery))
				{
					return;
				}
				Before = std::move(Asking);
				Asking = std::jthread(Core::ForThread("asking for the sizes of the databases", [this, Where = std::string(Server), Some = Shown]() mutable
				{ Ask(Where, Some); }));
				bAsking = true;
				Asked = std::chrono::steady_clock::now();
			}

		private:
			void Ask(const std::string& Server, std::vector<Core::FKeptDatabase>& Some)
			{
				try
				{
					Core::FPostgresConnection Connection(Server); // with the patience every connection has: ten seconds of its own failed on a busy computer (826)
					{
						const std::scoped_lock<std::mutex> Lock(Mutex);
						Stop = Connection.Stopper();
						if (bStopping) // untested (never so): as in the destructor
						{
							return;
						}
					}
					Core::AddSizes(Connection, Some);
				}
				catch (const std::exception& Problem)
				{ // untested: PostgreSQL away; they are asked again a minute later
					std::cerr << "strata: the sizes of the databases could not be asked: " << Core::ForLog(Problem) << "\n";
				}
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Stop = nullptr;
				Sizes.clear(); // those gone go too
				for (const Core::FKeptDatabase& One : Some)
				{
					Sizes[One.Number] = One.Size;
				}
				bAsking = false;
			}

			std::mutex Mutex{}; // of all below but Asking
			std::map<int64_t, int64_t> Sizes{};
			std::chrono::steady_clock::time_point Asked{};
			bool bAsking = false, bStopping = false;
			std::function<void()> Stop{}; // the statement under way
			std::jthread Asking{};        // last: it uses the others
		};
	} // namespace

	std::string KeepMasterPassword(const std::string& File, const std::string& New, const std::function<void()>& BeforeKept)
	{
		if (New.size() < MinMasterPassword)
		{
			throw FError("the master password has " + std::to_string(MinMasterPassword) + " characters at the least: it opens every database");
		}
		if (File.empty())
		{
			throw FError("there is no settings file to keep it in: name one with -c (`strata config <file>` writes one to begin with)");
		}
		const std::string Sealed = Core::Crypto::HashPassword(New);
		std::ifstream In(Core::PathFrom(File), std::ios::binary);
		const std::string Text{std::istreambuf_iterator<char>(In), {}};
		if (!In)
		{
			throw FSettingsFileClosed("the settings file cannot be read: " + File);
		}
		In.close();
		if (BeforeKept)
		{
			BeforeKept();
		}
		try
		{
			Core::RewriteFile(Core::PathFrom(File), Core::WithConfigValue(Text, "admin_passwd", Sealed));
		}
		catch (const std::exception& Problem)
		{
			throw FSettingsFileClosed("the settings file cannot be written: " + std::string(Problem.what()));
		}
		return Sealed;
	}

	struct FDatabaseManager::FImpl
	{
		FImpl() = default;
		FImpl(const FImpl&) = delete;
		FImpl& operator=(const FImpl&) = delete;
		FImpl(FImpl&&) = delete;
		FImpl& operator=(FImpl&&) = delete;
		~FImpl() = default;

		// Whether who sent this may know of the manager, with the key they showed.
		[[nodiscard]] bool IsOpenTo(const Server::Session::FSentHeaders& Sent, const std::string& Shown) const;
		const std::string OpeningKey = Core::Crypto::Hex(Core::Crypto::RandomBytes(16)); // of its address on this computer
		FWorkSetup Setup{};
		std::shared_ptr<FDatabaseServers> Servers{};
		std::shared_ptr<FManagerState> State{}; // a backup that is being fetched uses it too
		Core::Auth::FWaitingPlaces Places{};    // to wait in with a master password
		FDatabaseSizes Sizes{};
		std::mutex Mutex{}; // of the three below
		std::string Master{};
		std::shared_ptr<FDatabasesTurn> Doing{}; // the work this server does, or did last
		std::jthread Worker{};                   // last: it uses all the others

		// ---- who it is ----

		// The work under way and the answers, but for what a stranger is told when PostgreSQL cannot be reached.
		Server::FReply Answer(const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In);

		// What is asked of PostgreSQL before anybody is known. When it cannot be answered, the asker is told only that: what
		// went wrong, in libpq's words, names the host, the port, the user and the database, and goes to the server's log.
		template <typename FAsk>
		static auto BeforeKnown(const FAsk& Ask) -> decltype(Ask())
		{
			try
			{
				return Ask();
			}
			catch (const Core::FNoConnection&)
			{ // the log has said why
				Server::RefuseRequest(503, Unreachable);
			}
			catch (const std::exception& Problem)
			{
				std::cerr << "strata: the database manager could not reach what it keeps in PostgreSQL: " << Core::ForLog(Problem) << "\n";
				Server::RefuseRequest(503, Unreachable);
			}
		}
		// Who did what, when and from where, for whoever looks after the server.
		// review: never a password, a pass or a word; a name in it is one a database may have
		void WriteDown(const std::string& Address, const std::string& Happened) const
		{
			const std::string Now = Strata::FDatetimeValue{Strata::Now().Micros / 1000000 * 1000000}.ToString(); // to the second
			Setup.WriteDown(std::format("database manager, {} UTC, from {}: {}", Now, Address, Core::PlainText(Happened, Core::EReader::Log)));
		}
		// What passes and words are kept under: the sealed master password this server has now, by what SHA-256 makes of it.
		std::string PassesUnder()
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			return Core::Crypto::Sha256Hex(Master);
		}
		// Whether the pass sent is one, given under this server's master password: one that cannot be is refused without
		// asking PostgreSQL.
		bool HasPass(const Server::FHeaders& In)
		{
			const std::string Pass = Server::Session::BearerOf(In);
			return Core::Crypto::IsTokenShaped(Pass) && State->UsePass(Core::Crypto::Sha256Hex(Pass), PassesUnder());
		}
		// review: a request that waited out its delay is carried out only when the master password it was checked against is
		// still this server's, so that one changed meanwhile ends what was asked with the old one. Called under Mutex.
		void RefuseChangedMaster(const std::string& Checked) const
		{
			if (Master != Checked) // untested (never so): guesses wait in turn, so a change asked later is checked later; this is for the moment between
			{
				throw Server::FProblem(403, "That is not the master password.", "WrongMasterPassword");
			}
		}
		void RefuseWithoutPass(const Server::FHeaders& In)
		{
			if (!BeforeKnown([&]
			{ return HasPass(In); }))
			{
				throw Server::FProblem(401, "give the master password first", "MasterPasswordRequired");
			}
		}
		// Who gives a master password, as guesses are counted and places to wait in are given.
		struct FAsker
		{
			std::string Who{};     // what SHA-256 makes of what tells them apart
			st_id Known = 0;       // as the places tell them apart; 0: a stranger
			std::string Network{}; // where a stranger comes from
		};
		// review: whoever holds a pass, and a browser that entered before, wait for their own wrong guesses alone and in
		// places strangers cannot fill. All others are told apart by the network they come from, and wait for each other's
		// too (CountGuess): the owner at a new browser waits half a minute at the most, and is told to try again in a moment
		// (429) while strangers from two networks or more keep all four places of this server filled.
		static FAsker AskerOf(const Server::FHeaders& In, const std::string& Master, bool bPass)
		{
			FAsker Out;
			const std::string Browser = bPass ? "" : KnownBrowser(Server::Session::FSentHeaders(In).ManagerToken(), Master);
			if (!bPass && Browser.empty())
			{
				const std::string Network = Core::NetworkOfAddress(ValueOf(In, Server::RemoteAddress));
				Out.Who = Core::Crypto::Sha256Hex("network " + Network);
				Out.Network = Network;
				return Out;
			}
			Out.Who = Core::Crypto::Sha256Hex(bPass ? "pass " + Server::Session::BearerOf(In) : "browser " + Browser);
			Out.Known = NumberAs<st_id>(std::stoull(Out.Who.substr(0, 15), nullptr, 16)) + 1; // never 0
			return Out;
		}
		// review: a guess costs the time an Argon2id hash takes, and each wrong one makes the next wait longer, on every
		// server, as it is counted in PostgreSQL before it is looked at. A place to wait in comes first of all: whoever has
		// none asks nothing of PostgreSQL. Gives the sealed password it was checked against.
		std::string CheckMaster(const std::string& Given, const Server::FHeaders& In, bool bPass)
		{
			std::string Kept;
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Kept = Master;
			}
			if (Kept.empty())
			{
				throw Server::FProblem(403, "no master password is set yet: whoever runs this server sets one with `strata master-password`", "NoMasterPassword");
			}
			const FAsker Asker = AskerOf(In, Kept, bPass);
			const Core::Auth::FHeldPlace Place(Places, Asker.Known, Asker.Network);
			if (!Place.bMine)
			{
				Server::RefuseRequest(429, "others are trying at this moment: try again in a moment");
			}
			Setup.WaitOut(BeforeKnown([&]
			{ return State->CountGuess(Asker.Who, Asker.Known == 0); }));
			bool bReplace = false;
			if (!Core::Crypto::CheckPassword(Given, Kept, bReplace))
			{
				WriteDown(ValueOf(In, Server::RemoteAddress), "gave a wrong master password");
				throw Server::FProblem(403, "That is not the master password.", "WrongMasterPassword");
			}
			BeforeKnown([&]
			{ State->TakeBackGuess(Asker.Who, Asker.Known == 0); });
			return Kept;
		}

		// ---- the work ----

		// Carries out a piece of work, with the turn it was given.
		using FCarry = std::function<void(const FDatabaseWork&, FDatabasesTurn&)>;

		// Starts a piece of work, when nobody does one: `Carry` carries it out. Gives the answer to who asked for it.
		// `To`: the name of what is made of it.
		Server::FReply Start(const std::string& What, const std::string& Name, const Server::FHeaders& Who, FCarry Carry, const std::string& To = "")
		{
			const std::string Address = ValueOf(Who, Server::RemoteAddress);
			const std::string Asked = What + " " + Name + (To.empty() ? "" : " as " + To);
			std::shared_ptr<FDatabasesTurn> Turn;
			try
			{
				Turn = std::make_shared<FDatabasesTurn>(*State, What, Name, Setup.TurnLease, PassesUnder());
			}
			catch (const FTurnTaken& Taken)
			{
				Server::RefuseRequest(409, Taken.what());
			}
			WriteDown(Address, "asked for: " + Asked);
			std::shared_ptr<FDatabasesTurn> DoneBefore; // ended outside the lock, below: an earlier worker may still be ending
			std::jthread WorkedBefore;
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				DoneBefore = std::exchange(Doing, Turn);
				WorkedBefore = std::move(Worker);
				Worker = std::jthread(Core::ForThread("a piece of work of the database manager", [this, Turn, From = std::string(Address), Wish = std::string(Asked), Work = std::move(Carry)]
				{
					std::string Problem;
					try
					{
						Work(FDatabaseWork(Setup, *Servers, *Turn), *Turn);
					}
					catch (const Core::FNoConnection&)
					{ // untested: PostgreSQL away in the middle of the work; the log has said why
						Problem = Unreachable;
					}
					catch (const FError& Wrong)
					{
						Problem = Wrong.what();
					}
					catch (const std::exception& Wrong)
					{ // the system's own words, which name folders of this computer: for the log
						std::cerr << "strata: a piece of work of the database manager did not go well: " << Core::ForLog(Wrong) << "\n";
						Problem = "it did not go well: the server's log says why";
					}
					WriteDown(From, (Problem.empty() ? "done: " + Wish : "not done: " + Wish + ": " + Problem));
					Turn->Finish(Problem);
				}));
			}
			return Server::Reply(FJson{{"work", WorkJson({.What = What, .Name = Name, .Problem = "", .Done = 0, .Of = 0, .bGoing = true, .Backup = "", .Under = PassesUnder()})}}, 202);
		}
		// What whoever has a pass is shown of a piece of work.
		// review: servers with another dbfilter and master password may use the same PostgreSQL user, and so the same turn. Of
		// what one of them does only that it is at work is said here, never the name nor the backup.
		FJson WorkJson(const FWorkState& Work)
		{
			FJson Out;
			const std::string Under = PassesUnder();
			if (Work.What.empty() || Work.Under != Under)
			{
				Out = Work.bGoing ? FJson{{"what", "other"}, {"name", ""}, {"going", true}, {"done", 0}, {"of", 0}, {"problem", ""}, {"stopping", false}} : FJson();
				return Out;
			}
			Out = FJson{{"what", Work.What}, {"name", Work.Name}, {"going", Work.bGoing}, {"done", Work.Done}, {"of", Work.Of}, {"problem", Work.Problem}, {"stopping", Work.bToStop}};
			if (Work.What == "restore")
			{ // how many seconds it may take in all; 0: no limit
				Out["longest"] = Setup.Options.RestoreSeconds;
			}
			if (const std::optional<FKeptBackup> Kept = Work.Backup.empty() ? std::nullopt : State->BackupOf(Work.Backup, Under))
			{
				Out["backup"] = FJson{{"name", Kept->Name}, {"size", Kept->Size}};
			}
			return Out;
		}

		// `bOrHalfRemoved`: or one whose removal was cut off, which can only be removed.
		std::string NameThatIsThere(const FJson& In, const char* Key, bool bOrHalfRemoved = false) const
		{
			const std::string Name = TextUnder(In, Key);
			const std::vector<std::string> All = Servers->Names();
			if (std::ranges::find(All, Name) == All.end() && !(bOrHalfRemoved && IsHalfRemoved(Name)))
			{
				Server::RefuseRequest(404, "there is no database called " + Server::NameForMessage(Name));
			}
			return Name;
		}
		[[nodiscard]] std::vector<Core::FKeptDatabase> Kept() const
		{
			return Core::ListDatabases(Server::ConnectionOf(Setup.Options, "postgres"));
		}
		// One whose removal was cut off (PostgreSQL stopped in the middle of it), of a name this manager serves.
		// The manager removes a database that no server of it has: only one of its own PostgreSQL user's (ListDatabases),
		// that PostgreSQL marked as no longer valid, of a name it would serve
		[[nodiscard]] bool IsHalfRemoved(const Core::FKeptDatabase& One) const
		{
			return One.bHalfRemoved && WhyNoName(One.Name).empty() && CanBeOpened(Setup.Options.DatabaseFilter, One.Name);
		}
		[[nodiscard]] bool IsHalfRemoved(const std::string& Name) const
		{
			return std::ranges::any_of(Kept(), [&](const Core::FKeptDatabase& One)
			{ return One.Name == Name && IsHalfRemoved(One); });
		}
		[[nodiscard]] std::string NewName(const FJson& In) const
		{
			const std::string Name = TextUnder(In, "name");
			if (const std::string Why = WhyNotNew(Setup.Options, Name); !Why.empty())
			{
				Server::RefuseRequest(422, Why);
			}
			return Name;
		}

		// ---- the answers ----

		// POST /enter: anybody may ask; for the master password it gives a pass, which any server sharing this PostgreSQL accepts
		// for an hour after it was last used. Only what SHA-256 makes of the pass is kept. The browser is known from then on.
		Server::FReply Enter(const FJson& In, const Server::FHeaders& Who)
		{
			const std::string Checked = CheckMaster(TextUnder(In, "password"), Who, false);
			const std::string Pass = Core::Crypto::NewToken();
			const std::scoped_lock<std::mutex> Lock(Mutex); // so that no pass is kept for a password changed meanwhile
			RefuseChangedMaster(Checked);
			BeforeKnown([&]
			{ State->KeepPass(Core::Crypto::Sha256Hex(Pass), Core::Crypto::Sha256Hex(Checked)); });
			WriteDown(ValueOf(Who, Server::RemoteAddress), "entered");
			Server::FReply Out = Server::Reply(FJson{{"pass", Pass}});
			Out.Headers.emplace_back("Set-Cookie", Server::Session::FSentHeaders(Who).ManagerCookie(NewBrowser(Checked), Core::Auth::DeviceSeconds));
			return Out;
		}
		// GET with a pass: the databases this server's filter lets through, with their size, state and address, and the piece of
		// work under way or done last, by whichever server.
		Server::FReply List(const Server::FHeaders& Who)
		{
			const std::vector<std::string> Names = Servers->Names();
			std::vector<Core::FKeptDatabase> Shown = Kept();
			std::erase_if(Shown, [&](const Core::FKeptDatabase& One)
			{ return std::ranges::find(Names, One.Name) == Names.end() && !IsHalfRemoved(One); });
			Sizes.Fill(Server::ConnectionOf(Setup.Options, "postgres"), Shown);
			FJson All = FJson::array();
			for (const Core::FKeptDatabase& One : Shown)
			{
				if (std::ranges::find(Names, One.Name) != Names.end())
				{
					All.push_back(FJson{{"name", One.Name}, {"size", One.Size < 0 ? FJson() : FJson(One.Size)}, {"state", Servers->StateOf(One.Name)}, {"address", AddressOf(Setup.Options.DatabaseFilter, One.Name, ValueOf(Who, Server::HostName))}});
				}
				else
				{
					All.push_back(FJson{{"name", One.Name}, {"size", 0}, {"state", "half-removed"}, {"address", ""}});
				}
			}
			return Server::Reply(FJson{{"databases", std::move(All)}, {"work", WorkJson(ReadWork(*State))}});
		}
		Server::FReply Backup(const FJson& In, const Server::FHeaders& Who)
		{
			const std::string Source = NameThatIsThere(In, "database");
			const bool bFiles = ChoiceUnder(In, "files");
			return Start("backup", Source, Who, [this, Which = std::string(Source), bFiles](const FDatabaseWork& Work, FDatabasesTurn& Turn)
			{
				Work.Backup(Which, bFiles, [&](const FileSystem::path& Made)
				{ Turn.NoteBackup(State->KeepBackup(Made, Which + "_" + FDateValue::Today().ToString() + ".zip", PassesUnder(), Turn.Teller())); });
			});
		}
		Server::FReply Restore(const FJson& In, const Server::FHeaders& Who)
		{
			const std::string Name = NewName(In);
			const std::string File = Core::Crypto::Sha256Hex(TextUnder(In, "upload"));
			const bool bCopy = ChoiceUnder(In, "copy");
			const bool bSilent = ChoiceUnder(In, "silent");
			const std::optional<uint64_t> Size = State->SizeOfUpload(File);
			if (!Size)
			{
				Server::RefuseRequest(422, "the backup has not arrived whole: send it again");
			}
			return Start("restore", Name, Who, [this, Called = std::string(Name), Upload = std::string(File), Bytes = *Size, bCopy, bSilent](const FDatabaseWork& Work, FDatabasesTurn& Turn)
			{
				Work.Restore([&](const FileSystem::path& To)
				{ State->CopyUpload(Upload, Bytes, To, Turn.Teller()); }, Called, bCopy, bSilent);
			});
		}
		Server::FReply ChangeMaster(const FJson& In, const Server::FHeaders& Who, const std::string& Checked)
		{
			const std::string New = TextUnder(In, "password");
			const std::scoped_lock<std::mutex> Lock(Mutex);
			RefuseChangedMaster(Checked);
			const std::string Before = Master;
			bool bEnded = false;
			try
			{ // the passes end first, once the new one is known to be taken: whoever came in with the old one gives the new one, or nothing changes
				// review: the order of a change: passes, settings file, memory, and other servers that hold the old one; also when it stops halfway
				Master = KeepMasterPassword(Setup.Options.File, New, [&]
				{ State->EndPasses(); bEnded = true; });
			}
			catch (const FSettingsFileClosed& Problem)
			{ // where the file is on this computer is for the log
				std::cerr << "strata: the master password was not changed: " << Core::ForLog(Problem) << "\n";
				Server::RefuseRequest(422, std::string("this server cannot read or write its settings file (its log says why): the master password was not changed. Use `strata master-password` on the server. ") +
				                               (bEnded ? "The passes are ended already: enter again with the old one" : "The passes go on"));
			}
			WriteDown(ValueOf(Who, Server::RemoteAddress), "changed the master password");
			try
			{
				State->TakeAlong(Core::Crypto::Sha256Hex(Before), Core::Crypto::Sha256Hex(Master));
			}
			catch (const std::exception& Problem)
			{ // untested: PostgreSQL away at that moment; the password is changed all the same
				std::cerr << "strata: the backups made under the old master password can be fetched no more: " << Core::ForLog(Problem) << "\n";
			}
			return Server::Reply(FJson{{"changed", true}});
		}

		// What changes something: the master password comes with it each time.
		Server::FReply Change(const std::string& What, const FJson& In, const Server::FHeaders& Who)
		{
			const std::string Checked = CheckMaster(TextUnder(In, "master"), Who, true);
			if (What != "password")
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				RefuseChangedMaster(Checked);
			}
			if (What == "create")
			{
				const std::string Name = NewName(In);
				const std::string Login = TextUnder(In, "login");
				const std::string Password = TextUnder(In, "password");
				if (Core::Trimmed(Login).empty() || Password.empty())
				{ // else the first administrator would keep the login admin and the password admin
					Server::RefuseRequest(422, "the first administrator needs a login and a password");
				}
				return Start(What, Name, Who, [Called = std::string(Name), Person = std::string(Login), Secret = std::string(Password)](const FDatabaseWork& Work, FDatabasesTurn&)
				{ Work.Create(Called, Person, Secret); });
			}
			if (What == "duplicate")
			{
				const std::string Source = NameThatIsThere(In, "database");
				const std::string Name = NewName(In);
				return Start(What, Source, Who, [From = std::string(Source), Called = std::string(Name), bSilent = ChoiceUnder(In, "silent")](const FDatabaseWork& Work, FDatabasesTurn&)
				{ Work.Copy(From, Called, bSilent); }, Name);
			}
			if (What == "remove")
			{
				const std::string Name = NameThatIsThere(In, "database", true);
				if (TextUnder(In, "name") != Name)
				{
					Server::RefuseRequest(422, "type the name of the database again, letter for letter: nothing was removed");
				}
				return Start(What, Name, Who, [Called = std::string(Name)](const FDatabaseWork& Work, FDatabasesTurn&)
				{ Work.Remove(Called); });
			}
			if (What == "backup")
			{
				return Backup(In, Who);
			}
			return What == "restore" ? Restore(In, Who) : ChangeMaster(In, Who, Checked);
		}

		// A backup that comes in pieces: begun with its size, then each piece from where the last one ended.
		[[nodiscard]] Server::FReply BeginUpload(const FJson& In) const
		{
			const std::optional<int64_t> Size = Server::NumberUnder(In, "size", INT64_MAX, "\"size\" has to be how many bytes the backup has");
			MakeWorkFolder(PassingFolder(Setup.Options));                                                    // it is brought back from there
			if (!Size || std::cmp_greater(*Size, FileSystem::space(PassingFolder(Setup.Options)).available)) // untested (> as >=): a disk with exactly that room
			{
				Server::RefuseRequest(422, "there is no room on the server for a backup of this size");
			}
			const std::string Id = Core::Crypto::NewToken();
			if (!State->BeginUpload(Core::Crypto::Sha256Hex(Id), static_cast<uint64_t>(*Size)))
			{
				Server::RefuseRequest(429, "as many backups as may be are being sent at this moment: try again once one of them has arrived");
			}
			return Server::Reply(FJson{{"id", Id}, {"piece", Core::FilePieceBytes}});
		}
		// POST /upload/<id>/<at> with a pass: one piece of a backup being sent, kept where the files are, which only counts where
		// the last piece ended; any server takes the next one. Says how many bytes have arrived.
		[[nodiscard]] Server::FReply TakePiece(const std::string& Where, const std::string& Bytes) const
		{
			const size_t Slash = Where.find('/');
			if (Slash == std::string::npos)
			{
				Server::RefuseRequest(404, UploadGone);
			}
			return Server::Reply(FJson{{"received", State->TakePiece(Core::Crypto::Sha256Hex(Where.substr(0, Slash)), Where.substr(Slash + 1), Bytes)}});
		}
		// POST /stop with a pass: the work under way ends as soon as it notices, and everything is as it was before it.
		Server::FReply StopWorkUnderWay(const Server::FHeaders& Who)
		{
			if (!StopWork(*State, PassesUnder()))
			{
				Server::RefuseRequest(409, "nothing is being done that could be stopped");
			}
			WriteDown(ValueOf(Who, Server::RemoteAddress), "stopped the work under way");
			return Server::Reply(FJson{{"stopping", true}});
		}
		// POST /word with a pass: a word that fetches the backup made last, once, within a minute.
		Server::FReply GiveWord()
		{
			const std::string Word = Core::Crypto::NewToken();
			const std::string File = ReadWork(*State).Backup;
			const std::string Under = PassesUnder();
			if (!State->BackupOf(File, Under))
			{
				Server::RefuseRequest(404, "this backup is not kept any more: make it again");
			}
			State->GiveWord(Core::Crypto::Sha256Hex(Word), File, Under);
			return Server::Reply(FJson{{"word", Word}});
		}
		// POST /fetch: the backup, to whoever has that word. The browser itself sends it in a form, as it puts the answer on the
		// disk while it comes, and can send no pass with it: so the word is in no address, no history and no log. Any server
		// sends it, from where the files are.
		Server::FReply SendBackup(const std::string& Form, const Server::FHeaders& Who)
		{
			constexpr std::string_view Field = "word=";
			const std::string Word = Form.starts_with(Field) ? Form.substr(Field.size()) : "";
			const std::optional<FKeptBackup> Kept = Core::Crypto::IsTokenShaped(Word) ? BeforeKnown([&]
			{ return State->UseWord(Core::Crypto::Sha256Hex(Word), PassesUnder()); })
			                                                                          : std::nullopt;
			if (!Kept)
			{
				Server::RefuseRequest(404, "this word was used, or is over: ask for the backup again");
			}
			WriteDown(ValueOf(Who, Server::RemoteAddress), "was sent the backup " + Kept->Name);
			Server::FReply Out;
			Out.Headers = {{"Content-Type", "application/zip"}, {"Content-Disposition", "attachment; filename=\"" + Kept->Name + "\""}, {"Cache-Control", "no-store"}}; // a database's name has no letter that means anything there
			Out.Size = Kept->Size;
			// Kept on while it goes out, however long that takes: said at the first piece, and once a minute.
			Out.Read = [Keeps = State, File = Kept->File, Held = std::optional<std::chrono::steady_clock::time_point>()](uint64_t At, size_t Most) mutable
			{
				if (const auto Now = std::chrono::steady_clock::now(); !Held || Now - *Held > std::chrono::minutes(1)) // untested (after a minute): a download that takes longer than one
				{
					Held = Now;
					Keeps->HoldBackup(File);
				}
				return Keeps->Files()->Read(File, At, Most);
			};
			return Out;
		}
	};

	FDatabaseManager::FDatabaseManager(FWorkSetup Setup, std::shared_ptr<FDatabaseServers> Servers)
		: Impl(std::make_unique<FImpl>())
	{
		Impl->Master = Setup.Options.MasterPassword;
		Impl->State = std::make_shared<FManagerState>(Setup.Options);
		Impl->Setup = std::move(Setup);
		Impl->Servers = std::move(Servers);
	}

	// What was sent and made stays: another server may answer for it.
	FDatabaseManager::~FDatabaseManager()
	{
		{
			const std::scoped_lock<std::mutex> Lock(Impl->Mutex);
			if (Impl->Doing)
			{
				Impl->Doing->Stop(); // untested: work under way ends sooner
			}
		}
		Impl->Worker = {};
	}

	namespace
	{
		// Of the web client, whatever answers "/".
		std::string ManagerPage()
		{
			return std::string(ClientPage) + "#/databases";
		}
	} // namespace

	std::string FDatabaseManager::Address() const
	{
		return Impl->Setup.Options.bManagerEverywhere ? ManagerPage() : std::string(OpeningPath) + "?" + std::string(OpeningWord) + Impl->OpeningKey;
	}

	// review: the key comes in an address, so it stands in this computer's history of pages; it is over with the next start.
	// review: the cookie goes to whatever else answers at this name on this computer, on any port, as cookies do: it then
	// still takes the master password
	std::optional<Server::FReply> FDatabaseManager::LetIn(const std::string& Path, const Server::FHeaders& In) const
	{
		const Server::Session::FSentHeaders Sent(In);
		const std::string Query = Sent.Of(Core::Lower(Server::QueryString).c_str());
		if (Impl->Setup.Options.bManagerEverywhere || Path != OpeningPath || !Query.starts_with(OpeningWord) || // where everybody is let in, no key is asked for, and none given out
		    !Impl->IsOpenTo(Sent, Query.substr(OpeningWord.size())))
		{
			return std::nullopt;
		}
		Server::FReply Reply{.Status = 303};
		Reply.Headers.emplace_back("Location", ManagerPage());
		Reply.Headers.emplace_back("Set-Cookie", Sent.ManagerKeyCookie(Impl->OpeningKey));
		Reply.Headers.emplace_back("Cache-Control", "no-store");
		return Reply;
	}

	// review: that a request seems to come from this computer is not believed (462): it also brings the word this start wrote on
	// its console and in a file of its account's alone.
	bool FDatabaseManager::IsFor(const Server::FHeaders& In) const
	{
		const Server::Session::FSentHeaders Sent(In);
		return Impl->IsOpenTo(Sent, Sent.ManagerKey());
	}

	bool FDatabaseManager::FImpl::IsOpenTo(const Server::Session::FSentHeaders& Sent, const std::string& Shown) const
	{
		// A request that says nothing of where it came from came from no connection, and is not for the manager.
		const Server::FServerSettings& Options = Setup.Options;
		return Options.bDatabaseManager && !Options.bPublicDemo && !Sent.Of("remote-address").empty() && (Options.bManagerEverywhere || (Sent.IsFromHere() && Core::Crypto::SameSecret(Shown, OpeningKey)));
	}

	void FDatabaseManager::MoveClockForTests(std::chrono::minutes By) noexcept
	{
		Impl->State->MoveClockForTests(By);
	}

	bool FDatabaseManager::IsKnown(const Server::FHeaders& In)
	{
		try
		{
			return Impl->HasPass(In);
		}
		catch (const std::exception&)
		{
			return false;
		}
	}

	Server::FReply FDatabaseManager::Answer(const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In)
	{
		return Server::AnswerOrProblem("the database manager", [&]
		{
			try
			{
				return Impl->Answer(Method, Path, Body, In);
			}
			catch (const Core::FNoConnection&)
			{
				return Server::Problem(503, Unreachable);
			}
		});
	}

	Server::FReply FDatabaseManager::FImpl::Answer(const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In)
	{
		const std::string What = Path.size() > std::string_view(Server::DatabasesPath).size() ? Path.substr(std::string_view(Server::DatabasesPath).size() + 1) : "";
		const bool bPost = Method == "POST";
		if (bPost && Path == Server::BackupFetchPath)
		{ // sent by the browser itself, without a pass: the word in it is as good as one
			return SendBackup(Body, In);
		}
		if (bPost && What == "enter")
		{
			return Enter(Server::ParseBody(Body), In);
		}
		RefuseWithoutPass(In);
		State->ForgetOld();
		if (!bPost && What.empty())
		{
			return List(In);
		}
		if (bPost && What == "word")
		{
			return GiveWord();
		}
		if (bPost && What == "stop")
		{
			return StopWorkUnderWay(In);
		}
		if (bPost && What == "upload")
		{
			return BeginUpload(Server::ParseBody(Body));
		}
		if (bPost && What.starts_with("upload/"))
		{
			return TakePiece(What.substr(7), Body);
		}
		for (const char* const One : ManagerChanges)
		{
			if (bPost && What == One)
			{
				return Change(What, Server::ParseBody(Body), In);
			}
		}
		return Server::Problem(404, "the database manager has nothing here");
	}

} // namespace Strata::Databases
