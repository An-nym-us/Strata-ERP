// Fuzz target: a form a stranger sends to an app's public page (src/server/FormBody.cpp), as a browser writes one: the first
// line of the input is its Content-Type, the rest the body. Whatever is sent, what an app is given has names, is bounded, is
// text where it says so, and a file's name is no path.
#include "Fuzz.h"
#include "Strata/Sdk.h"
#include "records/RouteCall.h"

#include <basics/Text.h>
#include <server/FormBody.h>
#include <server/ServerReply.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

using namespace Strata;

STRATA_FUZZ_TARGET(RouteForm)
{
	const size_t End = std::min(Input.find('\n'), Input.size());
	const std::string Kind(Input.substr(0, End));
	const std::string Body(Input.substr(std::min(End + 1, Input.size())));
	if (!Server::IsFormKind(Kind))
	{
		return; // such a body never comes this far
	}
	std::vector<Core::FFormField> Form;
	try
	{
		Form = Server::ReadForm(Kind, Body);
	}
	catch (const Server::FProblem& Problem)
	{
		Fuzz::Expect(Problem.Status() == 400, "a form is refused as something else than a bad request");
		return;
	}
	const auto IsPlain = [](const std::string& Text)
	{ return std::ranges::none_of(Text, Ascii::IsControl); };
	size_t Bytes = 0;
	Fuzz::Expect(Form.size() <= Server::MostFormFields, "more fields than a form may have");
	for (const Core::FFormField& Field : Form)
	{
		Bytes += Field.Value.size();
		Fuzz::Expect(!Field.Name.empty() && Field.Name.size() <= Server::LongestFieldName && Core::IsUtf8(Field.Name), "a field without a name that is one");
		Fuzz::Expect(!Field.FileName.empty() || (Core::IsUtf8(Field.Value) && !Strata::HasPart(Field.Value, '\0') && Field.ContentType.empty()), "a text that is none");
		Fuzz::Expect(Field.FileName.size() <= Server::LongestFieldName && Field.FileName.find_first_of("/\\") == std::string::npos && Field.FileName != "." && Field.FileName != ".." && IsPlain(Field.FileName), "a file's name that is a path");
		Fuzz::Expect(IsPlain(Field.ContentType), "a kind that is no plain line");
	}
	Fuzz::Expect(Bytes <= Body.size(), "a form that grew");
}
