// strata apps allow: the list of the libraries a server may load (465), written by whoever runs the computer: after a yes, for
// the files named, or as another list of hashes (a release's) has them.
#include "commands/Commands.h"
#include "server/ServerSettings.h"

#include "basics/Crypto.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "mounting/AllowedLibraries.h"
#include "mounting/LibraryFile.h"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <vector>

namespace Strata::Commands
{

	namespace
	{
		using FHashesByFile = std::map<std::string, std::set<std::string>>;

		// What was asked for.
		struct FAllowOptions
		{
			std::vector<std::string> Libraries{}; // --library: these files alone, by name or by their whole path
			std::string HashList{};               // --from: those this list has, with its bytes
			bool bWholeList = false;              // the settings' own folders: what is in none of them is on the list no more
			[[nodiscard]] bool Asks() const noexcept
			{
				return Libraries.empty() && HashList.empty();
			}
		};

		// Takes an option with its value out of the words; empty when it is not there.
		std::string TakeOption(std::vector<std::string>& Words, const std::string& Option)
		{
			std::string Value;
			const auto Found = std::ranges::find(Words, Option);
			if (Found == Words.end() || Found + 1 == Words.end())
			{
				return Value;
			}
			Value = *(Found + 1);
			Words.erase(Found, Found + 2);
			return Value;
		}

		// The SHA-256 of every library in the folders, by file name, without loading any of them. False, and says why, when a folder
		// or a library in it cannot be read.
		bool HashFolders(const std::vector<std::string>& Folders, FHashesByFile& Found)
		{
			for (const std::string& Folder : Folders)
			{
				std::error_code FileError;
				const std::vector<std::string> Files = Core::LibraryFilesIn(Folder, FileError);
				if (FileError)
				{
					std::cerr << Folder << ": " << FileError.message() << "\n";
					return false;
				}
				for (const std::string& Path : Files)
				{
					Core::FLibraryFile Library;
					std::string Why;
					if (!Library.Hold(Path, Why))
					{
						std::cerr << Path << ": " << Why << "\n";
						return false;
					}
					Found[Core::Utf8Of(Core::PathFrom(Path).filename())].insert(Core::Crypto::Sha256Hex(Library.Bytes()));
				}
			}
			return true;
		}

		// The library a word of --library names, by its file name or by the path of the file; the end when none of the folders has it.
		FHashesByFile::const_iterator Named(const FHashesByFile& Found, const std::vector<std::string>& Folders, const std::string& Word)
		{
			const FileSystem::path Path = Core::PathFrom(Word);
			const bool bOfFolder = !Path.has_parent_path() || std::ranges::any_of(Folders, [&](const std::string& Folder)
			{
				std::error_code NotThere; // a path that leads nowhere is of no folder
				return FileSystem::equivalent(Path.parent_path(), Core::PathFrom(Folder), NotThere);
			});
			return bOfFolder ? Found.find(Core::Utf8Of(Path.filename())) : Found.end();
		}

		// Which of the libraries found are to be on the list. False, and says why, when one that was named is not there or has other
		// bytes than the list given says.
		bool Choose(const FAllowOptions& Options, const std::vector<std::string>& Folders, const FHashesByFile& Found, FHashesByFile& Chosen)
		{
			if (Options.Asks())
			{
				Chosen = Found;
				return true;
			}
			bool bOk = true;
			for (const std::string& File : Options.Libraries)
			{
				const auto There = Named(Found, Folders, File);
				if (There == Found.end())
				{
					std::cerr << File << " is in none of the apps folders\n";
					bOk = false;
					continue;
				}
				Chosen.insert(*There);
			}
			const Core::FAllowedLibraries Given = Options.HashList.empty() ? Core::FAllowedLibraries() : Core::ReadAllowedLibraries(Options.HashList);
			for (const auto& [File, Hashes] : Given.HashesByFile())
			{
				const auto There = Found.find(File);
				if (There == Found.end())
				{
					continue; // a release's list has its other files too
				}
				if (!std::ranges::includes(Hashes, There->second))
				{
					std::cerr << File << " has other bytes than " << Options.HashList << " says\n";
					bOk = false;
				}
				Chosen.insert(*There);
			}
			return bOk;
		}

		// The list as it is to be, and in what it differs from the one before, a line for each library.
		void MakeNewList(const FHashesByFile& Before, const FHashesByFile& Found, const FHashesByFile& Chosen, bool bWholeList, Core::FAllowedLibraries& Now)
		{
			const auto Say = [](const char* What, const std::string& File, const std::set<std::string>& Hashes)
			{
				for (const std::string& Hash : Hashes)
				{
					std::cout << What << Hash << "  " << File << "\n";
				}
			};
			for (const auto& [File, Hashes] : Chosen)
			{
				for (const std::string& Hash : Hashes)
				{
					Now.Allow(File, Hash); // refuses a name that could not be read back
				}
				const auto Was = Before.find(File);
				const char* What = "NEW         ";
				if (Was != Before.end())
				{
					What = Was->second == Hashes ? "as before   " : "CHANGED     ";
				}
				Say(What, File, Hashes);
			}
			for (const auto& [File, Hashes] : Before)
			{
				if (Chosen.contains(File))
				{
					continue;
				}
				const bool bGone = bWholeList && (!Found.contains(File));
				Say(bGone ? "NO MORE     " : "kept        ", File, Hashes);
				for (const std::string& Hash : Hashes)
				{
					if (!bGone)
					{
						Now.Allow(File, Hash);
					}
				}
			}
			for (const auto& [File, Hashes] : Found)
			{
				if ((!Chosen.contains(File)) && (!Before.contains(File)))
				{
					Say("NOT ALLOWED ", File, Hashes);
				}
			}
		}

		bool SaysYes()
		{
			std::cout << "write this list, so that the server loads what is on it and nothing else? Type yes: " << std::flush;
			std::string Line;
			std::getline(std::cin, Line);
			return Core::Lower(std::string(Core::Trimmed(Line))) == "yes";
		}

		// Writes the list whole beside the old one and puts it in its place, so that a server never reads half of one.
		bool ReplaceList(const std::string& File, const std::string& Text)
		{
			const FileSystem::path Place = Core::PathFrom(File);
			const FileSystem::path Beside = Core::PathFrom(File + ".new");
			std::error_code Problem;
			if (!WriteFile(Beside, Text))
			{
				Problem = std::make_error_code(std::errc::io_error);
			}
			else
			{                                                                                                                                            // there is no secret in it, and the server's account, which may only read it, is another than the one that writes it
				FileSystem::permissions(Beside, FileSystem::perms::group_read | FileSystem::perms::others_read, FileSystem::perm_options::add, Problem); // untested: Windows keeps who may read a file otherwise
				FileSystem::rename(Beside, Place, Problem);
			}
			if (Problem)
			{
				std::error_code Ignored;
				FileSystem::remove(Beside, Ignored);
				std::cerr << File << " could not be written\n";
			}
			return !Problem;
		}
	} // namespace

	int AllowApps(const FArguments& Args)
	{
		std::vector<std::string> Left;
		Server::FServerSettings Settings = ReadSettings(Args, Left);
		FAllowOptions Options;
		AddNames(Options.Libraries, TakeOption(Left, "--library"));
		Options.HashList = TakeOption(Left, "--from");
		Options.bWholeList = Options.Asks() && Left.empty();
		TakeAppsFolder(Left, Settings);
		if (!Left.empty() || Settings.AppsFolders.empty() || (!Options.Libraries.empty() && !Options.HashList.empty()))
		{
			return Usage();
		}
		if (!MayLoadApps(Settings))
		{
			return 1;
		}
		const std::string File = AllowedListOf(Settings);
		const bool bHad = FileSystem::exists(Core::PathFrom(File));
		// One that is there and is no such list stays: this throws.
		const FHashesByFile Before = bHad ? Core::ReadAllowedLibraries(File).HashesByFile() : FHashesByFile();
		FHashesByFile Found;
		FHashesByFile Chosen;
		if (!HashFolders(Settings.AppsFolders, Found) || !Choose(Options, Settings.AppsFolders, Found, Chosen))
		{
			return 1;
		}
		Core::FAllowedLibraries Now;
		MakeNewList(Before, Found, Chosen, Options.bWholeList, Now);
		if (bHad && Now.HashesByFile() == Before)
		{
			std::cout << File << " stays as it is\n";
			return 0;
		}
		if (Options.Asks() && !SaysYes())
		{
			std::cerr << "nothing is written\n";
			return 1;
		}
		if (!ReplaceList(File, Now.AsText()))
		{
			return 1;
		}
		std::cout << File << " is written: the server loads what is on it and nothing else\n";
		return 0;
	}

} // namespace Strata::Commands
