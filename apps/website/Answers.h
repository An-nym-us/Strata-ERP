// How the routes of the website answer (Website.cpp, OpeningRoutes.cpp): a page with what it may load and run, a refusal in
// words, and what becomes of a form that was sent.
#pragma once

#include "Messages.h"
#include "Render.h"

#include <Strata/Sdk.h>
#include <studio/Documents.h>

#include <functional>
#include <string>
#include <string_view>

namespace Website
{
	// What is no page loads and runs nothing.
	inline constexpr std::string_view Closed = "default-src 'none'; style-src 'self'; base-uri 'none'; frame-ancestors 'self'";

	// What stands behind the address of a route: "rides/spring", and what follows the "?".
	struct FSentAddress
	{
		std::string_view Path, Query;
	};
	// `Asked`: the path as a route is given it. It may be "/" too, where the website is the server's front page.
	FSentAddress AddressBehind(std::string_view Asked, std::string_view Route);

	void AnswerWith(Strata::FRouteReply& Reply, int Status, std::string_view ContentType, std::string_view Policy, std::string_view Kept, std::string Body);
	// A reply is JSON where nobody says otherwise.
	void AnswerJson(Strata::FRouteReply& Reply, int Status, const Studio::FDocument& Document);
	void Refuse(Strata::FRouteReply& Reply, int Status, const std::string& Message);
	// Whether something is only read, as it has to be where this is asked; else that is the answer.
	bool IsOnlyRead(const Strata::FRouteRequest& Request, Strata::FRouteReply& Reply);

	struct FAnswer
	{
		FDrawnPage Page;
		bool bPrivate = false; // whether nobody may keep it, as it is not the same for everybody
	};
	void AnswerPage(Strata::FRouteReply& Reply, int Status, FAnswer Answer);
	// Instead of a page that is longer than one may be: what apps show on it can have grown since it was published.
	void AnswerTooLong(Strata::FRouteReply& Reply);

	// What a browser sent. What cannot be read is the sender's mistake; any other failure while it is taken is one of ours.
	Studio::FDocument ReadSent(const std::string& Body);
	// Takes what was filled in with `Take`. A refusal says no more than what is wrong with it.
	void AnswerTaking(const Strata::FRouteRequest& Request, Strata::FRouteReply& Reply, const std::function<FTaken(const Studio::FDocument&)>& Take);
} // namespace Website
