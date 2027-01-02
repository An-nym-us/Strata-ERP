// Changing the classes of the database in one transaction, while servers work with it (ClassesChange.h).
#include "mounting/ClassesChange.h"
#include "Strata/Sdk.h"
#include "basics/AppsChanged.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"
#include "basics/WorkMeasure.h"
#include "models/Declared.h"
#include "models/Registry.h"
#include "mounting/AppOrder.h"
#include "mounting/AppRules.h"
#include "mounting/Apps.h"
#include "mounting/AppsTurn.h"
#include "mounting/ClassesTries.h"
#include "mounting/DataLoad.h"
#include "mounting/DeclareHooks.h"
#include "mounting/DeclaredDigest.h"
#include "mounting/FieldNotes.h"
#include "mounting/FirstInstall.h"
#include "mounting/LeftOutOfViews.h"
#include "mounting/NewFields.h"
#include "mounting/Runtime.h"
#include "records/ClassesAlone.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "records/NamedChanges.h"
#include "records/SavedWork.h"
#include "storage/Clashes.h"
#include "storage/PostgresConnection.h"
#include "storage/Store.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{
	const char* FClassesRefused::what() const noexcept
	{
		return FError::what();
	}

	const char* FClassesBusy::what() const noexcept
	{
		return FError::what();
	}

	FClassesChangeLimits& ClassesChangeLimits() noexcept
	{
		static constinit FClassesChangeLimits Limits;
		return Limits;
	}

	namespace
	{
		// The most parts that do not fit which one refusal names.
		constexpr size_t MostNamed = 5;

		// Throws where the app could not say what it declares, or declares something the classes cannot have that was not left out
		// before. Another app that cannot say it keeps what it had.
		void RequireAllFits(const std::string& App, const FGiven& Now, const FGiven& InUse)
		{
			if (Now.Unread.contains(App))
			{
				const auto Why = Now.WhyUnread.find(App);
				throw FClassesRefused("what '" + App + "' is to have made could not be read, so nothing was changed: " + (Why == Now.WhyUnread.end() ? "the server's log says why" : Why->second));
			}
			std::string Named;
			size_t Count = 0;
			for (const FLeftOut& One : Now.LeftOut)
			{
				const bool bKnown = std::ranges::any_of(InUse.LeftOut, [&](const FLeftOut& Was)
				{ return Was.App == One.App && Was.Model == One.Model && Was.Field == One.Field; });
				if (One.App != App || bKnown)
				{
					continue;
				}
				if (++Count <= MostNamed)
				{
					Named += " '" + One.Model + (One.Field.empty() ? "" : "." + One.Field) + "': " + One.Why + ".";
				}
			}
			if (Count > 0)
			{
				throw FClassesRefused("this does not fit, so nothing was changed." + Named + (Count > MostNamed ? " And " + std::to_string(Count - MostNamed) + " more." : ""));
			}
		}

		void RequireFewToFill(IStore& Store, const FRegistry& Next, const FRegistry& Before, int64_t Most)
		{
			if (Most > 0 && ValuesToFill(Store, Next, Before, Most) > Most)
			{
				throw FClassesRefused("the records that are there would get more than " + std::to_string(Most) + " values, which takes too long while everybody waits, so nothing was changed: have a background job do it");
			}
		}

		// What is over once nothing of the change is held any more but the turn of the apps, however it went.
		// review: a registry is told from another by its address alone in what was worked out for the users and is prepared on the
		// connections: the new one of a change that failed lives until ForgetPlans, so that no later one is taken for it
		class FAfterwards
		{
		public:
			FAfterwards(FDatabase& InDatabase, FClassesTry& InTry) noexcept
				: Database(InDatabase), Try(InTry)
			{
			}
			~FAfterwards()
			{
				WithoutThrowing("forgetting what was worked out for the classes of before", [this]
				{ Database.ForgetPlans(); });
				Made.reset();
				Try.Note(); // whoever has the turn next reads it
			}
			FAfterwards(const FAfterwards&) = delete;
			FAfterwards& operator=(const FAfterwards&) = delete;
			FAfterwards(FAfterwards&&) = delete;
			FAfterwards& operator=(FAfterwards&&) = delete;

			std::shared_ptr<FRegistry> Made{};

		private:
			FDatabase& Database;
			FClassesTry& Try;
		};

		// One change, from the first thing written to the commit, by whoever holds the turn of the apps and the classes alone.
		// review: app code runs in every part of this (Before, After, what declares, what is worked out, who follows a change) and
		// Runtime.Mutex is held in none: an app that has another environment made, or anything else of the host that takes Mutex,
		// is refused by FClassesAlone and waits for nobody. Nothing here asks for Mutex itself before the commit
		// review: a server's look at the database in another thread meanwhile (LookAtStoredApps) holds Mutex shared and waits for its
		// share of the classes until this is saved or taken back. Nobody asks for Mutex alone meanwhile, as that takes
		// ClassesChange first, and so nobody waits for that look either
		class FWithinOne
		{
		public:
			FWithinOne(FDatabase& InDatabase, const FAppsTurn& InTurn, const FClassesAsker& InAsker, const std::set<std::string>& InApps, FAfterwards& InAfterwards)
				: Database(InDatabase), Turn(InTurn), Asker(InAsker), Apps(InApps), Order(SetUpOrder(TheRuntime(), InApps)), Afterwards(InAfterwards)
			{
			}
			// False: an answer took all back.
			bool ChangeAndSave(FEnv& Around, FReadyClasses& Ready)
			{
				Around.bChangesClasses = true;
				Around.Transaction.LimitTime(NumberAs<int>(FWorkMeasure::AtMost(std::chrono::hours(1)).count())); // no statement of it outlives the whole
				if (!Asker.Before(Around))
				{
					return false;
				}
				FMadeClasses Made = Database.MakeClassesWithin(Around, Apps);
				Afterwards.Made = Made.Registry;
				RequireAllFits(Asker.App, Made.Given, Database.Given);
				WithNew(Around, WorkAsSystemIn, [&](FEnv& System)
				{ FillAndDescribe(System, *Around.ModelRegistry); });
				bool bKeep = true;
				WithNew(Around, WorkInTransactionOf, [&](FEnv& Person)
				{ bKeep = DoAfter(Person); });
				if (!bKeep)
				{
					return false;
				}
				WithNew(Around, WorkAsSystemIn, [&](FEnv& System)
				{ LookOver(System, Made.Given); });
				const int64_t Number = Around.Store().NewClassesNumber(FingerprintOf(Made.Given));
				Ready = FDatabase::PrepareToTake(std::move(Made), Apps);
				SaveChangeOfApps(Turn, Around, *Ready.Registry, Number);
				return true;
			}

		private:
			using FWorkThere = void (*)(FEnv&, FEnv&, const std::function<void()>&);
			// Works in the same transaction with the new classes, as the system or as the same person.
			void WithNew(FEnv& Around, FWorkThere WorkThere, const std::function<void(FEnv&)>& Work)
			{
				FEnv Env(&Database, Afterwards.Made);
				Env.bChangesClasses = true;
				WorkThere(Around, Env, [&]
				{ Work(Env); });
			}
			// The records that are there get the values of the new fields, and the new models and fields the rows that describe them.
			// review: rights and rules of a new model: with no access row nobody but administrators reads it, and its rules hold from
			// the commit on, as their rows are made here, in the same transaction
			void FillAndDescribe(FEnv& System, const FRegistry& Before)
			{
				RequireFewToFill(System.Store(), *Afterwards.Made, Before, Asker.MostValues);
				FillDeclared(System, &Before);
				ReflectDeclared(System);
				for (const FAppDef* const App : Order)
				{
					const FAppDef& Tied = RequirePointed(App);
					TieOptional(FDataLoad(System, Tied.Name), Tied);
				}
			}
			bool DoAfter(FEnv& Person)
			{
				if (!Asker.After(Person))
				{
					Person.ForgetWork(); // all of it goes: what was not written yet is not looked at any more
					Person.Forget();
					return false;
				}
				Flush(&Person);
				TellNamedFollowers(&Person); // here: whoever lent the transaction numbers the models in another way
				return true;
			}
			// What every change of apps ends with: nothing may be open that was not, and every value fits its field.
			void LookOver(FEnv& System, const FGiven& Given)
			{
				KeepPublicUserAsShipped(System);
				NoteLeftOutOfViews(System);
				NoteLeftOutDeclared(System, Given);
				Flush(&System);
				const std::set<std::string> Off = Database.NotAllThere(Given);
				RequireValuesFit(System.Store(), *Afterwards.Made, {}, Off);
				RenewFieldNotes(System.Store(), *Afterwards.Made, {}, Off);
			}

			FDatabase& Database;
			const FAppsTurn& Turn;
			const FClassesAsker& Asker;
			const std::set<std::string>& Apps;
			const std::vector<const FAppDef*> Order;
			FAfterwards& Afterwards;
		};

		// Does this, and says as FClassesBusy what only came at a bad moment.
		// review: what others held (the turn, the classes, a row) is told apart by the words it is refused with, as everywhere else
		void SayingBusy(const std::function<void()>& Work)
		{
			try
			{
				Work();
			}
			catch (const FTurnTaken& Taken)
			{
				throw FClassesBusy(Taken.what());
			}
			catch (const FError& Problem)
			{
				const std::string_view Words = Problem.what();
				if (Words == ClassesNotFree || Words.starts_with(RefusalWords("55P03"))) // which a change of a table says more behind
				{
					throw FClassesBusy(Problem.what());
				}
				if (IsClash(Words) || IsOtherClasses(Words))
				{
					throw FClassesBusy("somebody else changed the same at the same moment, so nothing was changed: try again in a moment");
				}
				throw;
			}
		}

		// The apps and the classes of this server are still the database's.
		void RequireNobodyElses(const FRuntime& Runtime, FDatabase& Database)
		{
			try
			{
				RefuseIfOthersChanged(Runtime, Database);
			}
			catch (const FError& Problem)
			{
				if (Detail::IsFault(&Problem) || IsNoConnection(Problem))
				{
					throw;
				}
				AppsChanged::HeardFromAnother(); // it is looked for at the next second
				throw FClassesBusy(Problem.what());
			}
		}
	} // namespace

	std::shared_ptr<FRegistry> ClassesOfCode()
	{
		FRuntime& Runtime = TheRuntime();
		const std::shared_lock<std::shared_mutex> Lock(Runtime.Mutex);
		return MakeRegistry(Runtime.OwningDatabase().Installed);
	}

	bool RehearseClasses(FEnv& Around, const std::shared_ptr<FRegistry>& Plain, const FClassesAsker& Asker)
	{
		FDatabase& Database = RequirePointed(Around.OwningDatabase);
		Around.bChangesClasses = true;
		if (!Asker.Before(Around))
		{
			return false;
		}
		const FMadeClasses Made = Database.LookAtClassesWithin(Around, Plain);
		Database.Access.NoteChange(); // before those classes go: others may come to be where they were
		RequireAllFits(Asker.App, Made.Given, Database.Given);
		RequireFewToFill(Around.Store(), *Made.Registry, *Around.ModelRegistry, Asker.MostValues);
		return true;
	}

	// review: the one order of waiting (Runtime.h): the gate is the caller's, then ClassesChange, the turn, Mutex for a moment, the
	// classes alone, rows; and back in the turned order. Mutex is taken once more to exchange the classes, when the transaction is over
	// review: a backup holds its share of the classes for as long as it lasts: this is refused meanwhile, with words that say so (ClassesNotFree)
	// review: a server of an older build takes no share: it could work with the old classes until its next look. CHANGES.md says
	// that all servers of a database are upgraded first
	bool ChangeClasses(const FClassesAsker& Asker, FClassesTry& Try)
	{
		FRuntime& Runtime = TheRuntime();
		const auto Patience = FWorkMeasure::AtMost(std::chrono::milliseconds(ClassesChangeLimits().Patience));
		FReadyClasses Ready; // those of before in the end, with the services that went: let go of when no lock is held
		bool bSaved = false;
		{
			const std::unique_lock<std::timed_mutex> Mine(Runtime.ClassesChange, Patience);
			if (!Mine.owns_lock())
			{
				throw FClassesBusy("somebody else is changing the apps, so nothing was changed: try again in a moment");
			}
			FDatabase& Database = Runtime.OwningDatabase();
			SayingBusy([&]
			{
				const FTurnPatience NotForLong(Patience);
				const FAppsTurn Turn(Database.Connections);
				FAfterwards Afterwards(Database, Try);
				RequireNobodyElses(Runtime, Database);
				std::set<std::string> Apps;
				{
					const std::shared_lock<std::shared_mutex> Lock(Runtime.Mutex);
					Apps = Database.Installed;
				}
				{
					const FClassesAlone Alone;
					Asker.InTheirName([&](FEnv& Around)
					{ bSaved = FWithinOne(Database, Turn, Asker, Apps, Afterwards).ChangeAndSave(Around, Ready); });
				}
				if (bSaved)
				{
					const std::unique_lock<std::shared_mutex> Lock(Runtime.Mutex);
					Database.TakeClasses(Ready);
				}
			});
		}
		if (bSaved)
		{
			WithoutThrowing("telling the other servers of other classes", AppsChanged::Tell);
		}
		return bSaved;
	}
} // namespace Strata::Core
