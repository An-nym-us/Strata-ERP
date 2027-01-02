// Bringing what a database keeps in line with the apps it has: an app that is new to it is set up, an older one upgraded,
// and what one kept is taken away when it leaves.
#include "access/Access.h"
#include "access/RoleRights.h"
#include "Strata/Base.h"
#include "basics/WithoutThrowing.h"
#include "models/Definitions.h"
#include "mounting/AppBuilds.h"
#include "mounting/AppRules.h"
#include "mounting/AppVersions.h"
#include "mounting/Apps.h"
#include "mounting/AppsTurn.h"
#include "mounting/DataLoad.h"
#include "mounting/DeclareHooks.h"
#include "mounting/DeclaredDigest.h"
#include "mounting/FieldNotes.h"
#include "mounting/FirstInstall.h"
#include "mounting/LeftOutOfViews.h"
#include "mounting/NewFields.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"
#include "settings/Settings.h"
#include "storage/Store.h"
#include "views/ViewChecks.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// Runs a function of an app's own set-up (a hook, a migration step). What it says went wrong is thrown, after `Where`.
		void RunOwn(FEnv& Env, st_hook_fn FunctionPointer, const std::string& Where)
		{
			Env.Store().LiftTimeLimits(); // again: one before it may have ended the transaction the limits were lifted for
			RequirePointed(FunctionPointer)(Env.Raw());
			if (Env.Abi.error != 0U)
			{
				Env.Abi.error = 0;
				throw FError(Where + ": " + Env.Error);
			}
		}
	} // namespace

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
			std::ranges::stable_sort(Steps, [](const FAppDef::FMigration& Left, const FAppDef::FMigration& Right)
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
		// some records and so would hide the rest from them. Nor does the first login get any once it is no administrator (549).
		// review: whether a role that only adds is told rightly through those it is built on, and an administrator who gave rights up gets none back
		void GiveNewRoles(const FDataLoad& Load)
		{
			if (Load.NewRoles().empty())
			{
				return;
			}
			if (!IsFirstLoginAdministrator(Load.AppEnv()))
			{
				WriteToServerLog("app '" + Load.AppName() + "': nobody holds the roles this upgrade brought, as the first login is no administrator any more: an administrator gives them");
				return;
			}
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
			// `Moved`: the columns that were copied to a new name as the classes were made.
			FAppSync(FEnv& SyncEnv, const std::vector<FMovedColumn>& Moved, const FSync& Wanted);
			FAppSync(const FAppSync&) = delete;
			FAppSync& operator=(const FAppSync&) = delete;
			FAppSync(FAppSync&&) = delete;
			FAppSync& operator=(FAppSync&&) = delete;
			~FAppSync() = default;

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
				std::string State{}, Version{};
			};

			void LoadWhatItBrings(const FAppDef& App, bool bNew);
			// Saves the app's row as installed, and notes the build it was set up with.
			void SaveRow(const FAppDef& App, const FAppRow* Had);

			FEnv& Env;
			const Strata::FEnv AppEnv;
			const FSync& What;
			const FRecordset Modules;
			std::unordered_map<std::string, FAppRow> Rows{}; // by app, as they were at the start
			std::set<std::string> Installed{};
			FFilling Defaults{}, Computed{}; // of every app so far (NewFields.h)
			std::set<std::string> Made{};    // by external id: the records of data files that were made in this turn
		};

		FAppSync::FAppSync(FEnv& SyncEnv, const std::vector<FMovedColumn>& Moved, const FSync& Wanted)
			: Env(SyncEnv), AppEnv(&SyncEnv.Abi), What(Wanted), Modules(AppEnv["ir.module.module"])
		{
			Defaults.Kept = PlacesKept(Env.Store());
			Computed.Kept = Defaults.Kept;
			Defaults.Known = PlacesKnown(Env.Store(), Moved);
			Computed.Known = Defaults.Known;
			const FRecordset All = Base::Search(Modules, FDomain());
			for (uint32_t Index = 0; Index < All.Num(); ++Index)
			{
				const FRecordset Row = All[Index];
				Rows[std::string(Row.Get("name").AsStr())] = {.Id = Row.Id(), .State = std::string(Row.Get("state").AsStr()), .Version = std::string(Row.Get("latest_version").AsStr())};
			}
		}

		void FAppSync::SetUp(const FAppDef& App)
		{
			Installed.insert(App.Name);
			const auto Found = Rows.find(App.Name);
			const FAppRow* const Had = Found == Rows.end() ? nullptr : &Found->second;
			const bool bNew = (Had == nullptr) || Had->State != "installed"; // untested (without "!Had"): the row that is not there would be read
			const bool bOlder = !bNew && CompareVersions(Had->Version, App.Version) < 0;
			const bool bAgain = What.Again.contains(App.Name);
			// A database without users (a new one, or one made before there were users) gets the
			// system user with base. Until it exists, what is made names no one as its maker.
			const bool bNoUsers = App.Name == "base" && NeedsBaseUsers(AppEnv); // untested (without "App.Name == "base""): by the time another app is set up, base has made the users
			// untested (without "!bNoUsers"; without "!What.Fresh.count(App.Name)"): only an old database has no users; Fresh apps are new
			if (!bNew && !bOlder && (!What.Upgrade.contains(App.Name)) && (!What.Fresh.contains(App.Name)) && !bNoUsers && !bAgain)
			{
				// untested (always so): every other app that is passed over has this server's build noted already
				if (What.BuildUnnoted.contains(App.Name))
				{
					Env.Store().KeepAppBuild(App.Name, BuildOf(App)); // access: none, the system notes how the app was set up
				}
				return;
			}
			if (bNoUsers)
			{
				Env.SetWho(FPrincipal{.Uid = 0, .bSystem = true});
			}
			const FRegistry* Before = What.bBeforeIsNow && bOlder ? nullptr : What.Before;
			if (bAgain)
			{
				Before = Env.ModelRegistry.get();
			}
			FillDefaults(Env, App.Name, Defaults);
			if (bOlder)
			{
				RunSteps(Env, App, Had->Version);
			}
			FillComputed(Env, App.Name, Before, Computed);
			LoadWhatItBrings(App, bNew || What.Fresh.contains(App.Name));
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
			if ((What.Fresh.contains(App.Name)) || bNew)
			{
				RunHooks(Env, App, ST_HOOK_INSTALL);
			}
		}

		void FAppSync::LoadWhatItBrings(const FAppDef& App, bool bNew)
		{
			FDataLoad Load(Env, App.Name);
			Load.NoteMadeIn(Made);
			if (!bNew)
			{
				Load.KeepWhatIsThere(Defaults.Known);
			}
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
			const bool bFrontPage = std::ranges::any_of(App.Routes, [](const FRouteDef& Route) noexcept
			{ return HasFlag(Route.Flags, ST_ROUTE_FRONT_PAGE); });
			const FVals Values = AppEnv.Vals({{"name", App.Name}, {"shortdesc", App.Summary}, {"summary", App.Summary}, {"state", "installed"}, {"latest_version", App.Version}, {"front_page", bFrontPage}});
			if (Had == nullptr)
			{
				Base::Create(Modules, Values);
			}
			else
			{
				Base::Write(Modules.Browse({Had->Id}), Values);
			}
			Env.Store().KeepAppBuild(App.Name, BuildOf(App)); // access: none, the system notes how the app was set up
		}

		void FAppSync::ListOthers(const FDatabase& Database)
		{
			for (const FAppDef* App : TheRuntime().Apps.Mounted())
			{
				if ((Installed.contains(App->Name)) || (Database.Off.contains(App->Name))) // switched off: still installed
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

		// Every view that did not fit when it was loaded has to fit now.
		void RequireViewsFit(FEnv& Env, const std::vector<FUnfitView>& Unfit)
		{
			const FRecordset Views = Strata::FEnv(Env.Raw())["ir.ui.view"];
			for (const FUnfitView& One : Unfit)
			{
				const FRecordset View = Views.Browse({One.View}).Exists();
				if (View.IsEmpty())
				{
					continue; // of the version before, and dropped with it
				}
				try
				{
					CheckView(View);
				}
				catch (const FError& Problem)
				{
					throw FError(One.From + Problem.what());
				}
			}
		}

		// The number the classes have once this is saved: another one where the other servers of the database have to take
		// something up. A mere start changes nothing for them, unless the apps declare something else in its records by now.
		// review: one that could not ask every app what it declares (Unread) starts without that, and by the number the others have
		int64_t NumberToSave(FEnv& Env, const FGiven& Given, const FSync& What)
		{
			const std::string Digest = FingerprintOf(Given);
			std::string Noted;
			const int64_t Now = Env.Store().ClassesNumberNow(Noted);
			const bool bOthers = !What.Fresh.empty() || !What.Upgrade.empty() || !What.Again.empty() || (Digest != Noted && Given.Unread.empty());
			return bOthers ? Env.Store().NewClassesNumber(Digest) : Now;
		}

	} // namespace

	void SyncApps(FDatabase& Database, const FAppsTurn& Turn, const std::vector<const FAppDef*>& Order, const FSync& What, const FColumnWork& Columns)
	{
		std::vector<FUnfitView> Unfit;
		FEnv Env(&Database);
		try
		{
			Env.Store().LiftTimeLimits(); // the turn lasts as long as the work, and so does the transaction the work is done in
			Database.ChangeColumns(Env.Store(), Columns.Changing);
			MarkChangedByPeople(Env); // before the steps and functions of an app write to anything
			FAppSync Sync(Env, Columns.Moved, What);
			Env.UnfitViews = &Unfit;
			for (const FAppDef* App : Order)
			{
				TakeOverRules(Env, RequirePointed(App));
			}
			for (const FAppDef* App : Order)
			{
				Sync.SetUp(RequirePointed(App));
			}
			ReflectDeclared(Env);
			FillDeclared(Env, What.Before);
			for (const FAppDef* App : Order)
			{
				const FAppDef& Tied = RequirePointed(App);
				TieOptional(FDataLoad(Env, Tied.Name), Tied);
			}
			NameShutRules(Env);
			Env.UnfitViews = nullptr;
			RequireViewsFit(Env, Unfit);
			for (size_t At = 0; What.bReady && At < Order.size(); ++At)
			{
				RunHooks(Env, RequirePointed(Order.at(At)), ST_HOOK_READY);
			}
			KeepPublicUserAsShipped(Env); // also where nothing was set up: a start is when what was written past the checks is found
			NoteLeftOutOfViews(Env);
			NoteLeftOutDeclared(Env, Database.Given);
			Sync.ListOthers(Database);
			// untested: the list of apps, read just above, sends it already; what is looked at below must not hang on that
			Flush(&Env); // what the steps and hooks wrote
			RequireValuesFit(Env.Store(), *Database.ModelRegistry, Columns.Moved, Database.NotAllThere());
			Database.NoteMovesDone(Env.Store(), Columns.Moved); // with the change: from now on the new columns hold what is newest
			RenewFieldNotes(Env.Store(), *Database.ModelRegistry, Columns.Moved, Database.NotAllThere());
			const int64_t Number = NumberToSave(Env, Database.Given, What);
			SaveChangeOfApps(Turn, Env, *Env.ModelRegistry, Number);
		}
		catch (...)
		{
			WithoutThrowing("taking back what was begun with the apps", [&Env]
			{ Env.Rollback(); });
			throw;
		}
		Database.FinishMoves(Columns.Moved, true);
	}

	void DropAppRecords(FEnv& Env, const FAppDef& App)
	{
		FDataLoad Load(Env, App.Name);
		const Strata::FEnv& AppEnv = Load.AppEnv();
		DropRules(Load, App);
		DropSettings(Env, App.Name);
		Load.DropUnseen(true);
		// Who ticked the app for an AI agent ticked this one, and not whatever is installed by that name later.
		Base::Unlink(Base::Search(AppEnv["res.users.agent.app"], FDomain{{.Field = "app", .OperatorCode = ST_EQ, .Value = App.Name}}));
		const FRecordset Row = Base::Search(AppEnv["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = App.Name}});
		if (!Row.IsEmpty())
		{
			Base::Write(Row, AppEnv.Vals({{"state", "uninstalled"}}));
		}
	}

} // namespace Strata::Core
