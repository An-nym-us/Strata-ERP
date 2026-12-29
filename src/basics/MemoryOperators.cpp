// Every form of new and delete, counted (MemoryOperators.h). The forms for arrays, and those that give a null pointer instead
// of throwing, call these by themselves: the C++ standard has it so. A sanitizer finds what is wrong with memory by a new
// and delete of its own: with one these are left out, and nothing is counted. The forms for blocks that begin at multiples of
// more than sixteen bytes stay as they are, and uncounted: nothing here asks for such a block.
#include "MemoryOperators.h"

#include <algorithm>
#include <cstddef>
#include <new>

#ifdef _WIN32
#	include "WindowsNames.h"
#	include <sal.h>
#else
#	include <cstdlib>
#	include <malloc.h>
#	include <memory>
#endif

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#	define STRATA_LEAVES_MEMORY_ALONE
#elif defined(__has_feature)
#	if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#		define STRATA_LEAVES_MEMORY_ALONE
#	endif
#endif

namespace
{
	using Strata::Counted::BytesOfBlock;

	// The system's own functions, which `malloc` and `free` call as well: a block of the one may go back by the other.
#ifdef _WIN32
	void* AskSystem(std::size_t Bytes) noexcept
	{
		return HeapAlloc(GetProcessHeap(), 0, (std::max)(Bytes, std::size_t{1})); // in brackets: Windows.h has a macro of this name
	}
	void GiveToSystem(void* Block) noexcept
	{
		HeapFree(GetProcessHeap(), 0, Block);
	}
	std::size_t SizeOf(const void* Block) noexcept
	{
		return HeapSize(GetProcessHeap(), 0, Block);
	}
	// Windows remembers how many bytes were asked for: a block going back is counted as it was when it was taken.
	void NoteLarger(const void* /*Block*/, std::size_t /*Counted*/) noexcept
	{
	}
#else
	void* AskSystem(std::size_t Bytes) noexcept
	{
		void* Block = nullptr;
		return posix_memalign(&Block, alignof(std::max_align_t), std::max(Bytes, std::size_t{1})) == 0 ? Block : nullptr;
	}
	void GiveToSystem(void* Block) noexcept
	{
		const std::unique_ptr<void, decltype(&std::free)> Gone(Block, &std::free);
	}
	std::size_t SizeOf(void* Block) noexcept
	{
		return malloc_usable_size(Block);
	}
	// Linux gives a little more now and then, and remembers only that: without this more would go back than was taken.
	void NoteLarger(void* Block, std::size_t Counted) noexcept
	{
		const std::size_t Whole = BytesOfBlock(SizeOf(Block));
		if (Whole > Counted)
		{
			Strata::Counted::Note(Whole - Counted);
		}
	}
#endif

	// Gives a block back that is counted as this many bytes.
	void GiveBack(void* Block, std::size_t Bytes) noexcept
	{
		Strata::Counted::Give(BytesOfBlock(Bytes));
		GiveToSystem(Block);
	}
} // namespace

namespace Strata::Counted
{
	const char* FMemoryRefused::what() const noexcept
	{
		return Words;
	}

	void* TakeBlock(std::size_t Bytes) noexcept
	{
		void* const Block = AskSystem(Bytes);
		if (Block != nullptr)
		{
			Note(BytesOfBlock(Bytes));
			NoteLarger(Block, BytesOfBlock(Bytes));
		}
		return Block;
	}

	void GiveBlock(void* Block) noexcept
	{
		if (Block != nullptr)
		{
			GiveBack(Block, SizeOf(Block));
		}
	}

	bool IsCounting() noexcept
	{
#ifdef STRATA_LEAVES_MEMORY_ALONE
		return false;
#else
		return true;
#endif
	}
} // namespace Strata::Counted

#ifndef STRATA_LEAVES_MEMORY_ALONE
#	ifdef _WIN32
#		define STRATA_GIVES_A_BLOCK [[nodiscard]] _Ret_notnull_ _Post_writable_byte_size_(Size) __declspec(allocator)
#	else
#		define STRATA_GIVES_A_BLOCK
#	endif
namespace
{
	// As `new` goes about it when the system has nothing: whoever was named with std::set_new_handler may make room, or throw.
	void MakeRoom()
	{
		auto* const Maker = std::get_new_handler();
		if (Maker == nullptr)
		{
			throw std::bad_alloc();
		}
		Maker();
	}
} // namespace

STRATA_GIVES_A_BLOCK void* operator new(std::size_t Size)
{
	const std::size_t Whole = BytesOfBlock(Size);
	Strata::Counted::Take(Whole); // before the system is asked, so that what is refused is never there
	while (true)
	{
		if (void* const Block = AskSystem(Size); Block != nullptr)
		{
			NoteLarger(Block, Whole);
			return Block;
		}
		try
		{
			MakeRoom();
		}
		catch (...)
		{
			Strata::Counted::Give(Whole);
			throw;
		}
	}
}

void operator delete(void* Block) noexcept
{
	Strata::Counted::GiveBlock(Block);
}

// speed: whoever gives a block back says how large it is, and Windows is not asked; Linux may have given more than that.
void operator delete(void* Block, std::size_t Size) noexcept
{
	if (Block != nullptr)
	{
#	ifdef _WIN32
		GiveBack(Block, Size);
#	else
		GiveBack(Block, std::max(Size, SizeOf(Block)));
#	endif
	}
}
#endif
