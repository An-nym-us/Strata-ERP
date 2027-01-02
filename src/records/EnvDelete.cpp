// The base model's unlink: what points at the records, what goes with them, and what is remembered of them. Too many to
// delete in one go are marked instead, and a job removes them in steps (src/jobs/DeletionSteps.cpp).
#include "access/Access.h"
#include "Strata/Base.h"
#include "basics/StackRoom.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"
#include "models/ParentPaths.h"
#include "records/EnvParts.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iterator>
#include <ranges>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// Deleted records: nothing is left to work out for them, and nobody is told of what changed on them.
		void ForgetWork(FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids)
		{
			for (const uint32_t Slot : Model->ComputedSlots)
			{
				Env->Outdated.Remove(Model->Abi.index, Slot, Ids);
			}
			Env->Changes.ForgetRecords(Model->Abi.index, Ids);
		}

		// The fields the model has itself, not those of a record it delegates to.
		std::vector<uint32_t> OwnSlots(const FModelClass* Model)
		{
			std::vector<uint32_t> Slots;
			for (const FField& Field : Model->Fields)
			{
				if (!Field.bInherited)
				{
					Slots.push_back(Field.Slot);
				}
			}
			return Slots;
		}
	} // namespace

	void NoteBackAgain(FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids)
	{
		MarkDependentsOutOfDate(Env, Model, OwnSlots(Model), Ids, EWhen::After);
		RequirePointed(Env).NoteTouched(Model, Ids);
	}

	// The records a person picked to be deleted, however much goes with them.
	struct FAskedToDelete
	{
		const FModelClass* Model = nullptr;
		const std::vector<st_id>* Ids = nullptr;
	};

	namespace
	{

		// Notes, for as long as it lives, that a person deletes these records; what the framework deletes with them, and what
		// is deleted under sudo, changes nothing.
		class FPersonDeletes
		{
		public:
			FPersonDeletes(FEnv* InEnv, const FModelClass* Model, const std::vector<st_id>& Ids) noexcept
				: Env(InEnv), Before(InEnv->AskedToDelete), Asked{.Model = Model, .Ids = &Ids}
			{
				Env->AskedToDelete = Env->bAsSystem ? Before : &Asked;
			}
			~FPersonDeletes()
			{
				Env->AskedToDelete = Before;
			}
			FPersonDeletes(const FPersonDeletes&) = delete;
			FPersonDeletes(FPersonDeletes&&) = delete;
			FPersonDeletes& operator=(const FPersonDeletes&) = delete;
			FPersonDeletes& operator=(FPersonDeletes&&) = delete;

		private:
			FEnv* const Env;
			const FAskedToDelete* const Before;
			const FAskedToDelete Asked;
		};

		// Records elsewhere that point at ones being deleted, through one field of theirs.
		struct FPointing
		{
			FModelClass* Owner;
			const FField* Field;
			std::vector<st_id> Ids = {}, Targets = {}; // beside each other: the record that points, and what at
		};

		// A link that is worked out and stored is about to be asked of the database: where it is out of date it is worked out
		// first, but for records that are on their way out themselves.
		void WorkOutLinks(FEnv* Env, FModelClass* Owner, uint32_t Slot)
		{
			if (const std::set<st_id>* Late = Env->Outdated.Find(Owner->Abi.index, Slot))
			{
				std::vector<st_id> Staying;
				std::ranges::copy_if(*Late, std::back_inserter(Staying), [&](st_id Id)
				{ return !Env->Deleting.contains({Owner->Abi.index, Id}); });
				Recompute(Env, Owner, Slot, Staying);
			}
		}

		// Which links PointingAt asks about: all, or only those that forbid the delete.
		enum class EAsked : uint8_t
		{
			Every,
			Refusing,
		};

		// Whether PointingAt passes over a link.
		constexpr bool PassedOver(EAsked Asked, uint32_t Ondelete) noexcept
		{
			// untested (never so): with Refusing, what it finds besides is then found for nothing
			return Asked == EAsked::Refusing && Ondelete != ST_OD_RESTRICT;
		}

		// Refuses a delete because of the records that point at these. A person is told only of what they may know of: when none of
		// those that point is theirs to read, the link is hidden from them, or what it points at is (a record further down that
		// would go along), they read what a record rule would have told them of the records they picked, word for word, so that nothing says that a
		// hidden record holds them (509).
		// review: what the words tell of hidden records that point here: the count, the model's name, and which of the two refusals comes
		[[noreturn]] void RefuseDelete(FEnv* Env, FModelClass* Model, const FPointing& Hit)
		{
			size_t Known = Hit.Ids.size();
			if (const FAskedToDelete* const Asked = Env->AskedToDelete)
			{
				const FAsSystem Theirs(Env, false);
				Known = FieldShown(Env, Hit.Owner, *Hit.Field) ? KnownTo(Env, Hit.Owner, Hit.Ids) : 0;
				if (Known == 0 || KnownTo(Env, Model, Hit.Targets) == 0)
				{
					const std::set<st_id> Held(Hit.Targets.begin(), Hit.Targets.end());
					throw FAccessError(OutOfReach(Asked->Model, ST_PERM_UNLINK, Asked->Model == Model ? std::vector<st_id>(Held.begin(), Held.end()) : *Asked->Ids));
				}
			}
			throw FError("cannot delete this " + Model->Description + ": " + std::to_string(Known) + " " + Hit.Owner->Description + (Known == 1 ? " record still refers" : " records still refer") + " to it through '" + Hit.Field->Label + "'");
		}

		// Finds them, and refuses the delete where the field says so.
		// The database is asked, so every link that waits in memory is sent first: one written just now may have moved a
		// record away from those being deleted, or to them.
		std::vector<FPointing> PointingAt(FEnv* Env, FModelClass* Model, const std::vector<st_id>& Ids, EAsked Asked = EAsked::Every)
		{
			std::vector<FPointing> Hits;
			for (const auto& [Owner, Slot] : Model->Referrers)
			{
				FPointing Hit{.Owner = Owner, .Field = &Owner->Fields.at(Slot)};
				if (PassedOver(Asked, Hit.Field->Ondelete))
				{
					continue;
				}
				WorkOutLinks(Env, Owner, Slot);
				WriteComputed(Env);
				// access: none, the framework finds everything that points at the records being deleted
				for (const auto& [Target, Pointing] : RequirePointed(Env).StoreToChange().Children(Owner->Table, Hit.Field->Column, Ids))
				{
					if (!RequirePointed(Env).Deleting.contains({Owner->Abi.index, Pointing}))
					{
						Hit.Ids.push_back(Pointing);
						Hit.Targets.push_back(Target);
					}
				}
				if (Hit.Ids.empty())
				{
					continue;
				}
				if (Hit.Field->Ondelete == ST_OD_RESTRICT)
				{
					RefuseDelete(Env, Model, Hit);
				}
				Hits.push_back(std::move(Hit));
			}
			return Hits;
		}

		// What points at deleted records goes with them, or lets go of them.
		void FollowDelete(FEnv* Env, const FPointing& Hit)
		{
			if (Hit.Field->Ondelete == ST_OD_CASCADE)
			{ // through their own unlink, so overrides and their own rules apply; what belongs to
				// the record (its messages) goes with it, whoever may delete the record
				const FRecordset Theirs = ModelOf(Env, Hit.Owner->Name).Browse(Hit.Ids.data(), NumberAs<uint32_t>(Hit.Ids.size()));
				Base::Unlink(Hit.Owner->Through == Hit.Field->Name ? Theirs.Sudo() : Theirs);
				return;
			}
			MarkDependentsOutOfDate(Env, Hit.Owner, {Hit.Field->Slot}, Hit.Ids, EWhen::After); // while the links are still there to follow
			const bool bFollowed = IsFollowed(Env, Hit.Owner, *Hit.Field);
			for (size_t Index = 0; bFollowed && Index < Hit.Ids.size(); ++Index)
			{
				NoteChange(Env, Hit.Owner, *Hit.Field, Hit.Ids.at(Index), FVal::From(FValue::Ref(Hit.Targets.at(Index)).Raw));
			}
			if (NumberAs<int>(Hit.Field->Slot) == Hit.Owner->TreeParentSlot)
			{ // records whose parent goes stand at the top of their tree, with those below them
				MoveInTree(Env, Hit.Owner, Hit.Ids, 0);
			}
			ChangeRows(Env, Hit.Owner, Hit.Ids, FRow{{Hit.Field->Column, FVal{}}});
			if (FCache* OwnerCache = Env->Caches.Find(Hit.Owner))
			{
				for (const st_id Id : Hit.Ids)
				{
					const auto FoundEntry = OwnerCache->RowOf.find(Id);
					if (FoundEntry != OwnerCache->RowOf.end())
					{
						OwnerCache->Set(FoundEntry->second, Hit.Field->Slot, FVal{});
					}
				}
			}
			Invalidate(Env, Hit.Field->Watchers);
		}

		// Nothing is remembered of records that are gone, or marked to go: what waited to be worked out for them, the lists
		// that may name them, their rows in the cache.
		void ForgetRecords(FEnv* Env, FCache& Cache, const std::vector<st_id>& Ids, const std::vector<uint32_t>& Rows)
		{
			const FModelClass* Model = Cache.ModelClass;
			RequirePointed(Env).Transaction.ForgetThere(Model);
			ForgetWork(Env, Model, Ids);
			if (RequirePointed(Env).CreatedInBatch != nullptr)
			{
				RequirePointed(Env).CreatedInBatch->Remove(Model, Ids);
			}
			Invalidate(Env, Model->RelDependents);
			Invalidate(Env, Model->AddedUpBy);
			for (const FField& Field : Model->Fields)
			{
				Invalidate(Env, Field.Watchers);
			}
			for (const uint32_t Row : Rows)
			{
				Cache.Gone.at(Row) = 1;
				Cache.AskForEachValue(Row);
				Cache.RowOf.erase(Cache.Ids.at(Row));
			}
		}

		// Takes records out of their table, its relations, and everything remembered of them. `Rows`: where they are in the cache.
		void RemoveRecords(FEnv* Env, FCache& Cache, const std::vector<st_id>& Ids, const std::vector<uint32_t>& Rows)
		{
			FModelClass* Model = Cache.ModelClass;
			if (Model->bReacts)
			{
				MarkDependentsOutOfDate(Env, Model, OwnSlots(Model), Ids, EWhen::Gone);
			}
			IStore& Store = RequirePointed(Env).StoreToChange(Model, Ids);
			Store.Remove(Model->Table, Ids);
			for (const FRelSpec& RelationTable : Model->RelCleanup)
			{
				Store.RelRemove(RelationTable, Ids, nullptr);
			}
			ForgetRecords(Env, Cache, Ids, Rows);
			if (!Model->FileSlots.empty())
			{
				DeleteFilesOf(Env, Model, Ids);
			}
		}

	} // namespace

	namespace
	{
		// Records whose unlink has run as one level of a cascade, left for the cascade to remove (FCascade).
		struct FLeftToRemove
		{
			FCache* Cache;
			std::vector<st_id> Ids;
			std::vector<uint32_t> Rows;
		};
	} // namespace

	// The levels of a cascade run one inside the other, each removing its records before its unlink returns, as in Odoo,
	// for as long as the thread's stack has room (StackRunsLow): what every app built for 15 to 17 was given, whose server
	// ended where the stack did (520). What lies below that is here. Each level down there goes through its own unlink one
	// after another, not one inside the other, so a chain of any length takes no more of the stack. The order is that of
	// the levels above: what is below a record is asked and removed before the next record beside it is asked, so a link
	// between two such that forbids a delete says the same at any depth. Only the unlink of a level returns before what is
	// below it was asked: its records are left here until then.
	// review: the one difference down there, against a stack that would end the server: what an app's unlink does after
	// calling the base's sees its records, and those below them, still there
	struct FCascade
	{
		FEnv* Env;
		std::vector<std::variant<FPointing, FLeftToRemove>> Steps = {}; // what is still to be done, the next one last
		const FPointing* Asked = nullptr;                               // the level whose unlink runs now: its records are left here
	};

	namespace
	{
		// The cascade whose level these records are, if any: it is asked once, by the base's unlink of that level. Other
		// records an app's unlink deletes (of the same model too) go at once.
		FCascade* CascadeAsking(FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids)
		{
			FCascade* const Deep = Env->DeepCascade;
			if ((Deep == nullptr) || (Deep->Asked == nullptr) || Deep->Asked->Owner->Abi.index != Model->Abi.index)
			{
				return nullptr;
			}
			const std::set<st_id> Level(Deep->Asked->Ids.begin(), Deep->Asked->Ids.end());
			if (!std::ranges::all_of(Ids, [&](st_id Id)
			{ return Level.contains(Id); }))
			{
				return nullptr;
			}
			Deep->Asked = nullptr;
			return Deep;
		}

		// These records are not being deleted any more: they are gone, or stay.
		void LetGo(FEnv* Env, uint32_t ModelNumber, const std::vector<st_id>& Ids) noexcept
		{
			WithoutThrowing("records are still noted as being deleted, and this request cannot delete them again", [&]
			{
				for (const st_id Id : Ids)
				{
					Env->Deleting.erase({ModelNumber, Id});
				}
			});
		}

		// What points at a level is asked next, in the order it was found.
		void AskNext(FCascade& Levels, std::vector<FPointing> Along)
		{
			std::ranges::move(Along | std::views::reverse, std::back_inserter(Levels.Steps));
		}

		// Runs the levels of a cascade, each removed once all below it is. However it ends, their records are no longer
		// being deleted, and the cascade around it, if any, is the environment's again.
		void DeleteAlong(FEnv* Env, std::vector<FPointing> Along)
		{
			FCascade Levels{.Env = Env};
			AskNext(Levels, std::move(Along));
			struct FUnderWay
			{
				FCascade& Running;
				FCascade* const Around;
				explicit FUnderWay(FCascade& InLevels) noexcept
					: Running(InLevels), Around(std::exchange(InLevels.Env->DeepCascade, &InLevels))
				{
				}
				~FUnderWay()
				{
					Running.Env->DeepCascade = Around;
					for (const auto& Step : Running.Steps)
					{
						if (const auto* Level = std::get_if<FLeftToRemove>(&Step))
						{
							LetGo(Running.Env, Level->Cache->ModelClass->Abi.index, Level->Ids);
						}
					}
				}
				FUnderWay(const FUnderWay&) = delete;
				FUnderWay(FUnderWay&&) = delete;
				FUnderWay& operator=(const FUnderWay&) = delete;
				FUnderWay& operator=(FUnderWay&&) = delete;
			} const UnderWay(Levels);
			while (!Levels.Steps.empty())
			{
				if (const auto* Level = std::get_if<FLeftToRemove>(&Levels.Steps.back()))
				{ // stays noted until it is done, to be let go of if it fails; what it deletes itself (files) is a cascade of its own
					RemoveRecords(Env, *Level->Cache, Level->Ids, Level->Rows);
					LetGo(Env, Level->Cache->ModelClass->Abi.index, Level->Ids);
					Levels.Steps.pop_back();
					continue;
				}
				const FPointing Hit = std::get<FPointing>(std::move(Levels.Steps.back()));
				Levels.Steps.pop_back();
				Levels.Asked = &Hit;
				FollowDelete(Env, Hit);
				Levels.Asked = nullptr;
			}
		}

		// Where the stack runs low, or a level of a cascade down there: what deletes along waits for the cascade, and
		// this level's records too when they are one. True: they are left to the cascade above.
		bool DeleteAlongDeep(FEnv* Env, FCache& Cache, const std::vector<st_id>& Ids, const std::vector<uint32_t>& Rows, const std::vector<FPointing>& Hits, FCascade* Above)
		{
			std::vector<FPointing> Along;
			for (const FPointing& Hit : Hits)
			{
				if (Hit.Field->Ondelete == ST_OD_CASCADE)
				{
					Along.push_back(Hit);
					continue;
				}
				FollowDelete(Env, Hit);
			}
			if (Above != nullptr)
			{
				Above->Steps.emplace_back(FLeftToRemove{.Cache = &Cache, .Ids = Ids, .Rows = Rows}); // once what is asked next is gone
				AskNext(*Above, std::move(Along));
				return true;
			}
			DeleteAlong(Env, std::move(Along));
			RemoveRecords(Env, Cache, Ids, Rows);
			return false;
		}

		// Deletes records the user may delete, with what goes with them. A delete that reaches other records is all or
		// nothing: `Guard` is then the savepoint to go back to if it is refused further down. True: they are a level of a
		// cascade under way, which removes them.
		bool DeleteRecords(FEnv* Env, FCache& Cache, const std::vector<st_id>& Ids, const std::vector<uint32_t>& Rows, bool bOutermost, uint32_t& Guard)
		{
			FModelClass& Model = RequirePointed(Cache.ModelClass);
			RequireRight(Env, &Model, ST_PERM_UNLINK);
			RequireRows(Env, &Model, ST_PERM_UNLINK, Ids);
			RequireNoHostSettings(Env, &Model, Ids);
			const FPersonDeletes Person(Env, &Model, Ids);
			// From here it is the framework's work: what goes with these records, or lets go of
			// them, is not the user's to be refused (in Odoo the database does it).
			const FAsSystem Framework(Env);
			if (IsFollowedByName(Env, &Model))
			{ // before what points at them is listed: what is done about them now may do so too
				Guard = bOutermost ? RequirePointed(Env).Savepoint() : Guard;
				TellOfDeleting(Env, &Model, Ids);
			}
			if (Model.bAccessTable)
			{
				RequirePointed(Env).Access.NoteWritten();
			}
			if (Model.bParentStore)
			{ // the tree is held before what is below these records is listed: one made or moved below them meanwhile is seen,
				// and goes to the top of the tree with its path (408, 451). access: none, the paths are the host's to keep
				KeepTreeStill(RequirePointed(Env).Store(), Model);
			}
			if (Model.bFiles)
			{
				NoteFilesGoing(Env, Ids);
			}
			FCascade* const Above = CascadeAsking(Env, &Model, Ids);
			const std::vector<FPointing> Hits = PointingAt(Env, &Model, Ids);
			if (bOutermost && Guard == 0U && !Hits.empty())
			{
				Guard = RequirePointed(Env).Savepoint();
			}
			if ((Above != nullptr) || StackRunsLow())
			{
				return DeleteAlongDeep(Env, Cache, Ids, Rows, Hits, Above);
			}
			for (const FPointing& Hit : Hits)
			{ // what goes along is removed before its unlink returns
				FollowDelete(Env, Hit);
			}
			RemoveRecords(Env, Cache, Ids, Rows);
			return false;
		}

		// Whether an unlink of so many records goes on in the background: a person's, of more than the administrator lets go
		// in one go (the setting delete_at_once). Not the system's own work (an uninstall, a clean-up nobody asked for) nor
		// an agent's, which leave nothing to run on after them; not the tables everyone's access is worked out from, which
		// are never half gone; and not what the job that removes in steps deletes itself.
		bool GoesOnInSteps(FEnv* InEnv, const FModelClass* Model, size_t Count)
		{
			FEnv& Env = RequirePointed(InEnv);
			// untested (without "Env.bRemovesInSteps"): a lot is no larger than goes at once, unless the setting is lowered at that moment
			if (Env.Who.bSystem || Env.Who.Agent || Env.bRemovesInSteps || Model->bAccessTable)
			{
				return false;
			}
			return NumberAs<int64_t>(Count) > Strata::FEnv(Env.Raw()).Setting("delete_at_once").AsInt();
		}

		// ir.deletion marks records and plans the job that removes them (src/jobs/DeletionSteps.cpp).
		constexpr TMethod<FRecordset(FRecordset)> BeginDeletion{"_begin"};

		// Too many records to delete in one go: they are marked as on their way out, which hides them from everybody, and a
		// job removes them in steps. First it is certain that the user may delete every one of them, that nobody changed one
		// since it was read, and that no record which points straight at them forbids it: then nothing is marked and the refusal
		// is the one a small delete gets. What only a step can find (a record further down that forbids it, one that changed
		// after this) fails the job, which shows again what it had not removed; what was removed stays removed.
		void MarkForDeleting(FEnv* InEnv, FCache& Cache, const std::vector<st_id>& Ids, const std::vector<uint32_t>& Rows)
		{
			FEnv& Env = RequirePointed(InEnv);
			FModelClass* Model = Cache.ModelClass;
			static const st_name DeletionName = MakePermanentName("ir.deletion");
			const FRecordset Deletions = ModelOf(&Env, DeletionName); // as the unlink was asked for: by the user, or under sudo
			RequireRight(&Env, Model, ST_PERM_UNLINK);
			RequireRows(&Env, Model, ST_PERM_UNLINK, Ids);
			RequireNoHostSettings(&Env, Model, Ids);
			Flush(&Env);                      // what waits to be saved or worked out for them is kept: they may be there again
			Env.RequireUnchanged(Model, Ids); // the apps have decided from what they read
			{
				const FPersonDeletes Person(&Env, Model, Ids);
				const FAsSystem Framework(&Env);
				PointingAt(&Env, Model, Ids, EAsked::Refusing);
			}
			const st_id Job = BeginDeletion(Deletions, FRecordset(Deletions.RawEnv(), Env.Rows(&Cache, Rows))).Id();
			Env.DeletionJob = (Env.DeletionJob != 0) ? Env.DeletionJob : Job;
			Env.NoteTouched(Model, Ids);
			Invalidate(&Env, Model->Referrers); // links to them read as empty from here on
			ForgetRecords(&Env, Cache, Ids, Rows);
		}

		// The records of `Records` that are there and not being deleted further up (a cascade that loops back is left to that
		// call), noted now as being deleted: their ids and rows.
		void TakeForDeleting(FEnv* Env, const st_rs& Records, std::vector<st_id>& Ids, std::vector<uint32_t>& Rows)
		{
			RequireRowsThere(Records);
			Ids.reserve(Records.n); // before any is noted: whatever is, the caller lets go of
			Rows.reserve(Records.n);
			const FCache* Cache = CacheOf(Records.cache);
			for (const uint32_t Row : Detail::RowsOf(Records))
			{
				if ((Cache->Gone.at(Row) == 0U) && Env->Deleting.insert({Cache->ModelClass->Abi.index, Cache->Ids.at(Row)}).second)
				{
					Ids.push_back(Cache->Ids.at(Row));
					Rows.push_back(Row);
				}
			}
		}

		// The next version of a method: an app's, or the framework's own at the end.
		uint8_t NextUnlink(st_call* Call)
		{
			void const* const Next = Detail::ListOf(Call->chain->fns, Call->chain->len).at(Call->pos + size_t{1});
			++Call->pos;
			const uint8_t Done = Detail::FunctionAt<decltype(&BaseUnlink)>(Next)(Call);
			--Call->pos;
			return Done;
		}

		// An unlink that goes on in steps. The apps' versions run once for all the records, so that what they refuse is refused
		// before anything is marked, and all of it is taken back: what they do beside it (letters that go with the records) is
		// for the steps, each of which runs them again for its own records and is saved or refused with them. Where an app
		// does something else than deleting the records, it is done.
		// speed: the records are marked twice
		// review: what the apps' unlinks do on trial that a savepoint does not take back, and an unlink inside an unlink
		uint8_t UnlinkInSteps(FEnv* InEnv, st_call* Call)
		{
			FEnv& Env = RequirePointed(InEnv);
			const st_id JobBefore = std::exchange(Env.DeletionJob, 0);
			uint32_t Guard = Env.Savepoint();
			try
			{
				Env.UnlinkTried = Call;
				Env.bTriedMarks = false;
				const uint8_t Done = NextUnlink(Call);
				Env.UnlinkTried = nullptr;
				const bool bMarked = Env.bTriedMarks;
				if (Env.Abi.error != 0U)
				{
					Env.Rethrow();
				}
				Env.SavepointEnd(std::exchange(Guard, 0U), !bMarked);
				Env.DeletionJob = (JobBefore != 0) || bMarked ? JobBefore : Env.DeletionJob;
				if (!bMarked)
				{
					return Done;
				}
				st_call Last{.env = Call->env, .self = Call->self, .chain = Call->chain, .pos = Call->chain->len - 1, .method = Call->method};
				return BaseUnlink(&Last);
			}
			catch (...)
			{
				Env.UnlinkTried = nullptr;
				Env.DeletionJob = JobBefore;
				if (Guard != 0U)
				{
					Env.SavepointGiveUp(Guard);
				}
				throw;
			}
		}
	} // namespace

	uint8_t STRATA_CALL FirstUnlink(st_call* Call) noexcept
	{
		try
		{
			{ // the apps' versions run with the checks of before, and enter by themselves
				const FEntry Env = Enter(Call->env);
				RequireRowsThere(Call->self);
				if (Env->Deleting.empty() && (Env->UnlinkTried == nullptr) && GoesOnInSteps(Env, CacheOf(Call->self.cache)->ModelClass, Call->self.n))
				{
					return UnlinkInSteps(Env, Call);
				}
			}
			return NextUnlink(Call);
		}
		catch (const std::exception& Exception)
		{
			Owner(Call->env)->Fail(Exception);
		}
		return 0;
	}

	uint8_t STRATA_CALL BaseUnlink(st_call* Call) noexcept
	{
		const FEntry Env = Enter(Call->env);
		const bool bOutermost = Env->Deleting.empty();
		std::vector<st_id> Ids;
		std::vector<uint32_t> Rows;
		uint32_t ModelNumber = 0;
		uint32_t Guard = 0;
		uint8_t Ok = 1;
		bool bLeftAbove = false; // a cascade under way removes them, and lets go of them then
		try
		{
			FCache& Cache = RequirePointed(CacheOf(Call->self.cache));
			ModelNumber = Cache.ModelClass->Abi.index;
			TakeForDeleting(Env, Call->self, Ids, Rows);
			if (bOutermost && GoesOnInSteps(Env, Cache.ModelClass, Ids.size()))
			{
				Env->bTriedMarks = Env->bTriedMarks || Env->UnlinkTried == Call;
				MarkForDeleting(Env, Cache, Ids, Rows);
			}
			else if (!Ids.empty())
			{
				bLeftAbove = DeleteRecords(Env, Cache, Ids, Rows, bOutermost, Guard);
			}
			if (Guard != 0U)
			{
				const uint32_t Other = Guard;
				Guard = 0;
				Env->SavepointEnd(Other, true);
			}
		}
		catch (const std::exception& Exception)
		{
			if (Guard != 0U)
			{
				Env->SavepointGiveUp(Guard);
			}
			Env->Fail(Exception);
			Ok = 0;
		}
		if (!bLeftAbove)
		{
			LetGo(Env, ModelNumber, Ids);
		}
		return Ok;
	}

} // namespace Strata::Core
