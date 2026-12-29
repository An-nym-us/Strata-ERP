// Files a person chose as rows, and rows as a file (Exchange.h). The files themselves are read and written by Sheets.h.
#include "exchange/Exchange.h"
#include "Strata/Sdk.h"
#include "basics/Crypto.h"
#include "basics/WorkMeasure.h"
#include "exchange/RequestParts.h"
#include "exchange/Sheets.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Server::Exchange
{
	using namespace Strata::Core;
	const char* FMalformed::what() const noexcept
	{
		return FError::what();
	}

	using EKind = Sheets::FCell::EKind;

	FJson ReadFile(const FJson& In)
	{
		std::string Bytes;
		if (!In.contains("data") || !In["data"].is_string() || !Crypto::FromBase64(In["data"].get_ref<const std::string&>(), Crypto::EBase64::Standard, Bytes))
		{
			RefuseImport("\"data\" is the file's bytes as base64 text");
		}
		const std::string Separator = TextOf(In, "separator", "");
		if (Separator.size() > 1 || Separator == "\"" || Separator == "\n" || Separator == "\r")
		{
			RefuseImport("\"separator\" is one character");
		}
		Sheets::FBook Book = Sheets::Read(Bytes, TextOf(In, "sheet", ""), Separator.empty() ? '\0' : Separator.front());
		FJson Out = FJson::object();
		Out["sheets"] = std::move(Book.Names);
		Out["sheet"] = std::move(Book.Name);
		Out["separator"] = (Book.Separator != 0) ? FJson(std::string(1, Book.Separator)) : FJson(nullptr);
		FJson Rows = FJson::array();
		for (size_t Row = 0; Row < Book.Rows.size(); ++Row)
		{
			FJson& Line = Rows.emplace_back(FJson::array());
			std::vector<std::string>& Texts = Book.Rows.at(Row);
			for (size_t Column = 0; Column < Texts.size(); ++Column)
			{
				std::string& Text = Texts.at(Column);
				double Value = 0;
				const bool bNumber = !Book.Numbers.empty() && Book.Numbers.at(Row).at(Column);
				if (bNumber)
				{
					ReadNumber(Text, Value);
				}
				Line.push_back(bNumber ? FJson(Value) : FJson(std::move(Text)));
			}
			Texts = {};
		}
		Out["rows"] = std::move(Rows);
		return Out;
	}

	namespace
	{
		// A text or a number a client sent, as a cell of a file; an empty one for anything else.
		Sheets::FCell CellOf(const FJson& Cell)
		{
			if (Cell.is_string())
			{
				return {.Text = Cell.get<std::string>(), .Kind = EKind::Text};
			}
			return Cell.is_number() ? Sheets::FCell{.Text = Sheets::NumberText(Cell.get<double>()), .Kind = EKind::Number} : Sheets::FCell{};
		}
	} // namespace

	FJson MakeFile(const FJson& In)
	{
		const FJson& Given = ListOf(In, "rows", "a list of rows, each a list of texts and numbers");
		size_t Values = 0; // a row with none counts as one
		for (const FJson& Row : Given)
		{
			if (!Row.is_array())
			{
				RefuseImport("\"rows\" is a list of rows, each a list of texts and numbers");
			}
			Values += std::max<size_t>(Row.size(), 1); // untested (a row with none): a file of empty rows alone
		}
		RequireFewLines(Values, 1);
		const std::string Name = TextOf(In, "name", "Sheet");
		const std::string Format = OneOf(In, "format", {"xlsx", "csv"});
		const std::unique_ptr<Sheets::ISheetWriter> Writer = WriterOf(Name, Given.size(), Format);
		for (const FJson& Row : Given)
		{
			Sheets::FRow Line;
			FWorkMeasure::FHeld Held; // until it is written
			for (const FJson& Cell : Row)
			{
				Held.Count((2 * sizeof(Sheets::FCell)) + (Cell.is_string() ? Cell.get_ref<const std::string&>().size() : 0));
				Line.push_back(CellOf(Cell));
			}
			Writer->Add(std::move(Line));
		}
		return FileJson(Name + "." + Format, Writer->Finish());
	}

} // namespace Strata::Server::Exchange
