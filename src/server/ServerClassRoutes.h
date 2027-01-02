// The routes of apps that change the classes of the database (FApp::RouteThatChangesClasses): for a request, and for a background job
// that was planned with FEnv::ChangeClassesAfterThis. What goes for both is in src/mounting/ClassesChange.h.
#pragma once

#include "jobs/Jobs.h"
#include "login/Auth.h"
#include "server/ServerAppRoutes.h"
#include "server/ServerReply.h"

#include <optional>
#include <string>

namespace Strata::Server
{
	// Answers a request for such a route, from inside the gate, where it is again afterwards. Nothing where there is none for
	// whoever asks: for another method than POST, and for everybody but administrators.
	std::optional<FReply> AnswerClassRoute(const Core::Auth::FWho& Who, const FClassRoute& Found, const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In);

	// Does the same as a background job, for whoever had it planned: with no rehearsal, for as many records as there are. That it is
	// done is saved with the change itself.
	void ChangeClassesAsJob(const Core::Jobs::FTaken& Job);
} // namespace Strata::Server
