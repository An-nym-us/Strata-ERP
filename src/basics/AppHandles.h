// The handles an app holds, and the host's own classes behind them. The app interface names an app being declared, a model,
// a set of values and the environment by types it says nothing about (st_appdef, st_vals), or by the part an app may read
// (st_env, st_cache). Each stands for one class of the host, and only the pairs listed here can be turned into each other:
// any other does not compile.
//
// It is safe as long as an app hands back only what the host gave it, which is what a handle is; and as long as the part an
// app may read stands first in its class (FEnv::Abi, FCache::Abi: "must stay first").
// review: that a handle came from the host cannot be seen here. An app runs in this process and is trusted with its memory
#pragma once

#include <Strata/Abi.h>

#include <type_traits>

namespace Strata::Core
{

	struct FAppDef;
	struct FCache;
	struct FEnv;
	struct FIdList;
	struct FModelDef;
	struct FValsObj;

	// The class behind a handle; there is none for a type that is not listed.
	template <class HandleType>
	struct THostClass;
	template <>
	struct THostClass<st_appdef>
	{
		using FType = FAppDef;
	};
	template <>
	struct THostClass<st_modeldef>
	{
		using FType = FModelDef;
	};
	template <>
	struct THostClass<st_vals>
	{
		using FType = FValsObj;
	};
	template <>
	struct THostClass<st_cache>
	{
		using FType = FCache;
	};
	// Its plain environment alone, never the sudo twin beside it: Owner() asks for that one's `main`.
	template <>
	struct THostClass<st_env>
	{
		using FType = FEnv;
	};
	// What the cell of a list points at. The cell of a text points at a true st_blob: which it is, the field's type says.
	template <>
	struct THostClass<st_blob>
	{
		using FType = FIdList;
	};

	// The host's object behind a handle, null for none. What an app was given to read alone stays so.
	template <class HandleType>
	THostClass<HandleType>::FType* HostSide(HandleType* Handle) noexcept
	{
		void* const Address = Handle;
		return static_cast<THostClass<HandleType>::FType*>(Address);
	}
	template <class HandleType>
	const THostClass<HandleType>::FType* HostSide(const HandleType* Handle) noexcept
	{
		const void* const Address = Handle;
		return static_cast<const THostClass<HandleType>::FType*>(Address);
	}
	// The handle of a host's object, as an app is given it: AppSide<st_vals>(&Values).
	template <class HandleType>
	HandleType* AppSide(typename THostClass<HandleType>::FType* Object) noexcept
	{
		void* const Address = Object;
		return static_cast<HandleType*>(Address);
	}

} // namespace Strata::Core
