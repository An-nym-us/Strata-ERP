// How much memory there is for this program.
#pragma once

#include <cstddef>

namespace Strata::Core
{

	// The bytes of memory the computer has, or the container this program runs in when it was given less. The largest number
	// there is when the system does not say.
	size_t MemoryOfComputer();

	// The bytes of it this program holds now, whoever in it and whether they are still used: freed ones may stay with it a while.
	size_t MemoryHeld();

	// Hands what was freed and stays with the program back to the system. A few milliseconds for each GB; never with a lock held.
	// Where threads are many it only gives back all when KeepLittleFreedMemory was called when the program began.
	void GiveMemoryBack();
	void KeepLittleFreedMemory();

} // namespace Strata::Core
