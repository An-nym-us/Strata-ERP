// Work on many records at once: made together, or gone through a batch at a time. And what lends the transaction it is done in
// to an environment of its own: those batches, questions about another user's access, an app's data when it goes.
#include "access/Access.h"
#include "Strata/Base.h"
#include "basics/AppHandles.h"
#include "basics/WithoutThrowing.h"
#include "models/Field.h"
#include "records/EnvParts.h"
#include "records/Environment.h"
#include "records/FilledFields.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <iterator>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// Lends an environment's transaction to another one for as long as this lives.
		class FLoan
		{
		public:
			// The borrower works for the same user, checked the same way; or for `Uid`, whose own access applies.
			FLoan(FEnv* From, FEnv* To, st_id Uid = 0)
				: Owner(From), Borrower(To), WrittenBefore(To->Access.TimesWritten())
			{
				Owner->Transaction.LendTo(Borrower->Transaction);
				if (HaveSameClasses())
				{
					Owner->InputsRead.MoveTo(Borrower->InputsRead);
					Owner->Named.SwapWith(Borrower->Named);
				}
				Borrower->Access.StartFrom(Owner->Access, Uid == 0);
				Borrower->bOnlyLooks = Owner->bOnlyLooks;
				if (Uid != 0)
				{
					Borrower->SetWho(FPrincipal{.Uid = Uid, .bSystem = false});
				}
				else
				{
					Borrower->Context = Owner->Context;
					Borrower->SetWho(Owner->Who);
					Borrower->bAsSystem = Owner->bAsSystem;
					Borrower->bDraft = Owner->bDraft;
					Borrower->KeptOut = Owner->KeptOut;
				}
			}
			FLoan(const FLoan&) = delete;
			FLoan(FLoan&&) = delete;
			FLoan& operator=(const FLoan&) = delete;
			FLoan& operator=(FLoan&&) = delete;
			~FLoan()
			{
				Borrower->ForgetWork(); // untested: the one who borrowed goes next, and what waits there with it
				Borrower->Changes.ForgetMade();
				Owner->Transaction.TakeBack(Borrower->Transaction);
				if (HaveSameClasses())
				{
					Borrower->InputsRead.MoveTo(Owner->InputsRead);
					Borrower->Named.SwapWith(Owner->Named);
				}
				Owner->CountChangesOf(*Borrower);
				// untested (without "WithoutThrowing"): as below; let go of here it would end the whole server
				WithoutThrowing("what follows a batch was not all noted", [this]() noexcept
				{ Owner->AfterCommit.TakeOver(Borrower->AfterCommit); });
				Borrower->AfterCommit.LetBytesStay(); // untested: only memory refused in that very moment leaves any, and they are not the borrower's to take back, as the owner may keep the rows
				if (Borrower->bDraft)
				{
					Owner->KeptOut = std::move(Borrower->KeptOut);
				}
				if (Borrower->Access.TimesWritten() != WrittenBefore)
				{ // a batch changed an access table: the transaction is the owner's to commit, and what the owner held of it is older
					Owner->Access.NoteWritten();
				}
			}

		private:
			// Whether the number of a model or field means the same to both.
			[[nodiscard]] bool HaveSameClasses() const noexcept
			{
				return Owner->ModelRegistry == Borrower->ModelRegistry;
			}

			FEnv* Owner;
			FEnv* Borrower;
			uint64_t WrittenBefore; // how often the borrower had changed access tables or settings when the loan began
		};

		// The batches of records a search finds, by id. Each is worked on in an environment of its own, so that no more than one of
		// them is in memory.
		class FBatches
		{
		public:
			using FWork = int(STRATA_CALL*)(st_env*, st_rs, void*);

			FBatches(FEnv* InEnv, FModelClass* InModel, const st_domain& InDomain, uint32_t InSize) noexcept
				: Env(InEnv), Model(InModel), Domain(InDomain), Size(InSize)
			{
			}
			FBatches(const FBatches&) = delete;
			FBatches(FBatches&&) = delete;
			FBatches& operator=(const FBatches&) = delete;
			FBatches& operator=(FBatches&&) = delete;
			~FBatches() = default;

			// False when there is none after it.
			bool WorkOnNext(FWork Work, void* User)
			{
				FEnv Child(Env->OwningDatabase, Env->ModelRegistry);
				const FLoan Loan(Env, &Child);
				const st_rs Records = FindNext(&Child);
				if (Records.n == 0U)
				{
					return false;
				}
				if (RequirePointed(Work)(Child.Raw(), Records, User) == 0)
				{
					Child.Rethrow();
				}
				Flush(&Child);
				NoteWhatWasRead(Child.Cache(Model), Detail::RowsOf(Records).at(0));
				return Records.n == Size;
			}

		private:
			st_rs FindNext(FEnv* Child)
			{
				st_rs Records{};
				std::vector<FStoreTerm> Terms = SearchTerms(Child, Model, Domain);
				const uint64_t AskedIn = RequirePointed(Child).Access.Epoch(); // as in BaseSearch
				FStoreTerm After;
				After.Column = "id";
				After.OperatorCode = ST_GT;
				After.Value = FVal::OfInt(Last);
				Terms.push_back(std::move(After));
				const bool bLong = std::ranges::any_of(Warm, [this](uint32_t Slot)
				{ return MayBeLong(Model->Fields.at(Slot)); });
				FStorePage Page = bLong ? CountedPage(Child) : FStorePage{}; // texts of any length count while they come
				Page.Order = {{.Column = "id", .bDescending = false, .Through = {}}};
				Page.Limit = Size;
				std::vector<st_id> Ids;
				std::vector<std::vector<FVal>> Values;
				std::vector<std::string> Columns;
				Columns.reserve(Warm.size());
				for (const uint32_t Slot : Warm)
				{
					Columns.push_back(Model->Fields.at(Slot).Column);
				}
				Columns.emplace_back(RowStampColumn); // which version of each row this is
				// access: SearchTerms added the record rules
				RequirePointed(Child).Store().SearchRead(Model->Table, Terms, Page, Columns, Ids, Values);
				LayKeptOver(Child, Model, Ids, Columns, Values);
				if (Ids.empty())
				{
					return Records;
				}
				Last = Ids.back();
				FCache* Cache = RequirePointed(Child).Cache(Model);
				Records = Browse(Child, Cache, Ids.data(), NumberAs<uint32_t>(Ids.size()));
				for (uint32_t Index = 0; Index < Records.n; ++Index)
				{
					RequirePointed(Cache).NoteStamp(Detail::RowsOf(Records).at(Index), Values.at(Index).back(), Env->Transaction.LatestSavepoint());
					Values.at(Index).pop_back(); // untested: a value after the last column asked for is never looked at
				}
				MarkSeen(Child, Cache, Records, AskedIn);
				EmptyLinksOnTheirWayOut(Child, Model, Warm, Values);
				for (uint32_t Index = 0; Index < Records.n && !Warm.empty(); ++Index)
				{
					for (size_t Column = 0; Column < Warm.size() && Column < Values.at(Index).size(); ++Column)
					{
						SetStored(Cache, Detail::RowsOf(Records).at(Index), Warm.at(Column), Values.at(Index).at(Column));
					}
				}
				return Records;
			}

			// What was read from storage this time is asked for with the search next time. `Row`: of any record of the batch.
			void NoteWhatWasRead(const FCache* Cache, uint32_t Row)
			{
				for (const FField& Field : Model->Fields)
				{
					const bool bPlain = Field.Stored() && !Field.bInherited && !IsMany(Field.Type) && Field.Type != ST_F_BINARY;
					if (bPlain && Cache->States.at(Field.Slot).at(Row) != 0 && std::ranges::find(Warm, Field.Slot) == Warm.end())
					{
						Warm.push_back(Field.Slot);
					}
				}
			}

			FEnv* Env;
			FModelClass* Model;
			const st_domain& Domain;
			uint32_t Size;
			st_id Last = 0;               // of the batch before
			std::vector<uint32_t> Warm{}; // fields the function read in the batches so far: they come with the search
		};

		int STRATA_CALL ApiForEachBatch(st_env* RawEnv, st_rs ModelRs, const st_domain* Domain, uint32_t Batch, FBatches::FWork Work, void* User)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				// The batches are part of this environment's transaction, and all of them or none: one that fails takes the
				// others back with it, whatever each had sent already.
				// speed: a savepoint and its release, two statements more for the whole walk. A walk that changes nothing
				// would need neither, which is only known once it is over.
				FUndo AllOrNone(Env, true);
				FBatches Batches(Env, CacheOf(ModelRs.cache)->ModelClass, RequirePointed(Domain), (Batch != 0U) ? Batch : 1000);
				while (Batches.WorkOnNext(Work, User))
				{
				}
				AllOrNone.KeepChanges();
				Env->Forget(); // what the batches changed is read again when asked for
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
			}
			return 0;
		}

		// While one of these lives, what record rules say of new records is not asked one by one, but once, per model. Inside
		// another one it is that one that asks.
		class FCreatedTogether
		{
		public:
			FCreatedTogether(FEnv* InEnv, bool bInOneGo) noexcept(false) // its lists may ask for memory
				: Env(InEnv), bOutermost(InEnv->CreatedInBatch == nullptr)
			{
				if (bOutermost)
				{
					Env->CreatedInBatch = &Made;
					Made.bInOneGo = bInOneGo;
				}
			}
			~FCreatedTogether()
			{
				if (bOutermost)
				{
					Env->CreatedInBatch = nullptr;
				}
			}
			FCreatedTogether(const FCreatedTogether&) = delete;
			FCreatedTogether(FCreatedTogether&&) = delete;
			FCreatedTogether& operator=(const FCreatedTogether&) = delete;
			FCreatedTogether& operator=(FCreatedTogether&&) = delete;
			void RequireAllowed() const
			{
				for (const auto& [Model, Ids] : Made.ByModel())
				{
					RequireRows(Env, Model, ST_PERM_CREATE, Ids);
				}
			}

			// What the values link to is read, and asked for, together (FMadeTogether::AddNamed).
			void TakeNamed(const FModelClass& Model, TListView<st_vals* const> Values)
			{
				for (const st_vals* const Given : Values)
				{
					for (const auto& [Name, Value] : HostSide(Given)->Items)
					{
						const int Slot = Model.Find(Name);
						if (Slot < 0 || Value.type != ST_REF || Detail::WholeIn(Value) <= 0)
						{
							continue;
						}
						const FField& Field = Model.Fields.at(NumberAs<size_t>(Slot));
						if (Field.Type == ST_F_MANY2ONE)
						{
							RequirePointed(Env->Cache(Field.LinkedModel)).Row(Detail::WholeIn(Value));
							RequirePointed(Env->CreatedInBatch).AddNamed(Field.LinkedModel, Detail::WholeIn(Value));
						}
					}
				}
			}
			[[nodiscard]] bool IsToBeMadeAnew(bool bRefused) const noexcept
			{
				return bOutermost && Made.IsToBeMadeAnew(bRefused);
			}

		private:
			FEnv* Env;
			bool bOutermost;
			FMadeTogether Made{};
		};

		// Makes a record of each of these sets of values, sent to storage a batch to a statement, and settles what follows from
		// them. Gives the rows they have in the cache.
		std::vector<uint32_t> CreateEach(FEnv* Env, FCache* Cache, TListView<st_vals* const> Values)
		{
			const FRecordset None(RequirePointed(Env).Raw(), st_rs{.cache = &Cache->Abi, .rows = nullptr, .n = 0, .reserved = 0});
			std::vector<uint32_t> Rows;
			Rows.reserve(Values.size());
			IStore& Store = RequirePointed(Env).Store();
			Store.BeginBatch();
			try
			{
				for (st_vals* const Given : Values)
				{
					const FRecordset One = Base::Create(None, FVals(Given));
					Rows.push_back(Detail::RowsOf(One.Raw()).at(0));
				}
			}
			catch (...)
			{
				Store.EndBatch(false);
				throw;
			}
			try
			{
				Store.EndBatch(true);
				Flush(Env);
			}
			catch (const std::exception& Problem)
			{
				ExplainRefusal(Cache->ModelClass, Problem);
			}
			return Rows;
		}

		// All of them, or none. Nothing when they are to be made anew, with a savepoint for each step (FMadeTogether::bInOneGo):
		// nothing is left of them then.
		std::optional<std::vector<uint32_t>> MakeAllOrNone(FEnv& Env, FCache* Cache, TListView<st_vals* const> Values, bool bInOneGo)
		{
			const uint32_t Mark = Env.Savepoint();
			std::vector<uint32_t> Rows;
			bool bAnew = false;
			{
				FCreatedTogether Together(&Env, bInOneGo);
				try
				{
					Together.TakeNamed(RequirePointed(Cache->ModelClass), Values);
					Rows = CreateEach(&Env, Cache, Values);
					Together.RequireAllowed();
					bAnew = Together.IsToBeMadeAnew(false);
				}
				catch (const std::exception& Problem)
				{
					// A clash is no step's, nor are other classes: the whole request is done again.
					bAnew = Together.IsToBeMadeAnew(true) && !IsClash(Problem.what()) && !IsOtherClasses(Problem.what());
					if (!bAnew)
					{
						Env.SavepointEnd(Mark, false);
						throw;
					}
				}
			}
			Env.SavepointEnd(Mark, !bAnew);
			return bAnew ? std::nullopt : std::optional(std::move(Rows));
		}

		st_rs STRATA_CALL ApiCreateMany(st_env* RawEnv, st_rs ModelRs, st_vals* const* Values, uint32_t Count)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				FCache* Cache = CacheOf(ModelRs.cache);
				const TListView<st_vals* const> Given = Detail::ListOf(Values, Count);
				if (Count > 1 && !Env->bDraft)
				{
					std::vector<std::vector<std::pair<st_name, st_value>>> AsGiven; // the apps' creates may write into them
					AsGiven.reserve(Count);
					std::ranges::transform(Given, std::back_inserter(AsGiven), [](const st_vals* One)
					{ return HostSide(One)->Items; });
					if (const std::optional<std::vector<uint32_t>> Rows = MakeAllOrNone(*Env, Cache, Given, true); Rows)
					{
						return Env->Rows(Cache, *Rows);
					}
					auto Old = AsGiven.begin();
					for (st_vals* const One : Given)
					{
						HostSide(One)->Items = std::move(*Old);
						++Old;
					}
				}
				return Env->Rows(Cache, MakeAllOrNone(*Env, Cache, Given, false).value_or(std::vector<uint32_t>{}));
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
			}
			return st_rs{};
		}

		// Those of the ids that are known to be allowed, taken out of the list: while records are made together, what was said of
		// a record before is still so (FMadeTogether::FWhoMay), unless a change of one of its model waits to be stored.
		std::vector<st_id> TakeKnownAllowed(FEnv& Env, const FMadeTogether::FWhoMay& Who, std::vector<st_id>& Ids)
		{
			if (Env.CreatedInBatch == nullptr)
			{
				return {};
			}
			const uint32_t Index = RequirePointed(Who.Model).Abi.index;
			if (Env.Computed.IsOf(Index) || Env.Outdated.IsOf(Index))
			{
				Env.CreatedInBatch->ForgetAllowed(Who.Model);
			}
			return Env.CreatedInBatch->TakeAllowed(Who, Ids);
		}

		// Which of the records another user may do `Perm` to, by that user's own rights and rules.
		int STRATA_CALL ApiUserMay(st_env* RawEnv, st_id Uid, st_rs Records, uint32_t Perm, const st_id** Ids, uint32_t* Count)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				RequireRowsThere(Records);
				FModelClass* Model = CacheOf(Records.cache)->ModelClass;
				FStoreTerm Among;
				Among.Column = "id";
				Among.OperatorCode = ST_IN;
				for (uint32_t Index = 0; Index < Records.n; ++Index)
				{
					Among.Ids.push_back(Detail::IdAt(Records, Index));
				}
				const FMadeTogether::FWhoMay Who{.Model = Model, .Uid = Uid, .Perm = Perm, .Epoch = Env->Access.Epoch()};
				std::vector<st_id> Found = TakeKnownAllowed(*Env, Who, Among.Ids);
				const auto Ask = [&](FEnv& Other)
				{
					if (Uid > 0 && !Among.Ids.empty() && IsOperationAllowed(&Other, Model, Perm)) // of no records none is asked for: an abstract model has no table to ask
					{
						std::vector<FStoreTerm> Terms = ReachTerms(&Other, Model, Perm);
						const std::set<st_id> Asked(Among.Ids.begin(), Among.Ids.end());
						const bool bKept = Env->CreatedInBatch != nullptr && !LooksAtOthers(Terms);
						for (const st_id Id : bKept ? Env->CreatedInBatch->NamedOf(Model) : std::vector<st_id>{})
						{
							if (!Asked.contains(Id))
							{
								Among.Ids.push_back(Id);
							}
						}
						Terms.push_back(std::move(Among));
						// access: this is the check: the other user's rules, asked of storage for exactly these records
						const std::vector<st_id> Readable = Other.Store().Search(Model->Table, Terms, FStorePage{});
						std::ranges::copy_if(Readable, std::back_inserter(Found), [&](st_id Id)
						{ return Asked.contains(Id); });
						if (bKept)
						{
							Env->CreatedInBatch->KeepAllowed(Who, Readable);
						}
					}
				};
				if (Found.empty() || !Among.Ids.empty())
				{
					WorkAsUser(*Env, Uid, Ask);
				}
				RequirePointed(Ids) = Env->Arena.KeepCopy<st_id>(Found).data();
				RequirePointed(Count) = NumberAs<uint32_t>(Found.size());
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception); // untested: only after a failure of the database
			}
			return 0;
		}

	} // namespace

	void FillBatchApi(st_host_api& Api) noexcept
	{
		Api.create_many = &ApiCreateMany;
		Api.for_each_batch = &ApiForEachBatch;
		Api.user_may = &ApiUserMay;
	}

	void WorkAsUser(FEnv& Owner, st_id Uid, const std::function<void(FEnv&)>& Work)
	{
		Flush(&Owner); // a rule may read a stored computed value
		Owner.Store();
		FEnv Other(Owner.OwningDatabase, Owner.ModelRegistry);
		const FLoan Loan(&Owner, &Other, Uid);
		Work(Other);
	}

	void WorkInTransactionOf(FEnv& Owner, FEnv& Borrower, const std::function<void()>& Work)
	{
		const bool bOtherClasses = Owner.ModelRegistry != Borrower.ModelRegistry;
		if (bOtherClasses)
		{ // while the tables it was read from are still there, and the numbers of their models mean them
			Flush(&Owner);
			TellNamedFollowers(&Owner);
			RequireInputsUnchanged(&Owner);
			Owner.InputsRead.ForgetRead();
		}
		FUndo AllOrNone(&Owner, true); // the work is part of the owner's transaction, and all of it or none
		{
			const FLoan Loan(&Owner, &Borrower);
			if (bOtherClasses)
			{ // the loan stands by now, and gives the transaction back whatever happens
				CarryNewLinks(Owner, Borrower);
			}
			Work();
			Flush(&Borrower);
			if (bOtherClasses)
			{                                      // the owner cannot ask at the commit: what the borrower noted has the numbers of its own classes
				RequireInputsUnchanged(&Borrower); // untested: only somebody who changes a record in the very moment an app goes is noticed here
			}
		}
		AllOrNone.KeepChanges();
		Owner.Forget(); // what the work changed is read again when asked for
	}

	// review: that nothing else a loan copies says whose work it is: a hook that runs here would act in the person's companies
	void WorkAsSystemIn(FEnv& Owner, FEnv& Borrower, const std::function<void()>& Work)
	{
		WorkInTransactionOf(Owner, Borrower, [&]
		{
			Borrower.SetWho(FPrincipal{});
			Borrower.Context = {};
			Borrower.Access.Forget();
			Borrower.Access.SetCompanies({});
			Work();
		});
	}

	namespace
	{
		void WorkOutTable(FEnv& Env, uint32_t Model, const std::set<uint32_t>& Slots, FFilledFields& Filling)
		{
			// access: none, an upgrade settles a changed stored field for every record
			Env.Store().ForEachBatch(RequirePointed(Env.ModelRegistry->ModelAt(Model)).Table, {}, [&](const std::vector<st_id>& Ids)
			{
				FEnv Child(Env.OwningDatabase, Env.ModelRegistry);
				const FLoan Loan(&Env, &Child);
				const Strata::FEnv Work(Child.Raw());
				const FContextScope Quietly = Work.WithContext({{"tracking_disable", true}});
				Child.Filling = &Filling;
				for (const uint32_t Slot : Slots)
				{
					Child.Outdated.Add(Model, Slot, Ids);
				}
				Flush(&Child);
			});
		}
	} // namespace

	void WorkOutInBatches(FEnv& Env, FFilledFields::FByModel Fields)
	{
		Flush(&Env);
		FFilledFields Filling(std::move(Fields));
		while (const auto Next = Filling.TakeNext(*Env.ModelRegistry))
		{
			WorkOutTable(Env, Next->first, Next->second, Filling);
		}
		Env.Forget(); // what the batches changed is read again when asked for
	}

} // namespace Strata::Core
