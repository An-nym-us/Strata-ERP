// The program's own new and delete (src/basics/MemoryOperators.cpp) as functions with names of their own: tests ask them for
// blocks of any size, whichever way there is, to see what is counted, refused and given back.
#pragma once

#include <cstddef>
#include <new>

inline constexpr void* (&NewBytes)(std::size_t) = ::operator new;
inline constexpr void* (&NewBytesOrNone)(std::size_t, const std::nothrow_t&) noexcept = ::operator new;
inline constexpr void* (&NewListOfBytes)(std::size_t) = ::operator new[];
inline constexpr void (&DeleteBytes)(void*) noexcept = ::operator delete;
inline constexpr void (&DeleteBytesOfSize)(void*, std::size_t) noexcept = ::operator delete;
inline constexpr void (&DeleteListOfBytes)(void*) noexcept = ::operator delete[];
