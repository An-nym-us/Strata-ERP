// How a field of a model is found by its name, for C++: what Abi.h does for C, with the step a C++ compiler takes for safe.
// Included by Abi.h alone, in the middle of it.
#pragma once

static inline const st_field_slot* st_find_slot(const st_model* Model, st_name Name)
{
	if (Name == 0U)
	{
		return nullptr;
	}
	// The table holds a power of two of slots and always an empty one, where the search ends.
	for (uint32_t At = st_slot_hash(Name) & Model->fmask;; At = (At + 1) & Model->fmask)
	{
		const st_field_slot* const Slot = std::next(Model->ftab, static_cast<std::ptrdiff_t>(At));
		if (Slot->name == Name)
		{
			return Slot;
		}
		if (Slot->name == 0)
		{
			return nullptr;
		}
	}
}
