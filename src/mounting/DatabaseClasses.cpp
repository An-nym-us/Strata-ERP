// The model classes of the open database, built anew when its apps change, and the tables brought in line with them.
#include "basics/AppsChanged.h"
#include "models/Tables.h"
#include "mounting/AppOrder.h"
#include "mounting/Runtime.h"

namespace Strata::Core
{

	// Notes on each model the records that switched-off apps' data files made in it.
	static void MarkOffRecords(IStore& Store, const FRegistry& Next, const std::set<std::string>& Off)
	{
		// What switched-off apps' data files put in the models that stay (views that change other apps'
		// screens, menus, actions, jobs, records) is kept out of every search until they are back.
		const FModelClass* ExternalIds = Next.Get(MakePermanentName("ir.model.data"));
		if (!Off.empty() && ExternalIds)
		{
			FStoreTerm OffApps;
			OffApps.Group = FStoreTerm::Any;
			for (const std::string& App : Off)
			{
				FStoreTerm One;
				One.Column = "module";
				One.OperatorCode = ST_EQ;
				One.Value = FVal::OfStr(App);
				OffApps.Parts.push_back(std::move(One));
			}
			// access: none, the system reads which records switched-off apps made
			for (const std::vector<FVal>& Row : Store.Read(ExternalIds->Table, Store.Search(ExternalIds->Table, {OffApps}, {}), {"model", "res_id"}))
			{
				FModelClass* Model = Row.size() == 2 && !Row[1].IsNull() ? Next.Get(MakePermanentName(Row[0].Text())) : nullptr;
				if (Model && Model != ExternalIds)
				{
					Model->OffRecords.push_back(static_cast<st_id>(Row[1].IntValue));
				}
			}
		}
	}

	std::shared_ptr<FRegistry> MakeRegistry(const std::set<std::string>& Apps)
	{
		auto Made = std::make_shared<FRegistry>();
		for (const FAppDef* AppDef : SetUpOrder(TheRuntime(), Apps))
		{
			Made->AddApp(*AppDef);
		}
		Made->Setup();
		return Made;
	}

	void FDatabase::FinishMoves(bool bDone)
	{
		if (Moved.empty())
		{
			return;
		}
		FStoredParts Old;
		for (const FMovedColumn& One : Moved)
		{
			Old.Columns.emplace_back(One.Table, bDone || One.bOnlyOldLeft ? One.From : One.To); // one in use is never taken away
		}
		Moved.clear();
		IStore& Store = Connections.Schema();
		Store.Begin(); // untested: only so that a failure leaves them all, and the wait for a table ends
		try
		{
			Store.DeleteStored(Old);
			Store.Commit();
		}
		catch (...) // untested: a server that fails just then; both columns are then there, and the next start copies again
		{
			Store.Rollback(); // untested: as above
			throw;            // untested: as above
		}
		Connections.NoteTablesGone(); // untested: they may have looked at the table as it was, and plan for it once more
	}

	void FDatabase::Rebuild(const std::set<std::string>& Want)
	{
		IStore& Store = Connections.LiveSchema(); // it may have waited for days since the last change of apps
		FinishMoves(false);                       // of a change of apps that failed
		const std::shared_ptr<FRegistry> Next = MakeRegistry(Want);
		EnsureTables(Store, *Next, Moved);
		MarkOffRecords(Store, *Next, Off);
		// Everything succeeded: swap. Environments already open keep the old registry.
		Next->ConnectApps();
		std::set<std::string> Staying = Want; // a switched-off app stays installed
		Staying.insert(Off.begin(), Off.end());
		Store.SaveApps(Staying);
		const std::shared_ptr<FRegistry> Before = std::exchange(ModelRegistry, Next);
		FreeServicesGone(Before.get());
		Access.NoteChange(); // the models and the rules apps declare changed: every user's access is worked out again
		Installed = Want;
		AppsChanged::Tell(); // the others look; one that follows this tells too, and finds nothing new to do
	}

} // namespace Strata::Core
