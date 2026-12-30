// Says that the lines being written are not kept: a form is filling itself in.
#pragma once

namespace Purchase
{
	// While it lives, a form is being filled in, whose lines are not kept, or a line of a request is handed to another: no order
	// or agreement is asked or waited for and nothing follows from what is written. Only the methods of a form and GiveLineTo set
	// it; no request can. Each app that uses it says `bOn` in the file of its lines, and so has one of its own.
	class FFormFilled
	{
	public:
		FFormFilled() noexcept
		{
			bOn = true;
		}
		~FFormFilled()
		{
			bOn = false;
		}
		FFormFilled(const FFormFilled&) = delete;
		FFormFilled& operator=(const FFormFilled&) = delete;
		FFormFilled(FFormFilled&&) = delete;
		FFormFilled& operator=(FFormFilled&&) = delete;

		[[nodiscard]] static bool IsOn() noexcept
		{
			return bOn;
		}

	private:
		static thread_local bool bOn;
	};
} // namespace Purchase
