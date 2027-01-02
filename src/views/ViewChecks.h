// What a view is checked for when it is saved, beside its changes finding their place.
#pragma once

#include <Strata/BaseModels.h>

#include <string_view>

namespace pugi
{
	class xml_node;
} // namespace pugi

namespace Strata::Core
{

	struct FEnv;
	struct FViewKind;

	// Refuses a view that is not what its type says or asks its model for what that does not have. It is checked as a
	// client would get it: the whole of the view it changes, with the changes of every other.
	void CheckView(const FRecordset& View);
	// The same for a view put together already: `Top` is its outermost element, `Kind` what it is of, and `View` the one a
	// refusal names. FMissingPart when it names a field or method that is not there. `Asker`: who is changing the view just now.
	// In what the changes being edited had to do with (ViewMarks.h), a field kept from that user is one that is not there.
	// `Whose`: the view being saved, as the marks name it, which answers for what it says of how the screen behaves (AttributeChecks.h);
	// empty: that is not looked at.
	void CheckWhole(const FRecordset& View, const FViewKind& Kind, const pugi::xml_node& Top, FEnv* Asker = nullptr, std::string_view Whose = {});

} // namespace Strata::Core
