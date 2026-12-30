// Which records a change is felt by: those that lead to the changed ones along a path of links.
//
// The path is followed from its end to its start. A step that is a list ("line_ids") is the records' own link back to who
// has them, and where this transaction keeps the records and has read that link, it is answered from memory. The rest of the
// path, and every record not known for certain, is asked of the database.
#include "records/ReachedRecords.h"

#include "Strata/Sdk.h"
#include "access/Access.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Cache.h"
#include "records/EnvParts.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// The field the last step of the path names, seen from `From`, and its model; null where a step is none this follows from memory.
		std::pair<const FModelClass*, const FField*> LastStepOf(const FModelClass* From, std::string_view Path)
		{
			const FModelClass* Model = From;
			const FModelClass* Of = nullptr;
			const FField* Step = nullptr;
			for (size_t Begin = 0; Begin <= Path.size();)
			{
				if (Model == nullptr)
				{
					return {nullptr, nullptr};
				}
				const size_t End = std::min(Path.find('.', Begin), Path.size());
				const int Slot = Model->Find(MakePermanentName(Path.substr(Begin, End - Begin)));
				if (Slot < 0 || Model->Fields.at(NumberAs<size_t>(Slot)).bInherited)
				{
					return {nullptr, nullptr};
				}
				Of = Model;
				Step = &Model->Fields.at(NumberAs<size_t>(Slot));
				Model = Step->LinkedModel;
				Begin = End + 1;
			}
			return {Of, Step};
		}

		// Who has these records in the list `List`, by their link back. Nothing where that is not certain: a record this
		// transaction does not keep may have been given to another since it was read, one whose link was not read yet or is to
		// be worked out again says nothing, and one on its way out reads as none though the row still names it.
		std::optional<std::vector<st_id>> HoldersInMemory(FEnv& Env, const FField& List, const std::vector<st_id>& Ids)
		{
			const FModelClass& Listed = RequirePointed(List.LinkedModel);
			const FCache* const Cache = Env.Caches.Find(&Listed);
			const auto Slot = NumberAs<uint32_t>(Listed.Find(List.Inverse));
			if (Cache == nullptr || !LinksToOneOnItsWayOut(&Env, Listed.Fields.at(Slot)).empty())
			{
				return std::nullopt;
			}
			std::set<st_id> Holders;
			for (const st_id Id : Ids)
			{
				const auto Row = Cache->RowOf.find(Id);
				if (Row == Cache->RowOf.end() || Cache->Stamps.at(Row->second) != FCache::StampKept)
				{
					return std::nullopt;
				}
				const uint8_t State = StateItself(Cache->States.at(Slot).at(Row->second));
				if (State == 1)
				{
					Holders.insert(Cache->Get(Row->second, Slot).IntValue);
				}
				else if (State != 2) // 2: it has no link, and nobody has it
				{
					return std::nullopt;
				}
			}
			return std::vector<st_id>(Holders.begin(), Holders.end());
		}

		// Whether the cache holds a value of the field for any record, also one put aside for another value of the context.
		bool IsInMemory(const FCache& Cache, uint32_t Slot)
		{
			constexpr auto IsThere = [](uint8_t State) noexcept
			{ return State != 0; };
			return std::ranges::any_of(Cache.States.at(Slot), IsThere) || std::ranges::any_of(Cache.Aside, [&](const FColumnAside& Old)
			{ return Old.Slot == Slot && std::ranges::any_of(Old.States, IsThere); });
		}

	} // namespace

	bool IsFelt(const FEnv& Env, const FModelClass* Model, uint32_t Slot)
	{
		std::vector<std::pair<const FModelClass*, uint32_t>> Asked{{Model, Slot}}; // one may be worked out from itself in another record
		for (size_t Next = 0; Next < Asked.size(); ++Next)
		{
			const auto [Of, At] = Asked.at(Next);
			const FField& Field = RequirePointed(Of).Fields.at(At);
			const FCache* const Cache = Env.Caches.Find(Of);
			if (Field.Stored() || !Field.Watchers.empty() || (Cache != nullptr && IsInMemory(*Cache, At)))
			{
				return true;
			}
			for (const FField::FTrigger& Trigger : Field.Triggers)
			{
				const std::pair<const FModelClass*, uint32_t> Further{Trigger.Target, Trigger.Slot};
				if (std::ranges::find(Asked, Further) == Asked.end())
				{
					Asked.push_back(Further);
				}
			}
		}
		return false;
	}

	std::vector<st_id> RecordsReaching(FEnv* InEnv, FModelClass* From, const std::string& Path, const std::vector<st_id>& Ids, bool bFromMemory)
	{
		FEnv& Env = RequirePointed(InEnv);
		std::string Left = Path;
		std::vector<st_id> Reached = Ids;
		while (bFromMemory && !Left.empty() && !Reached.empty())
		{
			const auto [Of, Step] = LastStepOf(From, Left);
			// access: none, as the search below: whether anything there is can hold a link to them, which nobody is told
			if (Step != nullptr && Step->Type == ST_F_MANY2ONE && Step->Stored() && Env.Store().IsLinkedByNobody(Of->Table, Step->Column, RequirePointed(Step->LinkedModel).Table, Reached))
			{
				Reached.clear(); // they were made just now
				break;
			}
			if (Step == nullptr || Step->Type != ST_F_ONE2MANY)
			{
				break;
			}
			std::optional<std::vector<st_id>> Holders = HoldersInMemory(Env, *Step, Reached);
			if (!Holders)
			{
				break;
			}
			Reached = *std::move(Holders);
			const size_t LastDot = Left.rfind('.');
			Left = LastDot == std::string::npos ? std::string() : Left.substr(0, LastDot);
		}
		if (!Left.empty() && !Reached.empty())
		{
			WriteComputed(&Env); // the search below must see what was worked out so far
			const st_value Value = Detail::IdsValue(Reached.data(), NumberAs<uint32_t>(Reached.size()));
			// access: none, the framework finds every record whose stored value depends on the change, also ones the user cannot see
			Reached = Env.Store().Search(From->Table, {SearchTerm(From, Left, ST_IN, Value)}, CountedPage(&Env));
		}
		return Reached;
	}

} // namespace Strata::Core
