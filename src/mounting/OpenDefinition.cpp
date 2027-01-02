// Which definition is being given on a thread, and what belongs to it.
#include "mounting/OpenDefinition.h"

#include "basics/AppHandles.h"
#include "models/Definitions.h"

#include <algorithm>

namespace Strata::Core
{

	namespace
	{
		constinit thread_local const FOpenDefinition* GAskedHere = nullptr;
	} // namespace

	FOpenDefinition::FOpenDefinition(FAppDef& InApp, EAsked InWhat) noexcept
		: Asked(InApp), What(InWhat), Before(GAskedHere)
	{
		GAskedHere = this;
	}

	FOpenDefinition::~FOpenDefinition()
	{
		GAskedHere = Before;
	}

	const FOpenDefinition* FOpenDefinition::Now() noexcept
	{
		return GAskedHere;
	}

	FAppDef* FOpenDefinition::AppOf(st_appdef* Handle) const noexcept
	{
		FAppDef* const Given = HostSide(Handle);
		return Given == &Asked.get() ? Given : nullptr;
	}

	FModelDef* FOpenDefinition::ModelOf(st_modeldef* Handle) const noexcept
	{
		FModelDef* const Given = HostSide(Handle);
		const bool bOfThis = std::ranges::any_of(Asked.get().Models, [Given](const FModelDef& Model) noexcept
		{ return &Model == Given; });
		return bOfThis ? Given : nullptr;
	}

} // namespace Strata::Core
