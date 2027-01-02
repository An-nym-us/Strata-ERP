// What the steps of an import share: the rows that came, what was read of them, and what went wrong.
#pragma once

#include "exchange/Columns.h"

#include <set>

namespace Strata::Server::Exchange
{

	// Where a cell stands in the rows, from 0.
	struct FPlace
	{
		size_t Row, Column;
	};

	// One record read from the table, before anything is saved.
	struct FParsed
	{
		size_t Row = 0;              // its first line
		FJson Values{};              // as a client would send them
		st_id Update = 0;            // the record to change; 0: a new one
		std::string NewExternalId{}; // the external id a new one gets
		bool bGood = true;
	};

	// What a cell says, without the spaces around it.
	std::string TrimmedCell(std::string_view Said);

	// Whether an error is no fault of a line, which would stay out for good, but ends the whole import where it is met. After a
	// clash it is done again from its reading on, on what is stored now (DoAgainOnClash): saved line by line, what was decided from
	// records read before would be written over what somebody else made of them, without a word. Where the connection to the
	// database was lost, or none could be made, every line after it would only fail too.
	bool EndsImport(const FError& Problem) noexcept;

	// The rows of an import, every cell of which is a text, a number or nothing.
	class FImportRows
	{
	public:
		// `In` is the request, and has to stay for as long as this.
		explicit FImportRows(const FJson& In);
		FImportRows(const FImportRows&) = delete;
		FImportRows& operator=(const FImportRows&) = delete;
		FImportRows(FImportRows&&) = delete;
		FImportRows& operator=(FImportRows&&) = delete;
		~FImportRows() = default;

		[[nodiscard]] size_t Num() const noexcept
		{
			return Rows.size();
		}
		// Whether a cell is a number in the file itself, and not a text that reads as one.
		[[nodiscard]] bool IsNumber(FPlace Place) const;
		// What a cell says, without the spaces around it.
		[[nodiscard]] std::string Text(FPlace Place) const;
		// Whether a row says something in one of these columns.
		[[nodiscard]] bool Fills(size_t Row, const std::vector<FColumn>& Wanted) const;

	private:
		const FJson& Rows;
	};

	// What went wrong, to be read by the person who imports, and the records that cannot be saved because of it.
	class FImportProblems
	{
	public:
		// `Column` below 0: the line as a whole. A warning stops nothing.
		void AddRemark(size_t Row, int64_t Column, const std::string& Message, bool bWarning = false);
		// A record cannot be saved. It is known by its first line.
		void MarkFailed(size_t FirstRow)
		{
			Failed.insert(FirstRow);
		}
		[[nodiscard]] bool HasFailed(size_t FirstRow) const
		{
			return Failed.contains(FirstRow);
		}
		[[nodiscard]] bool AnyFailed() const noexcept
		{
			return !Failed.empty();
		}
		// Moves the remarks into what is answered: "problems", and how many "more_problems" there were than are told.
		void PutInto(FJson& Out);

	private:
		FJson Problems = FJson::array();
		size_t ProblemCount = 0;
		std::set<size_t> Failed{};
	};

} // namespace Strata::Server::Exchange
