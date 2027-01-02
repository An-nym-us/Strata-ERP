// Taking in what the libraries of apps declare, and a newer version taking the place of an older one.
#include "mounting/MountedApps.h"
#include "Strata/Sdk.h"
#include "basics/AppHandles.h"
#include "basics/Texts.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "mounting/AppVersions.h"
#include "mounting/LibraryKeys.h"
#include "mounting/OpenDefinition.h"

#include <atomic>
#include <cstdint>
#include <exception>
#include <map>
#include <new>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// The words of an app in other languages become the ones it speaks with.
		void UseTexts(const FAppDef& App)
		{
			for (const FAppDef::FFile& Table : App.Texts)
			{
				Translations().Add(Table.Name, Table.Bytes);
			}
		}

		std::atomic<int> GTakenUntilNoMemory{-1}; // set by RunOutOfMemoryOnceForTests(); below 0: never

	} // namespace

	void FMountedApps::RunOutOfMemoryOnceForTests(int After) noexcept
	{
		GTakenUntilNoMemory = After;
	}

	FAppDef& FMountedApps::AddBase()
	{
		FAppDef& Base = Definitions.emplace_back();
		ByName["base"] = &Base;
		return Base;
	}

	const FAppDef* FMountedApps::Find(const std::string& Name) const
	{
		const auto Found = ByName.find(Name);
		return Found == ByName.end() ? nullptr : Found->second;
	}

	std::vector<const FAppDef*> FMountedApps::Mounted() const
	{
		std::vector<const FAppDef*> Out;
		for (const FAppDef& App : Definitions)
		{
			if (Find(App.Name) == &App) // rather than a version another took the place of
			{
				Out.push_back(&App);
			}
		}
		return Out;
	}

	const std::string* FMountedApps::NewestOf(const std::string& Name) const
	{
		if (const auto Newest = Waiting.find(Name); Newest != Waiting.end())
		{
			return &Newest->second->Version;
		}
		const FAppDef* const Had = Find(Name);
		return (Had != nullptr) ? &Had->Version : nullptr;
	}

	namespace
	{
		// Has the app say what it is, and looks whether the methods its library calls are the ones there are, its own among them.
		bool Define(FAppDef& AppDef, st_entry_fn Entry, const st_app_info& Info, const st_host_api& Api, const FMethodsDeclaredHere& Here)
		{
			try
			{
				const FOpenDefinition Open(AppDef, FOpenDefinition::EAsked::Code);
				if (Info.define(&Api, AppSide<st_appdef>(&AppDef)) == 0)
				{
					return false;
				}
				if (!IsOfThisProgram(Detail::AddressOfFunction(Entry))) // whose keys were looked at as it started
				{
					BindKeysOf(Detail::AddressOfFunction(Entry), Info.name);
				}
				AppDef.UnknownCalls = CallsNobodyDeclared(Here);
				return true;
			}
			catch (const std::exception& Wrong)
			{
				AppDef.Error = Wrong.what();
				return false;
			}
		}
	} // namespace

	const FAppDef* FMountedApps::Declare(st_entry_fn Entry, const std::string& Path, const st_host_api& Api, std::string& ErrorText)
	{
		const st_app_info* Info = InfoOf(Entry, ErrorText);
		if (Info == nullptr)
		{
			return nullptr;
		}
		if (IsOutsideApps(Info->name))
		{
			ErrorText = "app names starting with '__' are kept for external ids made outside apps (__export__, __import__)";
			return nullptr;
		}
		const std::string Given = (Info->version != nullptr) ? Info->version : "";
		const FAppDef* const Had = Find(Info->name);
		if (Had != nullptr)
		{
			const std::string& Best = *NewestOf(Info->name);
			if ((Had->Path == BuiltIn && Path != BuiltIn) || CompareVersions(Given, Best) <= 0) // untested (without the first half): no test has a library named as an app built into the program
			{
				ErrorText = "an app named '" + std::string(Info->name) + "' is already mounted" + (Given == Best ? std::string() : ", at version " + Best + ", and this one is " + Given);
				return nullptr;
			}
		}
		FAppDef& AppDef = Definitions.emplace_back();
		AppDef.Name = Info->name;
		AppDef.Version = Given;
		AppDef.Summary = (Info->summary != nullptr) ? Info->summary : "";
		AppDef.Path = Path;
		try
		{
			ReadDepends(AppDef, (Info->depends != nullptr) ? Info->depends : "");
		}
		catch (const FError& Wrong)
		{
			ErrorText = Wrong.what();
			Definitions.pop_back();
			return nullptr;
		}
		FMethodsDeclaredHere DeclaredHere;
		if (!Define(AppDef, Entry, *Info, Api, DeclaredHere) || !AppDef.Error.empty())
		{
			ErrorText = AppDef.Error.empty() ? "its definition failed" : AppDef.Error;
			if (Had != nullptr)
			{ // a method keeps the arguments it was first known with until the program ends
				ErrorText += ". Version " + Had->Version + " goes on; a version that declares a method differently is taken when the server starts again";
			}
			Definitions.pop_back();
			DeclaredHere.TakeBack(); // a corrected build may declare them otherwise
			return nullptr;
		}
		Waiting[AppDef.Name] = &AppDef;
		return &AppDef;
	}

	// review: an app that needs the one that has a method is mounted after it and refused at once. This is for the others: what they
	// asked for before was given a number of its own (MethodId), which leads to no function, so the call itself is refused in any case.
	std::vector<FWrongCaller> FMountedApps::TakeWrongCallers()
	{
		std::vector<FWrongCaller> Out;
		for (FAppDef& App : Definitions)
		{
			std::string Wrong;
			std::erase_if(App.UnknownCalls, [&](uint32_t Method)
			{
				const EMethodState State = StateOfMethod(Method);
				if (State == EMethodState::DeclaredOtherwise)
				{
					Wrong += (Wrong.empty() ? "'" : ", '") + NameToText(MethodName(Method)) + "'";
				}
				return State != EMethodState::Unknown;
			});
			const auto Newer = Waiting.find(App.Name);
			if (!Wrong.empty() && (Find(App.Name) == &App || (Newer != Waiting.end() && Newer->second == &App))) // rather than a version another took the place of
			{
				Out.push_back({.App = &App, .Why = "it calls " + Wrong + " with other arguments or another result than declared"});
			}
		}
		return Out;
	}

	void FMountedApps::LetGoOf(const FAppDef& App)
	{
		if (const auto Newer = Waiting.find(App.Name); Newer != Waiting.end() && Newer->second == &App)
		{
			Waiting.erase(Newer);
			return;
		}
		ByName.erase(App.Name);
	}

	const FAppDef* FMountedApps::TakeNewer(const std::string& Name)
	{
		const FAppDef*& Mounted = ByName[Name];
		auto Next = Waiting.extract(Name); // kept whole, so that putting it back asks for no memory
		const FAppDef* const Was = std::exchange(Mounted, Next.mapped());
		try
		{
			if (GTakenUntilNoMemory-- == 0)
			{
				throw std::bad_alloc();
			}
			UseTexts(*Mounted);
		}
		catch (...)
		{
			if (Was != nullptr)
			{ // of an app that is new nothing older can go on
				Mounted = Was;
				Waiting.insert(std::move(Next));
			}
			throw;
		}
		return Was;
	}

	std::map<std::string, const FAppDef*> FMountedApps::TakeAllNewer(const std::set<std::string>& Names)
	{
		std::map<std::string, const FAppDef*> Was;
		try
		{
			for (const std::string& Name : Names)
			{
				if (Waiting.contains(Name))
				{
					const FAppDef*& Older = Was[Name];
					Older = TakeNewer(Name);
				}
			}
		}
		catch (...)
		{
			for (const auto& [Name, Older] : Was)
			{
				if (Older != nullptr) // none: the one that could not be taken
				{
					PutBack(Name, Older);
				}
			}
			throw;
		}
		return Was;
	}

	void FMountedApps::PutBack(const std::string& Name, const FAppDef* Older)
	{
		const FAppDef& Again = RequirePointed(Older);
		Waiting[Name] = std::exchange(ByName[Name], &Again);
		UseTexts(Again); // where the newer version worded a text differently, the older one's own wording is the one it asks with
	}

} // namespace Strata::Core
