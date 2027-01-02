// The transaction of an environment: its start, its savepoints, its end, and lending it to another environment.
#include "records/Transaction.h"
#include "Strata/Sdk.h"
#include "models/Registry.h"
#include "records/ClassesAlone.h"
#include "records/Connections.h"
#include "records/Database.h"
#include "records/SavedWork.h"
#include "storage/Store.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

namespace Strata::Core
{

	IStore& FTransaction::Store()
	{
		if (bLent)
		{
			throw FError("these records belong to the work around a batch that is being processed; inside it, use the batch itself");
		}
		if (!bOpen)
		{
			Open();
		}
		return *Connection;
	}

	// Takes a turn and a connection and begins on it. Where any of that fails, neither is kept: the next use starts anew.
	// One that has the classes alone waits for no turn: those who have them wait behind it.
	void FTransaction::Open()
	{
		FClassesAlone::FHold Alone = FClassesAlone::Take(); // before anything is waited for: another beside it would wait for itself
		FConnections& Connections = Database->Connections.For(bOnlyReads);
		FConnectionTurn Mine = Connections.TakeTurn(!Alone.IsEmpty());
		std::unique_ptr<IStore> Taken = Connections.Take(TablesThen);
		if (Alone.IsEmpty())
		{
			Connections.Begin(Taken, TablesThen);
		}
		else
		{
			BeginAlone(Connections, Taken);
		}
		RefuseOtherClasses(Connections, Taken);
		if (TimeLimit > 0)
		{
			Taken->LimitTime(TimeLimit);
		}
		Alone.NoteBegan();
		ClassesHold = std::move(Alone);
		Turn = std::move(Mine);
		Connection = std::move(Taken);
		bOpen = true;
		Noted = Connection->ChangesNoted();
		Began = FDatetimeValue::Now().Micros;
	}

	void FTransaction::BeginAlone(FConnections& Connections, std::unique_ptr<IStore>& Taken)
	{
		if (!Connections.BeginWithClassesAlone(Taken, TablesThen, std::chrono::milliseconds(GClassesAlonePatienceMs.load())))
		{
			Connections.GiveBack(std::move(Taken), TablesThen);
			throw FError(ClassesNotFree);
		}
	}

	// The number came with the answer to BEGIN, so nothing more is asked. Classes with no number of their own were only made to be
	// looked at, or to ask apps what they declare. One that is only read from may be behind: the main one is asked then.
	// review: the order in which all work waits: the gate, a turn at the connections, this share of the classes, the tables. The
	// share lasts until the transaction ends, so once is enough: that holds as far as whoever changes the classes waits for it, as
	// one that has them alone does (FClassesAlone; the whole order is in Runtime.h)
	void FTransaction::RefuseOtherClasses(FConnections& Connections, std::unique_ptr<IStore>& Taken)
	{
		const int64_t Mine = Classes->NumberInDatabase();
		if (bAnyClasses || Mine == 0 || Taken->ClassesNumber() == Mine)
		{
			return;
		}
		Taken->Rollback();
		Connections.GiveBack(std::move(Taken), TablesThen);
		bOtherClasses = true;
		if (!bOnlyReads)
		{
			FWholeWork::NoteOtherClasses();
		}
		throw FError(std::string(OtherClassesWords()));
	}

	void FTransaction::AskChangesAgain()
	{
		if (bOpen)
		{
			Noted = Connection->ChangesNotedNow();
		}
	}

	void FTransaction::LimitTime(int Milliseconds)
	{
		TimeLimit = Milliseconds;
		if (bOpen && !bLent)
		{
			Connection->LimitTime(Milliseconds);
		}
	}

	// An app may take back what was refused where is only read, or not hear that it was not saved, and go on in a new transaction:
	// that one is not kept either, so that the main database does all of it.
	void FTransaction::End(bool bKeep)
	{
		if (std::exchange(bTakenBack, bOnlyReads) && bKeep)
		{
			throw FError("some of this work was taken back where is only read");
		}
		const FClassesAlone::FHold Alone = std::move(ClassesHold); // let go of last
		const FConnectionTurn Leaving = std::move(Turn);           // left when this ends, a commit that throws too
		std::unique_ptr<IStore> Ending = std::move(Connection);
		bOpen = false;
		There.clear(); // from here others may delete them
		Savepoints.clear();
		Steps.clear();
		HeldBytesGroups.clear();
		if (!Ending)
		{
			bTakenBack = bTakenBack && !bKeep;
			return;
		}
		if (bKeep)
		{
			Ending->Commit(); // if this throws, the connection is dropped
			bTakenBack = false;
		}
		else
		{
			Ending->Rollback();
		}
		Database->Connections.For(bOnlyReads).GiveBack(std::move(Ending), TablesThen);
	}

	void FTransaction::RequireUnshared() const
	{
		if (bLent || bBorrowed)
		{
			throw FError("a batch and the work around it are one transaction: it is committed or taken back as a whole, after the last batch");
		}
	}

	namespace
	{
		// What the database knows the savepoint with this number by.
		std::string SavepointName(uint32_t Number)
		{
			return "sp" + std::to_string(Number);
		}
	} // namespace

	uint32_t FTransaction::SetSavepoint()
	{
		IStore& Open = Store();
		const uint32_t Number = ++LastSavepoint;
		Open.Savepoint(SavepointName(Number));
		Savepoints.push_back(Number);
		return Number;
	}

	uint32_t FTransaction::MarkStep()
	{
		Store(); // refused while it is lent, as a savepoint is
		const uint32_t Number = ++LastSavepoint;
		Savepoints.push_back(Number);
		Steps.push_back(Number);
		return Number;
	}

	std::string FTransaction::CloseSavepoint(uint32_t Number)
	{
		if (bLent)
		{ // one set before the loan is the lender's: it ends after the last batch; the borrower's own are its to end
			RequireUnshared();
		}
		const auto Found = std::ranges::find(Savepoints, Number);
		if (!bOpen || Found == Savepoints.end())
		{
			throw FError("that savepoint is not open any more");
		}
		Savepoints.erase(Found, Savepoints.end()); // savepoints set after it end with it
		std::erase_if(Steps, [&](uint32_t Step) noexcept
		{ return Step >= Number; });
		return SavepointName(Number);
	}

	void FTransaction::LendTo(FTransaction& Borrower)
	{
		Borrower.Connection = std::move(Connection);
		Borrower.bOnlyReads = bOnlyReads;
		Borrower.bOpen = true;
		Borrower.bBorrowed = true;
		Borrower.Began = Began;
		Borrower.LastSavepoint = LastSavepoint;
		Borrower.HeldBytesGroups = HeldBytesGroups;
		Borrower.Noted = Noted; // untested: without it what it says of is only worked out again
		bLent = true;
	}

	void FTransaction::TakeBack(FTransaction& Borrower) noexcept
	{
		Connection = std::move(Borrower.Connection);
		Borrower.bOpen = false;
		Borrower.bBorrowed = false;
		Borrower.Savepoints.clear();
		Borrower.Steps.clear();
		LastSavepoint = Borrower.LastSavepoint;
		HeldBytesGroups.swap(Borrower.HeldBytesGroups); // what it was lent is among them; no memory is asked for
		Borrower.HeldBytesGroups.clear();
		bLent = false;
	}

	bool FTransaction::IsThere(const FModelClass* Model, st_id Id) const
	{
		return Model->Abi.index < There.size() && (There.at(Model->Abi.index).contains(Id)); // untested (never so; < as <=): not known only means the database is asked at once; and no model comes after the last
	}

	void FTransaction::NoteThere(const FModelClass* Model, st_id Id)
	{
		There.resize(std::max<size_t>(There.size(), RequirePointed(Model).ModelRegistry->AllModels().size()));
		There.at(RequirePointed(Model).Abi.index).insert(Id); // untested: not noted, the database is asked at once, which only takes longer
	}

	void FTransaction::ForgetThere(const FModelClass* Model)
	{
		if (Model->Abi.index < There.size()) // untested (< as <=): no model comes after the last
		{
			There.at(Model->Abi.index).clear();
		}
	}

} // namespace Strata::Core
