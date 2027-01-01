// An AI agent of somebody who is logged in, for the tests of what agents are answered.
#pragma once

#include "Harness.h"

#include <string>

// Makes one with only the right to look at one app, or to change its records as well; gives the headers of its requests.
inline Strata::Server::FHeaders MadeAgent(const Strata::Server::FHeaders& Who, const char* Password, const char* App, bool bChange = false)
{
	const FJsonDoc Ticked{{"app", App}, {"look", true}, {"change", bChange}, {"delete", false}};
	const FRemote Out = AskAs(Who, "POST", "/api/session/agents", {{"name", "Reader"}, {"password", Password}, {"apps", FJsonDoc::array({Ticked})}});
	CHECK_EQ(Out.Status, 200);
	return {{"Authorization", "Bearer " + Out.Body["key"].get<std::string>()}};
}
