// From a path under /api to what answers it, for a person whose request it is known to be.
#pragma once
#include "login/Auth.h"
#include "server/ServerReply.h"

#include <Strata/sdk/SdkChecks.h>
#include <Strata/sdk/SdkFixed.h>

#include <string>
#include <string_view>
#include <vector>

namespace Strata::Server
{
	// The words of a path, between its slashes. A path comes without its query string, so a '?' in it is a letter of it.
	std::vector<std::string> SplitPath(const std::string& Path);

	// The first words after /api in the paths there are, besides /api/session, with what may follow.
	struct FKnownPath
	{
		std::string_view First;
		TFixedList<std::string_view, 10> Rest;
	};
	TListView<const FKnownPath> KnownPaths();
	bool IsKnownPath(std::string_view First);

	// Answers a path under /api (Handle() turned the others away).
	FReply Route(const Core::Auth::FWho& Who, const std::string& Method, const std::string& Path, const std::string& Body, int64_t Asker);
} // namespace Strata::Server
