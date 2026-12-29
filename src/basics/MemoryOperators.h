// The memory a program or a library asks for with `new` goes one way, all of it, so that it is counted whoever asks:
// MemoryOperators.cpp replaces every form of new and delete, and tells what is named here. It is built into the host, which
// says in HeldMemory.cpp what becomes of the count, and on Windows into the library of each app (cmake/AppMemory.cpp), as
// every library has a new of its own there. On Linux an app's library uses the host's.
#pragma once

#include <cstddef>
#include <new>

namespace Strata::Counted
{

	// Memory that `new` refuses to a piece of work, and why. To whoever asked for it, it is memory that ran out; to say it
	// takes none.
	class FMemoryRefused : public std::bad_alloc
	{
	public:
		explicit FMemoryRefused(const char* InWords) noexcept
			: Words(InWords)
		{
		}
		FMemoryRefused(const FMemoryRefused&) noexcept = default;
		FMemoryRefused(FMemoryRefused&&) noexcept = default;
		FMemoryRefused& operator=(const FMemoryRefused&) noexcept = default;
		FMemoryRefused& operator=(FMemoryRefused&&) noexcept = default;
		~FMemoryRefused() override = default;
		[[nodiscard]] const char* what() const noexcept override;

	private:
		const char* Words; // they last as long as the program
	};

	// This many bytes are about to be taken. Throws an FMemoryRefused when they may not be, and has not counted them then.
	void Take(std::size_t Bytes);
	// So many were taken already, and are counted without a word.
	void Note(std::size_t Bytes) noexcept;
	// So many were given back, by whichever thread took them.
	void Give(std::size_t Bytes) noexcept;

	// What a block of this many bytes takes of the computer: a few bytes of the system's own, in steps of sixteen.
	constexpr std::size_t BytesOfBlock(std::size_t Bytes) noexcept
	{
		constexpr std::size_t Own = 8;
		constexpr std::size_t Step = 16;
		constexpr std::size_t Least = 32;
		constexpr std::size_t Most = std::size_t{1} << 62U; // nobody has as much; a sum with it stays a number
		const std::size_t Whole = Bytes < Most ? (Bytes + Own + Step - 1) / Step * Step : Most;
		return Whole < Least ? Least : Whole;
	}

	// For a library written in C that takes its functions for memory from outside: blocks that are counted, and never refused,
	// as such a library may not outlive a refusal; the work is stopped after it. Null when the computer has no more.
	void* TakeBlock(std::size_t Bytes) noexcept;
	void GiveBlock(void* Block) noexcept;

	// Whether new and delete are the ones that count: not in a program built with a sanitizer that has its own.
	bool IsCounting() noexcept;

} // namespace Strata::Counted
