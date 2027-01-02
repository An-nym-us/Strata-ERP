// The model classes of the open database, built anew when its apps change, and the tables brought in line with them.
#include "models/Tables.h"
#include "Strata/Sdk.h"
#include "basics/OutsideText.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "mounting/AppOrder.h"
#include "mounting/AppRules.h"
#include "mounting/Apps.h"
#include "mounting/AppsTurn.h"
#include "mounting/DeclareHooks.h"
#include "mounting/DeclaredDigest.h"
#include "mounting/FieldNotes.h"
#include "mounting/Runtime.h"
#include "records/Connections.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iterator>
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

		// The rows of ir.model for the models there are now. Such a model runs whoever named its row first: without the row the app
		// that has it now could not be set up, as it would make a second one (1121, Purchase switched off).
		std::set<std::pair<std::string, int64_t>> RowsOfModels(IStore& Store, const FRegistry& Next)
		{
			std::set<std::pair<std::string, int64_t>> Out;
			const FModelClass& Models = RequirePointed(Next.Get(MakePermanentName("ir.model")));
			const std::vector<st_id> Ids = Store.Search(Models.Table, {}, {}); // access: none, the system reads which models there are
			const std::vector<std::vector<FVal>> Rows = Store.Read(Models.Table, Ids, {"model"});
			for (size_t Index = 0; Index < Rows.size(); ++Index)
			{
				if (!Rows.at(Index).empty() && Next.Get(FindPermanentName(Rows.at(Index).at(0).Text())) != nullptr)
				{
					Out.emplace("ir.model", Ids.at(Index));
				}
			}
			return Out;
		}

		// The records that a running app's files take over from another app (formerly="app.id"): they are its own from now on, also
		// where the app they come from is switched off.
		std::set<std::pair<std::string, int64_t>> RecordsTakenOver(IStore& Store, const FModelClass& ExternalIds, const FAppDef& App)
		{
			std::set<std::pair<std::string, int64_t>> Out;
			for (const std::string& Id : FormerIds(App))
			{
				const size_t DotAt = Id.find('.');
				FStoreTerm OfApp;
				OfApp.Column = "module";
				OfApp.OperatorCode = ST_EQ;
				OfApp.Value = FVal::OfStr(Id.substr(0, DotAt));
				FStoreTerm Named = OfApp;
				Named.Column = "name";
				Named.Value = FVal::OfStr(Id.substr(DotAt + 1));
				// access: none, the system reads which records the apps made
				for (const std::vector<FVal>& Row : Store.Read(ExternalIds.Table, Store.Search(ExternalIds.Table, {OfApp, Named}, {}), {"model", "res_id"}))
				{
					if (Row.size() == 2 && !Row.at(1).IsNull())
					{
						Out.emplace(Row.at(0).Text(), Row.at(1).IntValue);
					}
				}
			}
			return Out;
		}

		// The record rules of switched-off apps that their code has no more, while another app runs the model they are about: as one
		// of an app that runs, such a rule stays shut (AppRules.h). Out of sight, the roles that have it would see every record. Not
		// a global one, which holds for nobody by choice: the rules of the app that has the model now do.
		std::set<std::pair<std::string, int64_t>> ShutRules(IStore& Store, const FRegistry& Next, const std::set<std::string>& Off, const std::set<std::pair<std::string, int64_t>>& ModelsThatRun)
		{
			const FModelClass& ExternalIds = RequirePointed(Next.Get(MakePermanentName("ir.model.data")));
			const FModelClass& Rules = RequirePointed(Next.Get(MakePermanentName("ir.rule")));
			std::vector<st_id> Undeclared;
			for (const std::string& Name : Off)
			{
				const FAppDef* const App = TheRuntime().Apps.Find(Name);
				if (App == nullptr)
				{
					continue; // nobody knows what it declares
				}
				FStoreTerm OfApp;
				OfApp.Column = "module";
				OfApp.OperatorCode = ST_EQ;
				OfApp.Value = FVal::OfStr(Name);
				FStoreTerm OfRules = OfApp;
				OfRules.Column = "model";
				OfRules.Value = FVal::OfStr("ir.rule");
				// access: none, the system reads which records the apps made
				for (const std::vector<FVal>& Row : Store.Read(ExternalIds.Table, Store.Search(ExternalIds.Table, {OfApp, OfRules}, {}), {"name", "res_id"}))
				{
					if (Row.size() == 2 && !Row.at(1).IsNull() && !DeclaresRule(*App, Row.at(0).Text()))
					{
						Undeclared.push_back(Row.at(1).IntValue);
					}
				}
			}
			std::set<std::pair<std::string, int64_t>> Out;
			const std::vector<std::vector<FVal>> Rows = Store.Read(Rules.Table, Undeclared, {"global", "model_id"}); // access: none, as above
			for (size_t Index = 0; Index < Rows.size(); ++Index)
			{
				const std::vector<FVal>& Row = Rows.at(Index);
				if (Row.size() == 2 && Row.at(0).IntValue == 0 && ModelsThatRun.contains({"ir.model", Row.at(1).IntValue}))
				{
					Out.emplace("ir.rule", Undeclared.at(Index));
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
			std::set<std::pair<std::string, int64_t>> Staying = RowsOfModels(Store, Next);
			Staying.merge(ShutRules(Store, Next, Off, Staying));
			for (const FAppDef* App : Next.AllApps())
			{
				Running.insert(RequirePointed(App).Name);
				Staying.merge(RecordsTakenOver(Store, *ExternalIds, RequirePointed(App)));
			}
			Staying.merge(RecordsOf(Store, *ExternalIds, Running));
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
			if (!bOutOfUse || NotAllThere().empty())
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
		EnsureColumns(Store, *ModelRegistry, nullptr, Renamed);
		EnsureRules(Store, *ModelRegistry, {});
		Connections.NoteTablesGone(); // this connection as well, should it all be taken back
	}

	void FDatabase::RequireValuesFit(IStore& Store) const
	{
		Core::RequireValuesFit(Store, *ModelRegistry, Moved, NotAllThere());
	}

	std::set<std::pair<std::string, std::string>> FDatabase::PlacesKnown(IStore& Store) const
	{
		return Core::PlacesKnown(Store, Moved);
	}

	void FDatabase::RenewFieldNotes(IStore& Store) const
	{
		Core::RenewFieldNotes(Store, *ModelRegistry, Moved, NotAllThere());
	}

	// review: a column of the declaring app's own that is to change its sort still holds the old one as the app is asked, so an
	// upgrade that changes such a column reads nothing until the next start
	FDatabase::FMadeClasses FDatabase::MakeClasses(const std::set<std::string>& Want, const FGiven* Kept)
	{
		IStore& Store = Connections.LiveSchema(); // it may have waited for days since the last change of apps
		// Asked before anything the classes are made from: should that change meanwhile, they are taken for older than they are,
		// and made once more. What is taken back, or built upon what was, stays by the number it had until it is saved.
		const int64_t Number = (Kept != nullptr && ModelRegistry) ? ModelRegistry->NumberInDatabase() : Store.ClassesNumberNow();
		FinishMoves(false); // of a change of apps that failed
		NoteColumnsOfBefore(Store);
		std::shared_ptr<FRegistry> Next = MakeRegistry(Want);
		RequirePlacesFree(Store, *Next);
		Changing = WorkOutColumnChanges(Store, *Next); // before anything is touched: it refuses what would lose a value
		EnsureColumns(Store, *Next, nullptr, Moved);
		MarkOffRecords(Store, *Next, Off);
		FGiven Declared = (Kept == nullptr) ? AskForDeclared(*this, Next) : DeclaredOf(*Kept, Want);
		if (DeclaresAnything(Declared))
		{
			const std::shared_ptr<FRegistry> Plain = std::exchange(Next, AddFitting(Store, *Next, Declared));
			Changing = WorkOutColumnChanges(Store, *Next);
			EnsureColumns(Store, *Next, Plain.get(), Moved);
			MarkOffRecords(Store, *Next, Off);
		}
		std::set<std::string> Later;
		for (const FColumnChange& Change : Changing)
		{
			Later.insert(Change.Table);
		}
		EnsureRules(Store, *Next, Later);
		Next->ConnectApps();
		Next->NoteNumberInDatabase(Number);
		return {.Registry = std::move(Next), .Given = std::move(Declared)};
	}

	void FDatabase::Rebuild(const std::set<std::string>& Want, const FGiven* Kept)
	{
		FMadeClasses Next = MakeClasses(Want, Kept);
		std::set<std::string> Staying = Want; // a switched-off app stays installed
		Staying.insert(Off.begin(), Off.end());
		Connections.Schema().SaveApps(Staying);
		UseClasses(std::move(Next), Want);
	}

	// New ones, and not `Before` itself: that one names those after it as its successors, and would come after itself.
	FDatabase::FMadeClasses FDatabase::ClassesAsBefore(const std::set<std::string>& Apps, const FGiven& Kept, const FRegistry& Before)
	{
		std::shared_ptr<FRegistry> Next = MakeRegistry(Apps);
		if (DeclaresAnything(Kept))
		{
			Next = FitDeclared(*Next, Kept.Sets).Classes; // what did not fit is still noted in it
		}
		for (const std::unique_ptr<FModelClass>& Model : Before.AllModels())
		{
			if (FModelClass* const Same = Next->Get(Model->Name); Same != nullptr)
			{
				Same->OffRecords = Model->OffRecords; // what switched-off apps put there stays out of sight
			}
		}
		Next->ConnectApps();
		Next->NoteNumberInDatabase(Before.NumberInDatabase());
		return {.Registry = std::move(Next), .Given = Kept};
	}

	// review: the list of apps in the database then still says what the change that failed wrote there: until the next start,
	// or the next look at what other servers changed, takes it up
	void FDatabase::GoBack(const std::set<std::string>& Apps, const FGiven& Kept, const FRegistry& Before)
	{
		try
		{
			Rebuild(Apps, &Kept);
		}
		catch (const std::exception& Problem)
		{
			UseClasses(ClassesAsBefore(Apps, Kept, Before), Apps);
			WriteToServerLog("a change of apps failed, and the database could not be asked as it was taken back: this server goes on with the apps it had. " + ForLog(Problem));
		}
	}

	namespace
	{
		// The rules of the classes get the names the database keeps them under, as whoever made them there was told: a rule that
		// is broken is then named alike by every server. Nothing is made, changed or made sure of.
		void ReadRuleNames(IStore& Store, const FRegistry& Registry)
		{
			for (const auto& Model : Registry.AllModels())
			{
				if (Model->bAbstract || Model->Rules.empty())
				{
					continue;
				}
				std::vector<FStoreConstraint> Rules;
				std::ranges::transform(Model->Rules, std::back_inserter(Rules), &FModelClass::FRule::Store);
				Rules = Store.EnsureConstraints(Model->Table, Rules, true);
				for (size_t At = 0; At < Rules.size(); ++At)
				{
					Model->Rules.at(At).Store.Name = Rules.at(At).Name;
				}
			}
		}

		// Throws where what the apps declare here is not what the server that changed them noted, or could not all be asked:
		// with other classes than that server's nobody is answered.
		void RequireSameDeclared(const FGiven& Declared, const std::string& Noted)
		{
			if (!Declared.Unread.empty())
			{
				throw FError("what " + AppsNamed(Declared.Unread) + " declares in this database could not be read here: the server's log says why");
			}
			if (!Noted.empty() && Noted != FingerprintOf(Declared)) // none is noted by a server of a build before this
			{
				throw FError("the models and fields made in this database are others here than at the server that changed the apps: start the server again that changed them last, or this one");
			}
		}
	} // namespace

	// Whoever changed the apps made the tables, links and notes: nothing of the database is touched here, whatever goes wrong.
	// review: that all a registry has from the database is read: the names of rules, the records out of sight, what is declared and where it does not fit
	void FDatabase::Follow(const std::set<std::string>& Want)
	{
		// Every request may hold a connection while it waits for this. An app that is asked what it declares opens an
		// environment on this thread, which waits for none either.
		const FConnectionTurn Beyond = Connections.TakeTurn(true);
		IStore& Store = Connections.LiveSchema();
		std::string Noted;
		const int64_t Number = Store.ClassesNumberNow(Noted); // before the rest, as in MakeClasses
		std::shared_ptr<FRegistry> Next = MakeRegistry(Want);
		MarkOffRecords(Store, *Next, Off);
		FGiven Declared = AskForDeclared(*this, Next);
		if (DeclaresAnything(Declared))
		{
			Next = AddFitting(Store, *Next, Declared);
			MarkOffRecords(Store, *Next, Off);
		}
		RequireSameDeclared(Declared, Noted);
		ReadRuleNames(Store, *Next);
		Next->ConnectApps();
		Next->NoteNumberInDatabase(Number);
		UseClasses({.Registry = std::move(Next), .Given = std::move(Declared)}, Want);
	}

	// Environments already open keep the old registry.
	void FDatabase::UseClasses(FMadeClasses Next, const std::set<std::string>& Want)
	{
		const std::shared_ptr<FRegistry> Before = std::exchange(ModelRegistry, std::move(Next.Registry));
		Given = std::move(Next.Given);
		FreeServicesGone(Before.get());
		Access.NoteChange(); // the models and the rules apps declare changed: every user's access is worked out again
		Installed = Want;
	}

} // namespace Strata::Core
