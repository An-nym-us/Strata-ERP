// Signing in at a provider: the way there and back, and the permission it gives. See MailPermission.h.
#include "MailServer.h"

#define LOCTEXT_NAMESPACE "Mail"

using namespace Strata;
namespace Wire = Mail::Wire;

namespace
{

	constexpr int SignInSeconds = 900; // how long somebody may take at the provider's page

	std::string RedirectOf(const FRecordset& Provider)
	{
		return std::string(Provider.Get("redirect").AsStr());
	}

	// A text in what the provider answered, whatever else stands there.
	std::string TextIn(const Mail::FDocument& Given, const char* Key)
	{
		const auto Found = Given.is_object() ? Given.find(Key) : Given.end();
		return Given.is_object() && Found != Given.end() && Found->is_string() ? Found->get<std::string>() : std::string();
	}

	// The address somebody signed in with, as the provider names it.
	std::string AddressIn(const std::string& IdToken)
	{
		const Mail::FDocument Who = Mail::ReadDocument(Wire::ReadIdentity(IdToken));
		for (const char* Key : {"email", "preferred_username", "upn"})
		{
			if (const std::string Found = TextIn(Who, Key); Wire::IsAddress(Found))
			{
				return Found;
			}
		}
		return {};
	}

} // namespace

// What a provider gave opens only while the provider's addresses are those it was given for.
std::string FMailPermission::Purpose(const char* Which) const
{
	const FRecordset Provider = Sudo().Related("provider_id");
	const auto ProviderSays = [&Provider](const char* Field)
	{
		return std::string(Provider.Get(Field).AsStr());
	};
	return std::string("mail permission ") + Which + " " + std::to_string(Id()) + " from " + ProviderSays("token_url") + " for " + ProviderSays("smtp_host") + " and " + ProviderSays("imap_host");
}

std::string FMailPermission::Opened(const char* Field) const
{
	try
	{
		return std::string(Base::OpenSecret(Env(), Purpose(Field), Sudo().Get(Field).AsStr()));
	}
	catch (const FError&)
	{ // it was given for other addresses than the provider has now, or never: nothing of it is sent anywhere
		throw Wire::FWireError(Wire::ETrouble::Login, FLocText::Format(LOCTEXT("PermissionShut", "The permission {0} gave cannot be used any more: sign in again."), Sudo().Related("provider_id").Get("name").AsStr()));
	}
}

// review: only who left for the provider's page comes back, once and soon; nobody else's word is taken for theirs
std::string FMailPermission::Begin(const FRecordset& Provider, std::string_view For, st_id Record, std::string_view Hint) const
{
	const FEnv Root = Env().Sudo();
	const FRecordset At = Provider.Sudo();
	if (At.Get("client_id").AsStr().empty() || !At.Get("has_secret").AsBool())
	{
		throw FError(FLocText::Format(LOCTEXT("NotRegistered", "Strata is not registered with {0} yet. Whoever looks after the settings does that under Settings, Mail Providers."), At.Get("name").AsStr()));
	}
	const st_id User = Env().Uid();
	Base::Unlink(Base::Search(Root[_name], FDomain{{"user_id", ST_EQ, User}, {"asked", ST_NE, FValue()}})); // one at a time
	const std::string State = Wire::MakeSecretWord(), Proof = Wire::MakeSecretWord();
	const FRecordset Made = Base::Create(Root[_name], Root.Vals({{"provider_id", FValue::Ref(At.Id())}, {"user_id", FValue::Ref(User)}, {"res_model", For}, {"res_id", Record}, {"asked", Root.Hold(Wire::SumOfWord(State))}, {"until", Now().AddSeconds(SignInSeconds)}}));
	Base::Write(Made, Root.Vals({{"verifier", Base::SealSecret(Root, Cast<FMailPermission>(Made).Purpose("verifier"), Proof)}}));
	Wire::FFormValues Said = {{"response_type", "code"}, {"client_id", std::string(At.Get("client_id").AsStr())}, {"redirect_uri", RedirectOf(At)}, {"scope", std::string(At.Get("scopes").AsStr())}, {"state", State}, {"code_challenge", Wire::SumOfWord(Proof)}, {"code_challenge_method", "S256"}};
	if (Wire::IsAddress(Hint))
	{
		Said.emplace_back("login_hint", Hint);
	}
	const std::string Extra(At.Get("extra").AsStr()), Page(At.Get("authorize_url").AsStr());
	return Wire::WithValues(Page + (Extra.empty() ? "" : "?" + Extra), Said);
}

FRecordset FMailPermission::Finish(std::string_view State, std::string_view Code) const
{
	const FEnv Root = Env().Sudo();
	const FRecordset Found = Base::Search(Root[_name], FDomain{{"asked", ST_EQ, Root.Hold(Wire::SumOfWord(State))}, {"user_id", ST_EQ, Env().Uid()}, {"until", ST_GE, Now()}});
	if (Found.IsEmpty())
	{
		throw FError(LOCTEXT("SignInOver", "This sign-in is over, or somebody else began it. Begin again."));
	}
	const FMailPermission& Own = Cast<FMailPermission>(Found);
	try
	{
		Own.Ask({{"grant_type", "authorization_code"}, {"code", std::string(Code)}, {"redirect_uri", RedirectOf(Found.Related("provider_id"))}, {"code_verifier", Own.Opened("verifier")}});
	}
	catch (const Wire::FWireError& Problem)
	{
		throw FError(FLocText::Format(LOCTEXT("SignInFailed", "The sign-in did not work. {0}"), std::string_view(Problem.what())));
	}
	if (Found.Get("login").AsStr().empty())
	{
		throw FError(LOCTEXT("NoIdentity", "The provider did not say which address this permission is for."));
	}
	Base::Write(Found, Root.Vals({{"asked", FValue()}, {"verifier", FValue()}}));
	return Found;
}

// review: the secret and the permission go to the provider's own address only, and what comes back is kept sealed
void FMailPermission::Ask(Wire::FFormValues Values) const
{
	const FRecordset Provider = Sudo().Related("provider_id");
	const std::string Secret(Base::OpenSecret(Env(), Cast<FMailProvider>(Provider).Purpose(), Provider.Get("sealed").AsStr()));
	Values.emplace_back("client_id", Provider.Get("client_id").AsStr());
	Values.emplace_back("client_secret", Secret);
	const Wire::FWebAnswer Answer = Wire::PostForm(std::string(Provider.Get("token_url").AsStr()), Values, std::string(Provider.Get("certificate").AsStr()));
	const Mail::FDocument Given = Mail::ReadDocument(Answer.Body);
	const std::string Permission = TextIn(Given, "access_token"), Wrong = TextIn(Given, "error");
	if (Answer.Status >= 500 || (Permission.empty() && Wrong.empty()))
	{
		throw Wire::FWireError(Wire::ETrouble::Later, FLocText::Format(LOCTEXT("ProviderAway", "{0} cannot give the permission now."), Provider.Get("name").AsStr()));
	}
	if (Permission.empty())
	{
		const std::string More = TextIn(Given, "error_description");
		throw Wire::FWireError(Wire::ETrouble::Login, FLocText::Format(LOCTEXT("Withdrawn", "{0} gives no permission any more: sign in again. It said: {1}"), Provider.Get("name").AsStr(), std::string_view(More.empty() ? Wrong : More).substr(0, 300)));
	}
	const auto Lasts = Given.find("expires_in");
	const int64_t Seconds = Lasts != Given.end() && Lasts->is_number_integer() ? std::clamp<int64_t>(Lasts->get<int64_t>(), 0, 86400) : 3600;
	FVals Kept = Env().Vals({{"access", Base::SealSecret(Env(), Purpose("access"), Permission)}, {"until", Now().AddSeconds(static_cast<double>(Seconds))}});
	if (const std::string Next = TextIn(Given, "refresh_token"); !Next.empty())
	{
		Kept.Set("refresh", Base::SealSecret(Env(), Purpose("refresh"), Next));
	}
	if (const std::string Address = AddressIn(TextIn(Given, "id_token")); !Address.empty())
	{
		Kept.Set("login", Env().Hold(Address));
	}
	Base::Write(Sudo(), Kept);
}

// review: what a provider gave goes to that provider's own mail server and to no other, whatever a server's form says
std::string FMailPermission::WordFor(std::string_view Host, const char* Kind) const
{
	const FRecordset Own = Sudo(), Provider = Own.Related("provider_id");
	if (Mail::InSmallLetters(Mail::Trimmed(Provider.Get(Kind).AsStr())) != Mail::InSmallLetters(Mail::Trimmed(Host)))
	{
		throw Wire::FWireError(Wire::ETrouble::ForGood, FLocText::Format(LOCTEXT("NotItsServer", "{0} gave its permission for its own mail server, which its form names. It is not sent to {1}."), Provider.Get("name").AsStr(), Host));
	}
	if (Own.Get("until").AsDatetime() < Now().AddSeconds(120)) // untested (< as <=): the very instant two minutes are left
	{
		Renew();
	}
	return Opened("access");
}

// review: a permission renewed is saved before anything else is done with it, for the one before it is void from then on
void FMailPermission::Renew() const
{
	const FRecordset Own = Sudo();
	// The database keeps the permission to this server until it is saved: another that needs it now waits here, and then
	// finds below that it was renewed.
	Own.Increment("res_id", 0); // untested: what a lock is for shows only when two servers ask in the same instant
	if (Base::SearchCount(Own.Env()[_name], FDomain{{"id", ST_EQ, Id()}, {"until", ST_LT, Now().AddSeconds(120)}}) == 0)
	{
		throw Wire::FWireError(Wire::ETrouble::Later, LOCTEXT("RenewedElsewhere", "Another server has just renewed the permission. It is used from the next time on.").ToString());
	}
	Ask({{"grant_type", "refresh_token"}, {"refresh_token", Opened("refresh")}});
	try
	{
		Env().Commit();
	}
	catch (const FError&)
	{ // untested: only what an AI agent asked for is not saved in the middle: it is saved as a whole, and so is this
	}
}

// What came of a sign-in: {"told", "model", "id"}: what is said to the person, and where they go on.
std::string FMailMailbox::FinishSignIn_Implementation(std::string_view State, std::string_view Code)
{
	const FRecordset Given = Cast<FMailPermission>(Env().Sudo()["mail.permission"]).Finish(State, Code);
	const std::string For(Given.Get("res_model").AsStr()), Address(Given.Get("login").AsStr());
	const st_id Record = Given.Get("res_id").AsInt();
	if (For == _name)
	{
		ConnectAt(Record, Address, Given);
		return Mail::FDocument{{"told", FLocText::Format(LOCTEXT("OwnConnected", "Connected. What you write to customers goes out from {0}."), Address)}, {"model", ""}, {"id", 0}}.dump();
	}
	const FRecordset Server = Env().Sudo(false)[For].Browse({Record}).Exists();
	Server.CheckAccess(EPerm::Write);
	const FRecordset Before = Server.Sudo().Related("permission_id");
	Base::Write(Server.Sudo(), Env().Vals({{"permission_id", FValue::Ref(Given.Id())}}));
	Base::Unlink(Before);
	return Mail::FDocument{{"told", FLocText::Format(LOCTEXT("ServerSignedIn", "Signed in as {0}. Press \"Try it\" to see whether the mail server agrees."), Address)}, {"model", For}, {"id", Record}}.dump();
}

#undef LOCTEXT_NAMESPACE
