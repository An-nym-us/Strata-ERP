// OpenSSL's lists (STACK_OF), by functions that know what each holds. Its own (sk_X509_num and the like) are macros that go through
// functions marked as unused, which clang says of each place that uses one. Each list's type is named without STACK_OF, whose word
// "struct" makes a new type inside a class for Visual Studio 2022.
#pragma once

#include <openssl/safestack.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

namespace Strata::Core::OpenSsl
{

	template <class ItemType>
	struct TListOf;
	template <>
	struct TListOf<X509>
	{
		using Type = ::stack_st_X509;
	};
	template <>
	struct TListOf<ASN1_OBJECT>
	{
		using Type = ::stack_st_ASN1_OBJECT;
	};
	template <>
	struct TListOf<X509_EXTENSION>
	{
		using Type = ::stack_st_X509_EXTENSION;
	};
	template <>
	struct TListOf<GENERAL_NAME>
	{
		using Type = ::stack_st_GENERAL_NAME;
	};
	// A list as OpenSSL's own functions take it, whatever it holds.
	template <class ItemType>
	OPENSSL_STACK* PlainList(typename TListOf<ItemType>::Type* List) noexcept
	{
		void* const Address = List;
		return static_cast<OPENSSL_STACK*>(Address);
	}
	template <class ItemType>
	const OPENSSL_STACK* PlainList(const typename TListOf<ItemType>::Type* List) noexcept
	{
		const void* const Address = List;
		return static_cast<const OPENSSL_STACK*>(Address);
	}

	// How many it holds; -1 for no list.
	template <class ItemType>
	int CountInList(const typename TListOf<ItemType>::Type* List) noexcept
	{
		return OPENSSL_sk_num(PlainList<ItemType>(List));
	}
	// The one at a place, which stays the list's.
	template <class ItemType>
	ItemType* InList(const typename TListOf<ItemType>::Type* List, int Index) noexcept
	{
		return static_cast<ItemType*>(OPENSSL_sk_value(PlainList<ItemType>(List), Index));
	}
	// Whether it was added, and is the list's now.
	template <class ItemType>
	bool AddToList(typename TListOf<ItemType>::Type* List, ItemType* Item) noexcept
	{
		return OPENSSL_sk_push(PlainList<ItemType>(List), Item) > 0;
	}
	// Frees a list with all it holds.
	template <class ItemType, auto FreeItem>
	void FreeList(typename TListOf<ItemType>::Type* List) noexcept
	{
		while (void* const One = OPENSSL_sk_pop(PlainList<ItemType>(List)))
		{
			// untested: what is left out gives memory back, which no test sees
			FreeItem(static_cast<ItemType*>(One));
		}
		// untested: what is left out gives memory back, which no test sees
		OPENSSL_sk_free(PlainList<ItemType>(List));
	}

} // namespace Strata::Core::OpenSsl
