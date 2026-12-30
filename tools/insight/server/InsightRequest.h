// A request that is recorded: only one the traced web client marked, on the thread that answers it (tools/insight).
#pragma once

// Before Server.h, which leaves them to whoever includes it.
#include <cstddef>
#include <cstdint>
#include <string>

#include "Strata/Server.h"

namespace Strata::Insight
{

	// Stands at the start of Server::Handle in the Insight build. A request inside a request is a part of the outer one.
	class FRequest
	{
	public:
		FRequest(const std::string& Method, const std::string& Path, const Server::FHeaders& Headers) noexcept;
		~FRequest();
		FRequest(const FRequest&) = delete;
		FRequest& operator=(const FRequest&) = delete;
		FRequest(FRequest&&) = delete;
		FRequest& operator=(FRequest&&) = delete;

	private:
		bool bMine = false; // whether this one began the recording, and so ends it
	};

} // namespace Strata::Insight
