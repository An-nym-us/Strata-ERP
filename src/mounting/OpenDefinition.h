// The definition an app is giving just now. A handle of one is good on the thread that asks the app, for as long as it is
// asked. One that an app kept, gave to another thread or mixed up with another is known by its address alone: nothing
// behind it is touched, as nothing may be there any more.
#pragma once

#include <Strata/Abi.h>

#include <cstdint>
#include <functional>

namespace Strata::Core
{

	struct FAppDef;
	struct FModelDef;

	// Lives while an app is asked. One begun inside another counts until it ends.
	class FOpenDefinition
	{
	public:
		enum class EAsked : uint8_t
		{
			Code,   // what the app's code brings, once, as it is mounted
			Records // what it declares out of a database's records: models and fields alone
		};
		FOpenDefinition(FAppDef& InApp, EAsked InWhat) noexcept;
		~FOpenDefinition();
		FOpenDefinition(const FOpenDefinition&) = delete;
		FOpenDefinition(FOpenDefinition&&) = delete;
		FOpenDefinition& operator=(const FOpenDefinition&) = delete;
		FOpenDefinition& operator=(FOpenDefinition&&) = delete;

		// This thread's; null when nobody is asked on it.
		static const FOpenDefinition* Now() noexcept;

		[[nodiscard]] FAppDef& App() const noexcept
		{
			return Asked;
		}
		[[nodiscard]] bool IsOfRecords() const noexcept
		{
			return What == EAsked::Records;
		}
		// The app or the model behind a handle; null when it is none of this definition's.
		[[nodiscard]] FAppDef* AppOf(st_appdef* Handle) const noexcept;
		[[nodiscard]] FModelDef* ModelOf(st_modeldef* Handle) const noexcept;

	private:
		std::reference_wrapper<FAppDef> Asked;
		EAsked What;
		const FOpenDefinition* Before;
	};

} // namespace Strata::Core
