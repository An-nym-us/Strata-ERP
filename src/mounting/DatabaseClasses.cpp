// The model classes of the open database, built anew when its apps change, and the tables brought in line with them.
#include "models/Tables.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "mounting/AppOrder.h"
#include "mounting/AppsTurn.h"
#include "mounting/FieldNotes.h"
#include "mounting/Runtime.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// The records these apps have an external id for, each with the name of its model.
		std::set<std::pair<std::string, int64_t>> RecordsOf(IStore& Store, const FModelClass& ExternalIds, const std::set<std::string>& Apps)
		{
			FStoreTerm OfApps;
			OfApps.Group = FStoreTerm::Any;
			for (const std::string& App : Apps)
			{
				FStoreTerm One;
				One.Column = "module";
				One.OperatorCode = ST_EQ;
				One.Value = FVal::OfStr(App);
				OfApps.Parts.push_back(std::move(One));
			}
			std::set<std::pair<std::string, int64_t>> Out;
			// access: none, the system reads which records the apps made
			for (const std::vector<FVal>& Row : Store.Read(ExternalIds.Table, Store.Search(ExternalIds.Table, {OfApps}, {}), {"model", "res_id"}))
			{
				if (Row.size() == 2 && !Row.at(1).IsNull())
				{
					Out.emplace(Row.at(0).Text(), Row.at(1).IntValue);
				}
			}
			return Out;
		}

		// Notes on each model the records that switched-off apps' data files made in it.
		void MarkOffRecords(IStore& Store, const FRegistry& Next, const std::set<std::string>& Off)
		{
			// What switched-off apps' data files put in the models that stay (views that change other apps'
			// screens, menus, actions, jobs, records) is kept out of every search until they are back.
			const FModelClass* ExternalIds = Next.Get(MakePermanentName("ir.model.data"));
			if (Off.empty() || (ExternalIds == nullptr))
			{
				return;
			}
			// What an app that runs has an external id for as well is its record too, as the row of a model that both extend: that stays (956).
			std::set<std::string> Running;
			for (const FAppDef* App : Next.AllApps())
			{
				Running.insert(RequirePointed(App).Name);
			}
			const std::set<std::pair<std::string, int64_t>> Staying = RecordsOf(Store, *ExternalIds, Running);
			for (const auto& Record : RecordsOf(Store, *ExternalIds, Off))
			{
				FModelClass* Model = Next.Get(MakePermanentName(Record.first));
				if ((Model != nullptr) && Model != ExternalIds && !Staying.contains(Record))
				{
					Model->OffRecords.push_back(Record.second);
				}
			}
		}
	} // namespace

	std::shared_ptr<FRegistry> MakeRegistry(const std::set<std::string>& Apps)
	{
		auto Made = std::make_shared<FRegistry>();
		for (const FAppDef* AppDef : SetUpOrder(TheRuntime(), Apps))
		{
			Made->AddApp(RequirePointed(AppDef));
		}
		Made->Setup();
		return Made;
	}

	namespace
	{
		// In the rows of `Table`, of those with `Of` in `OfColumn` when that is given: `From` becomes `To` in `Column`.
		void WriteNewName(IStore& Store, const std::string& Table, const std::string& Column, const FMovedColumn& One, const char* OfColumn = nullptr, const std::string& Of = {})
		{
			std::vector<FStoreTerm> Terms;
			const auto Is = [&](const std::string& InColumn, const std::string& Value)
			{
				FStoreTerm Term;
				Term.Column = InColumn;
				Term.OperatorCode = ST_EQ;
				Term.Value = FVal::OfStr(Value);
				Terms.push_back(std::move(Term));
			};
			Is(Column, One.From);
			if (OfColumn != nullptr)
			{
				Is(OfColumn, Of);
			}
			// access: none, a change of apps gives a field another name for everybody
			Store.ForEachBatch(Table, Terms, [&](const std::vector<st_id>& Ids)
			{ Store.Update(Table, Ids, {{Column, FVal::OfStr(One.To)}}); });
		}

		// The rows that name a renamed field name it by its new name: a file the field it is in, and a record that is about one
		// field of another (FModelClass::AboutField, as a message that tells of a change) that field. With the old name nobody
		// would find the file, and nothing would say whom the message is hidden from.
		void WriteNewNames(IStore& Store, const FRegistry& Registry, const FMovedColumn& One)
		{
			for (const auto& Model : Registry.AllModels())
			{
				if (Model->bAbstract)
				{
					continue;
				}
				if (Model->Table == One.Table && std::ranges::any_of(Model->FileSlots, [&](uint32_t Slot)
				{ return Model->Fields.at(Slot).Column == One.To; }))
				{
					WriteNewName(Store, Registry.TableOf("ir.attachment"), "res_field", One, "res_model", Model->NameText);
				}
				const FField* const Link = (Model->AboutField != 0U) ? Model->ThroughLink() : nullptr;
				if ((Link != nullptr) && Link->LinkedModel->Table == One.Table)
				{
					WriteNewName(Store, Model->Table, Model->RequireField(Model->AboutField).Column, One);
				}
			}
		}
	} // namespace

	void FDatabase::NoteMovesDone(IStore& Store, const std::vector<FMovedColumn>& Done) const
	{
		Store.NoteMovesDone(Done);
		for (const FMovedColumn& One : Done)
		{
			WriteNewNames(Store, *ModelRegistry, One);
		}
	}

	// review: that the dropped column is always the one nobody writes any more: a server of the build before, an app switched off, a stop
	void FDatabase::FinishMoves(bool bDone)
	{
		FStoredParts Old;
		std::vector<FMovedColumn> InUse; // those whose old column goes
		for (const FMovedColumn& One : Moved)
		{
			const bool bOutOfUse = bDone || One.bOnlyOldLeft; // the one copied from; one in use is never taken away
			if (!bOutOfUse || Off.empty())
			{ // else it may be the field of a switched-off app, whose data stays: it goes once no app is switched off
				Old.Columns.emplace_back(One.Table, bOutOfUse ? One.From : One.To);
				if (bOutOfUse)
				{
					InUse.push_back(One);
				}
			}
		}
		Moved.clear();
		if (Old.Columns.empty())
		{
			return;
		}
		IStore* Store = nullptr;
		try
		{
			// untested (its place in here): no test makes PostgreSQL unreachable between the commit and this
			Store = &Connections.LiveSchema(); // the apps' own steps may have taken hours since it was used
			Store->Begin();                    // untested: only so that a failure leaves them all, and the wait for a table ends
			Store->LiftTimeLimits();
			Store->DeleteStored(Old);
			NoteMovesDone(*Store, InUse); // once more, for what a server of the build before wrote by the old names since
			Store->Commit();
		}
		catch (const std::exception& Problem)
		{
			if (Store != nullptr)
			{
				Store->Rollback(); // untested: left out, the next thing asked of it is refused
			}
			if (!bDone)
			{
				throw; // untested: a table that is worked on just as a change of apps that failed is taken back
			}
			// The change is lasting, and the notes say which column is in use: nothing of it is taken back for this.
			WriteToServerLog("the column a renamed field had before could not be taken away, and goes with the next change of apps or start: " + std::string(Problem.what()));
		}
		Connections.NoteTablesGone(); // untested: they may have looked at the table as it was, and plan for it once more
	}

	// review: another server that still runs the build before, between this commit and its taking the change up: what it reads and
	// writes. And whether a step or hook of an app reaches a changed table on a second connection, which would wait for this one
	void FDatabase::ChangeColumns(IStore& Store)
	{
		const std::vector<FColumnChange> Now = std::exchange(Changing, {});
		if (Now.empty()) // untested (never so): the tables would only be gone over once more
		{
			return;
		}
		MakeColumnChanges(Store, *ModelRegistry, Now);
		std::vector<FMovedColumn> Renamed; // none: that was done before
		EnsureTables(Store, *ModelRegistry, Renamed, {});
		Connections.NoteTablesGone(); // this connection as well, should it all be taken back
	}

	void FDatabase::RequireValuesFit(IStore& Store) const
	{
		Core::RequireValuesFit(Store, *ModelRegistry, Moved, Off);
	}

	void FDatabase::RenewFieldNotes(IStore& Store) const
	{
		Core::RenewFieldNotes(Store, *ModelRegistry, Moved, Off);
	}

	std::shared_ptr<FRegistry> FDatabase::MakeClasses(const std::set<std::string>& Want)
	{
		IStore& Store = Connections.LiveSchema(); // it may have waited for days since the last change of apps
		FinishMoves(false);                       // of a change of apps that failed
		const std::shared_ptr<FRegistry> Next = MakeRegistry(Want);
		Changing = WorkOutColumnChanges(Store, *Next); // before anything is touched: it refuses what would lose a value
		std::set<std::string> Later;
		for (const FColumnChange& Change : Changing)
		{
			Later.insert(Change.Table);
		}
		EnsureTables(Store, *Next, Moved, Later);
		MarkOffRecords(Store, *Next, Off);
		Next->ConnectApps();
		return Next;
	}

	void FDatabase::Rebuild(const std::set<std::string>& Want)
	{
		std::shared_ptr<FRegistry> Next = MakeClasses(Want);
		std::set<std::string> Staying = Want; // a switched-off app stays installed
		Staying.insert(Off.begin(), Off.end());
		Connections.Schema().SaveApps(Staying);
		UseClasses(std::move(Next), Want);
	}

	void FDatabase::Follow(const std::set<std::string>& Want)
	{
		UseClasses(MakeClasses(Want), Want);
	}

	// Environments already open keep the old registry.
	void FDatabase::UseClasses(std::shared_ptr<FRegistry> Next, const std::set<std::string>& Want)
	{
		const std::shared_ptr<FRegistry> Before = std::exchange(ModelRegistry, std::move(Next));
		FreeServicesGone(Before.get());
		Access.NoteChange(); // the models and the rules apps declare changed: every user's access is worked out again
		Installed = Want;
	}

} // namespace Strata::Core
