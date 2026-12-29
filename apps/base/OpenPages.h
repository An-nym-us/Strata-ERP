// The pages that are opened without a login, from a secret link (apps/base/models/ir_open_page.h).
#pragma once

#include <string>
#include <string_view>

namespace Strata::Core::OpenPages
{

	struct FPage
	{
		int Status = 200;
		std::string Html{};
	};

	// The page a link leads to. `Choice`: the answer pressed in the email, which is only marked: programs that look into
	// emails follow every link, and answer nothing.
	FPage Show(std::string_view Secret, std::string_view Choice);
	// Gives the answer to the record's model, and the page that says thank you.
	FPage Take(std::string_view Secret, std::string_view Choice, std::string_view Comment);

} // namespace Strata::Core::OpenPages
