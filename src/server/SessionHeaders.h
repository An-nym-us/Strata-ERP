// What a request says of itself besides its body: its headers, the two cookies of a login among them.
#pragma once
#include "Strata/Server.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace Strata::Server::Session
{
	inline constexpr size_t LongestSecret = 1024; // a login, password or token longer than this is not one

	// The session's cookie is for /api only and is never shown to scripts, as is the one that says something was just saved; the device cookie
	// goes to the session routes alone, the database manager's to its own. SameSite=Strict: no other site's page can make a
	// browser send them.
	// Over an encrypted connection their names say so ("__Secure-session_id"): a browser takes such a cookie from
	// an encrypted page only, so a page that only pretends to be this server cannot plant one.
	class FSentHeaders
	{
	public:
		explicit FSentHeaders(const FHeaders& InHeaders) noexcept
			: Headers(InHeaders)
		{
		}
		FSentHeaders(const FSentHeaders&) = delete;
		FSentHeaders& operator=(const FSentHeaders&) = delete;
		FSentHeaders(FSentHeaders&&) = delete;
		FSentHeaders& operator=(FSentHeaders&&) = delete;
		~FSentHeaders() = default;

		// A header by its name in small letters; empty for none.
		std::string Of(const char* Name) const;
		// Whether nothing speaks against the request having been made on the computer the server runs on. No proof that it was.
		[[nodiscard]] bool IsFromHere() const;

		// What the browser sent back of the cookies it was given.
		[[nodiscard]] std::string SessionToken() const;
		[[nodiscard]] std::string DeviceToken() const;
		[[nodiscard]] std::string ManagerToken() const; // of the database manager's: this browser entered before
		// The word in the address the database manager is opened with on the server's own computer.
		[[nodiscard]] std::string ManagerKey() const;
		// Whether this browser saved something less than Live::MayBeMissing ago, at whichever server of the database. Whoever makes
		// it up is answered by the main database, as everybody is without others.
		[[nodiscard]] bool HasJustSaved() const;
		[[nodiscard]] std::string JustSavedCookie() const; // what says so, as a Set-Cookie header
		// The cookies as a Set-Cookie header gives them, for so many seconds.
		[[nodiscard]] std::string SessionCookie(const std::string& Token, int64_t Seconds) const;
		[[nodiscard]] std::string DeviceCookie(const std::string& Token, int64_t Seconds) const;
		[[nodiscard]] std::string ManagerCookie(const std::string& Token, int64_t Seconds) const;

	private:
		[[nodiscard]] bool IsEncrypted() const;
		std::string CookieName(const char* Name) const;
		std::string CookieOf(const char* Wanted) const;
		std::string Cookie(const char* Name, const std::string& Value, const char* Path, int64_t Seconds) const;

		const FHeaders& Headers; // the request's: they outlive this
	};
} // namespace Strata::Server::Session
