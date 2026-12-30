// The commands of the `strata` program, a file for each, and what they share. Each takes the words after its name and gives what
// the program ends with.
#pragma once

#include "Strata/Host.h"
#include "Strata/Server.h"
#include "crashes/CrashReport.h"
#include "server/ServerSettings.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Strata::Commands
{

	namespace FileSystem = std::filesystem;
	using FArguments = std::vector<std::string>;

	// strata new: the files of a new app.
	int NewApp(const FArguments& Args);
	// strata gather: the texts of an app, for translators.
	int GatherTexts(const FArguments& Args);
	// strata apps check: how the apps fit together, and the admin's choice per app.
	int CheckApps(const FArguments& Args);
	// strata apps allow: writes the list of the libraries a server may load, with their SHA-256: those its apps folders hold now,
	// after a yes, or those named.
	int AllowApps(const FArguments& Args);
	// strata passwd: a new password for a user, set from the console by whoever runs the server.
	int ChangePassword(const FArguments& Args);
	// strata views: the screens whose XML was changed in the browser, and takes their changes back.
	int TakeBackViews(const FArguments& Args);
	// strata master-password: the password of the database manager, written into the settings file.
	int SetMasterPassword(const FArguments& Args);
	int Serve(const FArguments& Args);
	// What the database manager starts for a new database before anybody can reach it: opens it once, and writes into it what a line
	// of JSON on its input says (a first administrator, or that it is a silent copy). Ends with 0 when it is ready.
	int PrepareDatabase(const FArguments& Args);
	// The same for many databases (dbfilter): a front door, and behind it a server for each.
	int ServeMany(const FArguments& Args, Server::FServerSettings& Options);

	// ---- what they share ----

	// Says what the program can do; gives what it ends with when a command is written wrong.
	int Usage();
	// "a,b,,c" as a, b, c.
	void AddNames(std::vector<std::string>& Out, const std::string& Names);
	// Mounts the app libraries of every apps folder the settings name: those on the list of allowed ones, unless the settings
	// trust the folders. Says which could not be, and once what to do about the list. True when all were.
	bool MountAll(const Server::FServerSettings& Settings);
	// The same for a command that looks at apps, and serves nobody. False when nothing was loaded, for somebody else could change
	// it (MayLoadApps); not asked when --apps-trust-folder is typed. `bAll`: whether every library was mounted.
	bool MountTyped(const FArguments& Args, const Server::FServerSettings& Settings, bool& bAll);
	// A command of this program as it is typed for these settings, whole: with the apps folder, the settings file and the list.
	std::string CommandFor(const std::string& Command, const Server::FServerSettings& Settings);
	// Where the list of the libraries a server may load is: as the settings say, or apps.allowed beside the settings file.
	std::string AllowedListOf(const Server::FServerSettings& Settings);
	// Whether a server may start with these settings: not when its own account, or another ordinary one, could change what it runs,
	// nor with an administrator's rights, unless allow_unsafe_start. Says loud what is wrong, either way.
	bool MayStart(const Server::FServerSettings& Settings);
	// The same for a command that whoever runs the computer types, as root too: what counts is whether ANOTHER account, the
	// server's own above all, could change what the command is about to load or write.
	bool MayLoadApps(const Server::FServerSettings& Settings);
	// Whether the key of the secrets has a folder to be kept in; says so when it has none. Without one it would go with the
	// process, and with it every password kept in the database (282).
	bool HasKeyFolder(const Server::FServerSettings& Settings);
	// Where files and the key of the secrets are kept, and where the mail settings may connect, for as long as a command has
	// a database open. Every command that opens one makes this first: opening may upgrade the apps, and a step of an upgrade
	// that seals passwords anew needs the key they were sealed with.
	class FOwnFolders
	{
	public:
		explicit FOwnFolders(Server::FServerSettings& Settings);
		~FOwnFolders();
		FOwnFolders(const FOwnFolders&) = delete;
		FOwnFolders& operator=(const FOwnFolders&) = delete;
		FOwnFolders(FOwnFolders&&) = delete;
		FOwnFolders& operator=(FOwnFolders&&) = delete;
	};
	// The same before an app is built again: whether another account could change what that starts: the build folder, the cmake
	// the folder names (empty when it names none), and the compiler and the other files its cache names.
	bool MayRebuild(const Server::FServerSettings& Settings, const FileSystem::path& BuildDir, const FileSystem::path& CMake);
	// The settings of a command that works on a database: from its words, the environment and the settings file. `Left` keeps
	// the words that are no setting.
	Server::FServerSettings ReadSettings(const FArguments& Args, std::vector<std::string>& Left);
	// Mounts the apps, opens the database the settings name, does `Work` in it and closes it. Gives what the command ends with: 0
	// when the work gave true and all of it went well.
	int OnDatabase(Server::FServerSettings& Settings, const std::function<bool()>& Work);
	// The apps folder typed before anything else counts before the one in the settings.
	void TakeAppsFolder(std::vector<std::string>& Left, Server::FServerSettings& Settings);
	// Gives the server the certificate its connections are encrypted with: the one given on the Settings screen (of the one
	// database served), the one named when it started, or Strata's own.
	bool EncryptServer(Server::FServer& Server, Server::FServerSettings& Options, std::string& ErrorText);
	// From now on a crash of this server is written into the crashes folder of its files, or into its log where it has none. Gives the
	// crashes of earlier starts, which the log says too. Called before anything that runs beside others is started.
	std::vector<Crashes::FCrashReport> CatchCrashes(const Server::FServerSettings& Options);
	// Answers until it is stopped: by Ctrl+C, or by whoever started it.
	void WaitForStop(Server::FServer& Server);
	// Said so nobody can miss it: framed in lines of '!', on the error stream.
	void PrintFramedWarning(const std::string& Title, const std::vector<std::string>& Lines);
	// Errors and warnings about the apps, loud; notes, plain. True when there was no error.
	bool SayProblems(const std::vector<Host::FAppProblem>& Problems, const Server::FServerSettings& Settings);
	// At every start: what the settings leave open that they should not, and why it matters.
	void WarnOfUnsafeSettings(const Server::FServerSettings& Settings);
	// Whether the server may go on with the PostgreSQL user of `Connection`: with one that rules PostgreSQL's computer every
	// start says so loudly, and a public demo ends.
	bool MayServeAs(const Server::FServerSettings& Settings, const std::string& Connection);
	// False, and loudly why, when a public demo may not start like this; `LeftOpen`: Server::LeftOpenBySettings or its like.
	bool MayBePublicDemo(const std::vector<std::string>& LeftOpen);
	bool WriteFile(const FileSystem::path& Path, const std::string& Text);

} // namespace Strata::Commands
