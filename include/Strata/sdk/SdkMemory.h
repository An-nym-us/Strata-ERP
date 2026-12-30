// Strata/SdkMemory.h
//
// The same memory seen as another type, for the host, for apps and for the connections to other servers (src/wire): text as
// the bytes OpenSSL takes and back, a structure in the place of its twin, a method's address as the interface carries it.
//
// It is safe because nothing here takes a pointer on trust alone: what the compiler can check it checks (sizes, alignment,
// that both sides are plain data), and a length goes with every start. Whoever needs such a step calls one of these; a step
// written anywhere else is refused by the analyzers. It asks no host for anything, so what talks to other servers can be built by itself.
// review: each function, as no tool sees what the bytes were before
#pragma once

#include "SdkChecks.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

namespace Strata::Detail
{

	// The bytes of a text, as OpenSSL and the PDF library read them. The text has to live as long as they are used.
	inline TListView<const unsigned char> BytesOf(std::string_view Text) noexcept
	{
		const void* const First = Text.data(); // bytes: letters, every one of them written
		return ListOf(static_cast<const unsigned char*>(First), Text.size());
	}

	// The room a text has from `At` to its end, for a library that writes bytes: make the text as long as they may be first.
	inline TListView<unsigned char> RoomIn(std::string& Text, size_t At = 0)
	{
		if (At > Text.size())
		{
			throw std::out_of_range("room behind the end of a text");
		}
		void* const First = Text.data(); // bytes: letters, every one of them written
		return ListOf(static_cast<unsigned char*>(First), Text.size()).subspan(At);
	}

	// Values whose every byte is part of what they hold: two alike are alike byte by byte. A structure with unused bytes between its
	// members is none (they hold whatever the memory held before), nor is a number with a fraction (0 and -0 are alike, their bytes not).
	template <class ValueType>
	concept CWholeBytes = std::is_trivially_copyable_v<ValueType> && std::has_unique_object_representations_v<ValueType> && !std::is_pointer_v<ValueType>;

	// The memory of a list of such values, as text to copy, to keep or to send.
	template <CWholeBytes ValueType>
	std::string_view TextOver(TListView<const ValueType> Values) noexcept
	{
		const void* const First = Values.data();
		// bytes: CWholeBytes lets no value in that has unused ones, so all that is given on is what the values hold
		return {static_cast<const char*>(First), Values.size_bytes()};
	}

	// The way back: such a list in the text it was kept as. The text has to live as long as the list is used; one that does
	// not hold whole values, or does not stand where they can, is refused.
	template <CWholeBytes ValueType>
	TListView<const ValueType> ValuesOver(std::string_view Text)
	{
		const void* const First = Text.data();
		if (Text.size() % sizeof(ValueType) != 0 || std::bit_cast<uintptr_t>(First) % alignof(ValueType) != 0)
		{
			throw std::invalid_argument("these bytes are no whole values");
		}
		return ListOf(static_cast<const ValueType*>(First), Text.size() / sizeof(ValueType));
	}

	// Bytes a library made, as text. No start is no text, and one that is said to have a length all the same is refused.
	inline std::string_view TextFrom(const unsigned char* First, size_t Count)
	{
		if ((First == nullptr) && Count != 0)
		{
			throw std::invalid_argument("bytes that are nowhere");
		}
		return (First != nullptr) ? TextOver(ListOf(First, Count)) : std::string_view();
	}

	// A structure of the interface as its twin in C++ (st_value as FValue): both plain in layout, of one size and alignment.
	// The twin has to be one whose only member is that structure, which the compiler cannot be asked.
	template <class TwinType, class GivenType>
	const TwinType* TwinOf(const GivenType* Given) noexcept
	{
		static_assert(std::is_standard_layout_v<TwinType> && std::is_standard_layout_v<GivenType>, "one of the two is no plain structure");
		static_assert(sizeof(TwinType) == sizeof(GivenType) && alignof(TwinType) == alignof(GivenType), "the two do not take the same place");
		static_assert(std::is_trivially_copyable_v<TwinType> && std::is_trivially_copyable_v<GivenType>, "one of the two owns something");
		const void* const Address = Given;
		return static_cast<const TwinType*>(Address);
	}

	// How far something lies behind the start of what holds it, and the way back from it: a field of a model class finds the
	// record it belongs to by this.
	inline size_t BytesBetween(const void* Start, const void* Later)
	{
		const auto First = std::bit_cast<uintptr_t>(Start);
		const auto Last = std::bit_cast<uintptr_t>(Later);
		if ((Start == nullptr) || Last < First)
		{
			throw std::invalid_argument("what is measured does not lie behind its start");
		}
		return Last - First;
	}
	template <class HolderType>
	const HolderType& HolderOf(const void* Part, size_t Distance) noexcept
	{
		const void* const Start = std::prev(static_cast<const char*>(Part), std::bit_cast<std::ptrdiff_t>(Distance));
		return *static_cast<const HolderType*>(Start);
	}

	// A function's address as the interface carries it (void*), and the function at such an address, null for none. What the
	// function takes and gives is not in the address: `FunctionType` has to be what it was made with. For a method the
	// registry has seen to that, as a method's number stands for its name and its signature together (method_id).
	template <class FunctionType>
	void* AddressOfFunction(FunctionType Function) noexcept
	{
		static_assert(std::is_pointer_v<FunctionType> && std::is_function_v<std::remove_pointer_t<FunctionType>>, "this is no function");
		// bytes: a number as wide as an address becomes that address; it has no unused ones, and what stands there is not read
		return std::bit_cast<void*>(std::bit_cast<uintptr_t>(Function));
	}
	template <class FunctionType>
	FunctionType FunctionAt(const void* Address) noexcept
	{
		static_assert(std::is_pointer_v<FunctionType> && std::is_function_v<std::remove_pointer_t<FunctionType>>, "this is no function");
		// bytes: a number as wide as an address becomes a function's; it has no unused ones, and what stands there is not read
		return std::bit_cast<FunctionType>(std::bit_cast<uintptr_t>(Address));
	}

} // namespace Strata::Detail
