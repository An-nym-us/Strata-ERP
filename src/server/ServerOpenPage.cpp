// Pages people open from an email (ServerOpenPage.h).
#include "wire/HttpLibrary.h"

#include "Strata/Server.h"

#include "server/ServerOpenPage.h"
#include "server/ServerReply.h"
#include "server/Session.h"
#include <base/OpenPages.h>

#include <string>
#include <vector>

namespace Strata::Server
{

	FReply AnswerOpenPage(const std::string& Method, const std::vector<std::string>& Parts, const std::string& Body)
	{
		const std::string Secret = Parts.size() > 1 ? Parts.at(1) : "";
		const std::string Pressed = Parts.size() > 2 ? Parts.at(2) : "";
		FReply Out;
		Core::OpenPages::FPage Page;
		if (Method == "POST")
		{
			if (Body.size() > Session::MostBody)
			{ // whatever it says it is: a choice and a comment are far smaller, and every "&" in it would become an entry of its own
				Out = Problem(413, Session::TooLargeBody);
				return Out;
			}
			httplib::Params Given;
			httplib::detail::parse_query_text(Body, Given);
			const auto Text = [&Given](const char* Key)
			{
				const auto Found = Given.find(Key);
				return Found == Given.end() ? std::string() : Found->second;
			};
			Page = Core::OpenPages::Take(Secret, Text("choice"), Text("comment"));
		}
		else
		{
			Page = Core::OpenPages::Show(Secret, Pressed);
		}
		Out.Status = Page.Status;
		Out.Body = Page.Html;
		Out.Headers = {{"Content-Type", "text/html; charset=utf-8"},
		               {"Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'"},
		               {"X-Frame-Options", "DENY"},
		               {"Referrer-Policy", "same-origin"}}; // the address is a secret; without any, the browser would not say that the answer comes from here
		return Out;
	}

} // namespace Strata::Server
