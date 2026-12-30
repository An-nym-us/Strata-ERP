// The apps whose libraries were read: the version of each that is mounted, and newer versions that wait to take its place.
#pragma once

#include "models/Definitions.h"

#include <deque>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace Strata::Core
{

	inline constexpr const char* BuiltIn = "(built in)"; // the path of an app compiled into the program

	// An app that calls methods otherwise than they are declared, found once all of them are known, and the words to say so.
	struct FWrongCaller
	{
		const FAppDef* App;
		std::string Why;
	};

	class FMountedApps
	{
	public:
		// The base app, for the host to write its definition into.
		FAppDef& AddBase();
		// Reads what a library declares: the app then waits, as a newer version does, until TakeNewer(). Null, with the
		// reason, for a library that is refused: it is none, it fails, or no newer than the version there is.
		const FAppDef* Declare(st_entry_fn Entry, const std::string& Path, const st_host_api& Api, std::string& ErrorText);

		// The mounted version of an app; null when there is none.
		[[nodiscard]] const FAppDef* Find(const std::string& Name) const;
		// Every app that is mounted, in the order their libraries were read.
		[[nodiscard]] std::vector<const FAppDef*> Mounted() const;
		// By app: a newer version found while the app is in use; it takes over when the app is upgraded.
		[[nodiscard]] const std::map<std::string, const FAppDef*>& Newer() const noexcept
		{
			return Waiting;
		}
		// The newest version there is of an app, waiting or mounted; nullptr when there is none.
		[[nodiscard]] const std::string* NewestOf(const std::string& Name) const;

		// The library that waits for an app takes the place of the one mounted; gives that one back. When it throws, the one that was
		// mounted still is.
		const FAppDef* TakeNewer(const std::string& Name);
		// The same for all of these apps that have one waiting: every one of them, or none when it throws. Gives those that ran until now.
		std::map<std::string, const FAppDef*> TakeAllNewer(const std::set<std::string>& Names);
		// Undoes TakeNewer: `Older` runs again, its texts with it, and the newer one waits.
		void PutBack(const std::string& Name, const FAppDef* Older);
		// Which of the apps call a method with other arguments or another result than an app that was mounted after them declares it
		// with. Each is told of once.
		std::vector<FWrongCaller> TakeWrongCallers();
		// This app is mounted no more, and does not wait either. Only for one that was mounted just now: nobody works with it yet.
		void LetGoOf(const FAppDef& App);
		// For tests: TakeNewer() runs out of memory once the newer version is the one mounted, as it can when its texts are taken in
		// (515): the next time, or after so many that go well.
		static void RunOutOfMemoryOnceForTests(int After = 0) noexcept;

	private:
		std::deque<FAppDef> Definitions{}; // replaced ones too: an environment that is still open works with them
		std::unordered_map<std::string, const FAppDef*> ByName{};
		std::map<std::string, const FAppDef*> Waiting{};
	};

} // namespace Strata::Core
