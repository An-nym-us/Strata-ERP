// Mounting library files: one by its path, or the newest version of each app in a folder.
#include "mounting/AppLibraries.h"
#include "Strata/Sdk.h"
#include "basics/Text.h"
#include "models/Definitions.h"
#include "mounting/AllowedLibraries.h"
#include "mounting/AppVersions.h"
#include "mounting/LibraryFile.h"
#include "mounting/Runtime.h"
#include "mounting/StoredApps.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// The app a library holds, as its file is named, for one that cannot be read: "sale-1.3" is sale.
		std::string AppOfFile(const std::string& File)
		{
			const size_t Cut = File.rfind('-'); // npos without one: the whole name is taken then, whatever is in it
			const bool bVersion = Cut + 1 < File.size() && File.find_first_not_of("0123456789.", Cut + 1) == std::string::npos;
			return bVersion ? File.substr(0, Cut) : File;
		}
	} // namespace

	// A library that was loaded and not mounted yet, or why it could not be.
	struct FAppLibraries::FLoaded
	{
		FLoaded() = default;
		FLoaded(const FLoaded&) = delete;
		FLoaded& operator=(const FLoaded&) = delete;
		FLoaded(FLoaded&&) = default;
		FLoaded& operator=(FLoaded&&) = default;
		~FLoaded() = default;

		std::string Path{}, File{}, App{}, Version{}, Missing{}, Why{}; // Missing: the protections it was built without
		bool bUnlisted = false;
		FLibraryFile Library{};
		st_entry_fn Entry = nullptr;
		std::vector<std::string> Before{}; // the apps it is mounted after when they come with it: what it depends on, and its "after"
	};

	namespace
	{
		std::vector<std::string> NamedBefore(const st_app_info& Info)
		{
			std::vector<std::string> Out;
			FAppDef Named;
			Named.Name = Info.name;
			Named.Version = (Info.version != nullptr) ? Info.version : "";
			try
			{
				ReadDepends(Named, (Info.depends != nullptr) ? Info.depends : "");
				Out = std::move(Named.Depends);
				Out.insert(Out.end(), Named.After.begin(), Named.After.end());
			}
			catch (const FError&)
			{ // it is refused as it is mounted, with the reason
				Out.clear();
			}
			return Out;
		}
	} // namespace

	// The libraries of one folder, each after those of the apps it names, so that a method is declared by the app that has it before
	// others call it. Where that leaves a choice, or goes round in a circle, by name; of several versions of an app the newest first.
	std::vector<FAppLibraries::FLoaded> FAppLibraries::InOrder(std::vector<FLoaded> Found)
	{
		std::map<std::string, std::vector<FLoaded>> Left;
		for (FLoaded& Each : Found)
		{
			std::vector<FLoaded>& Same = Left[Each.App];
			const auto Behind = std::ranges::find_if(Same, [&](const FLoaded& Other)
			{ return CompareVersions(Other.Version, Each.Version) < 0; });
			Same.insert(Behind, std::move(Each));
		}
		std::vector<FLoaded> Out;
		while (!Left.empty())
		{
			const auto WaitsForNone = [&](const auto& App)
			{
				return std::ranges::none_of(App.second, [&](const FLoaded& Version)
				{ return std::ranges::any_of(Version.Before, [&](const std::string& Other)
				  { return Other != App.first && Left.contains(Other); }); });
			};
			const auto Ready = std::ranges::find_if(Left, WaitsForNone);
			const auto Next = Ready == Left.end() ? Left.begin() : Ready;
			std::ranges::move(Next->second, std::back_inserter(Out));
			Left.erase(Next);
		}
		return Out;
	}

	// Whether the held file is one this server may load: when not, why. Asked of the bytes that are then loaded (465).
	// review: without a list all is loaded: whether every command and every start sets one first, and no one trusts the folder by accident
	bool FAppLibraries::IsAllowed(FLoaded& Held) const
	{
		if (AllowedList.empty())
		{
			return true;
		}
		try
		{
			Held.Why = (ReadOnce ? *ReadOnce : ReadAllowedLibraries(AllowedList)).WhyRefused(Utf8Of(PathFrom(Held.Path).filename()), Held.Library.Bytes());
		}
		catch (const FError& NoList)
		{
			Held.Why = NoList.what();
		}
		Held.bUnlisted = !Held.Why.empty();
		return !Held.bUnlisted;
	}

	void FAppLibraries::ReadNoMore()
	{
		try
		{
			ReadOnce.emplace(AllowedList.empty() ? std::string() : TextOfAllowedList(AllowedList));
		}
		catch (const FError&)
		{ // no list, or one that cannot be read: nothing is allowed, as at the start
			ReadOnce.emplace();
		}
	}

	// Whether the held file was built with the protections this program has, or runs without them: when not, why.
	bool FAppLibraries::HasProtections(FLoaded& Held, bool bAnyway)
	{
		Held.Missing = WeakerThanHost(Held.Library.Bytes());
		if (Held.Missing.empty())
		{
			return true;
		}
		if (FWeak& Known = Weak[Held.File]; !Known.bRuns) // mounted again, one that runs is still the one that was accepted
		{
			Known = {.Path = Held.Path, .App = Held.App, .Missing = Held.Missing, .bRuns = false};
		}
		if (!bAnyway)
		{
			Held.Why = "it was built without protections this server has (" + Held.Missing + "): build it again with strata_add_app, or choose to run it anyway";
		}
		return bAnyway;
	}

	FAppLibraries::FLoaded FAppLibraries::Load(const std::string& Path, bool bAnyway)
	{
		FLoaded Out;
		Out.Path = Path;
		Out.File = Utf8Of(PathFrom(Path).stem());
		Out.App = AppOfFile(Out.File);
		if (!Out.Library.Hold(Path, Out.Why) || !IsAllowed(Out) || !HasProtections(Out, bAnyway) || !Out.Library.Load(Out.Why))
		{
			Out.Library.LetGoOfFile(); // untested: gives memory back while the other libraries of the folder are read, which no test sees
			if (Out.bUnlisted)
			{ // one that was refused for its protections before: nobody can choose to run it any more
				std::erase_if(Weak, [&](const auto& Each)
				{ return Each.first == Out.File && !Each.second.bRuns; });
			}
			return Out;
		}
		Out.Entry = Out.Library.Entry();
		if (Out.Entry == nullptr)
		{
			Out.Why = "not a Strata app (no '" STRATA_ENTRY_SYMBOL "' entry point)";
		}
		if (const st_app_info* Info = (Out.Entry != nullptr) ? InfoOf(Out.Entry, Out.Why) : nullptr)
		{
			Out.App = Info->name;
			Out.Version = (Info->version != nullptr) ? Info->version : "";
			Out.Before = NamedBefore(*Info);
		}
		return Out;
	}

	// A library that is refused is remembered, so a database that has the app installed can say why it is missing.
	bool FAppLibraries::MountLoaded(FLoaded& Given, std::string& ErrorText)
	{
		bool bTaken = false;
		Read.insert(Given.Path); // first: also one whose mounting is cut short is not mounted a second time
		try
		{
			bTaken = (Given.Entry != nullptr) && Runtime.RegisterEntry(Given.Entry, Given.Path, Given.Why);
		}
		catch (...)
		{ // cut short (memory ran out) after its definition was taken in: that names code and texts in the library, which stays (515)
			Given.Library.KeepLoaded();
			throw;
		}
		if (!bTaken)
		{
			Read.erase(Given.Path);
			Unmounted[Given.File] = {.Path = Given.Path, .App = Given.App, .Why = Given.Why, .bUnlisted = Given.bUnlisted};
			ErrorText = Given.Path + ": " + Given.Why;
			return false;
		}
		Given.Library.KeepLoaded();
		Unmounted.erase(Given.File);
		if (!Given.Missing.empty())
		{
			Weak[Given.File].bRuns = true;
		}
		return true;
	}

	bool FAppLibraries::Mount(const std::string& Path, std::string& ErrorText, bool bAnyway)
	{
		FLoaded Given = Load(Path, bAnyway);
		const bool bTaken = MountLoaded(Given, ErrorText);
		std::vector<std::string> None;
		std::vector<std::string> Errors;
		CheckCallers(None, Errors);
		return bTaken;
	}

	void FAppLibraries::CheckCallers(std::vector<std::string>& JustMounted, std::vector<std::string>& Errors)
	{
		for (const auto& [App, Why] : Runtime.Apps.TakeWrongCallers())
		{
			const auto Here = std::ranges::find(JustMounted, App->Name);
			if (Here == JustMounted.end())
			{
				std::cerr << "strata: " << (App->Name == "base" ? "this program" : "app '" + App->Name + "'") << ": " << Why << ". The call is refused when it is made\n";
				continue;
			}
			JustMounted.erase(Here);
			Runtime.Apps.LetGoOf(*App);
			Read.erase(App->Path);
			Unmounted[Utf8Of(PathFrom(App->Path).stem())] = {.Path = App->Path, .App = App->Name, .Why = Why, .bUnlisted = false};
			Errors.push_back(App->Path + ": " + Why);
		}
	}

	std::vector<std::string> FAppLibraries::LibrariesIn(const std::string& FolderPath, bool bAgain, std::vector<std::string>& Errors) const
	{
		std::error_code FileError;
		std::vector<std::string> Files = LibraryFilesIn(FolderPath, FileError);
		std::erase_if(Files, [&](const std::string& File)
		{ return bAgain && Read.contains(File); }); // untested (without "bAgain"): only a library named by itself before its folder was is then not tried twice
		if (FileError)
		{
			Errors.push_back(FolderPath + ": " + FileError.message());
		}
		return Files;
	}

	std::vector<std::string> FAppLibraries::MountFolder(const std::string& FolderPath, bool bAgain, std::vector<std::string>& Errors)
	{
		std::vector<std::string> Mounted;
		std::vector<FLoaded> Found;
		for (const std::string& File : LibrariesIn(FolderPath, bAgain, Errors))
		{
			Found.push_back(Load(File, false));
		}
		// Of several versions the newest comes first and is the only one whose definitions are read; should it be
		// refused, the one before it is tried.
		Found = InOrder(std::move(Found));
		for (FLoaded& Each : Found)
		{
			const std::string* const Newest = Each.Version.empty() ? nullptr : Runtime.Apps.NewestOf(Each.App);
			if ((Newest != nullptr) && CompareVersions(Each.Version, *Newest) < 0)
			{ // an older version left beside a newer one: nothing is wrong with it, and nothing is done with it
				Read.insert(Each.Path);
				continue;
			}
			std::string ErrorText;
			if (MountLoaded(Each, ErrorText))
			{
				Mounted.push_back(Each.App);
			}
			else
			{
				Errors.push_back(ErrorText);
			}
		}
		CheckCallers(Mounted, Errors);
		return Mounted;
	}

	// A folder named twice, or another way ("apps", "./apps/"), is one folder: what was read in it is not read again.
	std::vector<std::string> FAppLibraries::MountFolder(const std::string& FolderPath, std::vector<std::string>& Errors)
	{
		std::error_code FileError;
		std::filesystem::path Whole = std::filesystem::absolute(PathFrom(FolderPath), FileError).lexically_normal();
		if (!Whole.has_filename())
		{
			Whole = Whole.parent_path();
		}
		const std::string Folder = FileError ? FolderPath : Utf8Of(Whole); // untested: a path the computer cannot make whole is not one a folder has
		const bool bKnown = std::ranges::find(Folders, Folder) != Folders.end();
		if (!bKnown)
		{
			Folders.push_back(Folder);
		}
		return MountFolder(Folder, bKnown, Errors);
	}

	std::vector<std::string> FAppLibraries::LookAgain(std::vector<std::string>& Errors)
	{
		std::vector<std::string> Out;
		if (!LooksAgain())
		{
			return Out;
		}
		// What was refused and is not in the folder any more has nothing left to say.
		std::erase_if(Unmounted, [](const auto& Each)
		{ return IsGone(Each.second.Path); });
		std::erase_if(Weak, [](const auto& Each)
		{ return !Each.second.bRuns && IsGone(Each.second.Path); });
		for (const std::string& FolderPath : Folders)
		{
			const std::vector<std::string> Found = MountFolder(FolderPath, true, Errors);
			Out.insert(Out.end(), Found.begin(), Found.end());
		}
		return Out;
	}

	void FAppLibraries::MountAccepted(const FStoredApps& Stored)
	{
		for (const auto& [App, Choice] : Stored.Choices)
		{
			const FWeak* const Found = FindWeak(App);
			if ((Found != nullptr) && !Found->bRuns && Choice == WeakChoice(Found->Missing)) // untested (without "Found"): memory at no address is then read
			{
				std::string Why; // kept in Unmounted too
				Mount(std::string(Found->Path), Why, true);
			}
		}
	}

	const FAppLibraries::FRefusal* FAppLibraries::RefusalOf(const std::string& App) const
	{
		const auto Found = std::ranges::find_if(Unmounted, [&](const auto& Each) noexcept
		{ return Each.second.App == App; });
		return Found == Unmounted.end() ? nullptr : &Found->second;
	}

	const FAppLibraries::FWeak* FAppLibraries::FindWeak(const std::string& Name) const
	{
		if (const auto Found = Weak.find(Name); Found != Weak.end())
		{
			return &Found->second;
		}
		const auto Found = std::ranges::find_if(Weak, [&](const auto& Each) noexcept
		{ return Each.second.App == Name; });
		return Found == Weak.end() ? nullptr : &Found->second;
	}

} // namespace Strata::Core
