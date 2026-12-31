// Answering a request for the website (Answers.h).
#include "Answers.h"
#include "Drawn.h"
#include "Messages.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;

namespace
{
	// A page loads what this server has, and runs the website's own script and no other.
	constexpr std::string_view PagePolicy = "default-src 'none'; img-src 'self'; style-src 'self'; font-src 'self'; script-src 'self'; form-action 'self'; base-uri 'none'; frame-ancestors 'self'";
	constexpr std::string_view Sending = "; connect-src 'self'"; // a page that sends or fetches something later on does it here
} // namespace

Website::FSentAddress Website::AddressBehind(std::string_view Asked, std::string_view Route)
{
	const size_t Mark = std::min(Asked.find('?'), Asked.size());
	std::string_view Path = Asked.substr(0, Mark);
	Path.remove_prefix(Path.starts_with(Route) ? Route.size() : 0U);
	Path.remove_prefix(Path.starts_with('/') ? 1U : 0U);
	return {.Path = Path, .Query = Asked.substr(std::min(Mark + 1, Asked.size()))};
}

void Website::AnswerWith(FRouteReply& Reply, int Status, std::string_view ContentType, std::string_view Policy, std::string_view Kept, std::string Body)
{
	Reply.Status = Status;
	Reply.ContentType = ContentType;
	Reply.Body = std::move(Body);
	Reply.Headers = {{"Content-Security-Policy", std::string(Policy)}, {"X-Frame-Options", "SAMEORIGIN"}, {"Referrer-Policy", "strict-origin-when-cross-origin"}, {"Cache-Control", std::string(Kept)}};
}

void Website::AnswerJson(FRouteReply& Reply, int Status, const Studio::FDocument& Document)
{
	Reply.Status = Status;
	Reply.Body = Written(Document);
}

void Website::Refuse(FRouteReply& Reply, int Status, const std::string& Message)
{
	AnswerJson(Reply, Status, {{"error", {{"message", Message}}}});
}

bool Website::IsOnlyRead(const FRouteRequest& Request, FRouteReply& Reply)
{
	const bool bRead = Request.Method == "GET" || Request.Method == "HEAD";
	if (!bRead)
	{
		Refuse(Reply, 405, LOCTEXT("OnlyRead", "A page is only read here.").ToString());
	}
	return bRead;
}

void Website::AnswerPage(FRouteReply& Reply, int Status, FAnswer Answer)
{
	AnswerWith(Reply, Status, "text/html; charset=utf-8", std::string(PagePolicy).append(Answer.Page.bAsks ? Sending : ""), Answer.bPrivate ? "no-store" : "no-cache", std::move(Answer.Page.Html));
}

void Website::AnswerTooLong(FRouteReply& Reply)
{
	const std::string Said = Studio::Escaped(LOCTEXT("NotShownNow", "This page cannot be shown at the moment.").ToString());
	AnswerWith(Reply, 503, "text/html; charset=utf-8", Closed, "no-cache", std::format(R"(<!doctype html>
<html><head><meta charset="utf-8"><title>{0}</title></head><body><h1>{0}</h1></body></html>
)",
	                                                                                   Said));
}

Studio::FDocument Website::ReadSent(const std::string& Body)
{
	try
	{
		return Studio::Received(Body);
	}
	catch (const FError& Problem)
	{
		throw FValidationError(Problem.what());
	}
}

void Website::AnswerTaking(const FRouteRequest& Request, FRouteReply& Reply, const std::function<FTaken(const Studio::FDocument&)>& Take)
{
	try
	{
		const FTaken Taken = Take(ReadSent(Request.Body));
		if (Taken.Status != 200)
		{
			Refuse(Reply, Taken.Status, Taken.What);
			return;
		}
		AnswerJson(Reply, 200, {{"thanks", Taken.What}, {"onward", Taken.Onward}});
	}
	catch (const FAnswerRefused& Problem) // the page then shows which question it was
	{
		AnswerJson(Reply, 422, {{"error", {{"message", Problem.what()}, {"question", Problem.Question}}}});
	}
	catch (const FValidationError& Problem)
	{
		Refuse(Reply, 422, Problem.what());
	}
}

#undef LOCTEXT_NAMESPACE
