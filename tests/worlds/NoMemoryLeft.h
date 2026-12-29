// A test program without memory, for real: the system gives it no more, and what it had left is taken.
#pragma once
#include <new>

// While one lives, every piece of memory asked for is refused, down to the smallest. Nothing may be checked meanwhile, as a
// check asks for memory: note what is seen in plain numbers and check it after.
class FNoMemoryLeft
{
public:
	FNoMemoryLeft() noexcept(false);
	~FNoMemoryLeft();
	FNoMemoryLeft(const FNoMemoryLeft&) = delete;
	FNoMemoryLeft(FNoMemoryLeft&&) = delete;
	FNoMemoryLeft& operator=(const FNoMemoryLeft&) = delete;
	FNoMemoryLeft& operator=(FNoMemoryLeft&&) = delete;

private:
	struct FTaken
	{
		FTaken* Next;
	};
	FTaken* Newest = nullptr;
	std::new_handler WhenRefused; // the test program ends itself there, as one over its memory (STRATA_TEST_MEMORY)
};
// Whether the system can be asked for that: with the address sanitizer the program ends when there is none left.
bool CanBeWithoutMemory() noexcept;
// Whether other threads go on meanwhile. Not on Windows: it gives a thread its stack piece by piece, and ends the program when
// there is none left to give, or none for a thread that begins (838).
bool CanStartThreadsWithoutMemory() noexcept;
