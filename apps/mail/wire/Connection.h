// The connection to a mail server is the host's own connection to another server (src/wire/ServerConnection.h), built into
// this app as well; here it gets the names mail's code knows it by.
#pragma once

#include <ServerConnection.h> // src/wire, seen by every app

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string_view>

namespace Mail::Wire
{
	using Strata::Network::ESafety;
	using Strata::Network::ETrouble;
	using Strata::Network::FConnection;
	using Strata::Network::FServerAddress;
	using Strata::Network::FWireError;

	// How long a mail server may take over one answer, from the seconds an administrator chose: 30 where that is none (a
	// server under load may be slow, 315), and five minutes at the most, for a job or a request waits all the while.
	inline std::chrono::seconds PatienceOf(int64_t Chosen) noexcept
	{
		return std::chrono::seconds(Chosen > 0 ? std::min<int64_t>(Chosen, 300) : 30);
	}

	// The last words to a server as what spoke with it ends. One that is gone already is what was wanted.
	inline void SayGoodbye(FConnection& Connection, std::string_view Words) noexcept
	{
		try
		{
			Connection.TryWrite(Words);
		}
		catch (...) // untested: only memory running out
		{
			constexpr std::string_view Trouble = "strata: there was no memory left to end the talk with a mail server\n";
			for (const char Letter : Trouble)
			{
				static_cast<void>(std::fputc(Letter, stderr)); // asks for no memory
			}
		}
	}
} // namespace Mail::Wire
