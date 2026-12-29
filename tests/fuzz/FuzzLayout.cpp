// Fuzz target: a print layout (a view of type document) as an administrator writes it, printed (314). The layout is checked
// as any view is when it is saved; one that is taken is filled with the record "thing_one" and drawn as a PDF: its fields,
// domains, widgets, lists, the language and address it names. Whatever it says, what comes out is a PDF or a refusal.
#include "Fuzz.h"

#include <string>

#include <Strata/Base.h>

#include <documents/Print.h>

using namespace Strata;

STRATA_FUZZ_TARGET(Layout)
{
	const Fuzz::FScope Scope;
	const FEnv Env = Scope.Env();
	const FRecordset View = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "fuzz.thing.document"}, {"model", "fuzz.thing"}, {"type", "document"}, {"arch", Env.Hold(std::string(Input))}}));
	const Documents::FPrinted Printed = Documents::Print(Env.Ref("fuzz.thing_one"), View.Id());
	Fuzz::Expect(Printed.Bytes.starts_with("%PDF-") && Printed.Bytes.size() > 100, "a print is no PDF");
}
