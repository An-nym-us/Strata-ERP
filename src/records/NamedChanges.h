// What changed in a transaction on the models and fields that apps follow by names given while the server runs (ir.follow): noted
// as it happens, and told to the apps once, last before the commit (NamedChanges.cpp). What a field's own app follows, by names in
// its code, is FollowedChanges.h.
#pragma once

#include "basics/Values.h"

#include <cstdint>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace Strata::Core
{

	struct FEnv;
	struct FField;
	struct FModelClass;

	// Who follows one model by its name (FollowersOf in access/Access.h).
	struct FNamedFollowers
	{
		struct FFollower
		{
			std::string Name{}; // the model whose _told_of_followed is called
			std::set<uint32_t> Slots{};
			bool bMade = false;
			bool bDeleted = false;
		};
		std::vector<FFollower> All{};
		std::set<uint32_t> Slots{}; // of all of them together
	};

	// The notes of a transaction, in the order they came. Each says what it is about once: a field's first value of the
	// transaction is what it held before any of it.
	class FNamedChanges
	{
	public:
		// What a note without a field says of its record.
		static constexpr uint32_t Made = UINT32_MAX;
		static constexpr uint32_t FromOutside = UINT32_MAX - 1; // somebody who is no colleague had a hand in it
		struct FNote
		{
			uint32_t Savepoint; // the number of the last one that was set by then
			uint32_t Model;
			uint32_t Slot; // or one of the two above
			st_id Id;
			FVal Before;
		};

		void Note(FNote One)
		{
			if (Known.emplace(One.Model, One.Slot, One.Id).second)
			{
				Notes.push_back(std::move(One));
			}
		}
		[[nodiscard]] bool Has(uint32_t Model, uint32_t Slot, st_id Id) const
		{
			return Known.contains({Model, Slot, Id});
		}
		[[nodiscard]] bool IsEmpty() const noexcept
		{
			return Notes.empty();
		}
		// The work went back to the savepoint with this number: what was noted after it was set never was. 0: nothing was.
		void ForgetSince(uint32_t Savepoint);
		// All of it, taken to be told.
		std::vector<FNote> Take() noexcept
		{
			Known.clear();
			return std::exchange(Notes, {});
		}
		// Another environment goes on in the transaction, or gives it back.
		void SwapWith(FNamedChanges& Other) noexcept
		{
			std::swap(Notes, Other.Notes);
			std::swap(Known, Other.Known);
			std::swap(bTelling, Other.bTelling);
			std::swap(bForOutside, Other.bForOutside);
		}

		// The whole work is done for somebody who is no colleague: a visitor, another program.
		void WorkForOutside() noexcept
		{
			bForOutside = true;
		}
		[[nodiscard]] bool IsForOutside() const noexcept
		{
			return bForOutside;
		}

		// The apps are being told, for as long as one of these lives. What they change meanwhile is told to nobody this way, or
		// two that follow each other would never end.
		class FTelling
		{
		public:
			explicit FTelling(FNamedChanges& Of) noexcept
				: Changes(Of), bEarlier(std::exchange(Of.bTelling, true))
			{
			}
			~FTelling()
			{
				Changes.bTelling = bEarlier;
			}
			FTelling(const FTelling&) = delete;
			FTelling(FTelling&&) = delete;
			FTelling& operator=(const FTelling&) = delete;
			FTelling& operator=(FTelling&&) = delete;

		private:
			FNamedChanges& Changes;
			bool bEarlier;
		};
		[[nodiscard]] bool IsTelling() const noexcept
		{
			return bTelling;
		}

	private:
		std::vector<FNote> Notes{};
		std::set<std::tuple<uint32_t, uint32_t, st_id>> Known{}; // the model, slot and id of each note
		bool bTelling = false;
		bool bForOutside = false;
	};

	// Whether an app is to hear of what is done now to records of the model.
	bool IsFollowedByName(FEnv* Env, const FModelClass* Model);
	// Whether anybody is to hear of a change of this field: a method of its model's (AfterChange), or an app by its name.
	bool IsFollowed(FEnv* Env, const FModelClass* Model, const FField& Field);
	// Notes it for the apps that follow the model by its name; nothing where none does.
	void NoteNamedChange(FEnv* Env, const FModelClass* Model, const FField& Field, st_id Id, const FVal& Before);
	// This transaction made the record.
	void NoteNamedMade(FEnv* Env, const FModelClass* Model, st_id Id);
	// These records are about to be deleted, and may be: who follows the model is told now, while they are there.
	void TellOfDeleting(FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids);
	// Tells of the rest, last before the commit. An app may refuse: nothing is saved then.
	void TellNamedFollowers(FEnv* Env);

} // namespace Strata::Core
