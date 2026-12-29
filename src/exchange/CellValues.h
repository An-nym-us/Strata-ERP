// What the text of a cell means as a value of a field: a number, a day or a moment as the file writes them, yes or no.
#pragma once

#include "exchange/Exchange.h"

#include <chrono>

namespace Strata::Server::Exchange
{

	class FCellValues
	{
	public:
		// `InDates`: "iso", "dmy" or "mdy". `InDecimal`: "." or ",". `InClock`: whose clock the times are on; null: UTC.
		FCellValues(std::string InDates, std::string InDecimal, const std::chrono::time_zone* InClock) noexcept
			: Dates(std::move(InDates)), Decimal(std::move(InDecimal)), Clock(InClock)
		{
		}
		FCellValues(const FCellValues&) = delete;
		FCellValues& operator=(const FCellValues&) = delete;
		FCellValues(FCellValues&&) = delete;
		FCellValues& operator=(FCellValues&&) = delete;
		~FCellValues() = default;

		// The value of a field that links to no other record, the way a client would send it. `bNumber`: the cell is a number
		// in the file itself. Throws an FError that says what the text is not.
		FJson ValueOf(const Core::FModelClass* Model, const Core::FField& Field, const std::string& Said, bool bNumber) const;

	private:
		const std::string Dates, Decimal;
		const std::chrono::time_zone* const Clock;

		[[nodiscard]] double Number(const std::string& Said, bool bPlain) const;
		[[nodiscard]] int64_t Whole(const std::string& Said, bool bPlain) const;
		[[nodiscard]] std::string Day(const std::string& Said) const;
		[[nodiscard]] std::string Moment(const std::string& Said) const;
	};

} // namespace Strata::Server::Exchange
