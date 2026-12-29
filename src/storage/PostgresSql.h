// SQL as Strata sends it to PostgreSQL, made so that it can hold nothing from outside: only text written in the code
// (the compiler refuses any other), names and texts quoted by libpq, whole numbers, the places of parameters ($1) and
// type names of a plain shape. Each way to make one is safe by itself; there is none from any other text.
// Every statement goes to the database as one, so a value spliced into SQL does not build (the owner's biggest worry,
// 2026-12-15; ROADMAP 314). Values travel beside the statement, in FParams.
#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>

#include <libpq-fe.h>

#include "Strata/sdk/SdkLetters.h"
#include "Strata/sdk/SdkText.h"

namespace Strata::Core
{

	class FSql;

	// SQL written in the code and nothing else, so it lasts as long as the program: what a function gives back and what is kept.
	class FWrittenSql
	{
	public:
		FWrittenSql() = default;
		consteval FWrittenSql(const char* Written) noexcept
			: Read(Written)
		{
		}

		[[nodiscard]] constexpr std::string_view Text() const noexcept
		{
			return Read;
		}

	private:
		std::string_view Read;
	};

	// SQL to read: text written in the code, or an FSql that lasts as long as this is read. What takes SQL takes one of these by value.
	// A class of its own beside FSql, and one with nothing to give back: cl before 14.51 refuses, or stops with a fault of its own at,
	// a consteval constructor of a class that has.
	class FSqlView
	{
	public:
		FSqlView() = default;
		// `consteval`: a pointer known only while the program runs, to text from a request, a file or the database, is refused
		// by the compiler.
		// review: that no way to make an FSqlView or an FSql (this, Name, Quoted, Parameter, Number, Fraction, joining) lets text from outside become SQL
		consteval FSqlView(const char* Written) noexcept
			: Read(Written)
		{
		}
		constexpr FSqlView(FWrittenSql Written) noexcept
			: Read(Written.Text())
		{
		}
		FSqlView(const FSql& Made) noexcept;

		[[nodiscard]] std::string_view Text() const noexcept
		{
			return Read;
		}
		friend FSql operator+(FSqlView Left, FSqlView Right);

	private:
		std::string_view Read;
	};

	class FSql
	{
	public:
		FSql() = default;
		explicit FSql(FSqlView Start)
			: Built(Start.Text())
		{
		}

		// A whole number, as SQL writes it.
		static FSql Number(int64_t Value)
		{
			return Made(std::to_string(Value));
		}
		// A number with a fraction, in the fewest digits that give it back; there is no SQL for one that is not finite.
		static FSql Fraction(double Value)
		{
			if (!std::isfinite(Value))
			{
				throw FError("a number that is not finite has no place in SQL");
			}
			std::array<char, 32> Digits{};
			const std::to_chars_result Written = std::to_chars(Digits.data(), std::to_address(Digits.end()), Value);
			return Made(std::string(Digits.data(), Written.ptr));
		}
		// A table's or column's name, quoted by libpq: whatever the name, it stays one name.
		static FSql Name(PGconn* Connection, std::string_view Text)
		{
			return FromLibpq(Connection, PQescapeIdentifier(Connection, Text.data(), Text.size()));
		}
		// A text as a value, for the one place a parameter cannot go (the definition of a rule), quoted by libpq.
		static FSql Quoted(PGconn* Connection, std::string_view Text)
		{
			return FromLibpq(Connection, PQescapeLiteral(Connection, Text.data(), Text.size()));
		}
		// The shape PostgreSQL gives the types Strata makes: words, digits and the sizes in brackets, as "numeric(16,2)" or
		// "timestamp without time zone".
		static bool IsPlainTypeName(std::string_view Text) noexcept
		{
			return !Text.empty() && Text.size() < 64 && Ascii::AreLettersDigitsOr(Text, " _(),[]");
		}
		// A column's type as PostgreSQL names it, of that shape; anything else is refused.
		static FSql TypeName(std::string_view Text)
		{
			if (!IsPlainTypeName(Text))
			{
				throw FError("a column has a type Strata does not make: " + std::string(Text));
			}
			return Made(std::string(Text));
		}
		// The place of the parameter so many: $1 is the first.
		static FSql Parameter(size_t Place)
		{
			return Made("$" + std::to_string(Place));
		}

		[[nodiscard]] std::string_view Text() const noexcept
		{
			return Built;
		}
		[[nodiscard]] bool IsEmpty() const noexcept
		{
			return Text().empty();
		}

		FSql& operator+=(FSqlView More)
		{
			Built += More.Text();
			return *this;
		}
		friend FSql operator+(FSql Left, FSqlView Right)
		{
			Left += Right;
			return Left;
		}
		friend FSql operator+(FSqlView Left, const FSql& Right)
		{
			return FSql(Left) += Right;
		}
		friend FSql operator+(FSql Left, const FSql& Right)
		{
			Left += Right;
			return Left;
		}
		friend bool operator==(const FSql& Left, const FSql& Right) noexcept
		{
			return Left.Built == Right.Built;
		}

	private:
		static FSql FromLibpq(const PGconn* Connection, char* Quoted)
		{
			if (Quoted == nullptr)
			{
				std::cerr << "strata database: while quoting: " << PQerrorMessage(Connection);            // untested: only for text that is no UTF-8, or no memory
				throw FFault("the database could not quote a name or a text: the server's log says why"); // untested: as above
			}
			FSql Out = Made(Quoted);
			PQfreemem(Quoted);
			return Out;
		}
		static FSql Made(std::string Safe) noexcept
		{
			FSql Out;
			Out.Built = std::move(Safe);
			return Out;
		}

		std::string Built;
	};

	inline FSqlView::FSqlView(const FSql& Made) noexcept
		: Read(Made.Text())
	{
	}
	inline FSql operator+(FSqlView Left, FSqlView Right)
	{
		return FSql(Left) += Right;
	}

} // namespace Strata::Core
