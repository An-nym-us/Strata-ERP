// Bringing what a database keeps in line with the apps it has: an app that is new to it is set up, an older one upgraded,
// and what one kept is taken away when it leaves.
#include "access/Access.h"
#include "mounting/FirstInstall.h"
#include "settings/Settings.h"
#include "mounting/AppRules.h"
#include "mounting/AppVersions.h"
#include "mounting/Apps.h"
#include "mounting/DataLoad.h"
#include "mounting/NewFields.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"

#include <Strata/BaseModels.h>

#include <algorithm>

namespace Strata::Core
{

	// Runs a function of an app's own set-up (a hook, a migration step). What it says went wrong is thrown, after `Where`.
	static void RunOwn(FEnv& Env, st_hook_fn FunctionPointer, const std::string& Where)
	{
		FunctionPointer(Env.Raw());
		if (Env.Abi.error)
		{
			Env.Abi.error = 0;
			throw FError(Where + ": " + Env.Error);
		}
	}

	void RunHooks(FEnv& Env, const FAppDef& App, uint32_t Kind)
	{
		for (const FHookDef& Hook : App.Hooks)
		{
			if (Hook.Kind == Kind)
			{
				RunOwn(Env, Hook.FunctionPointer, "app '" + App.Name + "'");
			}
		}
	}

	namespace
	{

		// The app's own steps from the version the database has, `From`, up to the app's, the oldest first.
		void RunSteps(FEnv& Env, const FAppDef& App, const std::string& From)
		{
			std::vector<FAppDef::FMigration> Steps = App.Migrations;
			std::stable_sort(Steps.begin(), Steps.end(), [](const FAppDef::FMigration& Left, const FAppDef::FMigration& Right)
			{ return CompareVersions(Left.Version, Right.Version) < 0; }); // untested (< as <=): only two steps of one version could show it
			for (const FAppDef::FMigration& Step : Steps)
			{
				if (CompareVersions(Step.Version, From) <= 0 || CompareVersions(Step.Version, App.Version) > 0)
				{
					continue;
				}
				RunOwn(Env, Step.FunctionPointer, "app '" + App.Name + "', the step to version " + Step.Version);
			}
		}

		// The administrator gets the roles an upgrade brought (the owner, 2026-12-12), but none that
		// could take something away from them: a role that forbids or removes, one for sharing, or
		// one built on such a role; nor the strangers' role (base.group_public), whose rules publish
		// some records and so would hide the rest from them.
		void GiveNewRoles(const FDataLoad& Load)
		{
			const st_id Strangers = Load.AppEnv().Ref("base.group_public", false).Id();
			for (const st_id Role : Load.NewRoles())
			{
				if (Role != Strangers && RoleOnlyAdds(Load.AppEnv(), Role))
				{
					Base::Write(Load.AppEnv().Ref("base.user_admin", false), Load.AppEnv().Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				}
			}
		}

		// The apps of a database brought in line with their code one after the other, in one environment.
		class FAppSync
		{
		public:
			FAppSync(FEnv& SyncEnv, const FSync& Wanted);

			// One app: the steps of an upgrade, its models, data files, rules and settings, and its row in
			// ir.module.module. Nothing, when it is installed in this version and nobody asked for it.
			void SetUp(const FAppDef& App);
			// Apps that are mounted but not installed are listed too, so a client can offer them.
			void ListOthers(const FDatabase& Database);

		private:
			// What ir.module.module says of an app.
			struct FAppRow
			{
				st_id Id = 0;
				std::string State, Version;
			};

			void LoadWhatItBrings(const FAppDef& App, bool bNew);
			void SaveRow(const FAppDef& App, const FAppRow* Had);

			FEnv& Env;
			const Strata::FEnv AppEnv;
			const FSync& What;
			const FRecordset Modules;
			std::unordered_map<std::string, FAppRow> Rows; // by app, as they were at the start
			std::set<std::string> Installed;
		};

		FAppSync::FAppSync(FEnv& SyncEnv, const FSync& Wanted)
			: Env(SyncEnv), AppEnv(&SyncEnv.Abi), What(Wanted), Modules(AppEnv["ir.module.module"])
		{
			const FRecordset All = Base::Search(Modules, FDomain());
			for (uint32_t Index = 0; Index < All.Num(); ++Index)
			{
				const FRecordset Row = All[Index];
				Rows[std::string(Row.Get("name").AsStr())] = {Row.Id(), std::string(Row.Get("state").AsStr()), std::string(Row.Get("latest_version").AsStr())};
			}
		}

		void FAppSync::SetUp(const FAppDef& App)
		{
			Installed.insert(App.Name);
			const auto Found = Rows.find(App.Name);
			const FAppRow* const Had = Found == Rows.end() ? nullptr : &Found->second;
			const bool bNew = !Had || Had->State != "installed"; // untested (without "!Had"): the row that is not there would be read
			const bool bOlder = !bNew && CompareVersions(Had->Version, App.Version) < 0;
			// A database without users (a new one, or one made before there were users) gets the
			// system user with base. Until it exists, what is made names no one as its maker.
			const bool bNoUsers = App.Name == "base" && NeedsBaseUsers(AppEnv); // untested (without "App.Name == "base""): by the time another app is set up, base has made the users
			// untested (without "!bNoUsers"): only a database from before there were users is set up already and has none
			if (!bNew && !bOlder && !What.Upgrade.count(App.Name) && !What.Fresh.count(App.Name) && !bNoUsers)
			{
				return;
			}
			if (bNoUsers)
			{
				Env.SetWho(FPrincipal{0, true});
			}
			const FRegistry* const Before = What.bBeforeIsNow && bOlder ? nullptr : What.Before;
			FillDefaults(Env, App.Name, Before);
			if (bOlder)
			{
				RunSteps(Env, App, Had->Version);
			}
			FillComputed(Env, App.Name, Before);
			LoadWhatItBrings(App, bNew);
			if (bNoUsers)
			{
				BaseUsers(Env); // the uid is 1 again from here
			}
			if (App.Name == "base")
			{
				PublicUser(Env);
			}
			SaveRow(App, Had);
			// Its own row says whether it was ever set up to the end: an app listed as installed whose
			// setting-up was cut short (the server stopped half way) is set up as a new one.
			if (What.Fresh.count(App.Name) || bNew)
			{
				RunHooks(Env, App, ST_HOOK_INSTALL);
			}
		}

		void FAppSync::LoadWhatItBrings(const FAppDef& App, bool bNew)
		{
			FDataLoad Load(Env, App.Name);
			ReflectModels(Load);
			for (const FAppDef::FFile& File : App.Data)
			{
				Load.LoadFile(File);
			}
			ReflectRules(Load, App);
			SyncSettings(Env, App);
			if (!bNew)
			{
				Load.DropUnseen(false);
				GiveNewRoles(Load);
			}
			else if (App.Name == "base")
			{
				BaseFirstInstall(AppEnv);
			}
		}

		void FAppSync::SaveRow(const FAppDef& App, const FAppRow* Had)
		{
			const FVals Values = AppEnv.Vals({{"name", App.Name}, {"shortdesc", App.Summary}, {"summary", App.Summary}, {"state", "installed"}, {"latest_version", App.Version}});
			if (!Had)
			{
				Base::Create(Modules, Values);
			}
			else
			{
				Base::Write(Modules.Browse({Had->Id}), Values);
			}
		}

		void FAppSync::ListOthers(const FDatabase& Database)
		{
			for (const FAppDef* App : TheRuntime().Apps.Mounted())
			{
				if (Installed.count(App->Name) || Database.Off.count(App->Name)) // switched off: still installed
				{
					continue;
				}
				const auto Had = Rows.find(App->Name);
				if (Had == Rows.end())
				{
					Base::Create(Modules, AppEnv.Vals({{"name", App->Name}, {"shortdesc", App->Summary}, {"summary", App->Summary}, {"state", "uninstalled"}}));
				}
				else if (Had->second.State == "installed")
				{
					Base::Write(Modules.Browse({Had->second.Id}), AppEnv.Vals({{"state", "uninstalled"}}));
				}
			}
		}

	} // namespace

	void SyncApps(FDatabase& Database, const std::vector<const FAppDef*>& Order, const FSync& What)
	{
		FEnv Env(&Database);
		try
		{
			FAppSync Sync(Env, What);
			for (const FAppDef* App : Order)
			{
				Sync.SetUp(*App);
			}
			for (size_t At = 0; What.bReady && At < Order.size(); ++At)
			{
				RunHooks(Env, *Order[At], ST_HOOK_READY);
			}
			KeepPublicUserAsShipped(Env); // also where nothing was set up: a start is when what was written past the checks is found
			Sync.ListOthers(Database);
			// untested: seen only after a crash, or a lock held for ten seconds, between this commit and taking the old columns away;
			// the store's part and the start that finds the note are tested (StoreTests, LiveAppTests)
			Database.NoteMovesDone(Env.Store()); // with the change: from now on the new columns hold what is newest
			Env.Commit();
		}
		catch (...)
		{
			try
			{
				Env.Rollback();
			}
			catch (...)
			{
			}
			throw;
		}
		Database.FinishMoves(true);
	}

	void DropAppRecords(FEnv& Env, const FAppDef& App)
	{
		FDataLoad Load(Env, App.Name);
		const Strata::FEnv& AppEnv = Load.AppEnv();
		DropRules(Load, App);
		DropSettings(Env, App.Name);
		Load.DropUnseen(true);
		// Who ticked the app for an AI agent ticked this one, and not whatever is installed by that name later.
		Base::Unlink(Base::Search(AppEnv["res.users.agent.app"], FDomain{{"app", ST_EQ, App.Name}}));
		const FRecordset Row = Base::Search(AppEnv["ir.module.module"], FDomain{{"name", ST_EQ, App.Name}});
		if (!Row.IsEmpty())
		{
			Base::Write(Row, AppEnv.Vals({{"state", "uninstalled"}}));
		}
	}

} // namespace Strata::Core
