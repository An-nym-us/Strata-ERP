// The request a public app route is answering, as far as its environment is asked for it: who sent it and the form it
// brought (src/server/ServerAppRoutes.cpp puts it there, src/mounting/AppApi.cpp gives it to the app).
#pragma once

#include <string>
#include <vector>

namespace Strata::Core
{

	// One field of a form: a text, or a file, which has a name.
	struct FFormField
	{
		std::string Name, Value, FileName, ContentType;
	};

	struct FRouteCall
	{
		std::string Address; // the network address it came from; empty when nobody said
		std::vector<FFormField> Form;
	};

} // namespace Strata::Core
