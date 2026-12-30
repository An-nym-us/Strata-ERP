// The library files apps come in: which were read, which were refused and why, and the folders they are looked for in.
#pragma once

#include "mounting/AllowedLibraries.h"
#include "mounting/LibraryFile.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	class FRuntime;
	struct FStoredApps;

	// Every method that mounts is called with the runtime's lock held alone.
	class FAppLibraries
	{
	public:
		struct FRefusal
		{
			std::string Path{}, App{}, Why{}; // App: as the library says, or else as its file is named ("sale-1.3" is sale)
			bool bUnlisted = false;           // the list of what may be loaded does not have it, or there is no list
		};
		struct FWeak
		{
			std::string Path{}, App{}, Missing{}; // the library, the app it is named for, and the protections it lacks
			bool bRuns = false;                   // the administrator accepted that
		};

		explicit FAppLibraries(FRuntime& MountingInto)
			: Runtime(MountingInto)
		{
		}
		FAppLibraries(const FAppLibraries&) = delete;
		FAppLibraries& operator=(const FAppLibraries&) = delete;
		FAppLibraries(FAppLibraries&&) = delete;
		FAppLibraries& operator=(FAppLibraries&&) = delete;
		~FAppLibraries() = default;

		// Reads one library file and mounts the app in it. One that was built without the protections this
		// program has is refused without any of its code being run, unless `bAnyway`.
		bool Mount(const std::string& Path, std::string& ErrorText, bool bAnyway = false);
		// Mounts the libraries in a folder, the newest version of each app. Gives the names of the apps found.
		std::vector<std::string> MountFolder(const std::string& FolderPath, std::vector<std::string>& Errors);
		// Mounts what has come into those folders since.
		std::vector<std::string> LookAgain(std::vector<std::string>& Errors);
		// Mounts the libraries built without protections that the administrator of this database accepted.
		void MountAccepted(const FStoredApps& Stored);
		// From now on a library is loaded only when the list in this file allows it (FAllowedLibraries); the file is read again
		// whenever a library is. An empty name: every library of the folders is loaded, as it is before the first call.
		void LoadOnlyListedIn(const std::string& ListFile)
		{
			AllowedList = ListFile;
			ReadOnce.reset();
		}
		// From now on the list stays as it is at this moment, and LookAgain() finds nothing: what comes into the folders, or onto
		// the list, counts from the next start.
		void ReadNoMore();
		[[nodiscard]] bool LooksAgain() const noexcept
		{
			return !ReadOnce;
		}

		// Looks once more at the apps that call a method no app had declared as they were mounted. One of `JustMounted` that calls it
		// otherwise than it is declared by now is refused after all, and leaves the list; of an app that was there before, which may
		// be at work, the log says it: the call itself is refused.
		void CheckCallers(std::vector<std::string>& JustMounted, std::vector<std::string>& Errors);

		// The libraries that were refused, by file name without extension.
		[[nodiscard]] const std::map<std::string, FRefusal>& Refused() const noexcept
		{
			return Unmounted;
		}
		// Why the library of this app was refused; null when none was.
		[[nodiscard]] const FRefusal* RefusalOf(const std::string& App) const;
		// The library with this file name without extension, or of this app, when it was built without protections; null otherwise.
		[[nodiscard]] const FWeak* FindWeak(const std::string& Name) const;

	private:
		struct FLoaded;
		FLoaded Load(const std::string& Path, bool bAnyway);
		bool IsAllowed(FLoaded& Held) const;
		bool HasProtections(FLoaded& Held, bool bAnyway);
		bool MountLoaded(FLoaded& Given, std::string& ErrorText);
		static std::vector<FLoaded> InOrder(std::vector<FLoaded> Found);
		std::vector<std::string> LibrariesIn(const std::string& FolderPath, bool bAgain, std::vector<std::string>& Errors) const;
		// `bAgain`: only the files that were not read yet.
		std::vector<std::string> MountFolder(const std::string& FolderPath, bool bAgain, std::vector<std::string>& Errors);

		FRuntime& Runtime;
		std::string AllowedList{};                   // the file with the list of what may be loaded; empty: whatever is in the folders
		std::optional<FAllowedLibraries> ReadOnce{}; // what that list said when it was read for the last time (ReadNoMore)
		std::map<std::string, FRefusal> Unmounted{};
		std::map<std::string, FWeak> Weak{}; // by the library's file name without extension
		std::vector<std::string> Folders{};  // the folders MountFolder() looked through
		std::set<std::string> Read{};        // the libraries read so far, by path: Windows gives the same one again for a path
	};

} // namespace Strata::Core
