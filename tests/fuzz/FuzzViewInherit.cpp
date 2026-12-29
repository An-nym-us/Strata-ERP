// Fuzz target: views that change another one (xpath, an element written as itself, every
// position, attributes, move), saved as a request may save them on the fixed form of fuzz.thing.
// The input is up to four views, parted by a line "====", each changing the one before it; one
// that starts with "primary:" is a view of its own made out of the one before, one with "layer:" is a layer, whose changes
// are left out where they do not fit.
#include "Fuzz.h"

#include <Strata/Base.h>

using namespace Strata;

STRATA_FUZZ_TARGET(ViewInherit)
{
	const Fuzz::FScope Scope;
	const FEnv Env = Scope.Env();
	const st_id Form = Env.Ref("fuzz.thing_form").Id();
	st_id Parent = Form;
	for (std::string_view Part : Fuzz::Parts(Input, 4))
	{
		const bool bPrimary = Part.starts_with("primary:");
		const bool bLayer = Part.starts_with("layer:");
		if (bPrimary || bLayer)
		{
			Part.remove_prefix(Part.find(':') + 1);
		}
		Parent = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "fuzzed"}, {"model", "fuzz.thing"}, {"inherit_id", FValue::Ref(Parent)}, {"mode", bPrimary ? "primary" : "extension"}, {"layer", bLayer}, {"arch", Part}})).Id();
	}
	Fuzz::ShowView(Env, "fuzz.thing", Form);
	Fuzz::ShowView(Env, "fuzz.thing", Parent);
}
