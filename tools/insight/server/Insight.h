// What the Strata Insight build puts at the start of every function (tools/insight/instrument-server.mjs): it tells the recording of
// the request at work that the function began, and when it goes, that it ended. Only the copy of the code that build makes has it.
#pragma once

#include <cstdint>

namespace Strata::Insight
{

	// Told by the host to its own recording (InsightHost.cpp), and by an app's library to the host's (InsightApp.cpp).
	void Enter(uint32_t Function) noexcept;
	void Leave() noexcept;

	// A function at work, from its first line to its end, however it ends.
	class FCall
	{
	public:
		explicit FCall(uint32_t Function) noexcept
		{
			Enter(Function);
		}
		~FCall()
		{
			Leave();
		}
		FCall(const FCall&) = delete;
		FCall& operator=(const FCall&) = delete;
		FCall(FCall&&) = delete;
		FCall& operator=(FCall&&) = delete;
	};

} // namespace Strata::Insight
