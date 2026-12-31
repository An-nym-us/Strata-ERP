// Private pages, given to people who logged in: the page, what they send with a form on it, and its pictures. Whether somebody
// may open it is decided in Opening.h; whoever may not is told the same as where there is nothing. /site knows of none of this:
// the login goes to addresses under /api alone.
#pragma once

#include <Strata/Sdk.h>

#include <string_view>

namespace Website
{
	// The address of a page, "/api/website/page/fr/team", and of a picture on one: "/api/website/picture/7/<key>", 7 being the page,
	// or 0 for an editor, who sees every picture.
	inline constexpr std::string_view OpenedPageRoute = "/api/website/page", OpenedPictureRoute = "/api/website/picture";
	// Where the forms of such a page are sent.
	inline constexpr std::string_view PersonSendRoute = "/api/website/send";

	// The page as it is read, in the language of its address, by an old address too.
	void AnswerOpenedPage(const Strata::FEnv& Env, const Strata::FRouteRequest& Request, Strata::FRouteReply& Reply);
	void AnswerOpenedPicture(const Strata::FEnv& Env, const Strata::FRouteRequest& Request, Strata::FRouteReply& Reply);
	// Takes what somebody filled in on a page they may open, or in the footer.
	void AnswerSentByPerson(const Strata::FEnv& Env, const Strata::FRouteRequest& Request, Strata::FRouteReply& Reply);
} // namespace Website
