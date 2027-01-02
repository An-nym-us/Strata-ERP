// How a <field> of a printed layout is written: a value in words, in the language of the document, as its widget, format, digits and
// `empty` say; and sums of such values.
#pragma once

#include "Strata/Sdk.h"
#include "documents/FieldPaths.h"

#include <pugixml.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Strata::Documents
{

	// Adds amounts up as the decimals they are written with, not as the nearest numbers a computer has: 0.1 and 0.2 are 0.3.
	class FExactSum
	{
	public:
		// Answers no for an amount, or a sum, too large to say exactly.
		bool Add(double Amount);
		[[nodiscard]] double Total() const;

	private:
		int64_t Whole = 0, Fraction = 0; // the second in parts of 10^15, on the same side of 0 as the first or not
	};

	bool IsNumber(const Core::FField& Field) noexcept;
	std::string_view WidgetOf(const pugi::xml_node& Node);
	// Whether a <field> is to be drawn as bars.
	bool IsBarcode(const pugi::xml_node& Node);

	// What a <field> shows, and whether that only stands there for nothing (empty="…"): then it is no number and no code.
	struct FSaid
	{
		std::string Words{};
		bool bStandsIn = false;
	};

	class FValueWords
	{
	public:
		// `InDocument`: the record that is printed.
		explicit FValueWords(const FRecordset& InDocument);
		FValueWords(const FValueWords&) = delete;
		FValueWords& operator=(const FValueWords&) = delete;
		FValueWords(FValueWords&&) = delete;
		FValueWords& operator=(FValueWords&&) = delete;
		~FValueWords() = default;

		// What a <field> shows of a record; nothing where whoever prints may not see it, or where the app that had the field is gone.
		[[nodiscard]] FSaid SaidOf(const pugi::xml_node& Node, const FRecordset& Of) const;
		// The words of that alone.
		[[nodiscard]] std::string ValueOf(const pugi::xml_node& Node, const FRecordset& Of) const;

		// Where a path leads from a record (FollowPath), each record on the way asked for once in this document.
		[[nodiscard]] FPlace PlaceOf(const FRecordset& Of, std::string_view Path) const;
		// The rows of a table, of which it is known that whoever prints sees them.
		void KnowSeen(const FRecordset& Rows) const;

		// The currency an amount is said in, none for a plain number: the document's own for a field of the record or the line that is
		// said to be money, and that of the record at the end of a path.
		[[nodiscard]] FRecordset CurrencyFor(const pugi::xml_node& Node, const FPlace& At) const;
		// The currency an amount is kept in, whatever it is said in; 0 for a plain number. Those of several are not added up.
		static st_id OwnCurrencyOf(const FPlace& At);
		// A number as the <field> of a column says its values.
		[[nodiscard]] std::string NumberSaid(const pugi::xml_node& Node, const Core::FField& Field, double Value, const FRecordset& Currency) const;

	private:
		const FRecordset Document, Currency;
		mutable FSeenRecords Seen{}; // only spares asking again

		[[nodiscard]] std::string WidgetSaid(const pugi::xml_node& Node, const FPlace& At, const std::string& Words) const;
	};

} // namespace Strata::Documents
