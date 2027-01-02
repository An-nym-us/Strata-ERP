// What a request says of itself besides its body (SessionHeaders.h).
#include "server/SessionHeaders.h"
#include "access/PublicDemo.h"
#include "basics/Values.h"
#include "live/ChangeLog.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Strata::Server::Session
{

	namespace
	{
		constexpr const char* SessionName = "session_id";
		constexpr const char* DeviceName = "strata_device";
		constexpr const char* ManagerKeyName = "strata_manager";
		constexpr const char* ManagerName = "strata_manager_device";
		constexpr const char* JustSavedName = "strata_just_saved";
	} // namespace

	std::string FSentHeaders::Of(const char* Name) const
	{
		for (const auto& [Key, Value] : Headers)
		{
			if (Core::Lower(Key) == Name)
			{
				return Value;
			}
		}
		return {};
	}

	bool FSentHeaders::IsEncrypted() const
	{
		return Of("encrypted-connection") == "1";
	}

	bool FSentHeaders::IsFromHere() const
	{
		// review: this keeps others out and lets nobody in by itself. A proxy or tunnel on this computer makes every request come
		// from its address, and may add nothing that says so, while whoever sends the request names it as they like (462). What
		// is for this computer alone therefore also asks for a word only somebody at it has read (FDatabaseManager::IsFor).
		const std::string From = Of("remote-address");
		const std::string Name = Of("host-name");
		const bool bOwnAddress = From == "::1" || From.starts_with("127.") || From.starts_with("::ffff:127.");
		const bool bOwnName = Name == "localhost" || Name == "127.0.0.1" || Name == "::1" || Name.ends_with(".localhost");
		return !Core::GPublicDemo && bOwnAddress && bOwnName && Of("passed-on").empty();
	}

	std::string FSentHeaders::SessionToken() const
	{
		return CookieOf(SessionName);
	}

	std::string FSentHeaders::DeviceToken() const
	{
		return CookieOf(DeviceName);
	}

	std::string FSentHeaders::ManagerKey() const
	{
		return CookieOf(ManagerKeyName);
	}

	std::string FSentHeaders::ManagerKeyCookie(const std::string& Key) const
	{
		return Cookie(ManagerKeyName, Key, "/", std::nullopt);
	}

	std::string FSentHeaders::SessionCookie(const std::string& Token, int64_t Seconds) const
	{
		return Cookie(SessionName, Token, "/api", Seconds);
	}

	std::string FSentHeaders::DeviceCookie(const std::string& Token, int64_t Seconds) const
	{
		return Cookie(DeviceName, Token, "/api/session", Seconds);
	}

	std::string FSentHeaders::ManagerToken() const
	{
		return CookieOf(ManagerName);
	}

	std::string FSentHeaders::ManagerCookie(const std::string& Token, int64_t Seconds) const
	{
		return Cookie(ManagerName, Token, "/api/databases", Seconds);
	}

	bool FSentHeaders::HasJustSaved() const
	{
		return !CookieOf(JustSavedName).empty();
	}

	std::string FSentHeaders::JustSavedCookie() const
	{
		return Cookie(JustSavedName, "1", "/api", Live::MayBeMissing.count());
	}

	std::string FSentHeaders::CookieName(const char* Name) const
	{
		return (IsEncrypted() ? "__Host-" : "") + std::string(Name);
	}

	// The value of one of the server's cookies in the request's Cookie header.
	std::string FSentHeaders::CookieOf(const char* Wanted) const
	{
		const std::string All = Of("cookie");
		const std::string Name = CookieName(Wanted);
		std::optional<std::string> Found;
		for (size_t At = 0; At < All.size();)
		{
			size_t End = All.find(';', At);
			End = End == std::string::npos ? All.size() : End;
			std::string_view Pair = std::string_view(All).substr(At, End - At);
			while (!Pair.empty() && Pair.front() == ' ')
			{
				Pair.remove_prefix(1);
			}
			if (Pair.size() > Name.size() && Pair.starts_with(Name) && Pair.at(Name.size()) == '=')
			{
				if (Found)
				{
					return {};
				}
				const std::string_view Value = Pair.substr(Name.size() + 1);
				Found = Value.size() > LongestSecret ? std::string() : std::string(Value);
			}
			At = End + 1;
		}
		return Found.value_or(std::string());
	}

	std::string FSentHeaders::Cookie(const char* Name, const std::string& Value, const char* Path, std::optional<int64_t> Seconds) const
	{
		return CookieName(Name) + "=" + Value + "; Path=" + (IsEncrypted() ? "/" : Path) + (Seconds ? "; Max-Age=" + std::to_string(*Seconds) : "") + "; HttpOnly; SameSite=Strict" + (IsEncrypted() ? "; Secure" : "");
	}

} // namespace Strata::Server::Session
