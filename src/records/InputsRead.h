// What stored values were worked out from, for as long as a transaction lasts. Two that work at the same time do not see
// each other's changes: each could store a value the other's change has made wrong, and nobody would work it out again
// (502, 504). Who keeps this up, and what it is asked for, is in EnvInputs.cpp.
#pragma once

#include "basics/Values.h"

#include <Strata/Abi.h>

#include <cstdint>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	class FInputsRead
	{
	public:
		// The values read of records of one model, by record and field slot.
		using FOfModel = std::map<st_id, std::map<uint32_t, FVal>>;

		// These records were made here, or a link of theirs is another one now: until the commit nobody else finds what is
		// worked out through them, and so nobody else has it worked out again.
		void NoteLinksChanged(uint32_t Model, const std::vector<st_id>& Ids, bool bMade = false)
		{
			for (const st_id Id : Ids)
			{
				bool& bMadeHere = NewLinks[Model][Id];
				bMadeHere = bMadeHere || bMade;
			}
		}
		[[nodiscard]] bool HasNewLinks(uint32_t Model, st_id Id) const
		{
			return FindNew(Model, Id) != nullptr;
		}

		// Those of the records whose value of this field is worked out for the first time since they were last forgotten, in
		// the order of their ids; none that was made here, which nobody else has.
		std::vector<st_id> TakeUnkept(uint32_t Model, uint32_t Slot, const std::vector<st_id>& Ids)
		{
			std::set<st_id> Unkept;
			std::set<st_id>& Before = Kept[{Model, Slot}];
			for (const st_id Id : Ids)
			{
				const bool* const bMadeHere = FindNew(Model, Id);
				if ((bMadeHere == nullptr || !*bMadeHere) && Before.insert(Id).second)
				{
					Unkept.insert(Id); // each once: the second time it is among those kept before
				}
			}
			std::vector<st_id> InOrder(Unkept.begin(), Unkept.end());
			return InOrder;
		}
		// The rows may be another's again, or their values are read anew: all are kept once more before they are relied on.
		void ForgetKept() noexcept
		{
			Kept.clear();
		}

		// A stored value was worked out from this value of another record, through a link nobody else sees yet. The last one counts.
		void Note(uint32_t Model, uint32_t Slot, st_id Id, FVal Value)
		{
			Read[Model][Id][Slot] = std::move(Value);
		}
		// These fields are changed here: what is worked out from them is worked out again, and what they held says nothing any more.
		void Drop(uint32_t Model, const std::vector<uint32_t>& Slots, const std::vector<st_id>& Ids);
		[[nodiscard]] const std::map<uint32_t, FOfModel>& Noted() const noexcept
		{
			return Read;
		}

		// What was read has been held against the database, and is kept to the transaction from there on.
		void ForgetRead() noexcept
		{
			Read.clear();
		}
		// The records with new links, by model index, and whether each was made here.
		[[nodiscard]] const std::map<uint32_t, std::unordered_map<st_id, bool>>& Linked() const noexcept
		{
			return NewLinks;
		}

		// Another environment goes on with the transaction, or gives it back: what was read goes with it. Only between two with
		// the same classes: the numbers of models and fields are theirs.
		void MoveTo(FInputsRead& Other) noexcept
		{
			Other.NewLinks = std::move(NewLinks);
			Other.Read = std::move(Read);
			Other.ForgetKept();
			Forget();
		}
		// The transaction ended.
		void Forget() noexcept
		{
			NewLinks.clear();
			Read.clear();
			ForgetKept();
		}

	private:
		// Whether the record was made here; null when it has no new link.
		[[nodiscard]] const bool* FindNew(uint32_t Model, st_id Id) const
		{
			const auto Records = NewLinks.find(Model);
			if (Records == NewLinks.end())
			{
				return nullptr;
			}
			const auto Record = Records->second.find(Id);
			return Record == Records->second.end() ? nullptr : &Record->second;
		}

		std::map<uint32_t, std::unordered_map<st_id, bool>> NewLinks{};  // by model index: the records, and whether each was made here
		std::map<std::pair<uint32_t, uint32_t>, std::set<st_id>> Kept{}; // (model index, field slot): the records
		std::map<uint32_t, FOfModel> Read{};                             // by model index
	};

} // namespace Strata::Core
