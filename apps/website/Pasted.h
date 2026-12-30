// What an editor pastes into a page, which may come from anywhere: it is looked at before it goes into the draft. A draft that cannot
// be kept would be sent again and again, and nothing that is done after it would be kept either (kit/draft.js).
#pragma once

#include <Strata/Sdk.h>

#include <string_view>

namespace Website
{
	// Looks at a page as it would be with something pasted in it, and refuses it, saying why, where it could not be kept: many limits
	// hold for a page as a whole, so that a section which is good by itself can be too much for it. Keeps nothing. `Body`, as it was sent:
	//   {"content": the page, or with "shared" what all pages share, "shared": true or false, "pasted": the id of the section,
	//    "piece": the id of the piece in it, where that alone was pasted}
	// What was pasted has to be whole besides: no picture that is not there, and no piece that no app brings. Of what stood on the page
	// already that is not asked, since a page is kept with such things in it.
	void RequirePasted(const Strata::FEnv& Env, std::string_view Body);
} // namespace Website
