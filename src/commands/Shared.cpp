// What the commands of the `strata` program share: how it is used, mounting the apps, and saying what is wrong with them.
#include "commands/Commands.h"
#include "Strata/Host.h"
#include "server/ServerSettings.h"
#include "wire/OutgoingRule.h"

#include "basics/ChildProcess.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "basics/WithoutThrowing.h"
#include "records/Files.h"
#include "server/Certificate.h"
#include "server/PublicDemo.h"
#include "storage/PostgresDatabases.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Commands
{

	int Usage()
	{
		std::cout << "strata - runtime-composed models in C++\n\n"
					 "  strata --version                       which version this is, and the interfaces of the apps it takes\n"
					 "  strata new <name> [folder]             create a new app (default folder: apps/<name>)\n"
					 "  strata list [<apps-folder>] [options of serve]\n"
					 "                                         mount every app library in a folder and list them. This, apps check,\n"
					 "                                         describe and gather load what the server of -c <file> may load, or what\n"
					 "                                         --apps-allowed <list> names, or, with --apps-trust-folder, whatever is there\n"
					 "  strata apps check [<apps-folder>] [options] [options of serve]\n"
					 "                                         list what is wrong between the apps, their libraries and the\n"
					 "                                         database, and choose per app what to do about it:\n"
					 "      --db <storage>                     the database to check (or the one -c names); without one, every\n"
					 "                                         mounted app is checked as if all were installed\n"
					 "      --rebuild <app>[,<app>...]         build these apps again first (cmake --build)\n"
					 "      --build-dir <folder>               the build folder for that (default: the one above the apps folder)\n"
					 "      --run-anyway <app>[,<app>...]      accept their present mismatch; a different one warns again\n"
					 "      --off <app>[,<app>...]             switch them off, and the apps that need them; records stay\n"
					 "      --on <app>[,<app>...]              switch them back on, and the apps they need\n"
					 "  strata apps allow [<apps-folder>] [options] [options of serve]\n"
					 "                                         write the list of the libraries the server may load (apps_allowed), each\n"
					 "                                         with its SHA-256: those in its apps folders now, once you say yes. Or:\n"
					 "      --library <file>[,<file>...]       these files alone; the rest of the list stays\n"
					 "      --from <list>                      those this list has with their bytes (a release's strata.sha256)\n"
					 "  strata describe <apps-folder> <app>... [options of serve]\n"
					 "                                         install apps on a scratch database and show the result\n"
					 "  strata gather <app-source-folder> <apps-folder> [<code-folder>...] [options of serve]\n"
					 "                                         collect the texts to translate into i18n/<app>.pot, and bring\n"
					 "                                         every i18n/<language>.po in line with it; the code folders are\n"
					 "                                         read too (base's texts are also in the host's code, src)\n"
					 "  strata passwd [<apps-folder>] <login> [options of serve] [--two-factor-off]\n"
					 "                                         give a user a new password, read from the next line typed:\n"
					 "                                         for an administrator who forgot theirs\n"
					 "  strata views [<apps-folder>] [options of serve] [--take-back <number>[,<number>...]|all]\n"
					 "                                         the screens whose XML was changed in the browser (debug mode); with\n"
					 "                                         --take-back these are as the apps ship them again\n"
					 "  strata master-password [-c <file>]     the password of the database manager, asked for and kept in the settings file\n"
					 "  strata config [file]                   write a settings file to begin with (strata.conf), every setting explained\n"
					 "  strata serve [<apps-folder>] [options] answer JSON requests from this computer (http://127.0.0.1:8700/api)\n"
				  << Server::ExplainOptions();
		return 2;
	}

	bool WriteFile(const FileSystem::path& Path, const std::string& Text)
	{
		std::ofstream Out(Path, std::ios::binary);
		Out << Text;
		Out.close(); // untested: what was not yet on the disk is lost only when that is full
		return static_cast<bool>(Out);
	}

	void AddNames(std::vector<std::string>& Out, const std::string& Names)
	{
		for (size_t At = 0; At <= Names.size();)
		{
			size_t End = Names.find(',', At);
			if (End == std::string::npos)
			{
				End = Names.size();
			}
			if (End > At)
			{
				Out.push_back(Names.substr(At, End - At));
			}
			At = End + 1;
		}
	}

	namespace
	{

		// The folder this program is in.
		std::string ProgramFolder()
		{
			return Core::Utf8Of(Core::OwnProgram().parent_path());
		}

		// The settings as the words, the environment and the settings file say them.
		Server::FServerSettings SettingsFrom(const FArguments& Args, std::vector<std::string>& Left, std::vector<std::string>& Warnings)
		{
			return Server::ReadServerSettings(Args, ProgramFolder(), [](const char* Name)
			{ return Core::EnvironmentValue(Name); }, Left, Warnings);
		}

	} // namespace

	std::string AllowedListOf(const Server::FServerSettings& Settings)
	{
		if (!Settings.AllowedApps.empty())
		{
			return Settings.AllowedApps;
		}
		const std::string Folder = Settings.File.empty() ? ProgramFolder() : Core::Utf8Of(FileSystem::absolute(Core::PathFrom(Settings.File)).parent_path());
		return Core::Utf8Of(Core::PathFrom(Folder) / "apps.allowed");
	}

	std::string CommandFor(const std::string& Command, const Server::FServerSettings& Settings)
	{
		std::string Out = "strata " + Command;
		if (Settings.AppsFolders.size() == 1)
		{
			Out += " \"" + Settings.AppsFolders.front() + "\"";
		}
		for (const auto& [Option, Path] : {std::pair<const char*, std::string>{"-c", Settings.File}, {"--apps-allowed", Settings.AllowedApps}})
		{
			if (!Path.empty())
			{ // whole: it may be typed in another folder
				Out += std::string(" ") + Option + " \"" + Core::Utf8Of(FileSystem::absolute(Core::PathFrom(Path))) + "\"";
			}
		}
		return Out;
	}

	bool MountAll(const Server::FServerSettings& Settings)
	{
		Host::LoadOnlyListed(Settings.bTrustAppsFolder ? "" : AllowedListOf(Settings));
		std::vector<std::string> Errors;
		for (const std::string& Folder : Settings.AppsFolders)
		{
			Host::MountDir(Folder, Errors);
		}
		if (Settings.bReadAppsOnce)
		{
			Host::ReadAppsNoMore();
		}
		for (const std::string& Problem : Errors)
		{
			std::cerr << "not mounted: " << Problem << "\n";
		}
		if (std::ranges::any_of(Host::Refused(), &Host::FRefused::bUnlisted))
		{
			std::cerr << "What may be loaded stands in " << AllowedListOf(Settings) << ". This shows what is in the apps folders, and writes it there once you say yes:\n  "
					  << CommandFor("apps allow", Settings) << "\n";
		}
		return Errors.empty();
	}

	bool MountTyped(const FArguments& Args, const Server::FServerSettings& Settings, bool& bAll)
	{
		// Whoever types it has said it; in a settings file others may have.
		// review: looked for among all words typed, wherever it stands, and it leaves out the whole look at who could change the code
		if (std::ranges::count(Args, "--apps-trust-folder") == 0 && !MayLoadApps(Settings))
		{
			return false;
		}
		bAll = MountAll(Settings);
		return true;
	}

	Server::FServerSettings ReadSettings(const FArguments& Args, std::vector<std::string>& Left)
	{
		std::vector<std::string> Warnings;
		Server::FServerSettings Settings = SettingsFrom(Args, Left, Warnings);
		for (const std::string& Warning : Warnings)
		{
			std::cerr << "warning: " << Warning << "\n";
		}
		if (!Settings.File.empty())
		{
			std::cout << "settings from " << Settings.File << "\n";
		}
		return Settings;
	}

	bool HasKeyFolder(const Server::FServerSettings& Settings)
	{
		if (Settings.Secrets.empty() && Core::OwnCertificateFolder().empty())
		{ // untested: only a server with a database and no home folder comes here, and the tests start none such
			std::cerr << "there is no folder for the key of the secrets, as there is no home folder: name one with --secrets <folder> or secrets_dir in strata.conf\n";
			return false;
		}
		return true;
	}

	FOwnFolders::FOwnFolders(Server::FServerSettings& Settings)
	{
		Settings.Files = Settings.Files.empty() ? "strata-files" : Settings.Files;
		Core::SetFileStore(Core::OpenFolderStore(Settings.Files));
		Core::SetSecretsFolder(Settings.Secrets.empty() ? Core::OwnCertificateFolder() : Settings.Secrets);
		Network::SetRuleOfTheSettings(Server::OutgoingRuleOf(Settings));
	}

	FOwnFolders::~FOwnFolders()
	{
		Core::WithoutThrowing("letting go of the folder of files", []
		{ Core::SetFileStore(nullptr); });
	}

	int OnDatabase(Server::FServerSettings& Settings, const std::function<bool()>& Work)
	{
		if (Settings.Storage.empty())
		{
			std::cerr << "say which database: db_name in the settings file, --db <storage>, or STRATA_DATABASE\n";
			return 2;
		}
		std::string ErrorText;
		if (!MayLoadApps(Settings))
		{
			return 1;
		}
		MountAll(Settings);
		if (!HasKeyFolder(Settings))
		{
			return 1; // untested: as in HasKeyFolder
		}
		const FOwnFolders Folders(Settings); // untested: no command in a test needs the key or a file; what an upgrade does without the key is ("email out: an upgrade seals")
		if (!Host::Open(Settings.Storage, ErrorText))
		{
			std::cerr << "could not open the database: " << ErrorText << "\n";
			return 1;
		}
		const bool bDone = Work();
		return Host::Close(ErrorText) && bDone ? 0 : 1;
	}

	void TakeAppsFolder(std::vector<std::string>& Left, Server::FServerSettings& Settings)
	{
		if (!Left.empty() && !Left.front().starts_with('-'))
		{
			Settings.AppsFolders = {Left.front()};
			Left.erase(Left.begin());
		}
	}

	void PrintFramedWarning(const std::string& Title, const std::vector<std::string>& Lines)
	{
		const std::string Bar(100, '!');
		std::cerr << "\n"
				  << Bar << "\n!!  " << Title << "\n"
				  << Bar << "\n";
		for (const std::string& Line : Lines)
		{
			std::cerr << "!!  - " << Line << "\n";
		}
		std::cerr << Bar << "\n\n";
	}

	void WarnOfUnsafeSettings(const Server::FServerSettings& Settings)
	{
		if (Settings.bUncheckedDatabase)
		{
			PrintFramedWarning("THE CONNECTION TO POSTGRESQL IS NOT SAFE",
			                   {"PostgreSQL is on another computer, and " + Settings.File + " says db_sslmode = " + Settings.DatabaseEncryption + ".",
			                    "Somebody on the network between the two can pretend to be PostgreSQL, and read and change every record and password.",
			                    "Give PostgreSQL a certificate, name who signed it with db_sslrootcert, and take db_sslmode out: it is verify-full then."});
		}
		if (Settings.MemoryMb == 0)
		{
			PrintFramedWarning("MEMORY IS NOT LIMITED",
			                   {"limit_memory_mb is 0: one request for very many records can take " + std::string((Settings.AllMemoryMb != 0) ? "all that limit_memory_all_mb leaves to everybody, and the others wait." : "all of the computer's memory, and end this server for everybody."),
			                    "Take the line out, and a limit made for this computer counts; or say how many MB one request may hold."});
		}
		else if (Settings.AllMemoryMb == 0)
		{
			PrintFramedWarning("MEMORY IS NOT LIMITED",
			                   {"limit_memory_all_mb is 0: many requests at once can take all of the computer's memory, and end this server for everybody.",
			                    "Take the line out, and half of the computer's memory counts; or say how many MB they may hold together."});
		}
	}

	bool MayServeAs(const Server::FServerSettings& Settings, const std::string& Connection)
	{
		// access: none, PostgreSQL is asked what its user may do
		// review: a PostgreSQL user that reaches its computer is only warned about on a normal start: whether that should be refused
		if (!Core::ReachesServerComputer(Connection))
		{
			return true;
		}
		if (Settings.bPublicDemo)
		{
			return MayBePublicDemo({Server::PowerfulUser});
		}
		PrintFramedWarning("STRATA'S POSTGRESQL USER MAY DO TOO MUCH",
		                   {Server::PowerfulUser, "Nothing in Strata needs more than CREATEDB. With more, one fault in Strata or in an app would be enough to take over PostgreSQL's computer."});
		return true;
	}

	bool MayBePublicDemo(const std::vector<std::string>& LeftOpen)
	{
		if (!LeftOpen.empty())
		{
			PrintFramedWarning("NOT SAFE AS A PUBLIC DEMO: THE SERVER DOES NOT START", LeftOpen);
		}
		return LeftOpen.empty();
	}

	namespace
	{

		// The problems of one kind, as lines.
		std::vector<std::string> Lines(const std::vector<Host::FAppProblem>& Problems, Host::FAppProblem::EKind Kind)
		{
			std::vector<std::string> Out;
			for (const Host::FAppProblem& Found : Problems)
			{
				if (Found.Kind == Kind)
				{
					Out.push_back(Found.Text);
				}
			}
			return Out;
		}

	} // namespace

	bool SayProblems(const std::vector<Host::FAppProblem>& Problems, const Server::FServerSettings& Settings)
	{
		const std::vector<std::string> Errors = Lines(Problems, Host::FAppProblem::Error);
		const std::vector<std::string> Warnings = Lines(Problems, Host::FAppProblem::Warning);
		if (!Errors.empty())
		{
			PrintFramedWarning("ERROR: " + std::to_string(Errors.size()) + " problem(s) with the apps: a database that has them installed is not opened", Errors);
		}
		if (!Warnings.empty())
		{
			PrintFramedWarning("WARNING: " + std::to_string(Warnings.size()) + " problem(s) with the apps: they run for now, and may misbehave", Warnings);
		}
		for (const std::string& Note : Lines(Problems, Host::FAppProblem::Note))
		{
			std::cout << "note: " << Note << "\n";
		}
		if (!Errors.empty() || !Warnings.empty())
		{
			std::string Database = Settings.Storage.empty() ? "" : " --db <storage>"; // the storage text may hold a password
			if (!Settings.DatabaseName.empty())
			{
				Database = " -d \"" + Settings.DatabaseName + "\"";
			}
			std::cerr << "This lists them, and with --rebuild, --run-anyway or --off <app> does something about one:\n  " << CommandFor("apps check", Settings) << Database << "\n\n";
		}
		return Errors.empty();
	}

} // namespace Strata::Commands
