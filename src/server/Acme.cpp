// The conversation with an ACME certificate authority. See Acme.h.
#include "wire/HttpLibrary.h"

#include "Strata/Sdk.h"
#include "basics/Crypto.h"
#include "basics/OutsideJson.h"
#include "basics/OutsideText.h"
#include "basics/WithoutThrowing.h"
#include "json.hpp"
#include "server/Acme.h"
#include "server/Certificate.h"
#include "server/CheckedClient.h"

#include <Strata/sdk/SdkLetters.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace Strata::Server::Acme
{
	IChallenges::~IChallenges() = default;

	const char* FAcmeRefusal::what() const noexcept
	{
		return FError::what();
	}

	namespace
	{
		using FJson = nlohmann::ordered_json;

		constexpr size_t MostAnswer = size_t{1} << 20U;
		// A nonce the authority refuses is asked for again (it may refuse any, RFC 8555 6.5): this many times at the most.
		constexpr int MostNonceTries = 20;
		// How often an authorization or an order is looked at before it is given up, and how long is waited in between.
		constexpr int MostLooks = 60, LeastWait = 1, LongestWait = 10;

		std::string Url64(std::string_view Bytes)
		{
			return Core::Crypto::ToBase64(Bytes, Core::Crypto::EBase64::Url);
		}

		// What the authority said, as it may stand in a message.
		std::string Said(const std::string& Text)
		{
			return Core::PlainText(Text, Core::EReader::Page, 300);
		}

		std::string TextOf(const FJson& Value, const char* Key)
		{
			const auto Found = Value.is_object() ? Value.find(Key) : Value.end();
			return Found != Value.end() && Found->is_string() ? Found->get<std::string>() : std::string();
		}

		// A token of a challenge, as it may stand in an address: base64url letters only (RFC 8555 8.3).
		bool IsToken(const std::string& Token) noexcept
		{
			return !Token.empty() && Token.size() <= 128 && Ascii::AreLettersDigitsOr(Token, "-_");
		}

		struct FAnswer
		{
			int Status = 0;
			int Wait = LeastWait; // from Retry-After, for looking again
			FJson Body{};         // the object it was; an empty one when it was anything else
			std::string Text{};   // as it came
			std::string Location{};
			int64_t AskAfter = 0; // the same as it came, in seconds: 0 when it said none
		};

		// The authority's complaint in an answer that is not what was asked for.
		std::string ProblemOf(const FAnswer& Answer)
		{
			const std::string Detail = TextOf(Answer.Body, "detail");
			return Said(Detail.empty() ? "HTTP " + std::to_string(Answer.Status) : Detail);
		}

		FAnswer Expect(FAnswer Answer, std::initializer_list<int> Wanted, const char* What)
		{
			if (std::ranges::find(Wanted, Answer.Status) == Wanted.end())
			{
				const std::string Text = std::string(What) + ": the certificate authority says " + ProblemOf(Answer);
				if (TextOf(Answer.Body, "type") == "urn:ietf:params:acme:error:rateLimited" && Answer.AskAfter > 0)
				{
					throw FAcmeRefusal(Text, Answer.AskAfter);
				}
				throw FError(Text);
			}
			return Answer;
		}

		// One authority, at one origin: nothing is sent anywhere else, whatever its answers name.
		class FAuthority
		{
		public:
			explicit FAuthority(const FAcmePlace& Place);
			FAuthority(const FAuthority&) = delete;
			FAuthority& operator=(const FAuthority&) = delete;
			FAuthority(FAuthority&&) = delete;
			FAuthority& operator=(FAuthority&&) = delete;
			~FAuthority() = default;

			FJson Directory{};

			// POST of a signed request: `Payload` JSON text, or empty to read what is at the address (POST-as-GET). With an
			// account that has no address yet, its key goes with it instead.
			FAnswer Post(const std::string& Address, const std::string& Payload, const FAccount& Account);

			// Where the directory says something is.
			std::string AddressOf(const char* What) const
			{
				const std::string Found = TextOf(Directory, What);
				if (Found.empty())
				{
					throw FError(std::string("the certificate authority's directory names no ") + What);
				}
				return Found;
			}

		private:
			std::string Origin;
			httplib::Client Client;
			std::string Nonce{};

			[[nodiscard]] std::string PathOf(const std::string& Address) const;
			FAnswer Read(const httplib::Result& Result);
			std::string SignedBody(const std::string& Address, const std::string& Payload, const FAccount& Account);
		};

		FAuthority::FAuthority(const FAcmePlace& Place)
			: Origin(OriginOf(Place.Directory)), Client(Origin.empty() ? std::string("https://invalid") : Origin)
		{
			if (Origin.empty())
			{
				throw FError("acme_directory has to be an https:// address");
			}
			Client.set_connection_timeout(std::chrono::seconds(20)); // untested: one that is not there is waited for longer
			Client.set_read_timeout(std::chrono::seconds(30));       // untested: one that does not answer is waited for longer
			Client.set_payload_max_length(MostAnswer);
			CheckServersOf(Client, Place.TrustedFile);
			const FAnswer Answer = Read(Client.Get(PathOf(Place.Directory)));
			Directory = Expect(Answer, {200}, "the certificate authority's directory cannot be read").Body;
			if (Directory.empty())
			{
				throw FError("the certificate authority's directory is not one");
			}
		}

		std::string FAuthority::PathOf(const std::string& Address) const
		{
			if (OriginOf(Address) != Origin)
			{
				throw FError("the certificate authority sent an address of another place: " + Said(Address));
			}
			const std::string Path = Address.substr(Origin.size());
			return Path.empty() ? "/" : Path;
		}

		FAnswer FAuthority::Read(const httplib::Result& Result)
		{
			if (!Result)
			{
				throw FError("the certificate authority at " + Origin + " cannot be reached: " + httplib::to_string(Result.error()));
			}
			FAnswer Out;
			Out.Status = Result->status;
			Out.Text = Result->body;
			Out.Body = Core::ReadOutsideJson(Out.Text); // not a body: what the authority answered
			Out.Body = Out.Body.is_object() ? Out.Body : FJson::object();
			Out.Location = Result->get_header_value("Location");
			const std::string After = Result->get_header_value("Retry-After");
			Out.AskAfter = After.size() <= 9 && !After.empty() && std::ranges::all_of(After, Ascii::IsDigit)
			                   ? std::stoll(After)
			                   : 0;
			Out.Wait = static_cast<int>(std::clamp<int64_t>(Out.AskAfter, LeastWait, LongestWait));
			if (const std::string Next = Result->get_header_value("Replay-Nonce"); IsToken(Next))
			{
				Nonce = Next;
			}
			return Out;
		}

		std::string FAuthority::SignedBody(const std::string& Address, const std::string& Payload, const FAccount& Account)
		{
			if (Nonce.empty())
			{
				Read(Client.Head(PathOf(AddressOf("newNonce"))));
				if (Nonce.empty())
				{
					throw FError("the certificate authority gives no nonce");
				}
			}
			FJson Protected{{"alg", "ES256"}, {"nonce", Nonce}, {"url", Address}};
			if (Account.Address.empty())
			{
				// not fuzzed: the JSON of this server's own key, written by PublicKeyJson
				Protected["jwk"] = FJson::parse(PublicKeyJson(Account.Key));
			}
			else
			{
				Protected["kid"] = Account.Address;
			}
			Nonce.clear(); // each is used once
			const std::string Head = Url64(Protected.dump());
			const std::string Body = Url64(Payload);
			return FJson{{"protected", Head}, {"payload", Body}, {"signature", Url64(SignForAcme(Account.Key, Head + "." + Body))}}.dump();
		}

		FAnswer FAuthority::Post(const std::string& Address, const std::string& Payload, const FAccount& Account)
		{
			const std::string Path = PathOf(Address);
			for (int Try = 1;; ++Try)
			{
				FAnswer Answer = Read(Client.Post(Path, SignedBody(Address, Payload, Account), "application/jose+json"));
				if (Answer.Status != 400 || TextOf(Answer.Body, "type") != "urn:ietf:params:acme:error:badNonce" || Try == MostNonceTries)
				{
					return Answer;
				}
			}
		}

		// The account's address at the authority, made or found by its key.
		std::string AccountAddress(FAuthority& Authority, const FAcmePlace& Place, const FAccount& Account)
		{
			FJson Asked{{"termsOfServiceAgreed", true}};
			if (!Place.Email.empty())
			{
				Asked["contact"] = FJson::array({"mailto:" + Place.Email});
			}
			const FAnswer Answer = Expect(Authority.Post(Authority.AddressOf("newAccount"), Asked.dump(), Account), {200, 201}, "no account was made at the certificate authority");
			if (OriginOf(Answer.Location) != OriginOf(Place.Directory))
			{
				throw FError("the certificate authority gave the account no address of its own place");
			}
			return Answer.Location;
		}

		// Whoever runs the server agreed to the authority's terms as they stand, and not to older ones.
		void CheckTerms(const FAcmePlace& Place, const FJson& Directory)
		{
			const std::string Terms = TextOf(Directory.value("meta", FJson::object()), "termsOfService");
			if (!Terms.empty() && Terms != Place.AgreedTerms)
			{
				throw FError("the certificate authority's terms are at " + Said(Terms) + ": read them, and to agree put that address in acme_agree_terms");
			}
		}

		// Looks at an authorization or order until it has the state wanted; throws when it went wrong, or took too long.
		FJson WaitFor(FAuthority& Authority, const FAccount& Account, const std::string& Address, const std::string& Wanted, const char* What)
		{
			for (int Look = 0; Look < MostLooks; ++Look)
			{
				const FAnswer Answer = Expect(Authority.Post(Address, "", Account), {200}, What);
				const std::string State = TextOf(Answer.Body, "status");
				if (State == Wanted)
				{
					return Answer.Body;
				}
				if (State != "pending" && State != "processing" && State != "ready")
				{
					const FJson Challenges = Answer.Body.value("challenges", FJson::array());
					const auto Failed = std::ranges::find_if(Challenges, [](const FJson& One)
					{ return One.contains("error"); });
					const FJson Error = Failed != Challenges.end() ? (*Failed)["error"] : Answer.Body.value("error", FJson::object());
					throw FError(std::string(What) + ": " + Said(State) + (TextOf(Error, "detail").empty() ? "" : ", " + Said(TextOf(Error, "detail"))));
				}
				std::this_thread::sleep_for(std::chrono::seconds(Answer.Wait));
			}
			// untested: sixty looks of a second or more; no test waits a minute
			throw FError(std::string(What) + ": the certificate authority took too long");
		}

		// Shown for its token while the authority checks, and taken away again whatever happens.
		class FPublished
		{
		public:
			FPublished(IChallenges& InChallenges, std::string InToken, const std::string& Answer)
				: Challenges(InChallenges), Token(std::move(InToken))
			{
				Challenges.Publish(Token, Answer);
			}
			~FPublished()
			{
				// untested: the database went away in between; the token is cleared at the next ask
				Core::WithoutThrowing("taking back what the certificate authority was shown", [this]
				{ Challenges.Withdraw(Token); });
			}
			FPublished(const FPublished&) = delete;
			FPublished& operator=(const FPublished&) = delete;
			FPublished(FPublished&&) = delete;
			FPublished& operator=(FPublished&&) = delete;

		private:
			IChallenges& Challenges;
			std::string Token;
		};

		// Shows the authority that this server answers under the name of one authorization (http-01).
		void Prove(FAuthority& Authority, const FAccount& Account, const std::string& Address, IChallenges& Challenges)
		{
			const FJson Authorization = Expect(Authority.Post(Address, "", Account), {200}, "the authorization cannot be read").Body;
			if (TextOf(Authorization, "status") == "valid")
			{
				return;
			}
			const FJson Offered = Authorization.value("challenges", FJson::array());
			const auto Http = std::ranges::find_if(Offered, [](const FJson& One)
			{ return TextOf(One, "type") == "http-01"; });
			if (Http == Offered.end() || !IsToken(TextOf(*Http, "token")))
			{
				throw FError("the certificate authority offers no way to show that this server answers under " + Said(TextOf(Authorization.value("identifier", FJson::object()), "value")));
			}
			const std::string Token = TextOf(*Http, "token");
			const FPublished Shown(Challenges, Token, Token + "." + KeyThumbprint(Account.Key));
			Expect(Authority.Post(TextOf(*Http, "url"), "{}", Account), {200}, "the challenge cannot be answered");
			WaitFor(Authority, Account, Address, "valid", "the certificate authority could not reach this server under its name");
		}
	} // namespace

	Core::FCertificate AskForCertificate(const FAcmePlace& Place, FAccount& Account, IChallenges& Challenges)
	{
		FAuthority Authority(Place);
		CheckTerms(Place, Authority.Directory);
		if (Account.Address.empty())
		{
			Account.Address = AccountAddress(Authority, Place, Account);
		}
		FJson Names = FJson::array();
		for (const std::string& Name : Place.Names)
		{
			Names.push_back({{"type", "dns"}, {"value", Name}});
		}
		const FAnswer Order = Expect(Authority.Post(Authority.AddressOf("newOrder"), FJson{{"identifiers", Names}}.dump(), Account), {201}, "the certificate cannot be ordered");
		for (const FJson& Authorization : Order.Body.value("authorizations", FJson::array()))
		{
			Prove(Authority, Account, Authorization.is_string() ? Authorization.get<std::string>() : std::string(), Challenges);
		}
		const std::string Key = NewAcmeKey();
		const std::string Request = FJson{{"csr", Url64(CertificateRequest(Place.Names, Key))}}.dump();
		Expect(Authority.Post(TextOf(Order.Body, "finalize"), Request, Account), {200}, "the certificate cannot be asked for");
		const FJson Done = WaitFor(Authority, Account, Order.Location, "valid", "the certificate was not given out");
		const FAnswer Chain = Expect(Authority.Post(TextOf(Done, "certificate"), "", Account), {200}, "the certificate cannot be fetched");
		const Core::FCertificate Pair{.Certificate = Chain.Text, .Key = Key};
		for (const std::string& Name : Place.Names)
		{
			if (const std::vector<std::string> Problems = Core::CertificateProblems(Pair, Name); !Problems.empty())
			{
				throw FError("the certificate given out cannot be used: " + Problems.front());
			}
		}
		return Pair;
	}
} // namespace Strata::Server::Acme
