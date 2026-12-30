// Certificates by themselves against a pretended certificate authority that answers what a test makes it say: every
// way the authority can be wrong (a damaged directory, no nonce, an address of another place, a refusal, terms not agreed
// to, a challenge that failed, a certificate of no use) ends in an error that says so, and nothing goes elsewhere.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"
#include "worlds/PretendMail.h"

#include <Strata/Server.h>
#include <basics/Crypto.h>
#include <basics/Text.h>
#include <server/Acme.h>
#include <server/AcmeRenewal.h>
#include <server/Certificate.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Server::Acme;

namespace
{

	// One request the authority was sent: its method, path and, for a signed one, what the protected head and the
	// payload said.
	struct FAsked
	{
		std::string Method{}, Path{};
		FJsonDoc Head{}, Payload{};
	};

	// What the authority answers: by default as it should, so that a test changes only what it is about.
	struct FReply
	{
		FReply() = default;
		FReply(const FReply&) = delete;
		FReply& operator=(const FReply&) = delete;
		FReply(FReply&&) = delete;
		FReply& operator=(FReply&&) = delete;
		~FReply() = default;

		int Status = 200;
		std::string Body = "{}";
		std::map<std::string, std::string> Headers{};
	};
	using FAnswers = std::function<void(const FAsked&, const std::string& Origin, FReply& Reply)>;

	FJsonDoc ReadUrl64Json(const std::string& Text)
	{
		std::string Bytes;
		return !Text.empty() && Core::Crypto::FromBase64(Text, Core::Crypto::EBase64::Url, Bytes) ? FJsonDoc::parse(Bytes, nullptr, false) : FJsonDoc();
	}

	// A certificate authority on 127.0.0.1 that takes HTTPS requests one at a time and answers what `Answer` says.
	class FPretendAuthority
	{
	public:
		explicit FPretendAuthority(FAnswers InAnswer, const std::optional<Pretend::FShown>& Shown = {})
			: Answer(std::move(InAnswer))
		{
			Listener = std::make_unique<Pretend::FListener>(true, [this](Pretend::FTalk& Talk)
			{ Serve(Talk); }, "127.0.0.1", Shown);
			Origin = "https://127.0.0.1:" + std::to_string(Listener->Port);
			std::ofstream(Trusted, std::ios::binary) << Listener->Certificate;
		}
		~FPretendAuthority()
		{
			TakeDown("removing the certificate to trust", [this]
			{ std::filesystem::remove(Trusted); });
		}
		FPretendAuthority(const FPretendAuthority&) = delete;
		FPretendAuthority& operator=(const FPretendAuthority&) = delete;
		FPretendAuthority(FPretendAuthority&&) = delete;
		FPretendAuthority& operator=(FPretendAuthority&&) = delete;

		FAcmePlace Place() const
		{
			FAcmePlace Out;
			Out.Directory = Origin + "/dir";
			Out.Names = {"erp.example.org"};
			Out.Email = "it@example.org";
			Out.TrustedFile = Core::Utf8Of(Trusted);
			return Out;
		}

		std::vector<FAsked> Heard() const
		{
			const std::scoped_lock<std::mutex> Guard(Lock);
			return All;
		}

		std::string Origin{};

	private:
		FAnswers Answer;
		std::filesystem::path Trusted = OwnTempPath("pretend_authority.pem");
		mutable std::mutex Lock{};
		std::vector<FAsked> All{};
		std::unique_ptr<Pretend::FListener> Listener{}; // last, so that it stops first

		void Serve(Pretend::FTalk& Talk)
		{
			std::string Line;
			if (!Talk.ReadLine(Line))
			{
				return;
			}
			FAsked Asked;
			Asked.Method = Line.substr(0, Line.find(' '));
			Asked.Path = Line.substr(Line.find(' ') + 1, Line.rfind(' ') - Line.find(' ') - 1);
			size_t Length = 0;
			while (Talk.ReadLine(Line) && !Line.empty())
			{
				if (Core::Lower(Line).starts_with("content-length:"))
				{
					Length = std::stoul(Line.substr(15));
				}
			}
			const FJsonDoc Signed = FJsonDoc::parse(Talk.ReadBytes(Length), nullptr, false);
			if (Signed.is_object())
			{
				Asked.Head = ReadUrl64Json(Signed.value("protected", ""));
				Asked.Payload = ReadUrl64Json(Signed.value("payload", ""));
			}
			FReply Reply;
			Answer(Asked, Origin, Reply);
			std::string Text = "HTTP/1.1 " + std::to_string(Reply.Status) + " X\r\nContent-Type: application/json\r\nConnection: close\r\n";
			for (const auto& [Name, Value] : Reply.Headers)
			{
				Text.append(Name).append(": ").append(Value).append("\r\n");
			}
			const std::string Body = Asked.Method == "HEAD" ? "" : Reply.Body;
			Talk.Write(Text + "Content-Length: " + std::to_string(Body.size()) + "\r\n\r\n" + Body);
			const std::scoped_lock<std::mutex> Guard(Lock);
			All.push_back(Asked);
		}
	};

	// The answers of an authority that does all as it should, up to a certificate that is for another key: each test
	// changes one of them. A new nonce comes with every answer but the directory's, as Let's Encrypt has it.
	void AsItShould(const FAsked& Asked, const std::string& Origin, FReply& Reply)
	{
		static std::atomic<int> Nonces = 0;
		if (Asked.Path != "/dir")
		{
			Reply.Headers["Replay-Nonce"] = "nonce" + std::to_string(++Nonces);
		}
		if (Asked.Path == "/dir")
		{
			Reply.Body = FJsonDoc{{"newNonce", Origin + "/nonce"}, {"newAccount", Origin + "/account"}, {"newOrder", Origin + "/order"}}.dump();
		}
		else if (Asked.Path == "/account")
		{
			Reply.Status = 201;
			Reply.Headers["Location"] = Origin + "/account/1";
		}
		else if (Asked.Path == "/order")
		{
			Reply.Status = 201;
			Reply.Headers["Location"] = Origin + "/order/1";
			Reply.Body = FJsonDoc{{"status", "pending"}, {"authorizations", {Origin + "/authz/1"}}, {"finalize", Origin + "/finalize/1"}}.dump();
		}
		else if (Asked.Path == "/authz/1")
		{
			Reply.Body = FJsonDoc{{"status", "valid"}}.dump();
		}
		else if (Asked.Path == "/finalize/1")
		{
			Reply.Body = FJsonDoc{{"status", "processing"}}.dump();
		}
		else if (Asked.Path == "/order/1")
		{
			Reply.Body = FJsonDoc{{"status", "valid"}, {"certificate", Origin + "/certificate/1"}}.dump();
		}
		else if (Asked.Path == "/certificate/1")
		{
			Reply.Body = Pretend::ShownFor({"erp.example.org"}).Certificate; // for a key the server never had
		}
	}

	// An authority that does all as it should but where `Change` says otherwise.
	FAnswers AsItShouldBut(std::function<bool(const FAsked&, const std::string&, FReply&)> Change)
	{
		return [Changed = std::move(Change)](const FAsked& Asked, const std::string& Origin, FReply& Reply)
		{
			AsItShould(Asked, Origin, Reply);
			Changed(Asked, Origin, Reply);
		};
	}

	class FNoChallenges : public IChallenges
	{
	public:
		FNoChallenges() = default;
		FNoChallenges(const FNoChallenges&) = delete;
		FNoChallenges& operator=(const FNoChallenges&) = delete;
		FNoChallenges(FNoChallenges&&) = delete;
		FNoChallenges& operator=(FNoChallenges&&) = delete;
		~FNoChallenges() override = default;
		std::vector<std::string> Shown{};
		void Publish(const std::string& Token, const std::string& /*Answer*/) override
		{
			Shown.push_back(Token);
		}
		void Withdraw(const std::string& /*Token*/) noexcept override
		{
		}
	};

	// What asking the authority for a certificate ends in: the text of the error.
	std::string AskedOf(const FPretendAuthority& Authority, FAcmePlace Place = {})
	{
		if (Place.Directory.empty())
		{
			Place = Authority.Place();
		}
		FAccount Account{.Key = NewAcmeKey(), .Address = ""};
		FNoChallenges Challenges;
		try
		{
			AskForCertificate(Place, Account, Challenges);
			return "a certificate";
		}
		catch (const FAcmeRefusal& Refused)
		{
			return std::string(Refused.what()) + " (again in " + std::to_string(Refused.Seconds) + " s)";
		}
		catch (const FError& Error)
		{
			return Error.what();
		}
	}

	void DirectoryTests()
	{
		Run("acme: an authority whose directory is damaged, lacks an entry or names another place is asked nothing more", []
		{
			CHECK(Has(AskedOf(FPretendAuthority(AsItShouldBut([](const FAsked& Asked, const std::string&, FReply& Reply)
			{
				Reply.Body = Asked.Path == "/dir" ? "[1, 2]" : Reply.Body;
				return true;
			}))),
			          "directory is not one"));
			const FPretendAuthority NoNonce(AsItShouldBut([](const FAsked& Asked, const std::string& Origin, FReply& Reply)
			{
				Reply.Body = Asked.Path == "/dir" ? FJsonDoc{{"newAccount", Origin + "/account"}}.dump() : Reply.Body;
				return true;
			}));
			CHECK(Has(AskedOf(NoNonce), "directory names no newNonce"));
			CHECK_EQ(NoNonce.Heard().size(), size_t{1});
			const FPretendAuthority Elsewhere(AsItShouldBut([](const FAsked& Asked, const std::string& Origin, FReply& Reply)
			{
				Reply.Body = Asked.Path == "/dir" ? FJsonDoc{{"newNonce", "https://elsewhere.example.org/nonce"}, {"newAccount", Origin + "/account"}}.dump() : Reply.Body;
				return true;
			}));
			CHECK(Has(AskedOf(Elsewhere), "an address of another place: https://elsewhere.example.org/nonce"));
			CHECK_EQ(Elsewhere.Heard().size(), size_t{1});
			const FPretendAuthority Huge(AsItShouldBut([](const FAsked& Asked, const std::string&, FReply& Reply)
			{
				Reply.Body = Asked.Path == "/dir" ? FJsonDoc{{"padding", std::string(size_t{1} << 20U, 'a')}}.dump() : Reply.Body;
				return true;
			}));
			CHECK(Has(AskedOf(Huge), "cannot be reached"));
			const FPretendAuthority Fine(AsItShould);
			FAcmePlace Plain = Fine.Place();
			Plain.Directory = "http" + Plain.Directory.substr(5);
			CHECK(Has(AskedOf(Fine, Plain), "acme_directory has to be an https:// address"));
			CHECK(Fine.Heard().empty());
		});

		Run("acme: an authority is reached only with a certificate signed by one trusted, for the name it was asked under", []
		{
			const FPretendAuthority Fine(AsItShould);
			FAcmePlace NoneTrusted = Fine.Place();
			NoneTrusted.TrustedFile = OwnTempPath("nobody.pem").string() + ".missing";
			CHECK(Has(AskedOf(Fine, NoneTrusted), "cannot be reached"));
			const FPretendAuthority OtherName(AsItShould, Pretend::ShownFor({"somebody.example"}));
			CHECK(Has(AskedOf(OtherName), "cannot be reached"));
			CHECK(Fine.Heard().empty() && OtherName.Heard().empty());
		});

		Run("acme: terms that changed are agreed to by nobody until acme_agree_terms names them", []
		{
			const FPretendAuthority Terms(AsItShouldBut([](const FAsked& Asked, const std::string& Origin, FReply& Reply)
			{
				if (Asked.Path == "/dir")
				{
					Reply.Body = FJsonDoc{{"newNonce", Origin + "/nonce"}, {"newAccount", Origin + "/account"}, {"newOrder", Origin + "/order"}, {"meta", {{"termsOfService", "https://terms.example.org/v2"}}}}.dump();
				}
				return true;
			}));
			FAcmePlace Place = Terms.Place();
			Place.AgreedTerms = "https://terms.example.org/v1";
			CHECK(Has(AskedOf(Terms, Place), "terms are at https://terms.example.org/v2"));
			CHECK_EQ(Terms.Heard().size(), size_t{1});
			Place.AgreedTerms = "https://terms.example.org/v2";
			CHECK(Has(AskedOf(Terms, Place), "cannot be used")); // up to the certificate, which is for another key
			const FPretendAuthority NoTerms(AsItShould);
			CHECK(Has(AskedOf(NoTerms, Place), "cannot be used")); // an authority without terms asks nobody to agree
		});
	}

	void NonceTests()
	{
		Run("acme: each signed request carries a nonce the authority gave and uses it once; without one nothing is signed", []
		{
			const FPretendAuthority Fine(AsItShouldBut([](const FAsked& Asked, const std::string&, FReply& Reply)
			{
				if (Asked.Path == "/account" || Asked.Path == "/order")
				{
					Reply.Headers.erase("Replay-Nonce"); // the next one is asked for anew
				}
				return true;
			}));
			CHECK(Has(AskedOf(Fine), "cannot be used"));
			std::vector<std::string> Used;
			size_t Asked = 0;
			for (const FAsked& One : Fine.Heard())
			{
				Asked += One.Method == "HEAD" ? size_t{1} : size_t{0};
				if (One.Method == "POST")
				{
					CHECK(std::ranges::find(Used, One.Head.value("nonce", "")) == Used.end());
					Used.push_back(One.Head.value("nonce", ""));
				}
			}
			CHECK_EQ(Asked, size_t{3}); // at the start, after the account and after the order
			for (const std::string& Bad : {std::string(""), std::string("has space"), std::string("x=y"), std::string(129, 'n')})
			{
				const FPretendAuthority NoNonce(AsItShouldBut([Nonce = std::string(Bad)](const FAsked&, const std::string&, FReply& Reply)
				{
					Reply.Headers["Replay-Nonce"] = Nonce;
					return true;
				}));
				CHECK(Has(AskedOf(NoNonce), "gives no nonce"));
			}
		});

		Run("acme: a nonce the authority calls bad is replaced and the request sent again, at most 20 times", []
		{
			std::atomic<int> Refused = 0;
			const FPretendAuthority Once(AsItShouldBut([&](const FAsked& Asked, const std::string&, FReply& Reply)
			{
				if (Asked.Path == "/account" && Refused++ == 0)
				{
					Reply.Status = 400;
					Reply.Body = R"({"type": "urn:ietf:params:acme:error:badNonce"})";
				}
				return true;
			}));
			CHECK(Has(AskedOf(Once), "cannot be used"));
			CHECK_EQ(Refused.load(), 2);
			const FPretendAuthority Always(AsItShouldBut([](const FAsked& Asked, const std::string&, FReply& Reply)
			{
				if (Asked.Path == "/account")
				{
					Reply.Status = 400;
					Reply.Body = R"({"type": "urn:ietf:params:acme:error:badNonce", "detail": "stale"})";
				}
				return true;
			}));
			CHECK(Has(AskedOf(Always), "no account was made at the certificate authority: the certificate authority says stale"));
			const std::vector<FAsked> Heard = Always.Heard();
			CHECK_EQ(std::ranges::count_if(Heard, [](const FAsked& One)
			{ return One.Path == "/account"; }),
			         20);
			const FPretendAuthority Forbidden(AsItShouldBut([](const FAsked& Asked, const std::string&, FReply& Reply)
			{
				if (Asked.Path == "/account")
				{
					Reply.Status = 403;
					Reply.Body = R"({"type": "urn:ietf:params:acme:error:badNonce"})";
				}
				return true;
			}));
			CHECK(Has(AskedOf(Forbidden), "says HTTP 403"));
			const std::vector<FAsked> Once403 = Forbidden.Heard();
			CHECK_EQ(std::ranges::count_if(Once403, [](const FAsked& One)
			{ return One.Path == "/account"; }),
			         1);
		});
	}

	void AccountTests()
	{
		Run("acme: an account names the email when there is one, is refused for now when the authority says so, and is at its place", []
		{
			const FPretendAuthority Fine(AsItShould);
			CHECK(Has(AskedOf(Fine), "cannot be used"));
			const FJsonDoc Asked = Fine.Heard().at(2).Payload;
			CHECK_EQ(Asked.value("contact", FJsonDoc()), FJsonDoc::array({"mailto:it@example.org"}));
			CHECK_EQ(Asked.value("termsOfServiceAgreed", false), true);
			CHECK(Fine.Heard().at(2).Head.contains("jwk") && !Fine.Heard().at(3).Head.contains("jwk"));
			CHECK_EQ(Fine.Heard().at(3).Head.value("kid", ""), Fine.Origin + "/account/1");
			FAcmePlace NoEmail = Fine.Place();
			NoEmail.Email = "";
			CHECK(Has(AskedOf(Fine, NoEmail), "cannot be used"));
			const std::vector<FAsked> Again = Fine.Heard();
			const auto Account = std::ranges::find_if(std::views::reverse(Again), [](const FAsked& One)
			{ return One.Path == "/account"; });
			CHECK(!Account->Payload.contains("contact"));
			const auto Limited = [](const std::string& After)
			{
				return AsItShouldBut([Pause = std::string(After)](const FAsked& Request, const std::string&, FReply& Reply)
				{
					if (Request.Path == "/account")
					{
						Reply.Status = 429;
						Reply.Body = R"({"type": "urn:ietf:params:acme:error:rateLimited", "detail": "too many"})";
						Reply.Headers["Retry-After"] = Pause;
					}
					return true;
				});
			};
			CHECK_EQ(AskedOf(FPretendAuthority(Limited("3600"))), std::string("no account was made at the certificate authority: the certificate authority says too many (again in 3600 s)"));
			for (const std::string Wrong : {"0", "", "soon", "-5", "1234567890"}) // none, or one that is no number of seconds
			{
				CHECK_EQ(AskedOf(FPretendAuthority(Limited(Wrong))), std::string("no account was made at the certificate authority: the certificate authority says too many"));
			}
			const FPretendAuthority Elsewhere(AsItShouldBut([](const FAsked& Request, const std::string&, FReply& Reply)
			{
				if (Request.Path == "/account")
				{
					Reply.Headers["Location"] = "https://elsewhere.example.org/account/1";
				}
				return true;
			}));
			CHECK(Has(AskedOf(Elsewhere), "gave the account no address of its own place"));
		});
	}

	void ChallengeTests()
	{
		Run("acme: an authorization is shown by http-01 with a plain token, looked at until it is valid, and its failure said", []
		{
			std::atomic<size_t> Looks = 0;
			const FPretendAuthority Waits(AsItShouldBut([&](const FAsked& Asked, const std::string& Origin, FReply& Reply)
			{
				if (Asked.Path == "/authz/1")
				{
					const size_t Look = Looks++;
					constexpr std::array<const char*, 4> States{{"pending", "processing", "ready", "valid"}};
					Reply.Body = FJsonDoc{{"status", States.at(std::min(Look, States.size() - 1))}, {"challenges", {{{"type", "dns-01"}, {"token", "dns"}}, {{"type", "http-01"}, {"token", "tok_en-1"}, {"url", Origin + "/challenge/1"}}}}}.dump();
					Reply.Headers["Retry-After"] = Look == 1 ? "2" : "1";
				}
				return true;
			}));
			const auto Started = std::chrono::steady_clock::now();
			CHECK(Has(AskedOf(Waits), "cannot be used"));
			CHECK(std::chrono::steady_clock::now() - Started >= std::chrono::seconds(3)); // two seconds, then one, as asked
			CHECK_EQ(Looks.load(), 4);
			const std::vector<FAsked> Heard = Waits.Heard();
			CHECK(std::ranges::any_of(Heard, [](const FAsked& One)
			{ return One.Path == "/challenge/1" && One.Payload == FJsonDoc::object(); }));
			const auto Failing = [](const FJsonDoc& Error, bool bInChallenge)
			{
				return AsItShouldBut([Said = FJsonDoc(Error), bInChallenge](const FAsked& Asked, const std::string& Origin, FReply& Reply)
				{
					if (Asked.Path == "/authz/1")
					{
						static std::atomic<int> Look = 0;
						FJsonDoc const Challenge{{"type", "http-01"}, {"token", "tok"}, {"url", Origin + "/challenge/1"}};
						const bool bFirst = Look++ % 2 == 0;
						FJsonDoc Body{{"status", bFirst ? "pending" : "invalid"}, {"challenges", FJsonDoc::array({FJsonDoc{{"type", "dns-01"}}, Challenge})}};
						(bInChallenge ? Body["challenges"][1] : Body)["error"] = Said;
						Reply.Body = Body.dump();
					}
					return true;
				});
			};
			CHECK(Has(AskedOf(FPretendAuthority(Failing({{"detail", "no answer on port 80"}}, true))), "could not reach this server under its name: invalid, no answer on port 80"));
			CHECK(Has(AskedOf(FPretendAuthority(Failing({{"detail", "order gone"}}, false))), ": invalid, order gone"));
			CHECK(Has(AskedOf(FPretendAuthority(Failing(FJsonDoc::object(), false))), "under its name: invalid"));
			for (const FJsonDoc& Offered : {FJsonDoc::array({FJsonDoc{{"type", "dns-01"}, {"token", "abc"}}}), FJsonDoc::array({FJsonDoc{{"type", "http-01"}, {"token", "a/b"}}}), FJsonDoc::array({FJsonDoc{{"type", "http-01"}}})})
			{
				const FPretendAuthority NoWay(AsItShouldBut([Challenges = FJsonDoc(Offered)](const FAsked& Asked, const std::string&, FReply& Reply)
				{
					if (Asked.Path == "/authz/1")
					{
						Reply.Body = FJsonDoc{{"status", "pending"}, {"identifier", {{"value", "erp.example.org"}}}, {"challenges", Challenges}}.dump();
					}
					return true;
				}));
				CHECK(Has(AskedOf(NoWay), "offers no way to show that this server answers under erp.example.org"));
			}
		});

		Run("acme: an authority that answers with JSON of another shape is refused in words, as one that offers nothing", []
		{
			const auto Answering = [](const char* Path, const char* Body)
			{
				return AsItShouldBut([Path, Body](const FAsked& Asked, const std::string&, FReply& Reply)
				{
					Reply.Body = Asked.Path == Path ? Body : Reply.Body;
					return true;
				});
			};
			for (const char* Body : {"[]", "5", "\"valid\"", "null", "{", ""})
			{
				CHECK(Has(AskedOf(FPretendAuthority(Answering("/authz/1", Body))), "offers no way to show that this server answers"));
				CHECK(Has(AskedOf(FPretendAuthority(Answering("/order", Body))), "an address of another place")); // it names none to finish the order at
				CHECK(Has(AskedOf(FPretendAuthority(Answering("/order/1", Body))), "the certificate was not given out"));
				CHECK(Has(AskedOf(FPretendAuthority(Answering("/dir", Body))), "directory is not one"));
			}
		});

		Run("acme: a server whose authority answers with JSON of another shape counts the failure and asks again later", []
		{
			const FLoginWorld World(true, {"sale"});
			const FPretendAuthority Authority(AsItShouldBut([](const FAsked& Asked, const std::string&, FReply& Reply)
			{
				Reply.Body = Asked.Path == "/order" ? "[]" : Reply.Body;
				return true;
			}));
			CHECK_ERROR("an address of another place", Server::RenewByAcme(Authority.Place()));
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Account = Base::Search(Env["ir.acme.account"], FDomain{}).Sudo();
				CHECK_EQ(Account.Get("failures").AsInt(), 1);
				CHECK(Has(std::string(Account.Get("last_problem").AsStr()), "an address of another place"));
			});
		});

		Run("acme: a certificate that is not for the key the server made, or not for its names, is not taken", []
		{
			CHECK(Has(AskedOf(FPretendAuthority(AsItShould)), "the certificate given out cannot be used: "));
		});
	}

	void ServerAskingTests()
	{
		Run("acme: while one server asks, every other sees that it does; one that comes at the same moment waits and leaves it the turn", []
		{
			const FLoginWorld World(true, {"sale"});
			std::atomic<int> SeenAsking = 0;
			const FPretendAuthority Authority(AsItShouldBut([&](const FAsked& Asked, const std::string&, FReply&)
			{
				if (Asked.Path == "/dir")
				{
					AsSystem([&](FEnv& Env) // another server's look, while this one asks
					{ SeenAsking += Base::Search(Env["ir.acme.account"], FDomain{{.Field = "asking_until", .OperatorCode = ST_NE, .Value = FValue()}}).Sudo().IsEmpty() ? 0 : 1; });
				}
				return true;
			}));
			const FAcmePlace Place = Authority.Place();
			CHECK_ERROR("cannot be used", Server::RenewByAcme(Place));
			CHECK_EQ(SeenAsking.load(), 1);
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Account = Base::Search(Env["ir.acme.account"], FDomain{}).Sudo();
				Id = Account.Id();
				Base::Write(Account, Env.Vals({{"asking_until", FValue()}}));
				Env.Commit();
			});
			const size_t Before = Authority.Heard().size();
			std::optional<bool> Asked;
			std::thread Other;
			{
				auto Handle = Host::NewEnv();
				Core::Owner(Handle.get())->Store().LockRow("ir_acme_account", Id); // a server that takes its turn now
				Other = std::thread([&]
				{
					try
					{
						Asked = Server::RenewByAcme(Place);
					}
					catch (const FError&)
					{
						Asked = true;
					}
				});
				std::this_thread::sleep_for(std::chrono::milliseconds(500)); // it waits for the row
				const FEnv Env(Handle.get());
				Base::Write(Env["ir.acme.account"].Browse({Id}).Sudo(), Env.Vals({{"asking_until", "2999-01-01 00:00:00"}}));
				Env.Commit();
			}
			Other.join();
			CHECK(Asked == false);
			CHECK_EQ(Authority.Heard().size(), Before);
		});

		Run("acme: a server asks soon after it starts and takes up the certificate given; stopping does not wait for the next ask", []
		{
			const FLoginWorld World;
			std::string ErrorText;
			const Core::FCertificate Old = Core::MakeCertificate({"127.0.0.1"});
			const Core::FCertificate New = Core::MakeCertificate({"127.0.0.1"});
			std::atomic<int> Asked = 0;
			std::chrono::steady_clock::time_point Stopping;
			{
				Server::FServer Http;
				CHECK(Http.Encrypt(Old.Certificate, Old.Key, ErrorText));
				Http.RenewCertificateFrom([&]
				{ return std::pair<std::string, std::string>{New.Certificate, New.Key}; });
				Http.AskForCertificatesWith([&]() noexcept
				{
					++Asked;
					return true;
				});
				CHECK(Http.Start("127.0.0.1", 0, ErrorText));
				const auto Trusting = [&](const Core::FCertificate& One)
				{ return Server::Request("127.0.0.1", Http.Port(), "GET", "/api/session", "", {}, "application/json", One.Certificate).Status; };
				CHECK(Becomes([&]() noexcept
				{ return Asked.load() == 1; }));
				CHECK(Becomes([&]
				{ return Trusting(New) == 401; }));
				CHECK_EQ(Trusting(Old), 0);
				Stopping = std::chrono::steady_clock::now();
			}
			CHECK(std::chrono::steady_clock::now() - Stopping < std::chrono::minutes(5)); // not an hour, as the next ask would be
			CHECK_EQ(Asked.load(), 1);
		});

		Run("certificate: a server that runs no jobs, as the front door of many databases, still takes up a newer one by itself (F106)", []
		{
			std::string ErrorText;
			const Core::FCertificate Old = Core::MakeCertificate({"127.0.0.1"});
			const Core::FCertificate New = Core::MakeCertificate({"127.0.0.1"});
			std::atomic<int> Looked = 0;
			Server::FServer Http;
			CHECK(Http.Encrypt(Old.Certificate, Old.Key, ErrorText));
			Http.RenewCertificateFrom([&]
			{
				++Looked;
				return std::pair<std::string, std::string>{New.Certificate, New.Key};
			});
			Http.LookForCertificatesHourly();
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			const auto Trusting = [&](const Core::FCertificate& One)
			{ return Server::Request("127.0.0.1", Http.Port(), "GET", "/", "", {}, "application/json", One.Certificate).Status; };
			CHECK(Becomes([&]
			{ return Trusting(New) != 0; }));
			CHECK(Trusting(Old) == 0 && Looked.load() == 1);
		});

		Run("certificate: a front door shows each database the certificate given on its own Settings screen, and only for names that open it (F25)", []
		{
			const FLoginWorld World;
			std::string ErrorText;
			const Core::FCertificate Own = Core::MakeCertificate({"127.0.0.1"});
			const Core::FCertificate Acme = Core::MakeCertificate({"acme.localhost"});
			const Core::FCertificate Taking = Core::MakeCertificate({"beta.localhost"});
			const Core::FCertificate Broken{.Certificate = Acme.Certificate, .Key = Own.Key};
			std::vector<std::tuple<std::string, std::string, std::string>> Given{{"acme", Acme.Certificate, Acme.Key}, {"alpha", Taking.Certificate, Taking.Key}, {"gamma", Broken.Certificate, Broken.Key}};
			Server::FServer Http;
			CHECK(Http.Encrypt(Own.Certificate, Own.Key, ErrorText));
			Http.RenewDatabaseCertificatesFrom([&]
			{ return Given; }, [](const std::string& Name)
			{ return Name.substr(0, Name.find('.')); });
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			const auto Status = [&](const std::string& Name, const Core::FCertificate& Trusted)
			{ return Server::Request(Name, Http.Port(), "GET", "/api/session", "", {}, "application/json", Trusted.Certificate).Status; };
			CHECK_EQ(Status("acme.localhost", Acme), 0); // nothing looked yet
			Http.RenewCertificate();
			CHECK_EQ(Status("acme.localhost", Acme), 401); // its own, and the name is let in
			CHECK_EQ(Status("ACME.localhost", Acme), 401);
			CHECK_EQ(Status("127.0.0.1", Own), 401);
			CHECK_EQ(Status("beta.localhost", Taking), 0); // alpha's certificate for beta's name: beta is not alpha's to take
			CHECK_EQ(Status("gamma.localhost", Acme), 0);  // a key that is not the certificate's: not used, the server's own shown
			Given.clear();
			Http.RenewCertificate();
			CHECK_EQ(Status("acme.localhost", Acme), 0); // forgotten on the Settings screen: gone at the next look
		});
	}

	void ServerAcmeAuthorityTestsEach()
	{
		DirectoryTests();
		NonceTests();
		AccountTests();
		ChallengeTests();
		ServerAskingTests();
	}
} // namespace

extern const FArea ServerAcmeAuthorityTests;
constinit const FArea ServerAcmeAuthorityTests("acme authority", {}, ServerAcmeAuthorityTestsEach);
