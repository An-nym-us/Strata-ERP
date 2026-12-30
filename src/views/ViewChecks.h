// What a view is checked for when it is saved, beside its changes finding their place.
#pragma once

#include <Strata/BaseModels.h>

namespace pugi
{
	class xml_node;
} // namespace pugi

namespace Strata::Core
{

	// Refuses a view that is not what its type says or asks its model for what that does not have. It is checked as a
	// client would get it: the whole of the view it changes, with the changes of every other.
	void CheckView(const FRecordset& View);
	// The same for a view put together already: `Top` is its outermost element, `Root` the view that stands on its own, and
	// `View` the one a refusal names. FMissingPart when it names a field or method that is not there.
	void CheckWhole(const FRecordset& View, const FRecordset& Root, const pugi::xml_node& Top);

} // namespace Strata::Core
