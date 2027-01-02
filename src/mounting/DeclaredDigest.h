// A digest of what the apps of a database declare out of its records, as the classes in use have it. It stands in the database
// beside the number of the classes (IStore::NewClassesNumber), so that a server that takes them up proves that it made the same.
#pragma once

#include <string>

namespace Strata::Core
{
	struct FGiven;

	// SHA-256 over every app, model, field, attribute and rule that was declared, and over what of it was left out, in an order
	// of its own: that of their names. Nothing in it is of this process alone, as the numbers of names are.
	// review: that it says all that DeclareTheSame compares: what is missing here may differ between two servers unnoticed
	std::string FingerprintOf(const FGiven& Given);
} // namespace Strata::Core
