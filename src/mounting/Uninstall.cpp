// Uninstalling an app: what of it is in the database, and how that is deleted with it.
#include "mounting/Apps.h"
#include "mounting/FirstInstall.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"

#include "Strata/Host.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// The tables these classes keep records in, each with its columns; a relation's table has none listed.
		std::map<std::string, std::set<std::string>> ColumnsByTable(const FRegistry& Registry)
		{
			std::map<std::string, std::set<std::string>> Found;
			for (const auto& Model : Registry.AllModels())
			{
				if (Model->bAbstract)
				{
					continue;
				}
				std::set<std::string>& Columns = Found[Model->Table];
				for (const FField& Field : Model->Fields)
				{
					Columns.insert(Field.Column);         // one that is not stored has no column there, and nothing is deleted for it
					if (!Field.RelationTableName.empty()) // untested (always so): the name of no table would be in both sets of classes
					{
						Found[Field.RelationTableName];
					}
				}
			}
			return Found;
		}

		// The models that are in the one set of classes and not in the other, those that keep records.
		std::vector<const FModelClass*> ModelsOnlyIn(const FRegistry& With, const FRegistry& Without)
		{
			std::vector<const FModelClass*> Found;
			for (const auto& Model : With.AllModels())
			{
				if (!Model->bAbstract && !Without.Get(Model->Name))
				{
					Found.push_back(Model.get());
				}
			}
			return Found;
		}

		// Some models are about another model, which they name: its own row in ir.model, screens and jobs people
		// made for it, external ids and the entries of people's inboxes, which name a record of it too. What is
		// about a model that goes is deleted: it would be of no use, or, when the app is installed again and the
		// numbers of its records start again, be about other records.
		void DeleteWhatIsAbout(const Strata::FEnv& AppEnv, const FRegistry& Staying, const std::vector<const FModelClass*>& Gone)
		{
			for (const auto& Model : Staying.AllModels())
			{
				if (Model->NameText == "res.users.agent.deed") // what an AI agent did there stays written down
				{
					continue;
				}
				if (Model->bAbstract) // untested (never so): no model that only others build on names another one
				{
					continue; // untested: as above
				}
				for (const char* NamesModel : {"model", "res_model"})
				{
					const int Index = Model->Find(FindPermanentName(NamesModel));
					// untested (< as <=; without "Model->Fields[static_cast<size_t>(Index)].Type != ST_F_CHAR"): the first field is the id, and no model here has another kind of field under these names
					if (Index < 0 || Model->Fields[static_cast<size_t>(Index)].Type != ST_F_CHAR)
					{
						continue;
					}
					for (const FModelClass* Left : Gone)
					{
						Base::Unlink(Base::Search(AppEnv[Model->NameText], FDomain{{NamesModel, ST_EQ, Left->NameText}}.WithArchived()));
					}
				}
			}
		}

		// References of models that stay to records of the models that go are emptied: the numbers of those records start
		// again when the app is installed again, and would be other ones. Nothing is told of it, as of a column that goes.
		void EmptyReferences(FEnv& Env, const FRegistry& Staying, const std::vector<const FModelClass*>& Gone)
		{
			for (const auto& Model : Staying.AllModels())
			{
				for (const FField& Field : Model->Fields)
				{
					if (Model->bAbstract || Field.Type != ST_F_REFERENCE || !Field.Stored() || Field.bInherited)
					{
						continue;
					}
					for (const FModelClass* Left : Gone)
					{
						FStoreTerm Names;
						Names.Column = Field.Column;
						Names.OperatorCode = ST_LIKE;
						// untested: "sale.order,5": without it more are read, and left alone below
						Names.Value = FVal::OfStr(Left->NameText + ",");
						// access: none, the app is uninstalled by the system, for everybody
						std::vector<st_id> Ids = Env.Store().Search(Model->Table, {Names}, FStorePage{});
						const std::vector<std::vector<FVal>> Held = Env.Store().Read(Model->Table, Ids, {Field.Column}); // access: as above
						size_t Place = 0;
						std::erase_if(Ids, [&](st_id)
						{
							FReferred To;
							return !FReferred::Parse(Held[Place++][0].StringValue, To) || To.Model != Left->NameText; // "other.sale.order,5"
						});
						Env.StoreToChange().Update(Model->Table, Ids, {{Field.Column, FVal{}}});
					}
				}
			}
		}

	} // namespace

	FStoredParts PartsOnlyIn(const FRegistry& With, const FRegistry& Without)
	{
		const std::map<std::string, std::set<std::string>> Staying = ColumnsByTable(Without);
		FStoredParts Parts;
		for (const auto& [Table, Columns] : ColumnsByTable(With))
		{
			const auto Stays = Staying.find(Table);
			if (Stays == Staying.end())
			{
				Parts.Tables.push_back(Table);
			}
			for (const std::string& Column : Columns)
			{
				if (Stays == Staying.end() || !Stays->second.count(Column))
				{
					Parts.Counters.push_back(CounterNameStart(Table, Column)); // an app installed again counts from the start
				}
				if (Stays != Staying.end() && !Stays->second.count(Column))
				{
					Parts.Columns.emplace_back(Table, Column);
				}
			}
		}
		return Parts;
	}

	void DeleteAppData(FEnv& Env, const FRegistry& With)
	{
		const Strata::FEnv AppEnv(&Env.Abi);
		const std::vector<const FModelClass*> Gone = ModelsOnlyIn(With, *Env.ModelRegistry);
		DeleteWhatIsAbout(AppEnv, *Env.ModelRegistry, Gone);
		EmptyReferences(Env, *Env.ModelRegistry, Gone);
		Env.Store().DeleteStored(PartsOnlyIn(With, *Env.ModelRegistry));
	}

} // namespace Strata::Core

namespace Strata::Host
{

	using namespace Strata::Core;

	// Refuses an app that cannot be uninstalled: base, one that is not installed, one that others need.
	static void RequireRemovable(const FMountedApps& Apps, const FDatabase& Database, const std::string& App)
	{
		if (App == "base")
		{
			throw FError("the base app cannot be removed");
		}
		if (!Database.Installed.count(App))
		{
			throw FError("app '" + App + "' is " + (Database.Off.count(App) ? "switched off: switch it on first" : "not installed"));
		}
		std::set<std::string> Others = Database.Installed;
		Others.insert(Database.Off.begin(), Database.Off.end()); // a switched-off app still needs what it needs
		for (const std::string& Other : Others)
		{
			const FAppDef* const Mounted = Apps.Find(Other);
			const std::vector<std::string> Needs = Mounted ? Mounted->Depends : std::vector<std::string>();
			if (std::find(Needs.begin(), Needs.end(), App) != Needs.end())
			{
				throw FError("app '" + App + "' is still needed by '" + Other + "'");
			}
		}
	}

	namespace
	{
		// What an app added to models that stay: each field of its own there, with how many records have a value in it.
		void AddFieldsThatGo(Core::FEnv& Env, const FRegistry& With, const FRegistry& Without, std::vector<FDeletedRecords>& Deleted)
		{
			const FStoredParts Parts = PartsOnlyIn(With, Without);
			const std::set<std::pair<std::string, std::string>> Going(Parts.Columns.begin(), Parts.Columns.end());
			for (const auto& Model : With.AllModels())
			{
				for (const FField& Field : Model->Fields)
				{
					if (Field.bInherited || !Field.Stored() || IsMany(Field.Type) || !Going.count({Model->Table, Field.Column}))
					{
						continue;
					}
					FStoreTerm HasValue; // "is not nothing"
					HasValue.Column = Field.Column;
					HasValue.OperatorCode = ST_NE;
					// access: none, how many values go is for the administrator who removes the app
					const int64_t Count = Env.Store().Count(Model->Table, {HasValue});
					const std::string Of = Model->Description.empty() ? Model->NameText : Model->Description;
					if (Count > 0)
					{
						Deleted.push_back({Model->NameText + "." + NameToText(Field.Name), (Field.Label.empty() ? NameToText(Field.Name) : Field.Label) + " (" + Of + ")", Count});
					}
				}
			}
		}

		// The records of models that stay which are about a record of a model that goes, as its files and messages are:
		// DeleteWhatIsAbout deletes them. What only describes the model itself (its screens, its ids) is not people's work.
		void AddWhatIsAbout(Core::FEnv& Env, const FRegistry& Staying, const std::vector<const FModelClass*>& Gone, std::vector<FDeletedRecords>& Deleted)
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
					const int Index = Model->Find(FindPermanentName(NamesModel));
					for (size_t At = 0; Index >= 0 && At < Gone.size(); ++At)
					{
						FStoreTerm Names;
						Names.Column = Model->Fields[static_cast<size_t>(Index)].Column;
						Names.OperatorCode = ST_EQ;
						Names.Value = FVal::OfStr(Gone[At]->NameText);
						Count += Env.Store().Count(Model->Table, {Names}); // access: none, as above
					}
				}
				if (Count > 0)
				{
					Deleted.push_back({Model->NameText, Model->Description.empty() ? Model->NameText : Model->Description, Count});
				}
			}
		}
	} // namespace

	bool WhatUninstallDeletes(const std::string& App, std::vector<FDeletedRecords>& Deleted, std::string& ErrorText)
	{
		try
		{
			FRuntime& Runtime = TheRuntime();
			const std::unique_lock Lock(Runtime.Mutex);
			FDatabase& Database = Runtime.OwningDatabase();
			RequireRemovable(Runtime.Apps, Database, App);
			std::set<std::string> Staying = Database.Installed;
			Staying.erase(App);
			const std::shared_ptr<FRegistry> Without = MakeRegistry(Staying);
			Core::FEnv Env(&Database);
			for (const FModelClass* Model : ModelsOnlyIn(*Database.ModelRegistry, *Without))
			{
				// access: none, how many records go is for the administrator who removes the app
				Deleted.push_back({Model->NameText, Model->Description.empty() ? Model->NameText : Model->Description, Env.Store().Count(Model->Table, {})});
			}
			AddFieldsThatGo(Env, *Database.ModelRegistry, *Without, Deleted);
			AddWhatIsAbout(Env, *Without, ModelsOnlyIn(*Database.ModelRegistry, *Without), Deleted);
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
			const std::unique_lock Lock(Runtime.Mutex);
			FDatabase& Database = Runtime.OwningDatabase();
			RequireRemovable(Runtime.Apps, Database, App);
			const std::set<std::string> Before = Database.Installed;
			std::set<std::string> Staying = Before;
			Staying.erase(App);
			{
				// The app's own hook and the deleting of its data are one transaction: when either fails
				// the app is as it was, with all it had. The hook works with the classes the app is part
				// of, which this environment keeps; what follows works without them.
				Core::FEnv WithApp(&Database);
				const std::shared_ptr<FRegistry> Full = Database.ModelRegistry;
				try
				{
					Database.Rebuild(Staying);
					RunHooks(WithApp, *Runtime.Apps.Find(App), ST_HOOK_UNINSTALL);
					Core::FEnv Without(&Database);
					WorkInTransactionOf(WithApp, Without, [&]
					{
						DeleteAppData(Without, *Full);
						DropAppRecords(Without, *Runtime.Apps.Find(App)); // what its data files put in models that stay
						KeepPublicUserAsShipped(Without);                 // what its hook gave the public user, as after any hook
					});
					WithApp.Commit();
				}
				catch (...)
				{
					WithApp.Rollback();
					Database.Rebuild(Before);
					throw;
				}
			}
			Database.Connections.NoteTablesGone(); // an app that comes back, or another one, may make the same tables with other columns
			if (Runtime.Apps.Newer().count(App))
			{ // nothing runs on the older one any more
				Runtime.Apps.TakeNewer(App);
			}
			return true;
		}
		catch (const std::exception& Exception)
		{
			ErrorText = Exception.what();
			return false;
		}
	}

} // namespace Strata::Host
