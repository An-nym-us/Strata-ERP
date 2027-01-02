// Copies of printed documents. A copy stands by itself: it has no layer that leaves out what an app took away. So what was copied is
// kept beside it as it was (`studio_copied`), and the copy is written anew from that whenever an app or a role comes or goes.
#pragma once

#include <Strata/Sdk.h>

#include <string>

namespace Studio
{
	// The XML of a document under another name; all else of it stays, the roles of its parts too. `Arch`: from WholeWithRoles (Layer.h).
	std::string CopiedAs(const std::string& Arch, const std::string& Name);

	// Writes every copy anew without what is not there now, and with what is there again. One the engine refuses stays as it was, which
	// is logged; or, where `bStrict`, whoever took something away is refused. `System`: under Sudo.
	void FitCopies(const Strata::FEnv& System, bool bStrict = false);
} // namespace Studio
