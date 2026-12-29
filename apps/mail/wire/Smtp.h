// Handing letters to a mail server (SMTP, RFC 5321), as a mail program does.
#pragma once

#include "Connection.h"
#include "Mime.h"

#include <algorithm>
#include <set>
#include <string>
#include <string_view>

namespace Mail::Wire
{

	// With what a server lets somebody in: a password, or the permission another service gave (OAuth). Neither: without any.
	struct FLogin
	{
		std::string User{};
		std::string Password{};
		std::string Token{};
	};

	// The permission as mail servers take it (Google's and Microsoft's XOAUTH2).
	std::string PermissionText(const FLogin& Login);

	class FSmtp
	{
	public:
		// Connects and logs in. Throws an FWireError, as Send does. `AnswerTime`: how long the server has for one answer,
		// however often it says a little of it (S29); ten minutes is what RFC 5321 gives the end of a letter.
		FSmtp(const FServerAddress& Address, const FLogin& Login, std::chrono::milliseconds InAnswerTime = std::chrono::minutes(10));
		~FSmtp();
		FSmtp(const FSmtp&) = delete;
		FSmtp(FSmtp&&) = delete;
		FSmtp& operator=(const FSmtp&) = delete;
		FSmtp& operator=(FSmtp&&) = delete;

		// Hands over one letter for one address. It returns when the server has taken it, and only then.
		void Send(const std::string& From, const std::string& To, std::string_view Letter);
		// An answer could not be read: what comes next may belong to the one before, so the connection is not used again (F67).
		[[nodiscard]] bool LostStep() const noexcept
		{
			return bLostStep;
		}

	private:
		FConnection Connection;
		std::chrono::milliseconds AnswerTime;
		std::set<std::string> Offers{}; // what the server said it can do, in capitals: "STARTTLS", "AUTH PLAIN"
		bool bLostStep = false;

		struct FAnswer
		{
			int Code = 0;
			std::string Text{};
		};
		FAnswer Read();
		FAnswer Ask(const std::string& Line);
		// Throws unless the answer begins with this digit. With the server's words, unless a login was refused.
		static void RequireKind(const FAnswer& Answer, int Kind, ETrouble Refused);
		// Asks, and requires that of the answer.
		std::string Require(const std::string& Line, int Kind, ETrouble Refused = ETrouble::ForGood);
		void Greet();
		void LogIn(const FLogin& Login);
	};

	// Whether a text can be an address in a letter: nothing in it ends the line, or the address, early.
	constexpr bool IsAddress(std::string_view Text)
	{
		const size_t At = Text.rfind('@');
		return At != std::string_view::npos && At > 0 && At + 1 < Text.size() && Text.size() <= 254 && std::ranges::none_of(Text, [](char One) noexcept
		{ return IsControl(One) || One == ' ' || One == '<' || One == '>' || One == ',' || One == ';' || One == '"'; });
	}

} // namespace Mail::Wire
