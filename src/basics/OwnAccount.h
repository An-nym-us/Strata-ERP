// Who may change a file or folder of this computer: asked before a server or a command loads code, so that one whose code an
// ordinary account could rewrite does not run without a word (465).
#pragma once

#include <filesystem>

namespace Strata::Core
{

	// Who, beside root or the administrators and the system, could change a thing: write to it, put something into it, take
	// something out of it, put another in its place, or give itself the right to.
	struct FWhoChanges
	{
		bool bThis = false;    // this program's own account
		bool bOthers = false;  // another one, or a group with others in it
		bool bUnknown = false; // the system did not say it for some part of the way there

		void Add(const FWhoChanges& More) noexcept
		{
			bThis = bThis || More.bThis;
			bOthers = bOthers || More.bOthers;
			bUnknown = bUnknown || More.bUnknown;
		}
	};

	// Asked of every folder and every link on the way as it is written, of where they lead, and of what is there; for what is not
	// there, who could make it: of the nearest folder that is. The system is asked and nothing is written.
	FWhoChanges WhoCanChange(const std::filesystem::path& Path);
	// The same for a folder and all that is in it, also where links in it lead.
	FWhoChanges WhoCanChangeWithin(const std::filesystem::path& Folder);
	// Whether this program runs as root or, on Windows, with an administrator's or the system's whole rights.
	bool HasFullRights() noexcept;

} // namespace Strata::Core
