// Uninstalling an app: what of it is in the database, and how that is deleted with it.
#include "basics/AppsChanged.h"
#include "Strata/Base.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/Registry.h"
#include "mounting/AppOrder.h"
#include "mounting/Apps.h"
#include "mounting/AppsTurn.h"
#include "mounting/DataThatGoes.h"
#include "mounting/DeclareHooks.h"
#include "mounting/DeclaredDigest.h"
#include "mounting/FieldNotes.h"
#include "mounting/FirstInstall.h"
#include "mounting/KeptData.h"
#include "mounting/LeftOutOfViews.h"
#include "mounting/MountedApps.h"
#include "mounting/PartsThatGo.h"
#include "mounting/Runtime.h"
#include "records/CurrentClasses.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include "Strata/Host.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	void DeleteAppData(FEnv& Env, const FRegistry& With, const std::string& App)
	{
		const Strata::FEnv AppEnv(&Env.Abi);
		const FWhatGoes Goes(With, *Env.ModelRegistry, App);
		FStoredParts Parts = Goes.Parts();
		const std::vector<FFieldNote> Kept = KeptThatGo(Env.Store().LoadFieldNotes(), App, Parts.Tables); // access: none, what the app's versions left goes with it
		std::vector<std::string> Gone = Goes.ModelNames();
		std::ranges::copy(ModelsKept(*Env.ModelRegistry, Kept), std::back_inserter(Gone));
		DeleteWhatIsAbout(AppEnv, *Env.ModelRegistry, Gone);
		for (const auto& [Model, Field] : Goes.FileFields())
		{ // without the field nobody would ever see them again, nor would they go before their record does
			UnlinkAll(AppEnv["ir.attachment"], FilesIn(Env.Store(), Model->NameText, Model->Table, Field->Column));
		}
		EmptyReferences(Env, *Env.ModelRegistry, Gone);
		static_cast<void>(DeletePlaces(Env, std::move(Parts), Kept)); // one that is in use otherwise stays, and so does its user
	}

} // namespace Strata::Core

namespace Strata::Host
{

	using namespace Strata::Core;

	namespace
	{
		// Refuses an app that cannot be uninstalled: base, one that is not installed, one that others need.
		void RequireRemovable(const FMountedApps& Apps, const FDatabase& Database, const std::string& App)
		{
			if (App == "base")
			{
				throw FError("the base app cannot be removed");
			}
			if (!Database.Installed.contains(App))
			{
				throw FError("app '" + App + "' is " + ((Database.Off.contains(App)) ? "switched off: switch it on first" : "not installed"));
			}
			std::set<std::string> Others = Database.Installed;
			Others.insert(Database.Off.begin(), Database.Off.end()); // a switched-off app still needs what it needs
			for (const std::string& Other : Others)
			{
				const FAppDef* const Mounted = Apps.Find(Other);
				const std::vector<std::string> Needs = (Mounted != nullptr) ? Mounted->Depends : std::vector<std::string>();
				if (std::ranges::find(Needs, App) != Needs.end())
				{
					throw FError(std::format("app '{}' is still needed by '{}'", App, Other));
				}
			}
		}
	} // namespace

	namespace
	{
		FDeletedRecords FieldThatGoes(const FModelClass& Model, const FField& Field, int64_t Count)
		{
			const std::string Of = Model.Description.empty() ? Model.NameText : Model.Description;
			return {.Model = Model.NameText + "." + NameToText(Field.Name), .Description = (Field.Label.empty() ? NameToText(Field.Name) : Field.Label) + " (" + Of + ")", .Count = Count};
		}

		// What an app added to models that stay: each field of its own there, with how many records have a value in it, and each
		// list of files, with how many are in it.
		void AddFieldsThatGo(Core::FEnv& Env, const FRegistry& With, const FWhatGoes& Goes, std::vector<FDeletedRecords>& Deleted)
		{
			const FStoredParts Parts = Goes.Parts();
			const std::set<std::pair<std::string, std::string>> Going(Parts.Columns.begin(), Parts.Columns.end());
			for (const auto& Model : With.AllModels())
			{
				for (const FField& Field : Model->Fields)
				{
					if (Field.bInherited || !Field.Stored() || IsMany(Field.Type) || (!Going.contains({Model->Table, Field.Column})))
					{
						continue;
					}
					FStoreTerm HasValue; // "is not nothing"
					HasValue.Column = Field.Column;
					HasValue.OperatorCode = ST_NE;
					// access: none, how many values go is for the administrator who removes the app
					const int64_t Count = Env.Store().Count(Model->Table, {HasValue});
					if (Count > 0)
					{
						Deleted.push_back(FieldThatGoes(*Model, Field, Count));
					}
				}
			}
			for (const auto& [Model, Field] : Goes.FileFields())
			{
				// access: as above
				const int64_t Count = IsMany(Field->Type) ? Base::SearchCount(Strata::FEnv(&Env.Abi)["ir.attachment"], FilesIn(Env.Store(), Model->NameText, Model->Table, Field->Column)) : 0;
				if (Count > 0)
				{
					Deleted.push_back(FieldThatGoes(*Model, *Field, Count));
				}
			}
		}

		// The records of models that stay which are about a record of a model that goes, as its files and messages are:
		// DeleteWhatIsAbout deletes them. What only describes the model itself (its screens, its ids) is not people's work.
		void AddWhatIsAbout(Core::FEnv& Env, const FRegistry& Staying, const std::vector<std::string>& Gone, std::vector<FDeletedRecords>& Deleted)
		{
			for (const auto& Model : Staying.AllModels())
			{
				const std::string& Name = Model->NameText; // the app's own screens and ids name a model too, and are no one's work
				if (Model->bAbstract || Model->Find(FindPermanentName("res_id")) < 0 || Name.starts_with("ir.actions.") || Name == "ir.model.data" || Name == "res.users.agent.deed")
				{
					continue;
				}
				int64_t Count = 0;
				for (const char* NamesModel : {"model", "res_model"})
				{
					const FField* const Field = Model->FieldNamed(FindPermanentName(NamesModel));
					for (size_t At = 0; (Field != nullptr) && At < Gone.size(); ++At)
					{
						FStoreTerm Names;
						Names.Column = Field->Column;
						Names.OperatorCode = ST_EQ;
						Names.Value = FVal::OfStr(Gone.at(At));
						Count += Env.Store().Count(Model->Table, {Names}); // access: none, as above
					}
				}
				if (Count > 0)
				{
					Deleted.push_back({.Model = Model->NameText, .Description = Model->Description.empty() ? Model->NameText : Model->Description, .Count = Count});
				}
			}
		}

		// Deletes what the app had, in the transaction its own hook ran in: `WithApp` still has its classes, `Database` works with
		// those that stay.
		void ClearWhatItHad(Core::FEnv& WithApp, FDatabase& Database, const FRegistry& Full, const FAppDef& App, const FColumnWork& Columns)
		{
			Core::FEnv Without(&Database);
			WorkInTransactionOf(WithApp, Without, [&]
			{
				Database.ChangeColumns(Without.Store(), Columns.Changing); // where the app had given a field another type
				DeleteAppData(Without, Full, App.Name);
				DropAppRecords(Without, App);     // what its data files put in models that stay
				KeepPublicUserAsShipped(Without); // what its hook gave the public user, as after any hook
				NoteLeftOutOfViews(Without);      // changes of screens that wrote of what it had
				RenewFieldNotes(Without.Store(), *Database.ModelRegistry, Columns.Moved, Database.NotAllThere());
			});
		}

		// What WhatUninstallDeletes gives, by the classes this server has.
		std::vector<FDeletedRecords> CountWhatGoes(const std::string& App)
		{
			std::vector<FDeletedRecords> Deleted;
			FRuntime& Runtime = TheRuntime();
			const std::scoped_lock<std::timed_mutex> Mine(Runtime.ClassesChange); // the apps and the classes are those of one moment
			const std::unique_lock<std::shared_mutex> Lock(Runtime.Mutex);
			FDatabase& Database = Runtime.OwningDatabase();
			RequireRemovable(Runtime.Apps, Database, App);
			std::set<std::string> Staying = Database.Installed;
			Staying.erase(App);
			const std::shared_ptr<FRegistry> Without = ClassesWith(Staying, Database.Given);
			Core::FEnv Env(&Database);
			const FWhatGoes Goes(*Database.ModelRegistry, *Without, App);
			for (const FModelClass* Model : Goes.Models())
			{
				// access: none, how many records go is for the administrator who removes the app
				Deleted.push_back({.Model = Model->NameText, .Description = Model->Description.empty() ? Model->NameText : Model->Description, .Count = Env.Store().Count(Model->Table, {})});
			}
			AddFieldsThatGo(Env, *Database.ModelRegistry, Goes, Deleted);
			const std::vector<FFieldNote> Kept = KeptThatGo(Env.Store().LoadFieldNotes(), App, Goes.Parts().Tables); // access: none, as above
			std::vector<std::string> Gone = Goes.ModelNames();
			std::ranges::copy(ModelsKept(*Database.ModelRegistry, Kept), std::back_inserter(Gone));
			AddWhatIsAbout(Env, *Without, Gone, Deleted);
			for (const FKeptData& Left : CountKept(Env, Kept, App, Goes.Parts().Tables))
			{
				Deleted.push_back({.Model = Left.Model + (Left.Field.empty() ? "" : "." + Left.Field), .Description = Left.Description, .Count = Left.Count});
			}
			return Deleted;
		}
	} // namespace

	bool WhatUninstallDeletes(const std::string& App, std::vector<FDeletedRecords>& Deleted, std::string& ErrorText)
	{
		try
		{
			AskWithCurrentClasses([&]
			{ Deleted = CountWhatGoes(App); });
			return true;
		}
		catch (const std::exception& Exception)
		{
			ErrorText = Exception.what();
			return false;
		}
	}

	bool Uninstall(const std::string& App, std::string& ErrorText)
	{
		try
		{
			FRuntime& Runtime = TheRuntime();
			const std::scoped_lock<std::timed_mutex> Mine(Runtime.ClassesChange);
			FDatabase& Database = Runtime.OwningDatabase();
			const FAppsTurn Turn(Database.Connections); // another server of the database does not change its apps meanwhile
			const std::unique_lock<std::shared_mutex> Lock(Runtime.Mutex);
			RefuseIfOthersChanged(Runtime, Database);
			RequireRemovable(Runtime.Apps, Database, App);
			const std::set<std::string> Before = Database.Installed;
			const FGiven Given = Database.Given;
			std::set<std::string> Staying = Before;
			Staying.erase(App);
			{
				// The app's own hook and the deleting of its data are one transaction: when either fails
				// the app is as it was, with all it had. The hook works with the classes the app is part
				// of, which this environment keeps; what follows works without them.
				Core::FEnv WithApp(&Database);
				const std::shared_ptr<FRegistry> Full = Database.ModelRegistry;
				FColumnWork Columns;
				try
				{
					Database.Rebuild(Staying, Columns, &Given); // what the others declared is not asked anew: one that could not say it now would lose it
					WithApp.Store().LiftTimeLimits();           // untested: for an app without a hook whose records alone take longer to delete than a limit allows
					RunHooks(WithApp, *Runtime.Apps.Find(App), ST_HOOK_UNINSTALL);
					ClearWhatItHad(WithApp, Database, *Full, *Runtime.Apps.Find(App), Columns);
					const int64_t Number = WithApp.Store().NewClassesNumber(FingerprintOf(Database.Given));
					SaveChangeOfApps(Turn, WithApp, *Database.ModelRegistry, Number);
				}
				catch (...)
				{
					WithApp.Rollback();
					Database.GoBack(Before, Given, *Full, Columns.Moved);
					throw;
				}
				Database.LeaveForNextChange(Columns.Moved);
			}
			AskAnew(Database, Turn, SetUpOrder(Runtime, Staying));
			Database.Connections.NoteTablesGone(); // an app that comes back, or another one, may make the same tables with other columns
			if (Runtime.Apps.Newer().contains(App))
			{ // nothing runs on the older one any more
				Runtime.Apps.TakeNewer(App);
			}
			AppsChanged::Tell(); // the others look once what changed is in the database (571)
			return true;
		}
		catch (const std::exception& Exception)
		{
			ErrorText = Exception.what();
			return false;
		}
	}

} // namespace Strata::Host
