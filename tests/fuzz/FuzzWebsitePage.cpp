// Fuzz target: what the website app reads (apps/website). An input that starts with "send:" is what a visitor's browser sends
// for a form, on a published page with a question of every kind; any other is what the editor sends to have a page drawn.
// Whatever it says, the server answers in JSON, never with a fault of its own, and a page it draws holds no script written
// into it. Nothing drawn is kept.
#include "Fuzz.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"

#include <cstdint>
#include <string>

#include <Strata/Base.h>
#include <Strata/Server.h>

#include <json.hpp>

using namespace Strata;
using FJsonText = nlohmann::json;

namespace
{
	Server::FReply Ask(const std::string& Path, const std::string& Body, const Server::FHeaders& Who)
	{
		Server::FReply Reply = Server::Handle("POST", Path, Body, Who);
		if (Reply.Status >= 500)
		{
			Fuzz::Found("the server failed to answer: " + std::to_string(Reply.Status) + " " + Reply.Body.substr(0, 300));
		}
		Fuzz::Expect(FJsonText::accept(Reply.Body), "the answer is not JSON");
		return Reply;
	}

	// The first page, published with a form that has a question of every kind.
	int64_t PublishForm()
	{
		std::string Why;
		Fuzz::Expect(Host::Install({"website"}, Why), "the website cannot be installed");
		int64_t Page = 0;
		{
			const Fuzz::FScope Scope;
			Page = Base::Search(Scope.Env()["website.page"], FDomain{{.Field = "path", .OperatorCode = ST_EQ, .Value = ""}}).Id();
		}
		FJsonText Questions = FJsonText::array();
		for (const char* const Kind : {"line", "long", "name", "email", "phone", "number", "date", "one", "many", "yes"})
		{
			Questions.push_back({{"title", "Question"}, {"kind", Kind}, {"choices", "Small\nLarge"}});
		}
		const FJsonText Form = {{"id", "f1"}, {"type", "form"}, {"col", 1}, {"span", 12}, {"row", 1}, {"rows", 1}, {"list", Questions}};
		const FJsonText Section = {{"id", "s1"}, {"background", "ground"}, {"items", FJsonText::array({Form})}};
		const FJsonText Content = {{"sections", FJsonText::array({Section})}};
		const Server::FHeaders Who = {{"Cookie", Fuzz::AdministratorsCookie()}};
		const std::string Methods = "/api/models/website.page.version/call/";
		const auto Must = [&](const char* Method, const FJsonText& Args)
		{
			const Server::FReply Reply = Ask(Methods + Method, FJsonText{{"args", Args}}.dump(), Who);
			if (Reply.Status != 200)
			{
				Fuzz::Found(std::string("the page with the form cannot be made: ") + Method + " " + Reply.Body.substr(0, 300));
			}
		};
		Must("keep_draft", FJsonText::array({Page, Content.dump(), 0, ""}));
		Must("publish", FJsonText::array({Page, "", 0}));
		return Page;
	}
} // namespace

STRATA_FUZZ_TARGET(WebsitePage)
{
	static const int64_t Page = PublishForm();
	constexpr std::string_view Visitor = "send:";
	if (Input.starts_with(Visitor))
	{
		static int Senders = 0; // each from an address of its own, or the limit for one sender would answer in place of the reader
		++Senders;
		const std::string From = "10." + std::to_string(Senders / 62500 % 250) + "." + std::to_string(Senders / 250 % 250) + "." + std::to_string(Senders % 250);
		Ask("/site/assets/send", std::string(Input.substr(Visitor.size())), {{Strata::Server::RemoteAddress, From}});
		return;
	}
	FJsonText Asked = FJsonText::parse(Input, nullptr, false);
	if (Asked.is_object())
	{
		Asked["page"] = Page;
	}
	const std::string Body = Asked.is_object() ? Asked.dump(-1, ' ', false, FJsonText::error_handler_t::replace) : std::string(Input);
	const Server::FReply Drawn = Ask("/api/website/draw", Body, {{"Cookie", Fuzz::AdministratorsCookie()}});
	Fuzz::Expect(Drawn.Status != 401 && Drawn.Status != 403, "the administrator was not let in");
	if (Drawn.Status == 200)
	{
		const std::string Html = FJsonText::parse(Drawn.Body).at("html").get<std::string>();
		Fuzz::Expect(!Strata::HasPart(Html, "<script>") && !Strata::HasPart(Html, "=\"javascript:"), "a page was drawn with a script written into it");
	}
}
