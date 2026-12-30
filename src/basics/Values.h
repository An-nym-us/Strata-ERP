// A value of any type that the host owns, and names: each text of the code that is used again and again, as a number.
#pragma once

#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Strata::Core
{

	// The ids of a value that is a list of them, or that holds nothing.
	inline std::vector<st_id> IdsIn(const st_value& List)
	{
		const TListView<const st_id> Ids = Detail::IdsIn(List);
		return {Ids.begin(), Ids.end()};
	}

	// ---- owned dynamic value ----------------------------------------------------

	struct FVal
	{
		uint32_t Type = ST_NULL;
		int64_t IntValue = 0;
		double FloatValue = 0;
		std::string StringValue{};

		static FVal From(const st_value& Value);
		static FVal OfInt(int64_t Value) noexcept
		{
			FVal Result;
			Result.Type = ST_INT;
			Result.IntValue = Value;
			return Result;
		}
		static FVal OfStr(std::string&& Text) noexcept
		{
			FVal Result;
			Result.Type = ST_STR;
			Result.StringValue = std::move(Text);
			return Result;
		}
		static FVal OfStr(const std::string& Text)
		{
			return OfStr(std::string(Text));
		}
		[[nodiscard]] st_value View() const;
		[[nodiscard]] bool IsNull() const noexcept
		{
			return Type == ST_NULL;
		}
		// Text or bytes: the value is in StringValue.
		[[nodiscard]] bool IsText() const noexcept
		{
			return Type == ST_STR || Type == ST_BYTES;
		}
		[[nodiscard]] double Num() const noexcept
		{
			return Type == ST_FLOAT ? FloatValue : NumberCutTo<double>(IntValue);
		}
		[[nodiscard]] std::string Text() const;
	};
	int Compare(const FVal& Left, const FVal& Right) noexcept;
	// Checks that `In` is JSON and gives it back in one fixed spelling; false if it is not JSON,
	// or nested deeper than JSON from a request may be (DeepestJson).
	bool NormalizeJson(const std::string& In, std::string& Out);
	// Whether JSON text opens more than `Most` brackets inside each other, found in one pass
	// without reading it. What reads JSON calls itself once per level, so a text of a million
	// brackets would run the program out of stack: this is checked before anything reads it.
	bool NestedDeeperThan(std::string_view Json, int Most);
	inline constexpr int DeepestJson = 64;

	// ---- names and methods (process-wide) ----------------------------------------

	st_name MakePermanentName(std::string_view Text);
	st_name FindPermanentName(std::string_view Text); // 0 if nothing has used this name yet; never adds it

	// A name once interned is kept for as long as the process runs, so only code may make one: the texts
	// in it are counted, those a request can think up are not. A text from outside gets its name from
	// MakeRequestName: the kept one if there is one, else one that is lent, which means nothing once the
	// FRequestNamesScope it was made in is over. Lent names belong to the thread that answers
	// the request; outside of a scope none is lent.
	st_name MakeRequestName(std::string_view Text);
	inline constexpr st_name RequestNameBit = 0x80000000U;
	struct FRequestNames;
	class FRequestNamesScope
	{
	public:
		FRequestNamesScope() noexcept;
		~FRequestNamesScope();
		FRequestNamesScope(const FRequestNamesScope&) = delete;
		FRequestNamesScope& operator=(const FRequestNamesScope&) = delete;
		FRequestNamesScope(FRequestNamesScope&&) = delete;
		FRequestNamesScope& operator=(FRequestNamesScope&&) = delete;

	private:
		std::unique_ptr<FRequestNames> Own{}; // of the outermost, once one is lent: one request may answer inside another
		size_t Before;                        // how many were lent when it began
	};
	// Whether two names are one text: code may have made a name kept after it was lent to a request.
	bool IsSameName(st_name Left, st_name Right);
	std::string NameToText(st_name Name);
	st_str NameToTextView(st_name Name);

	using Ascii::Lower;
	// The number of the method that is called so and has this signature, which always is the same one. 0: the name is declared with
	// another signature. Who asks declares nothing by it: the app that has the method does (DeclareMethod), in whatever order they come.
	uint32_t MethodId(st_name Name, uint64_t MethodSignature);
	// The number a name is declared with; 0 for none.
	uint32_t MethodFind(st_name Name);
	// From now on the name means the method with this number. False: there is no such number, or the name means one with another signature.
	bool DeclareMethod(uint32_t Id);
	enum class EMethodState : std::uint8_t
	{
		Unknown, // no app that is mounted has declared a method of this name
		Declared,
		DeclaredOtherwise // with other arguments, or another result
	};
	// What became of the method a number was given for.
	EMethodState StateOfMethod(uint32_t Id);
	// Notes the methods this thread declares while it lives, so that a library that is refused takes back its own new ones
	// and none another thread declared meanwhile, and those it asks for before they are declared, which its app calls.
	// One at a time on a thread.
	class FMethodsDeclaredHere
	{
	public:
		FMethodsDeclaredHere() noexcept(false); // throws where there is no memory for the notes
		~FMethodsDeclaredHere();
		FMethodsDeclaredHere(const FMethodsDeclaredHere&) = delete;
		FMethodsDeclaredHere& operator=(const FMethodsDeclaredHere&) = delete;
		FMethodsDeclaredHere(FMethodsDeclaredHere&&) = delete;
		FMethodsDeclaredHere& operator=(FMethodsDeclaredHere&&) = delete;
		void TakeBack() noexcept;
		[[nodiscard]] const std::set<uint32_t>& Asked() const noexcept
		{
			return Noted->Asked;
		}

		struct FNoted
		{
			std::vector<uint32_t> Made{};
			std::set<uint32_t> Asked{};
		};

	private:
		std::unique_ptr<FNoted> Noted = std::make_unique<FNoted>(); // a place of its own: the thread writes there, also of one that is const
	};
	uint32_t MethodCount();
	uint64_t MethodSig(uint32_t Id);
	st_name MethodName(uint32_t Id);
} // namespace Strata::Core
