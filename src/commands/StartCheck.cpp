// What a server, or a command that loads the apps' libraries, asks before it does: who could change the code it runs (465).
#include "Strata/Sdk.h"
#include "commands/Commands.h"
#include "server/ServerSettings.h"

#include "basics/ChildProcess.h"
#include "basics/OwnAccount.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "mounting/LibraryFile.h"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <system_error>
#include <vector>

namespace Strata::Commands
{

	namespace
	{
		// A file or folder that decides what is run, and what it is for people.
		struct FDecides
		{
			std::string What, Path;
			bool bWithin = false; // all that is in the folder counts
		};

		// The programs in a folder that are started, and every library beside them; the folder too, where others could be put.
		void AddProgramFolder(std::vector<FDecides>& Out, const std::string& Whose, const FileSystem::path& Folder, const std::vector<std::string>& Programs)
		{
			Out.push_back({.What = "the folder of " + Whose, .Path = Core::Utf8Of(Folder)});
			for (const std::string& Program : Programs)
			{
				Out.push_back({.What = Whose, .Path = Core::Utf8Of(Folder / Core::PathFrom(Program))});
			}
			std::error_code Ignored; // a folder that cannot be read is said for itself
			for (const auto& Entry : FileSystem::directory_iterator(Folder, Ignored))
			{
				const std::string Name = Core::Utf8Of(Entry.path().filename());
				if (Core::Lower(Name).ends_with(".dll") || Strata::HasPart(Name, ".so")) // Windows takes X.DLL for x.dll; "libpq.so.5" too
				{
					Out.push_back({.What = "a library of " + Whose, .Path = Core::Utf8Of(Entry.path())});
				}
			}
		}

		// review: the places the code of a server or a command comes from, and what says which they are; is one missing? The folder of
		// files people add is meant to be the server's own, and nothing in it is run.
		std::vector<FDecides> WhatDecides(const Server::FServerSettings& Settings)
		{
			std::vector<FDecides> Out;
			AddProgramFolder(Out, "this program", Core::OwnProgram().parent_path(), {Core::Utf8Of(Core::OwnProgram().filename())});
			for (const std::string& Folder : Settings.AppsFolders)
			{
				Out.push_back({.What = "an apps folder", .Path = Folder});
				std::error_code Ignored; // a folder that cannot be read is said when it is mounted
				for (const std::string& Library : Core::LibraryFilesIn(Folder, Ignored))
				{
					Out.push_back({.What = "the library of an app", .Path = Library});
				}
			}
			Out.push_back({.What = "the list of allowed libraries", .Path = AllowedListOf(Settings)});
			Out.push_back({.What = "the web client, which runs in every browser", .Path = Settings.Client, .bWithin = true});
			Out.push_back({.What = "the settings file", .Path = Settings.File});
			if (!Settings.DatabaseFilter.empty() && Settings.bDatabaseManager && !Settings.PostgresPrograms.empty())
			{
				const std::string Ending = Core::Utf8Of(Core::OwnProgram().extension());
				AddProgramFolder(Out, "PostgreSQL's programs, which backups start", Core::PathFrom(Settings.PostgresPrograms), {"pg_dump" + Ending, "pg_restore" + Ending});
			}
			return Out;
		}

		// The files a CMake build folder names by a whole path, as it keeps them ("CMAKE_LINKER:FILEPATH=C:/.../link.exe"), by the folder each is
		// in: the compiler, the linker and the build tool among them. A setting may name several, with ";" between.
		std::map<FileSystem::path, std::vector<std::string>> FilesNamedIn(const FileSystem::path& BuildDir)
		{
			std::map<FileSystem::path, std::vector<std::string>> Out;
			std::ifstream In(BuildDir / "CMakeCache.txt");
			for (std::string Line; std::getline(In, Line);)
			{
				// A remark ("//Enable/Disable ...") is no path, though Windows would take it for one of another computer and look for that.
				const size_t Equals = Line.starts_with("//") || Line.starts_with('#') ? std::string::npos : Line.find('=');
				if (Equals == std::string::npos)
				{
					continue;
				}
				for (const std::string& Word : Core::Split(Line.substr(Equals + 1), ';'))
				{
					const FileSystem::path Named = Core::PathFrom(std::string(Core::Trimmed(Word)));
					std::error_code Ignored; // most settings are no path at all
					if (Named.is_absolute() && FileSystem::is_regular_file(Named, Ignored))
					{
						Out[Named.parent_path()].push_back(Core::Utf8Of(Named.filename()));
					}
				}
			}
			return Out;
		}

		// Adds a line for each of these that somebody could change who should not. `bOwnCounts`: this program's own account should not either.
		void AddWhoChanges(std::vector<std::string>& Out, const std::vector<FDecides>& All, bool bOwnCounts)
		{
			for (const FDecides& One : All)
			{
				if (One.Path.empty())
				{
					continue;
				}
				const FileSystem::path Path = Core::PathFrom(One.Path);
				const Core::FWhoChanges Who = One.bWithin ? Core::WhoCanChangeWithin(Path) : Core::WhoCanChange(Path);
				if (Who.bThis && bOwnCounts)
				{
					Out.push_back("it can change " + One.What + ": " + One.Path);
				}
				if (Who.bOthers)
				{
					Out.push_back("an account that is no administrator's can change " + One.What + ": " + One.Path);
				}
				if (Who.bUnknown)
				{
					Out.push_back("the system does not say who can change " + One.What + ": " + One.Path);
				}
			}
		}

		// What is unsafe about loading the apps with these settings, a line each. `bServes`: strangers' requests are answered, so what
		// this program's own account may do counts as well.
		std::vector<std::string> WhatIsUnsafe(const Server::FServerSettings& Settings, bool bServes)
		{
			std::vector<std::string> Out;
			const bool bAllRights = Core::HasFullRights();
			if (bServes && bAllRights)
			{
				Out.emplace_back("it runs as root or an administrator: a fault in it is a fault of the whole computer. Start it as a user of its own");
			}
			if (Settings.bTrustAppsFolder)
			{
				Out.emplace_back("every library in its apps folders is loaded, listed or not (apps_trust_folder)");
			}
			AddWhoChanges(Out, WhatDecides(Settings), bServes && !bAllRights); // with every right all of it can be changed: one line said so
			return Out;
		}

		// Whether an unsafe start is allowed by whoever runs the computer. A server that was broken into would otherwise write the
		// permission into a settings file it can change, and have its own list loaded by the next command that root types.
		bool AllowsUnsafe(const Server::FServerSettings& Settings)
		{
			if (Settings.bAllowUnsafeStart || !Settings.bFileAllowsUnsafeStart)
			{
				return Settings.bAllowUnsafeStart;
			}
			const Core::FWhoChanges Who = Core::WhoCanChange(Core::PathFrom(Settings.File));
			// review: only other accounts are asked about, not this program's own, which could write the permission itself, once broken into
			return !Who.bOthers && !Who.bUnknown;
		}

		// Says what is unsafe, loud. False when it is not allowed: `Refusal` says what does not happen then.
		bool SayUnsafe(const Server::FServerSettings& Settings, const std::vector<std::string>& Lines, const std::string& Refusal)
		{
			if (Lines.empty())
			{
				return true;
			}
			const bool bAllowed = AllowsUnsafe(Settings);
			PrintFramedWarning(std::string(bAllowed ? "WARNING" : "ERROR") + ": somebody who should not could change the code that is run here", Lines);
			if (!bAllowed)
			{
				std::cerr << Refusal << " Give the program, the apps folder, the list and the settings file to root (on Windows: to the administrators), "
										"let the server's account only read them, and start the server as that account.\n"
										"On a computer that only you use: allow_unsafe_start = True in the settings file, or --allow-unsafe-start. "
										"In a settings file that another account can change it does not count.\n";
			}
			return bAllowed;
		}
	} // namespace

	bool MayStart(const Server::FServerSettings& Settings)
	{
		return SayUnsafe(Settings, WhatIsUnsafe(Settings, true), "THE SERVER DOES NOT START.");
	}

	bool MayLoadApps(const Server::FServerSettings& Settings)
	{
		return SayUnsafe(Settings, WhatIsUnsafe(Settings, false), "NOTHING IS DONE.");
	}

	// review: any file of a build folder may name a program that a build starts, so all of them are asked about, and so is every file its
	// cache names by a whole path, with the libraries beside it. The code that is built is not: whoever types this asks for that very
	// code to be built. Nor is what a build looks for by a name alone, in the PATH of whoever types this: CMake keeps the compiler, the
	// linker and the build tool by their whole paths.
	bool MayRebuild(const Server::FServerSettings& Settings, const FileSystem::path& BuildDir, const FileSystem::path& CMake)
	{
		std::vector<FDecides> All{{.What = "the build folder, which says what a build starts", .Path = Core::Utf8Of(BuildDir), .bWithin = true}, {.What = "the cmake it names", .Path = Core::Utf8Of(CMake)}};
		for (const auto& [Folder, Files] : FilesNamedIn(BuildDir))
		{
			AddProgramFolder(All, "what the build folder names", Folder, Files);
		}
		std::vector<std::string> Lines;
		AddWhoChanges(Lines, All, false);
		return SayUnsafe(Settings, Lines, "NOTHING IS BUILT.");
	}

} // namespace Strata::Commands
