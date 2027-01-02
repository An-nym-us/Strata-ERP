// What a statement sent through libpq carries and gives back, its parameters and its result, and which statements a
// connection has prepared.
#pragma once

#include "basics/MemoryOperators.h"
#include "storage/PostgresSql.h"
#include "storage/PostgresWire.h"
#include "storage/Store.h"

#include <libpq-fe.h>

#include <memory>
#include <ranges>
#include <string>
#include <unordered_map>
#include <vector>

namespace Strata::Core
{

	// Gives a query's result back to libpq when it is no longer held.
	struct FClearResult
	{
		size_t Bytes = 0; // on the account of the work of this thread (FHeldMemory), as libpq has its memory from no `new`
		void operator()(PGresult* Result) const noexcept
		{
			PQclear(Result);
			Counted::Give(Bytes);
		}
	};
	using FQueryResult = std::unique_ptr<PGresult, FClearResult>;

	// The rows of an answer, by their numbers.
	inline auto RowNumbers(const PGresult* Result) noexcept
	{
		return std::views::iota(0, PQntuples(Result));
	}

	// A result that may be large, counted for as long as it is held.
	inline FQueryResult CountedResult(PGresult* Result) noexcept
	{
		const size_t Bytes = (Result != nullptr) ? PQresultMemorySize(Result) : 0;
		Counted::Note(Bytes);
		return FQueryResult(Result, FClearResult{Bytes});
	}

	// How an answer comes that may be long (FPostgresConnection::RunInPieces). A piece is in memory whole before anybody can say
	// that it is too much: rows with texts come a few at a time, those of ids alone many.
	struct FPieces
	{
		int Rows = 20;
		bool bBinary = false;
	};
	inline constexpr FPieces OfTexts{.Rows = 20, .bBinary = true};
	inline constexpr FPieces OfIds{.Rows = 1000, .bBinary = true};
	// Rows with texts of any length whose size is asked about before they are copied (FStorePage::Held): no more than one is there before.
	// speed: a small answer of libpq's for each row
	inline constexpr FPieces OneByOne{.Rows = 1, .bBinary = true};

	// The statements a connection has prepared, by their text. What people search for shapes the text, so there is no end
	// to them: once there are many they are all forgotten, and those in use are soon prepared again.
	class FPreparedStatements
	{
	public:
		static constexpr size_t Most = 500, MostText = size_t{1} << 20U;

		// The name the server knows the statement by; null when it is not prepared.
		[[nodiscard]] const std::string* Find(const std::string& Sql) const
		{
			const auto Found = Names.find(Sql);
			return Found == Names.end() ? nullptr : &Found->second;
		}
		[[nodiscard]] bool IsFull() const noexcept
		{
			return Names.size() >= Most || Text >= MostText;
		}
		[[nodiscard]] std::string NextName() const
		{
			return "strata_" + std::to_string(Names.size());
		}
		// Notes the statement as prepared under NextName().
		const std::string& Add(const std::string& Sql)
		{
			const std::string& Name = Names.emplace(Sql, NextName()).first->second;
			Text += Sql.size();
			return Name;
		}
		// The server did not take the statement that was noted last: its name is free again.
		void Forget(const std::string& Sql) noexcept
		{
			Text -= Names.erase(Sql) * Sql.size();
		}
		// Every name the server knows, to close them.
		[[nodiscard]] std::vector<std::string> AllNames() const
		{
			std::vector<std::string> Out;
			std::ranges::transform(Names, std::back_inserter(Out), &std::pair<const std::string, std::string>::second);
			return Out;
		}
		void Clear() noexcept
		{
			Names.clear();
			Text = 0;
		}

	private:
		std::unordered_map<std::string, std::string> Names{};
		size_t Text = 0; // the length of them all
	};

	// The values that travel with a statement, never as part of its text.
	struct FParams
	{
		std::vector<std::string> Texts{};    // one for each value, an empty one for null
		std::vector<bool> Nulls{};           // beside them: which are null
		std::vector<int> Length{}, Format{}; // beside them; 1: in binary form, and only then does the length count
		bool bPlanEachTime = false;          // how the statement is best answered depends on these values

		void Push(std::string TextValue, bool bBinary = false)
		{
			Length.push_back(NumberAs<int>(TextValue.size()));
			Format.push_back(static_cast<int>(bBinary));
			Nulls.push_back(false);
			Texts.push_back(std::move(TextValue));
		}
		void Add(const FVal& Value)
		{
			if (Value.IsNull())
			{
				Texts.emplace_back();
				Nulls.push_back(true);
				Length.push_back(0);
				Format.push_back(0);
			}
			else
			{
				Push(Wire::AsText(Value));
			}
		}
		// A text to be found anywhere in another one, as a pattern: what means "anything" there is taken literally.
		void AddAnyPart(const FVal& Value)
		{
			std::string Pattern = "%";
			for (const char Character : Wire::AsText(Value))
			{
				if (Character == '%' || Character == '_' || Character == '\\')
				{
					Pattern += '\\';
				}
				Pattern += Character;
			}
			Push(Pattern + "%");
			// untested: the same answer, only slower
			bPlanEachTime = true; // a word that few records have is looked for in another way than one that many have
		}
		// Values as a text[] literal: `ValueAt` gives each.
		template <class FValueAt>
		// review: whether the quoting holds for every text: an empty one, one that reads NULL, quotes, backslashes, control characters
		void AddList(size_t Number, const FValueAt& ValueAt)
		{
			std::string Text = "{";
			for (size_t Index = 0; Index < Number; ++Index)
			{
				if (Index)
				{
					Text += ',';
				}
				const FVal& Value = ValueAt(Index);
				if (Value.IsNull())
				{
					Text += "NULL";
					continue;
				}
				Text += '"';
				for (const char Character : Wire::AsText(Value))
				{
					if (Character == '"' || Character == '\\')
					{
						Text += '\\';
					}
					Text += Character;
				}
				Text += '"';
			}
			Text += "}";
			Push(std::move(Text));
		}
		// One column of a table of values.
		void AddColumn(const std::vector<std::vector<FVal>>& Rows, size_t From, size_t Number, size_t Column)
		{
			AddList(Number, [&](size_t Index) -> const FVal&
			{ return Rows.at(From + Index).at(Column); });
		}
		void AddIds(const std::vector<st_id>& Ids)
		{ // a bigint[]
			Push(Wire::Ids(Ids), true);
		}
		// Where each value stands, as libpq is told; null for one that is null. They hold until another value is added.
		[[nodiscard]] std::vector<const char*> Pointers() const
		{
			std::vector<const char*> Out;
			Out.reserve(Texts.size());
			for (size_t Index = 0; Index < Texts.size(); ++Index)
			{
				Out.push_back(Nulls.at(Index) ? nullptr : Texts.at(Index).c_str());
			}
			return Out;
		}
		// The place in a statement of the parameter pushed last.
		[[nodiscard]] FSql LastPlace() const
		{
			return FSql::Parameter(Texts.size());
		}
		[[nodiscard]] int Count() const
		{
			return NumberAs<int>(Texts.size());
		}
		// PostgreSQL takes no more with one statement, and says so with a fault of its own (508). A path in a search brings the
		// values of the record rules of every model it goes through, so the conditions alone do not tell.
		void RequireFewEnough() const
		{
			constexpr size_t Most = 65535;
			if (Texts.size() > Most)
			{
				throw FError("this asks the database about " + std::to_string(Texts.size()) + " values at once, and it takes " + std::to_string(Most) + ": use fewer conditions, or shorter paths in them");
			}
		}
	};

} // namespace Strata::Core
