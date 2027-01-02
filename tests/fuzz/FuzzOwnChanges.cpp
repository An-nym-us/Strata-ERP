// Fuzz target: the changes somebody writes for a screen in debug mode (src/views/OwnText.cpp, src/views/OwnChanges.cpp): tried
// on the form of fuzz.thing, then kept and shown. What was tried without a fault can be kept and drawn,
// and nothing that runs by itself is in a screen that was.
#include "Fuzz.h"
#include "views/OwnText.h"

#include "views/OwnChanges.h"

#include <algorithm>
#include <string>
#include <string_view>

#include <Strata/Base.h>

using namespace Strata;

STRATA_FUZZ_TARGET(OwnChanges)
{
	const Fuzz::FScope Scope;
	const FEnv Env = Scope.Env();
	const std::string Text(Input);
	const Core::FAskedScreen Form{.ViewId = 0, .Type = "form"};
	const Core::FScreenXml Tried = Core::ScreenXmlFor(Env["fuzz.thing"], Form, {.Text = &Text});
	for (const Core::FViewFault& Fault : Tried.Faults)
	{
		Fuzz::Expect(Fault.Line >= 1 && Fault.Column >= 0 && !Fault.Why.empty(), "a fault without a line or words");
	}
	if (!Tried.Faults.empty())
	{
		return;
	}
	for (const char* Never : {"<script", "<style", "<iframe", " onclick=", " href=", " style=", " src=", "strata-from"})
	{
		Fuzz::Expect(std::ranges::search(Tried.Arch, std::string_view(Never)).empty(), "a screen holds what none may");
	}
	Core::KeepOwnChanges(Env["ir.ui.view"], {.Model = "fuzz.thing", .Type = Tried.Type}, Tried, Text);
	Fuzz::ShowView(Env, "fuzz.thing", Tried.Id);
	Fuzz::Expect(Core::ScreenXmlFor(Env["fuzz.thing"], Form).Arch == Tried.Arch, "what is kept is not what was tried");
}
