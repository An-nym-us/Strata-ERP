// Fuzz target: what a sign-in provider (OAuth 2) answers when a permission to send mail is renewed (314). An administrator
// signed in at the pretend provider once for a mail server; for each input the permission's time is over, a letter waits
// to go out, and the provider answers the renewal with the input, whatever it is asked. Whatever it says, the letter ends
// sent, or not sent or to be tried later with what was wrong written on it, never in a fault.
#include "FuzzMail.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "fuzz/Fuzz.h"
#include "worlds/OfTest.h"
#include "worlds/PretendMail.h"

#include <cstddef>
#include <string>

#include <Strata/Server.h>

#include <json.hpp>

using namespace Strata;

namespace
{
	// What the administrator's request answered, read as JSON; a fault of the target's when it was refused.
	nlohmann::json AskAsAdministrator(const std::string& Path, const nlohmann::json& Body)
	{
		const Server::FReply Reply = Server::Handle("POST", Path, Body.dump(), {{"Cookie", Fuzz::AdministratorsCookie()}});
		if (Reply.Status != 200)
		{
			Fuzz::Found("signing in at the provider was refused: " + Reply.Body);
		}
		return nlohmann::json::parse(Reply.Body);
	}

	struct FSignedIn
	{
		Pretend::FProvider Provider{};
		Fuzz::FPretendPostOffice Here{"signed@house.example"};

		FSignedIn() noexcept(false)
		{
			Here.Office.Token = Provider.Access;
			{
				const Fuzz::FScope Scope;
				const FEnv Env = Scope.Env();
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://erp.example");
				const FRecordset Made = Base::Create(Env["mail.provider"], Env.Vals({{"name", "Pretend"}, {"authorize_url", "https://provider.example/in"}, {"token_url", Env.Hold(Provider.TokenUrl())}, {"scopes", "openid mail"}, {"client_id", "strata here"}, {"client_secret", "our-secret"}, {"certificate", std::string_view(Provider.Certificate())}, {"smtp_host", "127.0.0.1"}, {"imap_host", "127.0.0.1"}}));
				Base::Write(Env["ir.mail_server"].Browse({Here.Server}), Env.Vals({{"provider_id", FValue::Ref(Made.Id())}}));
				Env.Commit();
			}
			const std::string Page = nlohmann::json::parse(AskAsAdministrator("/api/models/ir.mail_server/call/action_sign_in", {{"ids", {Here.Server}}, {"args", nlohmann::json::array()}}).at("result").get<std::string>()).at("url");
			const size_t At = Page.find("state=") + 6;
			const std::string State = Page.substr(At, Page.find('&', At) - At);
			AskAsAdministrator("/api/models/mail.mailbox/call/finish_sign_in", {{"ids", nlohmann::json::array()}, {"args", {State, Provider.Code}}});
		}
		FSignedIn(const FSignedIn&) = delete;
		FSignedIn& operator=(const FSignedIn&) = delete;
		FSignedIn(FSignedIn&&) = delete;
		FSignedIn& operator=(FSignedIn&&) = delete;
		~FSignedIn() = default;
	};
} // namespace

STRATA_FUZZ_TARGET(MailProviderAnswers)
{
	static constinit TOfTest<FSignedIn> Made;
	FSignedIn& Signed = *Made;
	const Fuzz::FScope Scope;
	const FEnv Env = Scope.Env();
	Base::Write(Base::Search(Env.Sudo()["mail.permission"], FDomain()), Env.Vals({{"until", Now().AddSeconds(-1)}})); // asked anew
	Env.Commit();
	Signed.Provider.WholeAnswer = Input.empty() ? std::string(" ") : std::string(Input); // empty is the provider being away
	Signed.Here.SendOne(Env);
	Signed.Provider.WholeAnswer.clear();
}
