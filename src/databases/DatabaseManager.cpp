// The database manager's answers (DatabaseManager.h).
#include "databases/DatabaseManager.h"

#include "basics/ConfigFile.h"
#include "basics/Crypto.h"
#include "basics/OpenFile.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "databases/DatabaseNames.h"
#include "login/LoginSlowdown.h"
#include "server/HttpEdge.h"
#include "server/ServerInput.h"
#include "server/ServerReply.h"
#include "server/Session.h"
#include "server/SessionHeaders.h"
#include "storage/PostgresDatabases.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace Strata::Databases
{

	namespace
	{
		namespace FileSystem = std::filesystem;
		using Server::FJson;
		using FClock = std::chrono::steady_clock;

		constexpr std::chrono::hours PassLasts{1};   // without being used
		constexpr std::chrono::hours BackupLasts{1}; // until it was to be fetched
		constexpr std::chrono::hours UploadLasts{6}; // since the last piece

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
	} // namespace

	std::string KeepMasterPassword(const std::string& File, const std::string& New)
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
			throw FError("the settings file cannot be read: " + File);
		}
		In.close();
		Core::WritePrivateFile(Core::PathFrom(File), Core::WithConfigValue(Text, "admin_passwd", Sealed));
		return Sealed;
	}

	struct FDatabaseManager::FImpl
	{
		// What is being done, or was done last.
		struct FTask
		{
			std::string What, Name, Problem;
			uint64_t Done = 0, Of = 0;
			bool bGoing = true;
			std::string Backup; // the word its file is fetched with
		};
		struct FKept
		{
			FileSystem::path Path;
			std::string Name;
			uint64_t Size = 0;
			FClock::time_point Until;
		};
		struct FUpload
		{
			FileSystem::path Path;
			uint64_t Size = 0, Received = 0;
			FClock::time_point Until;
		};

		FWorkSetup Setup;
		std::shared_ptr<FDatabaseServers> Servers;
		Core::Auth::FLoginSlowdown Slowdown;
		std::mutex Mutex; // of all below but the last three
		std::string Master;
		std::map<std::string, FClock::time_point> Passes; // by what SHA-256 makes of them
		std::map<std::string, FKept> Backups;
		std::map<std::string, FUpload> Uploads;
		std::optional<FTask> Task;
		std::atomic<bool> bStopping{false};
		std::atomic<int64_t> MinutesAhead{0}; // how far the tests moved the clock
		std::jthread Worker;                  // last: it uses all the others

		FClock::time_point Now() const
		{
			return FClock::now() + std::chrono::minutes(MinutesAhead.load());
		}

		// ---- who it is ----

		static std::string KeyOf(const Server::FHeaders& In)
		{
			return Core::Crypto::Sha256Hex(Server::Session::BearerOf(In));
		}
		bool HasPass(const Server::FHeaders& In)
		{
			const std::lock_guard Lock(Mutex);
			const auto Found = Passes.find(KeyOf(In));
			if (Found == Passes.end() || Found->second < Now()) // untested (always so, "<" as "<="): the very nanosecond it ends
			{
				return false;
			}
			Found->second = Now() + PassLasts;
			return true;
		}
		void RefuseWithoutPass(const Server::FHeaders& In)
		{
			if (!HasPass(In))
			{
				throw Server::FProblem{401, "give the master password first", "MasterPasswordRequired"};
			}
		}
		// review: a guess costs the time an Argon2id hash takes, and each wrong one from anywhere makes the next wait longer.
		void CheckMaster(const std::string& Given, const Server::FHeaders& In)
		{
			std::string Kept;
			{
				const std::lock_guard Lock(Mutex);
				Kept = Master;
			}
			if (Kept.empty())
			{
				throw Server::FProblem{403, "no master password is set yet: whoever runs this server sets one with `strata master-password`", "NoMasterPassword"};
			}
			using Core::Auth::EOutcome;
			const std::optional<EOutcome> Came = Slowdown.Check("master", 0, ValueOf(In, Server::RemoteAddress), [&]
			{
				bool bReplace = false;
				return Core::Crypto::CheckPassword(Given, Kept, bReplace) ? EOutcome::Right : EOutcome::Wrong;
			});
			if (!Came) // untested: too many guesses waiting at once; FLoginSlowdown's own tests fill its queue
			{
				Server::RefuseRequest(429, "others are trying at this moment: try again in a moment");
			}
			if (*Came != EOutcome::Right)
			{
				throw Server::FProblem{403, "That is not the master password.", "WrongMasterPassword"};
			}
		}

		// ---- the work ----

		// Starts a piece of work, when there is none: `Carry` carries it out. Gives the answer to who asked for it.
		Server::FReply Start(const std::string& What, const std::string& Name, std::function<void(const FDatabaseWork&)> Carry)
		{
			const std::lock_guard Lock(Mutex);
			if (Task && Task->bGoing) // untested: no test holds a piece of work going without leaning on how quick the computer is
			{
				Server::RefuseRequest(409, "one thing at a time: " + Task->Name + " is being worked on");
			}
			Task = FTask{What, Name, "", 0, 0, true, ""};
			Worker = std::jthread([this, Work = std::move(Carry)]
			{
				std::string Problem;
				try
				{
					Work(FDatabaseWork(Setup, *Servers, [this](uint64_t Done, uint64_t Of)
					{ NoteProgress(Done, Of); }));
				}
				catch (const std::exception& Wrong)
				{
					Problem = *Wrong.what() ? Wrong.what() : "it did not go well, and nobody said why";
				}
				const std::lock_guard Held(Mutex);
				Task->bGoing = false;
				Task->Problem = Problem;
			});
			return Server::Reply(FJson{{"work", TaskJson()}}, 202);
		}
		void NoteProgress(uint64_t Done, uint64_t Of)
		{
			if (bStopping) // untested: a server stopped in the middle of a piece of work, which only ends sooner for it
			{
				throw FError("the server was stopped");
			}
			const std::lock_guard Lock(Mutex);
			if (Task) // untested (always so): progress is told only while a piece of work is under way
			{
				Task->Done = Done;
				Task->Of = Of;
			}
		}
		// The caller holds the mutex.
		FJson TaskJson() const
		{
			if (!Task)
			{
				return nullptr;
			}
			FJson Out{{"what", Task->What}, {"name", Task->Name}, {"going", Task->bGoing}, {"done", Task->Done}, {"of", Task->Of}, {"problem", Task->Problem}};
			if (const auto Found = Backups.find(Task->Backup); Found != Backups.end())
			{
				Out["backup"] = FJson{{"link", std::string(Server::DatabasesPath) + "/backup/" + Found->first}, {"name", Found->second.Name}, {"size", Found->second.Size}};
			}
			return Out;
		}

		// Lets go of what nobody came back for.
		void ForgetOld()
		{
			const std::lock_guard Lock(Mutex);
			const FClock::time_point At = Now();
			std::erase_if(Passes, [&](const auto& One)
			{ return One.second < At; }); // untested (always so): only frees memory, as HasPass refuses an ended pass anyway
			const auto Gone = [&](const auto& One)
			{
				std::error_code Problem;
				return One.second.Until < At && (FileSystem::remove(One.second.Path, Problem) || !Problem); // one still being read stays for now
			};
			std::erase_if(Backups, Gone);
			std::erase_if(Uploads, Gone);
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
		std::vector<Core::FKeptDatabase> Kept() const
		{
			return Core::ListDatabases(Server::ConnectionOf(Setup.Options, "postgres"));
		}
		// One whose removal was cut off (PostgreSQL stopped in the middle of it), of a name this manager serves.
		// review: the manager removes a database that no server of it has: only one of its own PostgreSQL user's (ListDatabases),
		// that PostgreSQL marked as no longer valid, of a name it would serve
		bool IsHalfRemoved(const Core::FKeptDatabase& One) const
		{
			return One.bHalfRemoved && WhyNoName(One.Name).empty() && CanBeOpened(Setup.Options.DatabaseFilter, One.Name);
		}
		bool IsHalfRemoved(const std::string& Name) const
		{
			return std::ranges::any_of(Kept(), [&](const Core::FKeptDatabase& One)
			{ return One.Name == Name && IsHalfRemoved(One); });
		}
		std::string NewName(const FJson& In) const
		{
			const std::string Name = TextUnder(In, "name");
			if (const std::string Why = WhyNotNew(Setup.Options, Name); !Why.empty())
			{
				Server::RefuseRequest(422, Why);
			}
			return Name;
		}
		FileSystem::path PassingFile() const
		{
			Core::MakePrivateFolder(PassingFolder(Setup.Options)); // whole backups wait here
			return PassingFolder(Setup.Options) / Core::Crypto::Hex(Core::Crypto::RandomBytes(16));
		}

		// ---- the answers ----

		Server::FReply Enter(const FJson& In, const Server::FHeaders& Who)
		{
			CheckMaster(TextUnder(In, "password"), Who);
			const std::string Pass = Core::Crypto::NewToken();
			const std::lock_guard Lock(Mutex);
			Passes[Core::Crypto::Sha256Hex(Pass)] = Now() + PassLasts;
			return Server::Reply(FJson{{"pass", Pass}});
		}
		Server::FReply List(const Server::FHeaders& Who)
		{
			const std::vector<std::string> Names = Servers->Names();
			FJson All = FJson::array();
			for (const Core::FKeptDatabase& One : Kept())
			{
				if (std::ranges::find(Names, One.Name) != Names.end())
				{
					All.push_back(FJson{{"name", One.Name}, {"size", One.Size}, {"state", Servers->StateOf(One.Name)}, {"address", AddressOf(Setup.Options.DatabaseFilter, One.Name, ValueOf(Who, Server::HostName))}});
				}
				else if (IsHalfRemoved(One))
				{
					All.push_back(FJson{{"name", One.Name}, {"size", 0}, {"state", "half-removed"}, {"address", ""}});
				}
			}
			const std::lock_guard Lock(Mutex);
			return Server::Reply(FJson{{"databases", std::move(All)}, {"work", TaskJson()}});
		}
		Server::FReply Backup(const FJson& In)
		{
			const std::string Source = NameThatIsThere(In, "database");
			const bool bFiles = ChoiceUnder(In, "files");
			return Start("backup", Source, [this, Source, bFiles](const FDatabaseWork& Work)
			{
				FKept Kept{PassingFile(), Source + "_" + FDateValue::Today().ToString() + ".zip", 0, FClock::time_point::max()};
				try
				{
					Work.Backup(Source, bFiles, Kept.Path);
				}
				catch (const std::exception&)
				{ // untested: a backup that fails half way (a full disk, PostgreSQL gone)
					std::error_code Ignored;
					FileSystem::remove(Kept.Path, Ignored);
					throw;
				}
				Kept.Size = FileSystem::file_size(Kept.Path);
				Kept.Until = Now() + BackupLasts;
				const std::string Word = Core::Crypto::NewToken();
				const std::lock_guard Lock(Mutex);
				Backups[Word] = std::move(Kept);
				Task->Backup = Word;
			});
		}
		Server::FReply Restore(const FJson& In)
		{
			const std::string Name = NewName(In), Id = TextUnder(In, "upload");
			const bool bCopy = ChoiceUnder(In, "copy"), bSilent = ChoiceUnder(In, "silent");
			FileSystem::path Path;
			{
				const std::lock_guard Lock(Mutex);
				const auto Found = Uploads.find(Id);
				if (Found == Uploads.end() || Found->second.Received != Found->second.Size)
				{
					Server::RefuseRequest(422, "the backup has not arrived whole: send it again");
				}
				Path = Found->second.Path;
				Found->second.Until = FClock::time_point::max(); // it is needed until the work is done; untested: a restore that lasts hours
			}
			return Start("restore", Name, [this, Name, Id, Path, bCopy, bSilent](const FDatabaseWork& Work)
			{
				const auto Forget = [&]
				{
					const std::lock_guard Lock(Mutex);
					Uploads[Id].Until = Now() + UploadLasts; // it can be tried again, under another name perhaps
				};
				try
				{
					Work.Restore(Path, Name, bCopy, bSilent);
				}
				catch (const std::exception&)
				{
					Forget();
					throw;
				}
				Forget();
			});
		}
		Server::FReply ChangeMaster(const FJson& In)
		{
			std::string Sealed;
			try
			{
				Sealed = KeepMasterPassword(Setup.Options.File, TextUnder(In, "password"));
			}
			catch (const FileSystem::filesystem_error&)
			{                                                                                                                   // untested: a settings file the server may not write
				Server::RefuseRequest(422, "the settings file cannot be written by this server: use `strata master-password`"); // untested: as above
			}
			const std::lock_guard Lock(Mutex);
			Master = Sealed;
			Passes.clear(); // whoever came in with the old one gives the new one
			return Server::Reply(FJson{{"changed", true}});
		}

		// What changes something: the master password comes with it each time.
		Server::FReply Change(const std::string& What, const FJson& In, const Server::FHeaders& Who)
		{
			CheckMaster(TextUnder(In, "master"), Who);
			if (What == "create")
			{
				const std::string Name = NewName(In), Login = TextUnder(In, "login"), Password = TextUnder(In, "password");
				if (Core::Trimmed(Login).empty() || Password.empty())
				{ // else the first administrator would keep the login admin and the password admin
					Server::RefuseRequest(422, "the first administrator needs a login and a password");
				}
				return Start(What, Name, [Name, Login, Password](const FDatabaseWork& Work)
				{ Work.Create(Name, Login, Password); });
			}
			if (What == "duplicate")
			{
				const std::string Source = NameThatIsThere(In, "database"), Name = NewName(In);
				return Start(What, Source, [Source, Name, bSilent = ChoiceUnder(In, "silent")](const FDatabaseWork& Work)
				{ Work.Copy(Source, Name, bSilent); });
			}
			if (What == "remove")
			{
				const std::string Name = NameThatIsThere(In, "database", true);
				if (TextUnder(In, "name") != Name)
				{
					Server::RefuseRequest(422, "type the name of the database again, letter for letter: nothing was removed");
				}
				return Start(What, Name, [Name](const FDatabaseWork& Work)
				{ Work.Remove(Name); });
			}
			return What == "backup" ? Backup(In) : What == "restore" ? Restore(In)
			                                                         : ChangeMaster(In);
		}

		// A backup that comes in pieces: begun with its size, then each piece from where the last one ended.
		Server::FReply BeginUpload(const FJson& In)
		{
			const std::optional<int64_t> Size = Server::NumberUnder(In, "size", INT64_MAX, "\"size\" has to be how many bytes the backup has");
			const FileSystem::path Path = PassingFile();
			if (!Size || static_cast<uint64_t>(*Size) > FileSystem::space(Path.parent_path()).available) // untested (always so, ">" as ">="): a disk with exactly that room
			{
				Server::RefuseRequest(422, "there is no room on the server for a backup of this size");
			}
			const std::string Id = Core::Crypto::NewToken();
			const std::lock_guard Lock(Mutex);
			Uploads[Id] = FUpload{Path, static_cast<uint64_t>(*Size), 0, Now() + UploadLasts};
			return Server::Reply(FJson{{"id", Id}, {"piece", uint64_t(8) * 1024 * 1024}});
		}
		Server::FReply TakePiece(const std::string& Where, const std::string& Bytes)
		{
			const size_t Slash = Where.find('/');
			const std::lock_guard Lock(Mutex);
			const auto Found = Uploads.find(Where.substr(0, Slash));
			if (Found == Uploads.end() || Slash == std::string::npos)
			{
				Server::RefuseRequest(404, "this backup is not being sent any more: begin again");
			}
			FUpload& Upload = Found->second;
			if (Where.substr(Slash + 1) != std::to_string(Upload.Received) || Bytes.size() > Upload.Size - Upload.Received)
			{
				Server::RefuseRequest(409, "the next piece begins at byte " + std::to_string(Upload.Received));
			}
			std::ofstream Out(Upload.Path, std::ios::binary | std::ios::app);
			Out << Bytes;
			Out.close(); // untested (always so): it closes going out of scope; here, to ask whether all was written
			if (!Out)    // untested: a full disk
			{
				Server::RefuseRequest(507, "there is no room left on the server"); // untested: a full disk
			}
			Upload.Received += Bytes.size();
			Upload.Until = Now() + UploadLasts;
			return Server::Reply(FJson{{"received", Upload.Received}});
		}
		Server::FReply SendBackup(const std::string& Word)
		{
			const std::lock_guard Lock(Mutex);
			const auto Found = Backups.find(Word);
			if (Found == Backups.end())
			{
				Server::RefuseRequest(404, "this backup is not kept any more: make it again");
			}
			const FKept& Kept = Found->second;
			Server::FReply Out;
			Out.Headers = {{"Content-Type", "application/zip"}, {"Content-Disposition", "attachment; filename=\"" + Kept.Name + "\""}, {"Cache-Control", "no-store"}}; // a database's name has no letter that means anything there
			Out.Size = Kept.Size;
			const std::shared_ptr<std::FILE> File = Core::OpenFile(Kept.Path, "rb");
			Out.Read = [File](uint64_t At, size_t Most)
			{
				std::string Piece(Most, '\0');
				Piece.resize(File && Core::GoTo(File.get(), At) ? std::fread(Piece.data(), 1, Most, File.get()) : 0);
				return Piece;
			};
			return Out;
		}
	};

	FDatabaseManager::FDatabaseManager(FWorkSetup Setup, std::shared_ptr<FDatabaseServers> Servers)
		: Impl(std::make_unique<FImpl>())
	{
		Impl->Master = Setup.Options.MasterPassword;
		Impl->Setup = std::move(Setup);
		Impl->Servers = std::move(Servers);
	}

	FDatabaseManager::~FDatabaseManager()
	{
		Impl->bStopping = true; // untested: work under way ends sooner
		Impl->Worker = {};
		std::error_code Ignored;
		for (const auto& [Word, Kept] : Impl->Backups)
		{
			FileSystem::remove(Kept.Path, Ignored);
		}
		for (const auto& [Id, Upload] : Impl->Uploads)
		{
			FileSystem::remove(Upload.Path, Ignored);
		}
	}

	// review: from this computer means over its own address, under its own name, and not passed on by another server in front of
	// this one, whose every request comes from this computer.
	bool FDatabaseManager::IsFor(const Server::FHeaders& In) const
	{
		// The same rule as the password a new database begins with: one place says what "here" is (375).
		// A request that says nothing of where it came from came from no connection, and is not for the manager.
		const Server::Session::FSentHeaders Sent(In);
		return Impl->Setup.Options.bDatabaseManager && !Sent.Of("remote-address").empty() && (Impl->Setup.Options.bManagerEverywhere || Sent.IsFromHere());
	}

	void FDatabaseManager::MoveClockForTests(std::chrono::minutes By)
	{
		Impl->MinutesAhead += By.count();
	}

	bool FDatabaseManager::IsKnown(const Server::FHeaders& In)
	{
		return Impl->HasPass(In);
	}

	Server::FReply FDatabaseManager::Answer(const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In)
	{
		return Server::AnswerOrProblem("the database manager", [&]
		{
			Impl->ForgetOld();
			const std::string What = Path.size() > std::string_view(Server::DatabasesPath).size() ? Path.substr(std::string_view(Server::DatabasesPath).size() + 1) : "";
			const bool bPost = Method == "POST";
			if (!bPost && What.starts_with("backup/"))
			{ // followed by the browser itself, which sends no pass: the word in it is as good as one
				return Impl->SendBackup(What.substr(7));
			}
			if (bPost && What == "enter")
			{
				return Impl->Enter(Server::ParseBody(Body), In);
			}
			Impl->RefuseWithoutPass(In);
			if (!bPost && What.empty())
			{
				return Impl->List(In);
			}
			if (bPost && What == "upload")
			{
				return Impl->BeginUpload(Server::ParseBody(Body));
			}
			if (bPost && What.starts_with("upload/"))
			{
				return Impl->TakePiece(What.substr(7), Body);
			}
			for (const char* const One : {"create", "duplicate", "backup", "restore", "remove", "password"})
			{
				if (bPost && What == One)
				{
					return Impl->Change(What, Server::ParseBody(Body), In);
				}
			}
			return Server::Problem(404, "the database manager has nothing here");
		});
	}

} // namespace Strata::Databases
