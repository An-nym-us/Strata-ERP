// The screens of a model nobody wrote a view for.
#pragma once

#include <string>

namespace Strata::Core
{

	struct FModelClass;

	// Whether a form of this model can have a <chatter/>: it took one of the mail app's mixins.
	// Not when it only shows the fields of a record it points at (_inherits): the messages are that record's.
	bool HasChatter(const FModelClass* Model);
	// A model nobody wrote a view for still shows: its fields, plainly. Refuses a kind of view the model has nothing for.
	std::string DefaultArch(const FModelClass* Model, const std::string& Type);

} // namespace Strata::Core
