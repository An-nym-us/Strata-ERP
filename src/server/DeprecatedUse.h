// What a request uses that a later version of Strata will no longer have (basics/Version.h): whoever wrote the program that
// asks is told in the answer, in a header "Warning", and the server's own people once, in the notices for the operator.
#pragma once

#include "Strata/Server.h"

#include <set>
#include <string>
#include <string_view>

namespace Strata::Server
{

	// The request this thread answers uses `Kind` `Name` ("field", "sale.order.name"). Called only once it is sure that whoever
	// asks may know of it: what is said of something hidden would tell that it is there.
	void NoteUse(std::string_view Kind, const std::string& Name);

	// Gathers what is noted while it lives, for one request.
	class FDeprecatedUse
	{
	public:
		FDeprecatedUse() noexcept(false);
		~FDeprecatedUse();
		FDeprecatedUse(const FDeprecatedUse&) = delete;
		FDeprecatedUse& operator=(const FDeprecatedUse&) = delete;
		FDeprecatedUse(FDeprecatedUse&&) = delete;
		FDeprecatedUse& operator=(FDeprecatedUse&&) = delete;

		// Writes it into the answer, with the address asked for if that goes too.
		void Say(FReply& Answer, const std::string& Path);

	private:
		std::set<std::string> Used{}; // what is said of each, as people read it
	};

} // namespace Strata::Server
