// Asks the apps of a database what they declare out of its records, and puts it into their classes.
#include "mounting/DeclareHooks.h"

#include "basics/AppHandles.h"
#include "basics/OutsideText.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "models/Declared.h"
#include "models/Definitions.h"
#include "models/Registry.h"
#include "mounting/Apps.h"
#include "mounting/AppsTurn.h"
#include "mounting/FieldNotes.h"
#include "mounting/LeftOutOfViews.h"
#include "mounting/OpenDefinition.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include <Strata/Sdk.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// The most parts left out that are told one by one.
		constexpr size_t MostTold = 20;
		// How long one app may take to say what it declares: the database waits, and with it everybody who works there.
		constexpr std::chrono::minutes MostTimeToSay{1};

		// What one app declares now. Throws when it cannot say all of it: half of it would look as if the rest were gone.
		std::shared_ptr<const FAppDef> AskOne(FDatabase& Database, const std::shared_ptr<FRegistry>& Plain, const FAppDef& App, FEnv* Around)
		{
			const auto Parts = std::make_shared<FAppDef>(); // not the app's own: other requests read that one, and other servers compare it
			Parts->Name = App.Name;
			Parts->Version = App.Version;
			const FWorkMeasure Measure(FWorkMeasure::AtMost(MostTimeToSay));
			const FOpenDefinition Open(*Parts, FOpenDefinition::EAsked::Records);
			FEnv Env(&Database, Plain); // goes without a commit
			const auto Ask = [&]
			{
				Env.bOnlyLooks = Env.bSavesNothing = true;
				Env.Transaction.LimitTime(NumberAs<int>(std::chrono::milliseconds(MostTimeToSay).count()));
				for (const st_declare_fn Function : App.FromRecords)
				{
					RequirePointed(Function)(Env.Raw(), AppSide<st_appdef>(Parts.get()));
					if (Env.Abi.error != 0U)
					{
						Env.Abi.error = 0;
						throw FError(Env.Error);
					}
					if (!Parts->Error.empty())
					{
						throw FError(Parts->Error);
					}
				}
			};
			if (Around == nullptr)
			{
				Ask();
			}
			else
			{
				WorkAsSystemIn(*Around, Env, [&] // it asks, as it does elsewhere, and not whoever works in `Around`
				{
					const uint32_t Before = Env.Savepoint();
					Ask();
					Env.SavepointEnd(Before, false); // what it wrote goes, as it does with an environment of its own
				});
			}
			for (FModelDef& Made : Parts->Models)
			{
				Made.bFromRecords = true;
			}
			return Parts;
		}
	} // namespace

	// review: that what an app cannot say now never counts as gone: Unread is asked wherever something missing would be let go
	FGiven AskForDeclared(FDatabase& Database, const std::shared_ptr<FRegistry>& Plain, FEnv* Around)
	{
		FGiven Out;
		for (const FAppDef* const App : RequirePointed(Plain.get()).AllApps())
		{
			const FAppDef& Asked = RequirePointed(App);
			if (Asked.FromRecords.empty())
			{
				continue;
			}
			try
			{
				Out.Sets.push_back({.App = Asked.Name, .Parts = AskOne(Database, Plain, Asked, Around)});
			}
			catch (const std::exception& Problem)
			{
				Out.Unread.insert(Asked.Name);
				Out.WhyUnread[Asked.Name] = Detail::IsFault(&Problem) ? "the server's log says why" : PlainText(Problem.what(), EReader::Page);
				const auto Before = std::ranges::find(Database.Given.Sets, Asked.Name, &FDeclared::App);
				const bool bKnown = Before != Database.Given.Sets.end();
				if (bKnown)
				{
					Out.Sets.push_back(*Before);
				}
				WriteToServerLog("app '" + Asked.Name + "': the fields and models made in this database could not be read, and " +
				                 (bKnown ? "stay as they were read before" : "are missing until they can be; what they hold stays") + ": " + ForLog(Problem));
			}
		}
		return Out;
	}

	FGiven DeclaredOf(const FGiven& Given, const std::set<std::string>& Apps)
	{
		FGiven Out;
		for (FDeclared One : Given.Sets)
		{
			One.bNamesOnly = !Apps.contains(One.App);
			Out.Sets.push_back(std::move(One));
		}
		std::ranges::set_intersection(Given.Unread, Apps, std::inserter(Out.Unread, Out.Unread.end()));
		return Out;
	}

	bool DeclaresAnything(const FGiven& Given) noexcept
	{
		return std::ranges::any_of(Given.Sets, [](const FDeclared& One) noexcept
		{ return !One.bNamesOnly && !One.Parts->Models.empty(); });
	}

	namespace
	{
		// Notes with what was declared which fields cannot be in their places; false when all of it was noted before.
		bool NoteUnfit(FGiven& Given, const std::vector<FLeftOut>& Unfit)
		{
			bool bNew = false;
			for (const FLeftOut& One : Unfit)
			{
				const auto Set = std::ranges::find(Given.Sets, One.App, &FDeclared::App);
				if (Set != Given.Sets.end() && Set->Unfit.emplace(std::pair(One.Model, One.Field), One.Why).second)
				{
					bNew = true;
				}
			}
			return bNew;
		}

		void TellLeftOut(const FGiven& Given)
		{
			for (size_t At = 0; At < std::min(Given.LeftOut.size(), MostTold); ++At)
			{
				const FLeftOut& One = Given.LeftOut.at(At);
				WriteToServerLog("app '" + One.App + "': '" + One.Model + (One.Field.empty() ? "" : "." + One.Field) + "', made in this database, is left out: " + One.Why);
			}
			if (Given.LeftOut.size() > MostTold) // untested: only what the log says
			{
				WriteToServerLog("and " + std::to_string(Given.LeftOut.size() - MostTold) + " more parts made in this database are left out");
			}
		}

		// Whether these are what is in use, with nothing that waits for something to change.
		bool AreInUse(const FGiven& Now, const FGiven& InUse)
		{
			return InUse.LeftOut.empty() && Now.Unread == InUse.Unread && std::ranges::equal(Now.Sets, InUse.Sets, DeclareTheSame);
		}

		bool AsksRecords(const std::vector<const FAppDef*>& Apps)
		{
			return std::ranges::any_of(Apps, [](const FAppDef* App)
			{ return !RequirePointed(App).FromRecords.empty(); });
		}

		// Makes the classes anew, with what is declared now where that is known, and gives the new parts their rows and values.
		void TakeUp(FDatabase& Database, const FAppsTurn& Turn, const std::vector<const FAppDef*>& Order, const FGiven* Now)
		{
			const FGiven Before = Database.Given;
			const std::shared_ptr<FRegistry> ClassesBefore = Database.ModelRegistry;
			const std::set<std::string> Same = Database.Installed;
			FColumnWork Columns;
			try
			{
				Database.Rebuild(Same, Columns, Now);
				FSync What;
				What.Before = ClassesBefore.get();
				SyncApps(Database, Turn, Order, What, Columns);
			}
			catch (...) // untested: no test makes PostgreSQL unreachable just here
			{
				Database.GoBack(Same, Before, *ClassesBefore, Columns.Moved);
				throw;
			}
		}

		// Does this after a change of apps that stays as it is, whatever becomes of this.
		template <class F>
		void AfterTheChange(const F& Work)
		{
			try
			{
				Work();
			}
			catch (const std::exception& Problem) // untested: as above
			{
				WriteToServerLog("the apps are changed, but what they declare in this database could not be taken up anew; the next start does: " + ForLog(Problem));
			}
		}
	} // namespace

	std::shared_ptr<FRegistry> AddFitting(IStore& Store, const FRegistry& Plain, FGiven& Given)
	{
		const std::vector<FFieldNote> Notes = Store.LoadFieldNotes(); // access: none, what fields the apps had; no model reaches it
		for (FDeclared& One : Given.Sets)
		{
			One.Unfit.clear(); // of another time
			One.Noted.clear();
			for (const FFieldNote& Note : Notes)
			{
				if (Note.App == One.App)
				{
					One.Noted.insert({{Note.Model, Note.Field}, {Note.Model, ""}});
				}
			}
		}
		for (;;)
		{
			FFitted Fitted = FitDeclared(Plain, Given.Sets);
			if (!NoteUnfit(Given, DeclaredThatDoNotFit(Store, RequirePointed(Fitted.Classes.get())))) // each time round one more is left out
			{
				Given.LeftOut = std::move(Fitted.LeftOut);
				TellLeftOut(Given);
				return std::move(Fitted.Classes);
			}
		}
	}

	void NoteLeftOutDeclared(FEnv& Env, const FGiven& Given)
	{
		std::map<std::string, std::string> Words;
		for (const FLeftOut& One : Given.LeftOut)
		{
			std::string& Text = Words[One.App + "," + One.Model];
			if (Text.empty())
			{
				Text = FLocText::Format(NSLOCTEXT("Base", "DeclaredLeftOut", "What was made in this database for '{0}' is left out where it does not fit, and what it holds is kept:"), One.Model);
			}
			Text += " " + (One.Field.empty() ? One.Model : One.Field) + " (" + One.Why + ").";
		}
		for (const std::string& App : Given.Unread)
		{
			Words[App] = FLocText::Format(NSLOCTEXT("Base", "DeclaredUnread", "The fields and models made in this database with the app '{0}' could not be read. What they hold is kept; the server's log says why."), App);
		}
		SettleNotices(Strata::FEnv(&Env.Abi), "declared", std::move(Words));
	}

	void AskAnew(FDatabase& Database, const FAppsTurn& Turn, const std::vector<const FAppDef*>& Order)
	{
		if (AsksRecords(Order)) // untested (always so): the same classes would only be made once more
		{
			AfterTheChange([&]
			{ TakeUp(Database, Turn, Order, nullptr); });
		}
	}

	void AskAfterSetUp(FDatabase& Database, const FAppsTurn& Turn, const std::vector<const FAppDef*>& Order)
	{
		if (!AsksRecords(Order)) // untested (never so): nobody would be asked
		{
			return;
		}
		AfterTheChange([&]
		{
			const FGiven Now = AskForDeclared(Database, MakeRegistry(Database.Installed));
			if (!AreInUse(Now, Database.Given))
			{
				TakeUp(Database, Turn, Order, &Now);
			}
		});
	}

	std::shared_ptr<FRegistry> ClassesWith(const std::set<std::string>& Apps, const FGiven& Given)
	{
		std::shared_ptr<FRegistry> Plain = MakeRegistry(Apps);
		const FGiven Theirs = DeclaredOf(Given, Apps);
		return DeclaresAnything(Theirs) ? FitDeclared(*Plain, Theirs.Sets).Classes : Plain;
	}
} // namespace Strata::Core
