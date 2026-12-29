// Fuzz target: a request of somebody logged in who is no administrator, to the routes the other targets do not take
// (314): JSON-RPC, files (their names, sizes, pieces and the first bytes of what is sent), sheets to import, actions and
// menus, debug mode, grouping sets and last pages. Written as for the Session target: "METHOD /path", headers, an empty line, the body; that user's cookie is added.
// Logins, apps and live screens are left to their own targets. Whatever is asked, the server answers, never with a fault of
// its own, and in JSON where it is not sending a file.
#include "Fuzz.h"
#include "Strata/Sdk.h"
#include "worlds/OfTest.h"

#include <string>

#include <Strata/Base.h>
#include <Strata/Server.h>

#include <login/Passwords.h>

#include <json.hpp>

using namespace Strata;

namespace
{
	// The cookie of an internal user made for this, once per process; and a folder for the files sent, in the process's own
	// folder for temporary files, where none was given.
	std::string LogInUser()
	{
		Fuzz::KeepFiles();
		{
			const Fuzz::FScope Scope;
			Base::Create(Scope.Env()["res.users"], Scope.Env().Vals({{"name", "Fuzzer"}, {"login", "fuzzer"}}));
			Scope.Env().Commit();
		}
		std::string Why;
		Fuzz::Expect(Core::Auth::SetPassword("fuzzer", Fuzz::Password, Why), "the fuzzing user has no password");
		const nlohmann::json Body = {{"login", "fuzzer"}, {"password", Fuzz::Password}};
		for (const auto& [Name, Value] : Server::Handle("POST", "/api/session/login", Body.dump()).Headers)
		{
			if (Name == "Set-Cookie")
			{
				return Value.substr(0, Value.find(';'));
			}
		}
		Fuzz::Found("the fuzzing user cannot log in");
	}
	constinit TOfTest<std::string> GUsersCookie;
} // namespace

STRATA_FUZZ_TARGET(Routes)
{
	Fuzz::FWrittenRequest Asked = Fuzz::ReadRequest(Input);
	for (const char* Elsewhere : {"/api/session", "/api/apps", "/api/live", "/api/mcp", "/api/models/"})
	{
		if (Asked.Path.starts_with(Elsewhere))
		{
			return;
		}
	}
	if (!Asked.Path.starts_with("/api/") || Strata::HasPart(Input, "res.users"))
	{
		return; // a user's own record holds their password: changing it ends the login the inputs share
	}
	if (GUsersCookie->empty())
	{
		*GUsersCookie = LogInUser();
	}
	std::erase_if(Asked.Headers, [](const auto& Header)
	{ return Strata::Ascii::Lower(Header.first) == "cookie"; }); // the wire passes one on at the most
	Asked.Headers.emplace_back("Cookie", *GUsersCookie);
	const Fuzz::FTakenBack TakenBack;
	const Server::FReply Reply = Server::Handle(Asked.Method, Asked.Path, Asked.Body, Asked.Headers);
	Fuzz::Expect(Reply.Status != 401, "the session was lost");
	if (Reply.Status >= 500)
	{
		Fuzz::Found("the server failed to answer: " + std::to_string(Reply.Status) + " " + Reply.Body.substr(0, 300));
	}
	Fuzz::Expect(Reply.Read || Reply.Body.empty() || nlohmann::json::accept(Reply.Body), "the answer is not JSON");
}
