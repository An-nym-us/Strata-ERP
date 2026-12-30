// What a request uses that a later version no longer has (DeprecatedUse.h).
#include "server/DeprecatedUse.h"

#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Text.h"
#include "basics/Version.h"

#include <algorithm>
#include <mutex>
#include <set>
#include <string>
#include <utility>

namespace Strata::Server
{

	namespace
	{

		constinit thread_local std::set<std::string>* Gathering = nullptr; // of the request this thread answers

		// Whether an address is one of a route, whose parts in <> stand for any.
		bool IsOfRoute(const std::string& Path, const std::string& Route)
		{
			return std::ranges::equal(Core::Split(Path, '/'), Core::Split(Route, '/'), [](const std::string& Asked, const std::string& Known)
			{ return Known.starts_with('<') || Known == Asked; });
		}

		// The operator reads of each once, however often it is used.
		void TellOperator(const std::string& Text)
		{
			static std::mutex Lock;
			static Core::TKeptToTheEnd<std::set<std::string>> const Told;
			if (const std::lock_guard<std::mutex> Hold(Lock); !(*Told).insert(Text).second)
			{
				return;
			}
			Host::NoteForOperator("deprecated", Text, FLocText::Format(NSLOCTEXT("Server", "NoticeDeprecated", "A program that uses this server asks for something a later version no longer has: {0}."), Text));
		}

	} // namespace

	void NoteUse(std::string_view Kind, const std::string& Name)
	{
		if (std::string Text = Core::DeprecationOf(Kind, Name); !Text.empty() && Gathering != nullptr)
		{
			Gathering->insert(std::move(Text));
		}
	}

	FDeprecatedUse::FDeprecatedUse() noexcept(false)
	{
		Gathering = &Used;
	}

	FDeprecatedUse::~FDeprecatedUse()
	{
		Gathering = nullptr; // untested: nothing asks between two requests
	}

	void FDeprecatedUse::Say(FReply& Answer, const std::string& Path)
	{
		// A route that is not there for whoever asks is not spoken of (401 and 404).
		for (const Core::FDeprecated& One : Core::Deprecations())
		{
			if (One.What.starts_with("route ") && Answer.Status != 401 && Answer.Status != 404 && IsOfRoute(Path, One.What.substr(6)))
			{
				NoteUse("route", One.What.substr(6));
			}
		}
		for (const std::string& Text : Used)
		{
			Answer.Headers.emplace_back("Warning", "299 strata \"" + Text + "\"");
			TellOperator(Text);
		}
	}

} // namespace Strata::Server
