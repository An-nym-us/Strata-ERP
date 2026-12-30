// The number of a transfer: no two of a company have the same one. An operation type whose numbering starts like another's
// goes on after the numbers that are given out already, and a number typed in is refused when another transfer has it.
// Transfers of before this version may have the same one twice: they keep it, and a new one never gets it.
#include "StockTransferNumber.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <base/models/ir_sequence.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// How many numbers in a row are passed over one by one before the counter is put after the highest one: two numberings
	// in use side by side need no more, and a counter that is written has to be waited for.
	constexpr int MostPassedSingly = 5;
	// How many before the numbering is called wrong: one that counts down has no highest one to go on after.
	constexpr int MostPassedOver = 100;
	// The longest number a counter is put after. A name is text that people type: one of more digits is none of a numbering,
	// and after the longest of these there are more left than will ever be given.
	constexpr size_t MostDigits = 12;
	constexpr uint32_t NamesAtOnce = 20;
	// How many numbers one search asks about.
	constexpr size_t MostAskedAtOnce = 100;

	bool IsNumber(std::string_view Name) noexcept
	{
		return !Name.empty() && Name != "/"; // "/" is a transfer without one, of a type without a numbering
	}

	// access: of every transfer of the company, whoever may see it: a number is given once in it.
	bool IsGivenOut(const FEnv& System, std::string_view Number, st_id Company, st_id ExceptTo)
	{
		return !Base::Search(System["stock.picking"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Number}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company)}, {.Field = "id", .OperatorCode = ST_NE, .Value = ExceptTo}}.Limit(1)).IsEmpty();
	}

	// Those of the numbers that a transfer of the company has.
	// access: of every transfer of the company, whoever may see it: a number is given once in it.
	std::set<std::string> GivenOutOf(const FEnv& System, const std::vector<FVals>& Numbered, st_id Company)
	{
		std::set<std::string> Taken;
		for (size_t From = 0; From < Numbered.size(); From += MostAskedAtOnce)
		{
			FDomain Any = FDomain::Any({});
			for (size_t Index = From; Index < std::min(Numbered.size(), From + MostAskedAtOnce); ++Index)
			{
				Any = Any || FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Numbered.at(Index).Get("name")}};
			}
			for (const FRecordset&& Transfer : Base::Search(System["stock.picking"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company)}} && Any))
			{
				Taken.emplace(Transfer.Get("name").AsStr());
			}
		}
		return Taken;
	}

	// What stands before and after the digits of a numbering's numbers, and how many digits they have at the least.
	struct FNumberForm
	{
		std::string Before;
		std::string After;
		size_t Digits = 1;

		explicit FNumberForm(const FRecordset& Numbering)
			: Before(Detail::SequenceText(Numbering.Get("prefix").AsStr())), After(Detail::SequenceText(Numbering.Get("suffix").AsStr())), Digits(NumberAs<size_t>(std::max<int64_t>(Numbering.Get("padding").AsInt(), 1)))
		{
		}
		// The number in a name of so many digits; nothing for a name that only looks like one, which somebody typed.
		[[nodiscard]] int64_t NumberIn(std::string_view Name, size_t Length) const
		{
			const std::string_view Middle = Name.size() == Before.size() + Length + After.size() && Name.ends_with(After) ? Name.substr(Before.size(), Length) : std::string_view();
			int64_t Number = 0;
			return ReadNumber(Middle, Number).bWholeText ? Number : 0;
		}
	};

	size_t CharactersIn(std::string_view Text)
	{
		return NumberAs<size_t>(std::ranges::count_if(Text, [](char One)
		{ return (NumberCutTo<unsigned char>(One) & 0xC0U) != 0x80U; }));
	}

	// The highest number of so many digits that a transfer of the company has in this form, or 0. Names of one length are in
	// the order of their numbers, so it is the last one between the lowest and the highest that is a number.
	// access: of every transfer of the company, whoever may see it: a number is given once in it.
	int64_t HighestOfLength(const FEnv& System, const FNumberForm& Form, size_t Length, st_id Company)
	{
		const size_t Zeros = Length - std::min(Length, MostDigits);
		const std::string Lowest = Form.Before + (Length > Form.Digits ? "1" : "0");
		std::string AnyOfLength;
		for (const size_t Characters : {CharactersIn(Form.Before), Length, CharactersIn(Form.After)})
		{
			AnyOfLength.append(Characters, '_');
		}
		std::string Last = Form.Before;
		for (size_t Digit = 0; Digit < Length; ++Digit)
		{
			Last += Digit < Zeros ? '0' : '9';
		}
		Last += Form.After;
		for (st_op Until = ST_LE;; Until = ST_LT)
		{
			const FDomain Fitting{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company)}, {.Field = "name", .OperatorCode = ST_GE, .Value = Lowest}, {.Field = "name", .OperatorCode = Until, .Value = Last}, {.Field = "name", .OperatorCode = ST_EQ_LIKE, .Value = AnyOfLength}};
			const FRecordset Found = Base::Search(System["stock.picking"], FDomain(Fitting).OrderBy("name desc").Limit(NamesAtOnce));
			for (const FRecordset&& Transfer : Found)
			{
				Last = std::string(Transfer.Get("name").AsStr());
				if (const int64_t Number = Form.NumberIn(Last, Length); Number > 0)
				{
					return Number;
				}
			}
			if (Found.Num() < NamesAtOnce)
			{
				return 0;
			}
		}
	}

	thread_local const StockEngine::FNumbersTogether* GNumbersTogether = nullptr;
} // namespace

// speed: a search for every length a number can have, each by the index of the names
void StockEngine::GoOnAfterGivenOut(const FRecordset& Numbering, st_id Company)
{
	const FRecordset Counter = Numbering.Sudo();
	if (Counter.Get("number_increment").AsInt() < 0)
	{
		return; // counts down: what is given out stands above it
	}
	const FNumberForm Form(Counter);
	int64_t Highest = 0;
	for (size_t Length = std::max(Form.Digits, MostDigits); Highest == 0 && Length >= Form.Digits; --Length)
	{
		Highest = HighestOfLength(Counter.Env(), Form, Length, Company);
	}
	if (Highest >= FIrSequence::NextNumber(Cast<FIrSequence>(Counter)))
	{
		Base::Write(Counter, Counter.Env().Vals({{"number_next", Highest + 1}}));
	}
}

// speed: one search for each number that is given out already; only a numbering that starts like another's has any.
std::string StockEngine::NextFreeNumber(const FRecordset& Numbering, st_id Company)
{
	for (int Passed = 0; Passed < MostPassedOver; ++Passed)
	{
		if (Passed == MostPassedSingly)
		{
			GoOnAfterGivenOut(Numbering, Company);
		}
		std::string Number = Cast<FIrSequence>(Numbering).NextById();
		if (!IsNumber(Number) || !IsGivenOut(Numbering.Env().Sudo(), Number, Company, 0))
		{
			return Number;
		}
	}
	throw FError(FLocText::Format(LOCTEXT("NumbersGivenOut", "The next numbers of \"{0}\" are all given out already: an administrator gives this operation type a prefix of its own, or its numbering a higher next number."), std::string(Numbering.Sudo().Get("name").AsStr())));
}

StockEngine::FNumbersTogether::FNumbersTogether(const FEnv& System, const std::vector<FVals>& Rows)
	: Before(GNumbersTogether)
{
	std::map<st_id, std::vector<FVals>> Wanting; // by company
	for (const FVals& Row : Rows)
	{
		const FRecordset Numbering = System["stock.picking.type"].Browse({Row.Get("picking_type_id").AsInt()}).Related("sequence_id");
		if (!Numbering.IsEmpty())
		{
			FVals Numbered = Row; // the same values: the transfer is made with them
			Numbered.Set("name", FValue(std::string_view(Cast<FIrSequence>(Numbering).NextById())));
			Wanting[Row.Get("company_id").AsInt()].push_back(Numbered);
		}
	}
	for (auto& [Company, Numbered] : Wanting)
	{
		const std::set<std::string> Taken = GivenOutOf(System, Numbered, Company);
		for (FVals& Row : Numbered)
		{
			std::string Number(Row.Get("name").AsStr());
			while (Taken.contains(Number) || Given.contains({Company, Number})) // given out already, by a numbering that starts alike or by somebody who typed it
			{
				Number = NextFreeNumber(System["stock.picking.type"].Browse({Row.Get("picking_type_id").AsInt()}).Related("sequence_id"), Company);
				Row.Set("name", FValue(std::string_view(Number)));
			}
			Given.emplace(Company, std::move(Number));
		}
	}
	GNumbersTogether = this;
}
StockEngine::FNumbersTogether::~FNumbersTogether()
{
	GNumbersTogether = Before;
}
bool StockEngine::FNumbersTogether::HasGiven(const FVals& Vals)
{
	return GNumbersTogether != nullptr && Vals.Has("name") && Vals.Has("company_id") && GNumbersTogether->Given.contains({Vals.Get("company_id").AsInt(), std::string(Vals.Get("name").AsStr())});
}

FRecordset StockEngine::WhoseNumberChanges(const FRecordset& Transfers, const FVals& Vals)
{
	return Transfers.Sudo().Filtered([&](const FRecordset& Transfer)
	{ return (Vals.Has("name") && Vals.Get("name").AsStr() != Transfer.Get("name").AsStr()) || (Vals.Has("company_id") && Vals.Get("company_id").AsInt() != Transfer.Related("company_id").Id()); });
}

void StockEngine::KeepNumber(FVals& Vals)
{
	Vals.Set("unique_number", IsNumber(Vals.Get("name").AsStr()) ? Vals.Get("name") : FValue());
}

void StockEngine::RequireNumbersFree(const FRecordset& Transfers)
{
	for (const FRecordset&& Transfer : Transfers.Sudo())
	{
		const std::string Number(Transfer.Get("name").AsStr());
		if (IsNumber(Number) && IsGivenOut(Transfer.Env(), Number, Transfer.Related("company_id").Id(), Transfer.Id()))
		{
			throw FError(FLocText::Format(LOCTEXT("NumberTaken", "{0}: another transfer of this company has this number already."), Number));
		}
	}
}

#undef LOCTEXT_NAMESPACE
