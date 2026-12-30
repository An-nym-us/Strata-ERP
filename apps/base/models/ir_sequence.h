// Numbers given out one after another, for the names of orders and invoices.
#pragma once

#include <Strata/Model.h>
#include <Strata/Sdk.h>

#include <format>
#include <utility>

namespace Strata
{

	namespace Detail
	{
		// One part of a moment as a sequence writes it: "month" gives "07".
		inline std::string SequencePart(std::string_view Name, const FDatetimeValue& Moment)
		{
			const FDateValue Day{Moment.Micros / MicrosPerDay};
			const int64_t Seconds = (Moment.Micros - (Day.Days * MicrosPerDay)) / 1000000;
			const auto Digits = [](int64_t Number, int Width)
			{
				return std::format("{:0{}}", Number, Width);
			};
			if (Name == "year")
			{
				return std::to_string(Day.Year());
			}
			if (Name == "y")
			{
				return Digits(Day.Year() % 100, 2);
			}
			if (Name == "month")
			{
				return Digits(Day.Month(), 2);
			}
			if (Name == "day")
			{
				return Digits(Day.Day(), 2);
			}
			if (Name == "doy")
			{
				return Digits(Day.Days - FDateValue::Of(Day.Year(), 1, 1).Days + 1, 3);
			}
			if (Name == "h24")
			{
				return Digits(Seconds / 3600, 2);
			}
			if (Name == "min")
			{
				return Digits(Seconds / 60 % 60, 2);
			}
			if (Name == "sec")
			{
				return Digits(Seconds % 60, 2);
			}
			throw FError("a sequence has '%(" + std::string(Name) + ")s' in its prefix or suffix; it can be year, y, month, day, doy, h24, min or sec");
		}

		// A sequence's prefix or suffix, with %(year)s and its like filled in.
		inline std::string SequenceText(std::string_view Pattern)
		{
			std::string Out;
			if (!Strata::HasPart(Pattern, "%("))
			{
				Out = Pattern;
				return Out;
			}
			const FDatetimeValue Moment = Now();
			for (size_t At = 0; At < Pattern.size();)
			{
				const size_t Close = Pattern.compare(At, 2, "%(") == 0 ? Pattern.find(")s", At) : std::string_view::npos;
				if (Close == std::string_view::npos)
				{
					Out += Pattern.at(At++);
					continue;
				}
				Out += SequencePart(Pattern.substr(At + 2, Close - At - 2), Moment);
				At = Close + 2;
			}
			return Out;
		}
	} // namespace Detail

	// class IrSequence(models.Model):
	//     _name = 'ir.sequence'
	//
	// Numbers given out one after another, for order and invoice names:
	//   Order.Name = FIrSequence::Next(Env(), "sale.order");        // "S00042"
	struct FIrSequence : TModel<FIrSequence>
	{
		STRATA_MODEL_CLASS(FIrSequence)
		static constexpr auto _name = "ir.sequence";
		static constexpr auto _description = "Sequence";
		static constexpr auto _order = "name";
		// Numbers are given out to work that uses them: asked for from outside, each call would leave a gap in the orders (493).
		static constexpr auto _code_methods = "next_by_id, next_by_code";

		FChar Name = Char("name").Required();
		FChar Code = Char("code").String("Sequence Code").Index();
		FSelection Implementation = Selection("implementation", {{"standard", "Standard"}, {"no_gap", "No gap"}}).Default("standard").Required().Help("Standard: nobody waits for a number, and one taken by work that was then cancelled is skipped. No gap: every number is used, and whoever takes one waits until the one before has saved; for invoices and other documents the law wants numbered without gaps.");
		FBoolean Active = Boolean("active").Default(true);
		FChar Prefix = Char("prefix").Help("Text before the number. May hold %(year)s, %(y)s, %(month)s, %(day)s, %(doy)s, %(h24)s, %(min)s, %(sec)s.");
		FChar Suffix = Char("suffix").Help("Text after the number.");
		FInteger NumberNext = Integer("number_next").String("Next Number").Default(1).Required();
		// As Odoo: a standard sequence counts beside number_next, apart from the transaction; this is the number it gives next.
		FInteger NumberNextActual = Integer("number_next_actual").String("Actual Next Number").Compute("_compute_number_next_actual").Inverse("_inverse_number_next_actual").Depends({"number_next", "number_increment", "implementation"}).Help("The number the sequence gives next.");
		FInteger NumberIncrement = Integer("number_increment").String("Step").Default(1).Required();
		FInteger Padding = Integer("padding").String("Sequence Size").Default(0).Required().Help("The number is filled with zeros on the left up to this many digits.");
		FMany2one CompanyId = Many2one("company_id", "res.company").String("Company");
		// Not Odoo's, which has no most: a padding of millions would ask for that much memory at every number.
		FConstraint PaddingInBounds = Check("padding_in_bounds", FDomain{{.Field = "padding", .OperatorCode = ST_GE, .Value = 0}, {.Field = "padding", .OperatorCode = ST_LE, .Value = 32}}, "A sequence is filled with 0 to 32 digits.");

		// Not Odoo's, where every employee reads every sequence: a person reads those of no company
		// and of the companies they work in; the Settings role, which keeps them, reads them all
		// (the owner, 2026-12-12; problem 167).
		FRecordRule CompanyRule = Rule("ir_sequence_rule_company", FLocText("Base", "RuleSequenceCompany", "Sequences of every company, and of the companies the user works in"),
		                               FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_PARENT_OF, .Value = UserCompanies}})
		                              .OnFor({"base.group_user"});
		FRecordRule SystemRule = Rule("ir_sequence_rule_system", FLocText("Base", "RuleSequenceAll", "Every sequence"), FDomain()).OnFor({"base.group_system"});

		STRATA_METHOD("_compute_number_next_actual", ComputeNumberNextActual)
		void ComputeNumberNextActual_Implementation()
		{
			for (const FIrSequence& One : *this)
			{
				One.NumberNextActual = NextNumber(One);
			}
		}

		STRATA_METHOD("_inverse_number_next_actual", InverseNumberNextActual)
		void InverseNumberNextActual_Implementation()
		{
			for (const FIrSequence& One : *this)
			{
				const int64_t Wanted = One.NumberNextActual;
				One.NumberNext = Wanted;
			}
		}

		// A standard sequence counts again from number_next whenever it, the step or the kind changes; before the step or
		// the kind changes, the number it would give next is written there, so nothing is given twice.
		STRATA_METHOD("write", OnWrite)
		bool OnWrite_Implementation(FSuper Super, FVals Vals)
		{
			if (!Vals.Has("number_next") && !Vals.Has("number_increment") && !Vals.Has("implementation"))
			{
				return Super(Vals);
			}
			if (!Vals.Has("number_next"))
			{
				for (const FIrSequence& One : *this)
				{
					if (CountsBeside(One))
					{ // whoever took a number has saved or given up before the next one is looked at, and nobody takes another meanwhile (536)
						static_cast<const FRecordset&>(One).KeepNumbersBeside("number_next");
					}
					One.NumberNext = NextNumber(One); // counts again from there, by this same write
				}
			}
			const bool bDone = Super(Vals);
			for (const FIrSequence& One : *this)
			{
				static_cast<const FRecordset&>(One).RestartNumbersBeside("number_next");
			}
			return bDone;
		}

		// The next name of this sequence: takes the number and moves the sequence on.
		STRATA_METHOD("next_by_id", NextById)
		std::string NextById_Implementation()
		{
			const FRecordset& Self = *this;
			Self.EnsureOne();
			// As Odoo: whoever may read a sequence may take its next number; the counting itself is the system's.
			Self.CheckAccess(EPerm::Read);
			const int64_t Step = NumberIncrement;
			const FRecordset Counting = Self.Sudo();
			std::string Number = std::to_string(CountsBeside(*this) ? Counting.TakeNumberBeside("number_next", (Step != 0) ? Step : 1) : Counting.Increment("number_next", (Step != 0) ? Step : 1));
			const int64_t Width = Padding;
			if (std::cmp_less(Number.size(), Width))
			{
				Number.insert(0, NumberAs<size_t>(Width) - Number.size(), '0');
			}
			return Detail::SequenceText(std::string(Prefix)) + Number + Detail::SequenceText(std::string(Suffix));
		}

		// Whether the numbers come from the counter beside number_next, which only counts up, by 1,000,000,000 at the most
		// (a step of 0 is 1). A standard sequence with another step, one that counts down, gives and keeps its numbers in
		// number_next itself, as one without gaps does.
		static bool CountsBeside(const FIrSequence& One)
		{
			const int64_t Step = One.NumberIncrement;
			return std::string(One.Implementation) == "standard" && Step >= 0 && Step <= 1000000000;
		}

		// The number a sequence gives next, without taking it.
		static int64_t NextNumber(const FIrSequence& One)
		{
			const int64_t Step = One.NumberIncrement;
			return CountsBeside(One) ? static_cast<const FRecordset&>(One).NextNumberBeside("number_next", (Step != 0) ? Step : 1) : static_cast<int64_t>(One.NumberNext);
		}

		// The next name of the sequence with this code: the one of the company the
		// work is being done for, or else one shared by all. Empty when there is none.
		STRATA_METHOD("next_by_code", NextByCode)
		std::string NextByCode_Implementation(std::string_view SequenceCode)
		{
			const FRecordset Sequences = Env()["ir.sequence"];
			const FRecordset Company = Env().Company();
			FRecordset Found;
			if (!Company.IsEmpty())
			{
				Found = Base::Search(Sequences, FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = SequenceCode}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company.Id())}}.Limit(1));
			}
			if (Found.IsEmpty())
			{
				Found = Base::Search(Sequences, FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = SequenceCode}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}}.Limit(1));
			}
			return Found.IsEmpty() ? std::string() : Cast<FIrSequence>(Found).NextById();
		}

		// self.env['ir.sequence'].next_by_code(code), in one call.
		static std::string Next(const FEnv& Env, std::string_view SequenceCode)
		{
			return Cast<FIrSequence>(Env["ir.sequence"]).NextByCode(SequenceCode);
		}
	};

} // namespace Strata
