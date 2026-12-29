// The certificate a Settings administrator gives on the Settings screen (/api/certificate): checked before anything
// changes, kept in the database with its key sealed, and taken up by every server of the database without a restart.
#pragma once

#include "login/Auth.h"
#include "server/Certificate.h"

#include <Strata/Sdk.h>
#include <Strata/Server.h>

#include <optional>
#include <string>

namespace Strata::Server
{
	inline constexpr const char* CertificatePath = "/api/certificate";

	// A notice for the operator when the certificate connections are encrypted with ends within Core::RenewDays, or has
	// ended. Not for Strata's own, which it renews by itself. Run once an hour.
	void NoteIfCertificateEnds(const std::string& Certificate);
	// GET: the certificate kept in the database, or {"stored": false} when the server shows the one it was started with.
	// POST {"certificate", "key", "password"}, files as base64 (the key left out for a .pfx): checked, then kept, or 422
	// with the problems in plain words, a line each. POST /forget: back to the one the server was started with. Settings administrators
	// only; for anyone else there is no such path.
	FReply AnswerCertificate(const Core::Auth::FWho& Who, const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In);

	// The certificate kept in the database, without its key: also on a server that cannot open that.
	std::optional<std::string> StoredCertificateText(const Strata::FEnv& Env);
	// The certificate kept in the database with its key opened, as `Env` may read it; none when there is none. Throws when
	// the key was sealed by a server with another key file.
	std::optional<Core::FCertificate> StoredCertificate(const Strata::FEnv& Env);
	// The same, read by a front door straight from a database it does not open itself (`Connection`: its settings).
	std::optional<Core::FCertificate> StoredCertificateIn(const std::string& Connection);
	// Kept in place of the one before, the key sealed: what every server of the database reads, and takes up within the hour.
	void KeepCertificate(const Strata::FEnv& Env, const Core::FCertificate& Pair);
} // namespace Strata::Server
