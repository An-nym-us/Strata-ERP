// Taking in what the libraries of apps declare, and a newer version taking the place of an older one.
#include "mounting/MountedApps.h"
#include "basics/Texts.h"
#include "mounting/AppVersions.h"

#include <utility>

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

	} // namespace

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
		const auto Newest = Waiting.find(Name);
		const FAppDef* const Had = Find(Name);
		return Newest != Waiting.end() ? &Newest->second->Version : Had ? &Had->Version
		                                                                : nullptr;
	}

	const FAppDef* FMountedApps::Declare(st_entry_fn Entry, const std::string& Path, const st_host_api& Api, std::string& ErrorText)
	{
		const st_app_info* Info = InfoOf(Entry, ErrorText);
		if (!Info)
		{
			return nullptr;
		}
		if (IsOutsideApps(Info->name))
		{
			ErrorText = "app names starting with '__' are kept for external ids made outside apps (__export__, __import__)";
			return nullptr;
		}
		const std::string Given = Info->version ? Info->version : "";
		const FAppDef* const Had = Find(Info->name);
		if (Had)
		{
			const std::string& Best = *NewestOf(Info->name);
			if (Had->Path == BuiltIn || CompareVersions(Given, Best) <= 0) // untested (without "Had->Path == BuiltIn"): no test has a library named as an app built into the program
			{
				ErrorText = "an app named '" + std::string(Info->name) + "' is already mounted" + (Given == Best ? std::string() : ", at version " + Best + ", and this one is " + Given);
				return nullptr;
			}
		}
		FAppDef& AppDef = Definitions.emplace_back();
		AppDef.Name = Info->name;
		AppDef.Version = Given;
		AppDef.Summary = Info->summary ? Info->summary : "";
		AppDef.Path = Path;
		AppDef.BuiltFor = Info->abi_version;
		try
		{
			ReadDepends(AppDef, Info->depends ? Info->depends : "");
		}
		catch (const FError& Wrong)
		{
			ErrorText = Wrong.what();
			Definitions.pop_back();
			return nullptr;
		}
		FMethodsDeclaredHere DeclaredHere;
		int Ok = Info->define(&Api, reinterpret_cast<st_appdef*>(&AppDef));
		if (!Ok || !AppDef.Error.empty())
		{
			ErrorText = AppDef.Error.empty() ? "its definition failed" : AppDef.Error;
			if (Had)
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

	const FAppDef* FMountedApps::TakeNewer(const std::string& Name)
	{
		const FAppDef* const Next = Waiting.at(Name);
		const FAppDef* const Was = std::exchange(ByName[Name], Next);
		Waiting.erase(Name);
		UseTexts(*Next);
		return Was;
	}

	void FMountedApps::PutBack(const std::string& Name, const FAppDef* Older)
	{
		Waiting[Name] = std::exchange(ByName[Name], Older);
		UseTexts(*Older); // where the newer version worded a text differently, the older one's own wording is the one it asks with
	}

} // namespace Strata::Core
