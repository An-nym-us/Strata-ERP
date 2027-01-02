// Telling apps of changes on the models they follow by names given while the server runs (NamedChanges.h).
#include "records/NamedChanges.h"
#include "Strata/Sdk.h"
#include "access/Access.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "records/EnvParts.h"
#include "records/Environment.h"
#include "records/FollowedChanges.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		constexpr TMethod<void(std::string_view, FRecordset, bool)> ToldOfFollowed{"_told_of_followed"}; // base/models/ir_follow.h
		constexpr size_t MostAtOnce = 1000;                                                              // records in one call

		// Who follows the model, for what is done now; null: nobody, or it is a form being filled in, what a follower does, or
		// what an app brings with it while it is set up.
		const FNamedFollowers* WhoHears(FEnv* Env, const FModelClass* Model)
		{
			return Env->bDraft || Env->Named.IsTelling() || Env->UnfitViews != nullptr ? nullptr : FollowersOf(Env, Model);
		}

		bool IsDoneFromOutside(const FEnv& Env)
		{
			static const st_name Outside = MakePermanentName("from_outside");
			const FVal* const Said = Env.ContextValue(Outside);
			return Env.Named.IsForOutside() || (Said != nullptr && Said->IntValue != 0);
		}

		void Note(FEnv& Env, const FModelClass* Model, uint32_t Slot, st_id Id, const FVal& Before)
		{
			const uint32_t Savepoint = Env.Transaction.LatestSavepoint();
			Env.Named.Note({.Savepoint = Savepoint, .Model = Model->Abi.index, .Slot = Slot, .Id = Id, .Before = Before});
			if (IsDoneFromOutside(Env))
			{
				Env.Named.Note({.Savepoint = Savepoint, .Model = Model->Abi.index, .Slot = FNamedChanges::FromOutside, .Id = Id, .Before = {}});
			}
		}

		// What is noted of one model.
		struct FOfModel
		{
			std::set<st_id> Made{};
			std::set<st_id> Outside{};
		};

		// Calls the method of one follower with these records, so many at a time: those that are still there, as whoever was told
		// before may have deleted some. The ones about to be deleted are there, though a search may not find them any more.
		void Tell(FEnv* Env, const std::string& Follower, std::string_view What, const FModelClass* Model, const std::vector<st_id>& Ids, bool bOutside)
		{
			const FRecordset Hears = ModelOf(Env, FindPermanentName(Follower)).Sudo();
			const FRecordset Of = ModelOf(Env, Model->Name).Sudo();
			for (size_t From = 0; From < Ids.size(); From += MostAtOnce)
			{
				const std::vector<st_id> Some(Ids.begin() + NumberAs<std::ptrdiff_t>(From), Ids.begin() + NumberAs<std::ptrdiff_t>(std::min(Ids.size(), From + MostAtOnce)));
				const FRecordset There = What == "deleted" ? Of.Browse(Some) : Of.Browse(Some).Exists();
				if (!There.IsEmpty())
				{
					ToldOfFollowed(Hears, What, There, bOutside);
				}
			}
		}
		// The same, those that somebody from outside had a hand in apart from the others.
		void TellApart(FEnv* Env, const std::string& Follower, std::string_view What, const FModelClass* Model, const std::set<st_id>& Ids, const std::set<st_id>& Outside)
		{
			std::vector<st_id> Ours;
			std::vector<st_id> Theirs;
			for (const st_id Id : Ids)
			{
				(Outside.contains(Id) ? Theirs : Ours).push_back(Id);
			}
			Tell(Env, Follower, What, Model, Ours, false);
			Tell(Env, Follower, What, Model, Theirs, true);
		}

		// The records on which a field this one follows is no longer what it was; not those that are gone.
		std::set<st_id> ReallyChanged(FEnv& Env, const FModelClass* Model, const FNamedFollowers::FFollower& Follower, const FFollowedChanges::FBefore& Before)
		{
			std::set<st_id> Out;
			for (const uint32_t Slot : Follower.Slots)
			{
				const auto Found = Before.find({Model->Abi.index, Slot});
				if (Found == Before.end() || Env.FilledAnew.contains({Model->Abi.index, Slot}))
				{
					continue;
				}
				std::vector<st_id> Ids;
				std::ranges::copy(std::views::keys(Found->second), std::back_inserter(Ids));
				// access: none, what is stored now is compared with what was, and shown to nobody
				const std::vector<std::vector<FVal>> Rows = Env.Store().Read(Model->Table, Ids, {Model->Fields.at(Slot).Column});
				for (size_t Index = 0; Index < Ids.size(); ++Index)
				{
					if (!Rows.at(Index).empty() && Compare(Rows.at(Index).at(0), Found->second.at(Ids.at(Index))) != 0)
					{
						Out.insert(Ids.at(Index));
					}
				}
			}
			return Out;
		}

		void TellAll(FEnv& Env, const std::vector<FNamedChanges::FNote>& Notes)
		{
			std::map<uint32_t, FOfModel> Noted;
			FFollowedChanges::FBefore Before;
			for (const FNamedChanges::FNote& One : Notes)
			{
				FOfModel& Of = Noted[One.Model];
				if (One.Slot == FNamedChanges::Made)
				{
					Of.Made.insert(One.Id);
				}
				else if (One.Slot == FNamedChanges::FromOutside)
				{
					Of.Outside.insert(One.Id);
				}
				else
				{
					Before[{One.Model, One.Slot}].emplace(One.Id, One.Before);
				}
			}
			FFollowedChanges::FTelling Telling(Env.Changes);
			for (const auto& [Index, Of] : Noted)
			{
				const FModelClass* const Model = Env.ModelRegistry->ModelAt(Index);
				const FNamedFollowers* const Followers = FollowersOf(&Env, Model);
				const std::vector<FNamedFollowers::FFollower> All = Followers == nullptr ? std::vector<FNamedFollowers::FFollower>() : Followers->All; // kept: one of them may renew its list
				for (const FNamedFollowers::FFollower& Follower : All)
				{
					const std::set<st_id> Changed = ReallyChanged(Env, Model, Follower, Before);
					Telling.Tell(Before);
					if (Follower.bMade)
					{
						TellApart(&Env, Follower.Name, "made", Model, Of.Made, Of.Outside);
					}
					TellApart(&Env, Follower.Name, "changed", Model, Changed, Of.Outside);
				}
			}
			Flush(&Env); // what they changed in turn
		}
	} // namespace

	void FNamedChanges::ForgetSince(uint32_t Savepoint)
	{
		while (!Notes.empty() && Notes.back().Savepoint >= Savepoint)
		{
			Known.erase({Notes.back().Model, Notes.back().Slot, Notes.back().Id});
			Notes.pop_back();
		}
	}

	bool IsFollowedByName(FEnv* Env, const FModelClass* Model)
	{
		return WhoHears(Env, Model) != nullptr;
	}

	bool IsFollowed(FEnv* Env, const FModelClass* Model, const FField& Field)
	{
		if (Field.bFollowed)
		{
			return true;
		}
		const FNamedFollowers* const Followers = WhoHears(Env, Model);
		return Followers != nullptr && Followers->Slots.contains(Field.Slot);
	}

	void NoteNamedChange(FEnv* Env, const FModelClass* Model, const FField& Field, st_id Id, const FVal& Before)
	{
		if (const FNamedFollowers* const Followers = WhoHears(Env, Model); Followers != nullptr && Followers->Slots.contains(Field.Slot) && !Env->Named.Has(Model->Abi.index, FNamedChanges::Made, Id)) // a new one was nothing before
		{
			Note(RequirePointed(Env), Model, Field.Slot, Id, Before);
		}
	}

	void NoteNamedMade(FEnv* Env, const FModelClass* Model, st_id Id)
	{
		if (WhoHears(Env, Model) != nullptr)
		{
			Note(RequirePointed(Env), Model, FNamedChanges::Made, Id, {});
		}
	}

	void TellOfDeleting(FEnv* InEnv, const FModelClass* Model, const std::vector<st_id>& Ids)
	{
		FEnv& Env = RequirePointed(InEnv);
		const FNamedFollowers* const Followers = WhoHears(&Env, Model);
		if (Followers == nullptr)
		{
			return;
		}
		const std::vector<FNamedFollowers::FFollower> All = Followers->All; // kept: one of them may renew its list
		std::set<st_id> There;                                              // before this transaction
		std::set<st_id> Outside;
		for (const st_id Id : Ids)
		{
			if (!Env.Named.Has(Model->Abi.index, FNamedChanges::Made, Id))
			{
				There.insert(Id);
			}
			if (IsDoneFromOutside(Env) || Env.Named.Has(Model->Abi.index, FNamedChanges::FromOutside, Id))
			{
				Outside.insert(Id);
			}
		}
		const FNamedChanges::FTelling Telling(Env.Named);
		for (const FNamedFollowers::FFollower& Follower : All)
		{
			if (Follower.bDeleted)
			{
				TellApart(&Env, Follower.Name, "deleted", Model, There, Outside);
			}
		}
	}

	void TellNamedFollowers(FEnv* InEnv)
	{
		FEnv& Env = RequirePointed(InEnv);
		if (Env.Named.IsTelling())
		{
			throw FFault("an app that is told of changes cannot commit: what it is told of is not saved yet");
		}
		if (Env.Named.IsEmpty())
		{
			return;
		}
		std::vector<FNamedChanges::FNote> Notes = Env.Named.Take();
		try
		{
			const FNamedChanges::FTelling Telling(Env.Named);
			TellAll(Env, Notes);
		}
		catch (...)
		{ // one refused: whoever tries to commit again has them told again
			for (FNamedChanges::FNote& One : Notes)
			{
				Env.Named.Note(std::move(One));
			}
			throw;
		}
	}

} // namespace Strata::Core
