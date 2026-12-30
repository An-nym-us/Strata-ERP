// The stored fields being worked out for every record of their tables, a batch at a time (WorkOutInBatches): in which order,
// and what depends on them, which waits until its turn instead of being worked out again after each batch.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace Strata::Core
{
	struct FModelClass;
	class FRegistry;

	class FFilledFields
	{
	public:
		using FPlace = std::pair<uint32_t, uint32_t>;            // a model's index and a field's slot
		using FByModel = std::map<uint32_t, std::set<uint32_t>>; // the slots, by the model's index

		explicit FFilledFields(FByModel Fields)
			: Waiting(std::move(Fields))
		{
		}
		// The fields of the next model, first one whose fields need none of the others that wait; none: all are worked out.
		std::optional<FByModel::value_type> TakeNext(const FRegistry& Registry);
		// A field of other records depends on what a batch changed: whether it waits for its turn. One that had its turn does
		// not (a tree, whose fields depend on their own): it is worked out again for the records concerned, as at any change.
		bool PutOff(const FRegistry& Registry, FPlace Field);

	private:
		FByModel Waiting;
		std::set<FPlace> Taken{};
		std::map<FPlace, bool> Known{}; // what PutOff answered of fields that are not stored
	};

} // namespace Strata::Core
