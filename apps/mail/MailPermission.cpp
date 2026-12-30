// Signing in at a provider: the way there and back, and the permission it gives. See MailPermission.h.
#include "MailIn.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "base/models/ir_secret.h"
#include "json.hpp"
#include "mail/Mail.h"
#include "mail/MailPermission.h"
#include "mail/MailServer.h"
#include "mail/MailWords.h"
#include "mail/wire/Connection.h"
#include "mail/wire/Smtp.h"
#include "mail/wire/Web.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <string>
#include <thread>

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
	// review: its signature is not checked: that it comes straight from the provider, and that the provider vouches for each of these claims
	std::string AddressIn(const std::string& IdToken)
	{
		const Mail::FDocument Who = Strata::ReadJson(Wire::ReadIdentity(IdToken));
		for (const char* Key : {"email", "preferred_username", "upn"})
		{
			if (const std::string Found = TextIn(Who, Key); Wire::IsAddress(Found))
			{
				return Found;
			}
		}
		return {};
	}

	// Whether a web address says one of these values itself, or something that could be taken for one: a second
	// "redirect_uri" or "response_type" could have the provider hand the permission to somebody else.
	bool SaysItself(std::string_view Address, const Wire::FFormValues& Values)
	{
		std::string_view Rest = Address.substr(std::min(Address.find('?'), Address.size() - 1) + 1);
		if (Address.find_first_of("#;") != std::string_view::npos)
		{
			return true;
		}
		while (!Rest.empty())
		{
			const std::string_view One = Rest.substr(0, Rest.find('&'));
			const std::string_view Name = One.substr(0, One.find('='));
			const bool bPlain = Ascii::AreLettersDigitsOr(Name, "_");
			if (!bPlain || std::ranges::any_of(Values, [&](const auto& Value) noexcept
			{ return Value.first == Name; }))
			{
				return true;
			}
			Rest.remove_prefix(std::min(One.size() + 1, Rest.size()));
		}
		return false;
	}

	// Saves what `Write` writes on a permission. Refused at every try, it is told as something that goes on later: a letter
	// waits, and a person reads what to do. Why is in the log.
	void SaveOf(const FRecordset& Permission, std::initializer_list<int> PauseSeconds, const std::function<void()>& Write)
	{
		const std::string Provider(Permission.Related("provider_id").Get("name").AsStr()); // read before anything goes wrong
		try
		{
			Mail::SaveInTries(Permission.Env(), PauseSeconds, Write);
		}
		catch (const FError& Problem)
		{
			std::cerr << "strata: mail permission " << Permission.Id() << " was not saved: " << Problem.what() << "\n";
			throw Wire::FWireError(Wire::ETrouble::Later, FLocText::Format(LOCTEXT("PermissionNotSaved", "{0} gives its permission anew each hour, and the next one could not be saved. Strata tries again later. If it says then that you have to sign in again, do so."), Provider));
		}
	}

} // namespace

std::string FMailProvider::WrongAddresses() const
{
	const FRecordset Own = Sudo();
	const std::string SignIn(Own.Get("authorize_url").AsStr());
	const std::string Token(Own.Get("token_url").AsStr());
	const std::string Page = Wire::HostOfPage(SignIn);
	const std::string Asked = Wire::HostOfPage(Token);
	if (Page.empty() || Asked.empty())
	{
		return LOCTEXT("NoPlainAddress", "The sign-in page and the address for permissions each begin with https:// and the name of a server.").ToString();
	}
	const Wire::FKnownProvider* AtPage = Wire::KnownProviderOf(Page);
	const Wire::FKnownProvider* Known = (AtPage != nullptr) ? AtPage : Wire::KnownProviderOf(Asked);
	if (Known == nullptr)
	{
		return {};
	}
	if (!Wire::IsKnownPage(SignIn, Known->SignInPage) || !Wire::IsKnownPage(Token, Known->TokenPage))
	{
		return FLocText::Format(LOCTEXT("OtherPages", "{0} signs people in at {1} and gives its permissions at {2} only: {3} and {4} are not those two."), Known->Name, Known->SignInPage, Known->TokenPage, SignIn, Token);
	}
	for (const char* Kind : {"smtp_host", "imap_host"})
	{
		const std::string Host = Ascii::Lower(Mail::Trimmed(Own.Get(Kind).AsStr()));
		if (!Host.empty() && !Known->MailServers.contains(Host))
		{
			return FLocText::Format(LOCTEXT("NotKnownServer", "What {0} permits goes to its own mail servers only, and {1} is none of them."), Known->Name, Host);
		}
	}
	return Mail::Trimmed(Own.Get("certificate").AsStr()).empty() ? std::string() : FLocText::Format(LOCTEXT("NoOwnCertificate", "{0} is known by a certificate everybody trusts: leave the certificate empty."), Known->Name);
}

bool FMailProvider::KeepAddresses_Implementation(FSuper Super, FVals Vals)
{
	if (!Env().Context("loading_data").AsBool() || Get("client_id").AsStr().empty())
	{
		return Super(Vals);
	}
	FVals Rest = Env().Vals({});
	uint32_t Kept = 0;
	for (const char* Address : {"authorize_url", "token_url", "smtp_host", "imap_host"})
	{
		Kept += static_cast<uint32_t>(Vals.Has(Address));
	}
	for (const char* Field : {"name", "scopes", "extra", "smtp_encryption", "steps"})
	{
		if (Vals.Has(Field))
		{
			Rest.Set(Field, Vals.Get(Field));
		}
	}
	if (Rest.Num() + Kept != Vals.Num())
	{ // untested: the app's own file says nothing else; whoever adds a field to it reads this at the first upgrade
		throw FError("the data of a mail provider gives a field that FMailProvider::KeepAddresses does not name");
	}
	return Super(Rest);
}

void FMailProvider::CheckAddresses_Implementation()
{
	for (const FMailProvider& One : *this)
	{
		if (const std::string Wrong = One.WrongAddresses(); !Wrong.empty())
		{
			throw FError(Wrong);
		}
	}
}

std::string FMailProvider::WhereItGoes() const
{
	const FRecordset Own = Sudo();
	const std::string Page = Wire::HostOfPage(Own.Get("authorize_url").AsStr());
	if (Wire::KnownProviderOf(Page) != nullptr)
	{
		return {};
	}
	std::string Servers = Wire::HostOfPage(Own.Get("token_url").AsStr());
	for (const char* Kind : {"smtp_host", "imap_host"})
	{
		const std::string_view Host = Mail::Trimmed(Own.Get(Kind).AsStr());
		Servers += Host.empty() ? "" : ", " + std::string(Host);
	}
	return FLocText::Format(LOCTEXT("WhereItGoes", "Go on to {0}? {1} was added here by hand. What you allow on that page is sent to these servers: {2}. Go on only if you know them."), Page, Own.Get("name").AsStr(), Servers);
}

// What a provider gave opens only while the provider's addresses are those it was given for.
std::string FMailPermission::Purpose(const char* Which, bool bAsBefore) const
{
	const FRecordset Provider = Sudo().Related("provider_id");
	const auto ProviderSays = [&Provider](const char* Field)
	{
		return std::string(Provider.Get(Field).AsStr());
	};
	return std::string("mail permission ") + Which + " " + std::to_string(Id()) + " from " + (bAsBefore ? ProviderSays("token_url") : Cast<FMailProvider>(Provider).AskedAt()) + " for " + ProviderSays("smtp_host") + " and " + ProviderSays("imap_host");
}

void FMailPermission::SayShut() const
{
	throw Wire::FWireError(Wire::ETrouble::Login, FLocText::Format(LOCTEXT("PermissionShut", "The permission {0} gave cannot be used any more: sign in again."), Sudo().Related("provider_id").Get("name").AsStr()));
}

std::string FMailPermission::Opened(const char* Field) const
{
	try
	{
		return std::string(Base::OpenSecret(Env(), Purpose(Field), Sudo().Get(Field).AsStr()));
	}
	catch (const FError&)
	{ // it was given for other addresses than the provider has now, or never: nothing of it is sent anywhere
		SayShut();
	}
}

// Only who left for the provider's page comes back, once and soon; nobody else's word is taken for theirs.
std::string FMailPermission::Begin(const FRecordset& Provider, std::string_view For, st_id Record, std::string_view Hint) const
{
	const FEnv Root = Env().Sudo();
	const FRecordset At = Provider.Sudo();
	if (At.Get("client_id").AsStr().empty() || !At.Get("has_secret").AsBool())
	{
		throw FError(FLocText::Format(LOCTEXT("NotRegistered", "Strata is not registered with {0} yet. Whoever looks after the settings does that under Settings, Mail Providers."), At.Get("name").AsStr()));
	}
	if (RedirectOf(At).empty())
	{ // the provider would have nowhere to send the person back to
		throw FError(LOCTEXT("NoAddressOfOurs", "Strata does not know its own address yet, which the provider sends you back to. It learns it when an administrator logs in over https at the address everybody uses."));
	}
	if (const std::string Wrong = Cast<FMailProvider>(At).WrongAddresses(); !Wrong.empty())
	{ // one kept from before this was asked
		throw FError(Wrong);
	}
	const st_id User = Env().Uid();
	Base::Unlink(Base::Search(Root[_name], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = User}, {.Field = "asked", .OperatorCode = ST_NE, .Value = FValue()}})); // one at a time
	const std::string State = Wire::MakeSecretWord();
	const std::string Proof = Wire::MakeSecretWord();
	const FRecordset Made = Base::Create(Root[_name], Root.Vals({{"provider_id", FValue::Ref(At.Id())}, {"user_id", FValue::Ref(User)}, {"res_model", For}, {"res_id", Record}, {"asked", Root.Hold(Wire::SumOfWord(State))}, {"until", Now().AddSeconds(SignInSeconds)}}));
	Base::Write(Made, Root.Vals({{"verifier", Base::SealSecret(Root, Cast<FMailPermission>(Made).Purpose("verifier"), Proof)}}));
	Wire::FFormValues Said = {{"response_type", "code"}, {"client_id", std::string(At.Get("client_id").AsStr())}, {"redirect_uri", RedirectOf(At)}, {"scope", std::string(At.Get("scopes").AsStr())}, {"state", State}, {"code_challenge", Wire::SumOfWord(Proof)}, {"code_challenge_method", "S256"}};
	if (Wire::IsAddress(Hint))
	{
		Said.emplace_back("login_hint", Hint);
	}
	const std::string Extra(At.Get("extra").AsStr());
	const std::string Page = std::string(At.Get("authorize_url").AsStr()) + (Extra.empty() ? "" : "?" + Extra);
	if (SaysItself(Page, Said))
	{
		throw FError(FLocText::Format(LOCTEXT("SaysItself", "What is said to the sign-in page of {0} as well is written name=value with & between them, and none of the names is one Strata says itself, such as redirect_uri."), At.Get("name").AsStr()));
	}
	return Wire::WithValues(Page, Said);
}

// review: that a sign-in is finished once, in time and by the person who began it, also when two answers arrive together
FRecordset FMailPermission::Finish(std::string_view State, std::string_view Code) const
{
	const FEnv Root = Env().Sudo();
	const FRecordset Found = Base::Search(Root[_name], FDomain{{.Field = "asked", .OperatorCode = ST_EQ, .Value = Root.Hold(Wire::SumOfWord(State))}, {.Field = "user_id", .OperatorCode = ST_EQ, .Value = Env().Uid()}, {.Field = "until", .OperatorCode = ST_GE, .Value = Now()}});
	if (Found.IsEmpty())
	{
		throw FError(LOCTEXT("SignInOver", "This sign-in is over, or somebody else began it. Begin again."));
	}
	const FMailPermission& Own = Cast<FMailPermission>(Found);
	try
	{
		Own.Keep(Own.Ask({{"grant_type", "authorization_code"}, {"code", std::string(Code)}, {"redirect_uri", RedirectOf(Found.Related("provider_id"))}, {"code_verifier", Own.Opened("verifier")}}));
	}
	catch (const Wire::FWireError& Problem)
	{
		throw FError(FLocText::Format(LOCTEXT("SignInFailed", "The sign-in did not work. {0}"), std::string_view(Mail::ToldOf(Problem))));
	}
	if (Found.Get("login").AsStr().empty())
	{
		throw FError(LOCTEXT("NoIdentity", "The provider did not say which address this permission is for."));
	}
	Base::Write(Found, Root.Vals({{"asked", FValue()}, {"verifier", FValue()}}));
	return Found;
}

// The secret and the permission go to the provider's own address only.
FMailPermission::FGiven FMailPermission::Ask(Wire::FFormValues Values) const
{
	const FRecordset Provider = Sudo().Related("provider_id");
	RequireAddresses();
	const std::string Secret = Cast<FMailProvider>(Provider).KeptSecret();
	if (Secret.empty())
	{
		throw Wire::FWireError(Wire::ETrouble::ForGood, FLocText::Format(LOCTEXT("TypeSecretAgain", "The secret {0} gave was kept for its address and certificate as they were then, and does not open any more. Whoever looks after the settings types it again under Settings, Mail Providers."), Provider.Get("name").AsStr()));
	}
	Values.emplace_back("client_id", Provider.Get("client_id").AsStr());
	Values.emplace_back("client_secret", Secret);
	const Wire::FWebAnswer Answer = Wire::PostForm(std::string(Provider.Get("token_url").AsStr()), Values, std::string(Provider.Get("certificate").AsStr()), Mail::RuleOfTheSettings(Env()));
	const Mail::FDocument Given = Strata::ReadJson(Answer.Body);
	const std::string Permission = TextIn(Given, "access_token");
	const std::string Wrong = TextIn(Given, "error");
	if (Answer.Status >= 500 || (Permission.empty() && Wrong.empty()))
	{
		throw Wire::FWireError(Wire::ETrouble::Later, FLocText::Format(LOCTEXT("ProviderAway", "{0} cannot give the permission now."), Provider.Get("name").AsStr()));
	}
	if (Permission.empty())
	{
		// Which of the errors of RFC 6749 and OpenID Connect it was, and nothing else it says: that may repeat what it was sent (719).
		constexpr std::array<std::string_view, 9> Known{{"invalid_request", "invalid_client", "invalid_grant", "unauthorized_client", "unsupported_grant_type", "invalid_scope", "access_denied", "interaction_required", "consent_required"}};
		const bool bKnown = std::ranges::find(Known, Wrong) != Known.end();
		throw Wire::FWireError(Wire::ETrouble::Login, bKnown ? FLocText::Format(LOCTEXT("Withdrawn", "{0} gives no permission any more: sign in again. It said: {1}"), Provider.Get("name").AsStr(), Wrong) : FLocText::Format(LOCTEXT("WithdrawnSilently", "{0} gives no permission any more: sign in again."), Provider.Get("name").AsStr()));
	}
	const auto Lasts = Given.find("expires_in");
	const int64_t Seconds = Lasts != Given.end() && Lasts->is_number_integer() ? std::clamp<int64_t>(Lasts->get<int64_t>(), 0, 86400) : 3600;
	return {.Permission = Permission, .Next = TextIn(Given, "refresh_token"), .Address = AddressIn(TextIn(Given, "id_token")), .Seconds = Seconds};
}

void FMailPermission::Keep(const FGiven& Given) const
{
	FVals Kept = Env().Vals({{"access", Base::SealSecret(Env(), Purpose("access"), Given.Permission)}, {"until", Now().AddSeconds(static_cast<double>(Given.Seconds))}, {"renewing", FValue()}});
	if (!Given.Next.empty())
	{
		Kept.Set("refresh", Base::SealSecret(Env(), Purpose("refresh"), Given.Next));
	}
	if (!Given.Address.empty())
	{
		Kept.Set("login", Env().Hold(Given.Address));
	}
	Base::Write(Sudo(), Kept);
}

void FMailPermission::SendOnlyTo(const std::string& Way) const
{
	Base::Write(Sudo(), Env().Vals({{"reached", Way}}));
}

void FMailPermission::RequireAddresses() const
{
	if (const std::string Wrong = Cast<FMailProvider>(Sudo().Related("provider_id")).WrongAddresses(); !Wrong.empty())
	{ // one kept from before this was asked
		throw Wire::FWireError(Wire::ETrouble::ForGood, Wrong);
	}
}

// review: what a provider gave goes to that provider's own mail server and to no other, reached as it was when somebody signed
// in for it, whatever a server's form says (499); which servers are Google's and Microsoft's own stands in the program, not in
// the provider's form (717).
std::string FMailPermission::WordFor(std::string_view Host, const char* Kind, const std::string& Way) const
{
	RequireAddresses();
	const FRecordset Own = Sudo();
	const FRecordset Provider = Own.Related("provider_id");
	if (Ascii::Lower(Mail::Trimmed(Provider.Get(Kind).AsStr())) != Ascii::Lower(Mail::Trimmed(Host)))
	{
		throw Wire::FWireError(Wire::ETrouble::ForGood, FLocText::Format(LOCTEXT("NotItsServer", "{0} gave its permission for its own mail server, which its form names. It is not sent to {1}."), Provider.Get("name").AsStr(), Host));
	}
	if (Own.Get("reached").AsStr() != Way)
	{ // the provider's own host, but at another port, less encrypted or known by another certificate
		SayShut();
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
	// One server at a time asks: a permission is good for one renewal. It marks that and saves the mark, and holds nothing in
	// the database while the provider answers, which may take a minute. A mark whose server went is over after two.
	Own.Increment("res_id", 0); // untested: until the mark is saved another waits here; that shows only when two servers ask in the same instant
	const FDomain Free = FDomain{{.Field = "renewing", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "renewing", .OperatorCode = ST_LT, .Value = Now().AddSeconds(-120)}};
	if (Base::SearchCount(Own.Env()[_name], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Id()}, {.Field = "until", .OperatorCode = ST_LT, .Value = Now().AddSeconds(120)}} && Free) == 0)
	{
		throw Wire::FWireError(Wire::ETrouble::Later, LOCTEXT("RenewedElsewhere", "Another server has just renewed the permission. It is used from the next time on.").ToString());
	}
	const std::string Next = Opened("refresh");
	// Where nothing can be saved in the middle (an AI agent's work is saved as a whole) or somebody else changed the row, it ends
	// here: the provider has not been asked, and the permission there is stays good for asking the next time.
	SaveOf(Own, {}, [&]
	{ Base::Write(Own, Env().Vals({{"renewing", Now()}})); });
	std::optional<FGiven> Given;
	try
	{
		Given = Ask({{"grant_type", "refresh_token"}, {"refresh_token", Next}});
	}
	catch (const Wire::FWireError&)
	{
		SaveOf(Own, {0}, [&]
		{ Base::Write(Own, Env().Vals({{"renewing", FValue()}})); });
		throw;
	}
	// The provider may take the one before no more: the new one is held on to while the database starts anew.
	SaveOf(Own, {0, 1, 4}, [&]
	{ Keep(*Given); });
}

void Mail::SaveInTries(const FEnv& Env, std::initializer_list<int> PauseSeconds, const std::function<void()>& Write)
{
	const TListView<const int> Pauses = Detail::ListOf(PauseSeconds.begin(), PauseSeconds.size());
	for (size_t Tried = 0;; ++Tried)
	{
		try
		{
			Write();
			Env.Commit();
			return;
		}
		catch (const FError&)
		{
			Env.Rollback(); // and what was read of it, so that it is read as it is now
			if (Tried == Pauses.size())
			{
				throw;
			}
		}
		std::this_thread::sleep_for(std::chrono::seconds(Pauses.at(Tried)));
	}
}

// What came of a sign-in: {"told", "model", "id"}: what is said to the person, and where they go on.
std::string FMailMailbox::FinishSignIn_Implementation(std::string_view State, std::string_view Code)
{
	const FRecordset Given = Cast<FMailPermission>(Env().Sudo()["mail.permission"]).Finish(State, Code);
	const std::string For(Given.Get("res_model").AsStr());
	const std::string Address(Given.Get("login").AsStr());
	const st_id Record = Given.Get("res_id").AsInt();
	if (For == _name)
	{
		ConnectAt(Record, Address, Given);
		return Mail::FDocument{{"told", FLocText::Format(LOCTEXT("OwnConnected", "Connected. What you write to customers goes out from {0}."), Address)}, {"model", ""}, {"id", 0}}.dump();
	}
	const FRecordset Server = Env().Sudo(false)[For].Browse({Record}).Exists();
	Server.CheckAccess(EPerm::Write);
	if (Server.IsEmpty())
	{
		throw FError(LOCTEXT("ServerGone", "The server you signed in for is not there any more."));
	}
	Cast<FMailPermission>(Given).SendOnlyTo(Mail::ReachedAs(Server.Sudo(), For == FFetchServer::_name ? FFetchServer::Fields : Mail::OutgoingFields));
	const FRecordset Before = Server.Sudo().Related("permission_id");
	Base::Write(Server.Sudo(), Env().Vals({{"permission_id", FValue::Ref(Given.Id())}}));
	Base::Unlink(Before);
	return Mail::FDocument{{"told", FLocText::Format(LOCTEXT("ServerSignedIn", "Signed in as {0}. Press \"Try it\" to see whether the mail server agrees."), Address)}, {"model", For}, {"id", Record}}.dump();
}

#undef LOCTEXT_NAMESPACE
