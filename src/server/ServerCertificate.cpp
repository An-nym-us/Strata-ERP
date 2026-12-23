// The certificate given on the Settings screen. See ServerCertificate.h.
#include "server/ServerCertificate.h"
#include "basics/Crypto.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "server/ServerInput.h"
#include "server/ServerRequest.h"
#include "server/SessionHeaders.h"
#include "storage/PostgresDatabases.h"
#include "Strata/Host.h"

#include <iostream>

namespace Strata::Server
{
	namespace
	{
		// What a sealed key opens for: nothing else that is sealed opens as a certificate's key, nor this as anything else.
		constexpr std::string_view KeyPurpose = "certificate key";

		FRecordset Kept(const Strata::FEnv& Env)
		{
			return Base::Search(Env.Sudo()["ir.certificate"], FDomain{});
		}

		// A file the screen sent, as base64; empty when it sent none.
		std::string FileOf(const FJson& In, const char* Key)
		{
			const FJson Given = In.value(Key, FJson());
			std::string Out;
			if (Given.is_null())
			{
				return Out;
			}
			if (!Given.is_string() || Given.get_ref<const std::string&>().size() > Core::MostCertificateBytes / 3 * 4 + 4)
			{
				RefuseRequest(400, std::string(Key) + ": a file as base64, of " + std::to_string(Core::MostCertificateBytes / 1024) + " KB at the most");
			}
			if (!Core::Crypto::FromBase64(Given.get_ref<const std::string&>(), Core::Crypto::EBase64::Standard, Out))
			{
				RefuseRequest(400, std::string(Key) + ": not base64");
			}
			return Out;
		}

		// What GET /api/certificate, POST /api/certificate once the certificate given is kept, and POST /api/certificate/forget
		// once it is forgotten answer a Settings administrator: the certificate given on the Settings screen (its names, issuer,
		// fingerprint and end), or {"stored": false}.
		FJson Described(const Strata::FEnv& Env)
		{
			const FRecordset Row = Kept(Env);
			if (Row.IsEmpty())
			{
				return FJson{{"stored", false}};
			}
			const std::string Certificate(Row.Get("certificate").AsStr());
			return FJson{{"stored", true}, {"name", Row.Get("name").AsStr()}, {"names", Core::NamesOfCertificate(Certificate)}, {"issuer", Row.Get("issuer").AsStr()}, {"fingerprint", Row.Get("fingerprint").AsStr()}, {"ends_at", Row.Get("ends_at").AsDatetime().ToString()}, {"days_left", Core::CertificateDaysLeft(Certificate)}};
		}

		// Reads the files, checks them as a browser coming under this request's name would, and keeps them.
		FReply TakeGiven(FRequest& ClientRequest, const std::string& Body, const FHeaders& In)
		{
			const FJson Given = ParseBody(Body);
			RefuseUnknownKeys(Given, {"certificate", "key", "password"}, "certificate");
			const FJson Password = Given.value("password", FJson(""));
			if (!Password.is_string())
			{
				RefuseRequest(400, "password: a text");
			}
			// The name the screen was opened under: the server answers no other once it shows the new one.
			const std::string Name = Session::FSentHeaders(In).Of(Core::Lower(HostName).c_str());
			if (Name.empty())
			{
				RefuseRequest(400, "the request does not say which name it was addressed to");
			}
			Core::FCertificate Pair;
			try
			{
				Pair = Core::OpenCertificateFiles(FileOf(Given, "certificate"), FileOf(Given, "key"), Password.get_ref<const std::string&>());
			}
			catch (const FError& Problem)
			{
				RefuseRequest(422, Problem.what());
			}
			std::string Problems; // a line each, as the screen lists them
			for (const std::string& Problem : Core::CertificateProblems(Pair, Name))
			{
				Problems += (Problems.empty() ? "" : "\n") + Problem;
			}
			if (!Problems.empty())
			{
				RefuseRequest(422, Problems);
			}
			const Strata::FEnv Env(ClientRequest.Env()->Raw());
			KeepCertificate(Env, Pair);
			ClientRequest.KeepChanges();
			std::cerr << "strata server: user " << ClientRequest.Env()->Who.Uid << ": the certificate is now " << Core::CertificateFingerprint(Pair.Certificate) << "\n";
			return Reply(Described(Env));
		}
	} // namespace

	FReply AnswerCertificate(const Core::Auth::FWho& Who, const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In)
	{
		FRequest ClientRequest(Who);
		if (!IsAdministrator())
		{
			RefuseRequest(404, NoSuchPath("certificate"));
		}
		const bool bForget = Path == std::string(CertificatePath) + "/forget";
		if (!bForget && Path != CertificatePath)
		{
			RefuseRequest(404, NoSuchPath("certificate"));
		}
		if (Method != "POST" && (Method != "GET" || bForget))
		{
			RefuseRequest(405, "use POST to give a certificate or forget it");
		}
		const Strata::FEnv Env(ClientRequest.Env()->Raw());
		if (Method == "GET")
		{
			return Reply(Described(Env));
		}
		if (!bForget)
		{
			return TakeGiven(ClientRequest, Body, In);
		}
		Base::Unlink(Kept(Env));
		ClientRequest.KeepChanges();
		std::cerr << "strata server: user " << Who.Uid << ": the certificate given on the Settings screen is forgotten\n";
		return Reply(Described(Env));
	}

	void KeepCertificate(const Strata::FEnv& Env, const Core::FCertificate& Pair)
	{
		const std::vector<std::string> Names = Core::NamesOfCertificate(Pair.Certificate);
		Base::Unlink(Kept(Env));
		Base::Create(Env.Sudo()["ir.certificate"], Env.Vals({{"name", Names.empty() ? std::string("?") : Names.front()}, {"names", Core::NamesOfCertificateText(Pair.Certificate)}, {"certificate", Pair.Certificate}, {"sealed_key", Core::SealSecret(KeyPurpose, Pair.Key)}, {"fingerprint", Core::CertificateFingerprint(Pair.Certificate)}, {"issuer", Core::CertificateIssuer(Pair.Certificate)}, {"ends_at", FValue(FDatetimeValue{Core::CertificateEndsAt(Pair.Certificate)})}}));
	}

	std::optional<Core::FCertificate> StoredCertificate(const Strata::FEnv& Env)
	{
		const FRecordset Row = Kept(Env);
		if (Row.IsEmpty())
		{
			return std::nullopt;
		}
		return Core::FCertificate{std::string(Row.Get("certificate").AsStr()), Core::OpenSecret(KeyPurpose, Row.Sudo().Get("sealed_key").AsStr())};
	}
	std::optional<Core::FCertificate> StoredCertificateIn(const std::string& Connection)
	{
		std::optional<std::pair<std::string, std::string>> Found = Core::GivenCertificateIn(Connection);
		if (!Found)
		{
			return std::nullopt;
		}
		return Core::FCertificate{std::move(Found->first), Core::OpenSecret(KeyPurpose, Found->second)};
	}

	void NoteIfCertificateEnds(const std::string& Certificate)
	{
		if (Core::IsOwnCertificate(Certificate)) // Strata makes a new one of its own in time
		{
			return;
		}
		const int Days = Core::CertificateDaysLeft(Certificate);
		if (Days >= Core::RenewDays)
		{
			return;
		}
		const std::vector<std::string> Names = Core::NamesOfCertificate(Certificate);
		const std::string Name = Names.empty() ? std::string("?") : Names.front();
		const std::string Said = Days < 0 ? FLocText::Format(NSLOCTEXT("Server", "NoticeCertificateEnded", "The certificate for {0} has ended: browsers refuse it. Give a new one on the Settings screen."), Name)
		                                  : FLocText::Format(NSLOCTEXT("Server", "NoticeCertificateEnds", "The certificate for {0} ends in {1} days. Give a new one on the Settings screen before then."), Name, std::to_string(Days));
		Host::NoteForOperator("certificate", Core::CertificateFingerprint(Certificate), Said);
	}

} // namespace Strata::Server
