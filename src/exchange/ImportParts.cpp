// The rows of an import as the request holds them, and its list of what went wrong (ImportParts.h).
#include "exchange/ImportParts.h"
#include "exchange/Columns.h"
#include "exchange/Exchange.h"
#include "exchange/RequestParts.h"
#include "exchange/Sheets.h"
#include "storage/PostgresConnection.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server::Exchange
{
	using namespace Strata::Core;

	namespace
	{
		constexpr size_t MostProblems = 500; // told; the others are counted

		const FJson& RowsOf(const FJson& In)
		{
			const FJson& Rows = ListOf(In, "rows", "a list of rows, each a list of texts and numbers");
			for (const FJson& Row : Rows)
			{
				if (!Row.is_array() || !std::ranges::all_of(Row, [](const FJson& Cell) noexcept
				{ return Cell.is_null() || Cell.is_string() || Cell.is_number(); }))
				{
					RefuseImport("\"rows\" is a list of rows, each a list of texts and numbers");
				}
			}
			return Rows;
		}
	} // namespace

	std::string TrimmedCell(std::string_view Said)
	{
		const size_t First = Said.find_first_not_of(" \t\r\n");
		return First == std::string_view::npos ? std::string() : std::string(Said.substr(First, Said.find_last_not_of(" \t\r\n") - First + 1));
	}

	// review: a limit that is reached in the middle (a request's time, a statement's, the server's memory) is still told as a fault of
	// each line from there on.
	bool EndsImport(const FError& Problem) noexcept
	{
		return IsClash(Problem.what()) || IsConnectionLost(Problem) || IsNoConnection(Problem);
	}

	FImportRows::FImportRows(const FJson& In)
		: Rows(RowsOf(In))
	{
	}

	bool FImportRows::IsNumber(FPlace Place) const
	{
		return Place.Column < Rows[Place.Row].size() && Rows[Place.Row][Place.Column].is_number();
	}

	std::string FImportRows::Text(FPlace Place) const
	{
		if (IsNumber(Place))
		{
			return Sheets::NumberText(Rows[Place.Row][Place.Column].get<double>());
		}
		const FJson& Line = Rows[Place.Row];
		return Place.Column >= Line.size() || Line[Place.Column].is_null() ? std::string() : TrimmedCell(Line[Place.Column].get_ref<const std::string&>());
	}

	bool FImportRows::Fills(size_t Row, const std::vector<FColumn>& Wanted) const
	{
		return std::ranges::any_of(Wanted, [&](const FColumn& Column)
		{ return !Text({.Row = Row, .Column = Column.At}).empty(); });
	}

	void FImportProblems::AddRemark(size_t Row, int64_t Column, const std::string& Message, bool bWarning)
	{
		if (++ProblemCount <= MostProblems)
		{
			Problems.push_back({{"row", Row}, {"column", Column < 0 ? FJson(nullptr) : FJson(Column)}, {"message", Message}, {"warning", bWarning}});
		}
	}

	void FImportProblems::PutInto(FJson& Out)
	{
		Out["problems"] = std::move(Problems);
		Out["more_problems"] = ProblemCount - std::min(ProblemCount, MostProblems);
	}

} // namespace Strata::Server::Exchange
