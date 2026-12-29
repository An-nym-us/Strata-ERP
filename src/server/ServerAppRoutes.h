// HTTP routes that installed apps register themselves (ServerAppRoutes.cpp).
#pragma once

#include "login/Auth.h"
#include "server/ServerReply.h"

#include <cstdint>
#include <optional>
#include <string>

namespace Strata::Server
{

	// These dispatch app routes at the server edge: public ones in the public user's environment (base's
	// user_public: published things only), user ones in the signed-in person's. The app's handler owns its checks inside it.
	// `Path` is matched without its query string, which comes among `In` (QueryString).
	// "/" is answered by the app an administrator chose as the front page, and that answer says so (Behind::FrontPage).
	// `bCounted`: whether the request counts towards its sender's limit already, as it does once however often it is done again.
	std::optional<FReply> AnswerPublicAppRoute(const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In, bool& bCounted);
	std::optional<FReply> AnswerUserAppRoute(const Core::Auth::FWho& Who, const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In);

	// Why a form of `Length` bytes sent to `Path` is not even read: nothing there takes forms, it is too large, or its sender
	// made all the requests they may. Nothing, when it is to be read. Asked from inside the server (FInside).
	std::optional<FReply> RefuseForm(const std::string& Path, const FHeaders& In, uint64_t Length);

	// Whether a route of an installed app answers this path, for anyone or for whoever is logged in.
	bool AnswersAppRoute(const std::string& Path);

} // namespace Strata::Server
