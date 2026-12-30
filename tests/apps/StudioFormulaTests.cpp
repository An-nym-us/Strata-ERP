// Formulas of worked-out fields (apps/studio, FormulaCheck.h and FormulaRun.h): what may stand in one, what each part gives, the
// limits, what is refused and in which words, and the results at the edges. No database: see StudioFieldWorld.h.
#include "StudioFieldWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "worlds/FixedText.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace StudioFields;

namespace
{
	// ---- formulas, as the editor writes them ----

	FDocument Holding(const char* Word, const FDocument& Of)
	{
		FDocument Out = FDocument::object();
		Out[Word] = Of;
		return Out;
	}
	FDocument Part(const char* Word, const std::vector<FDocument>& Of)
	{
		return Holding(Word, FDocument(Of));
	}
	FDocument Field(const std::string& Path)
	{
		return Holding("field", FDocument(Path));
	}
	FDocument Number(const std::string& Written)
	{
		return Holding("number", FDocument(Written));
	}
	FDocument Text(const std::string& Written)
	{
		return Holding("text", FDocument(Written));
	}
	FDocument Yes(bool bYes)
	{
		return Holding("yes", FDocument(bYes));
	}
	FDocument Date(const std::string& Written)
	{
		return Holding("date", FDocument(Written));
	}
	FDocument Choice(const std::string& Key)
	{
		return Holding("choice", FDocument(Key));
	}
	FDocument Rounded(const FDocument& Of, const FDocument& Digits)
	{
		FDocument Out = Holding("round", Of);
		Out["digits"] = Digits;
		return Out;
	}
	FDocument If(const std::string& Conditions, const FDocument& Then, const FDocument& Otherwise)
	{
		FDocument Out = Holding("if", Studio::Parsed(Conditions));
		Out["then"] = Then;
		Out["else"] = Otherwise;
		return Out;
	}
	// One written number, so many times.
	std::vector<FDocument> Ones(size_t Count)
	{
		return std::vector<FDocument>(Count, Number("1"));
	}
	// A number within so many steps.
	FDocument Nested(int Deep)
	{
		FDocument Out = Number("1");
		for (int Step = 1; Step < Deep; ++Step)
		{
			Out = Rounded(Out, 2);
		}
		return Out;
	}

	// ---- what comes of them ----

	Studio::FFormula Checked(const FDocument& Definition, const FPretendModels& Models, const std::string& Model = "shop.order")
	{
		const Studio::FDeclarations Declared = Models.Declared();
		return Studio::FFieldCheck(Definition, Declared).Check(Model).Formula.value();
	}
	// What somebody is told who makes this formula for a field of a kind, "taken" where it is taken.
	std::string Told(const FDocument& Definition, const FPretendModels& Models = {}, const std::string& Model = "shop.order")
	{
		try
		{
			Checked(Definition, Models, Model);
			return "taken";
		}
		catch (const Strata::FError& Refusal)
		{
			return Refusal.what();
		}
	}
	std::string Told(const std::string& Kind, const FDocument& Formula)
	{
		return Told(WorkedOutBy(Kind, Formula));
	}
	// Whether a formula is taken for a field of any kind.
	bool IsTaken(const FDocument& Formula)
	{
		return std::ranges::any_of(Studio::FieldKinds, [&](const Studio::FFieldKind& Kind)
		{ return Told(std::string(Kind.Word), Formula) == "taken"; });
	}

	std::string Said(const Studio::FWorkedOut& Result)
	{
		if (const auto* YesNo = std::get_if<bool>(&Result))
		{
			return *YesNo ? "yes" : "no";
		}
		if (const auto* Whole = std::get_if<int64_t>(&Result))
		{
			return "whole " + std::to_string(*Whole);
		}
		if (const auto* Decimal = std::get_if<double>(&Result))
		{
			return Strata::FDecimal::FromValue(*Decimal).value().ToText();
		}
		if (const auto* Words = std::get_if<std::string>(&Result))
		{
			return "'" + *Words + "'";
		}
		const auto* Day = std::get_if<Strata::FDateValue>(&Result);
		return (Day != nullptr) ? Day->ToString() : "nothing";
	}
	std::string Result(const std::string& Kind, const FDocument& Formula, const FNamedValues& Record = {}, int CurrencyDigits = 2)
	{
		return Said(ResultOf(Checked(WorkedOutBy(Kind, Formula), {}), Record, CurrencyDigits));
	}
	std::string Decides(const std::string& Conditions, const FNamedValues& Record = {})
	{
		return Result("yes_no", If(Conditions, Yes(true), Yes(false)), Record);
	}

	constexpr const char* Unreadable = "This formula cannot be read.";
	constexpr const char* NoFit = "What this formula gives does not fit this kind of field.";
	constexpr const char* OtherMoney = "The amounts of this formula can be in different currencies. Use amounts of one currency.";
	constexpr const char* OtherRoles = "This formula reads fields that are kept for different roles, so there is nobody its result could be shown to.";
	constexpr const char* SeenByMore = "This field would show somebody what they may not see: it is worked out from a field kept for other roles.";
	constexpr FFixedText EighteenNines = "999999999999999999";

	void ShapeTests()
	{
		Run("studio formulas: what is no formula is refused", []
		{
			CHECK(Fresh({}));
			FDocument TwoWords = Number("1");
			FDocument NoDigits = Holding("round", Number("1"));
			FDocument NoElse = If(R"([["pieces", "=", 1]])", Number("1"), Number("2"));
			TwoWords["text"] = "a";
			NoElse.erase("else");
			NoElse["otherwise"] = Number("2");
			FDocument NoThen = NoElse;
			NoThen.erase("then");
			NoThen["else"] = Number("2");
			FDocument RoundAndMore = Rounded(Number("1"), 2);
			RoundAndMore["up"] = true;
			for (const FDocument& Wrong : {FDocument(), FDocument(5), FDocument("total"), FDocument::array(), FDocument::object(), Part("sum", Ones(2)), TwoWords, NoDigits, NoElse, NoThen, RoundAndMore, Holding("number", FDocument(5)), Holding("field", FDocument(5)), Holding("text", FDocument(5)), Holding("yes", FDocument("yes")), Holding("date", FDocument(5)), Holding("choice", FDocument(5)), Holding("plus", FDocument(5)), Holding("plus", Number("1")), Part("plus", Ones(0)), Part("plus", Ones(1)), Part("minus", Ones(1)), Part("minus", Ones(3)), Part("times", Ones(1)), Part("divided", Ones(1)), Part("divided", Ones(3)), Part("least", Ones(1)), Part("most", Ones(1)), Part("joined", {Text("a")}), Part("days_after", {Date("2026-12-31")}), Part("days_between", {Date("2026-12-31")}), Part("plus", {Number("1"), FDocument(5)})})
			{
				CHECK_EQ(Wrong.dump() + Told("decimal", Wrong), Wrong.dump() + Unreadable);
			}
		});
		Run("studio formulas: what is written out has to be a number, a line of text, a date or a choice", []
		{
			CHECK(Fresh({}));
			CHECK_EQ(Told("decimal", Number(EighteenNines + "." + EighteenNines)), "taken");
			for (const std::string& Wrong : {std::string(), std::string("1e5"), std::string("1,5"), "1" + EighteenNines})
			{
				CHECK_EQ(Told("decimal", Number(Wrong)), "'" + Wrong + "' is no number a formula can work with. Write digits, and a point before the decimals: up to 18 digits on each side of it.");
			}
			CHECK_EQ(Told("text", Text("")), "taken");
			CHECK_EQ(Told("text", Text(std::string(250, 'a'))), "taken");
			CHECK_EQ(Told("text", Text(std::string(251, 'a'))), "A text in a formula is one line of at most 250 characters.");
			CHECK_EQ(Told("text", Text("a\nb")), "A text in a formula is one line of at most 250 characters.");
			for (const std::string Wrong : {"", "2026-02-30", "0000-12-31", "31.12.2026"})
			{
				CHECK_EQ(Told("date", Date(Wrong)), "'" + Wrong + "' is no date. Write it like 2026-12-31.");
			}
			CHECK_EQ(Told("choice", Choice("sale")), "taken");
			CHECK_EQ(Told("choice", Choice("gone")), "'gone' is none of the choices.");
			for (const FDocument& Digits : {FDocument(-1), FDocument(7)})
			{
				CHECK_EQ(Told("decimal", Rounded(Number("1"), Digits)), "A number is rounded to 0 to 6 decimals.");
			}
			CHECK_EQ(Told("decimal", Rounded(Number("1"), 6)), "taken");
		});
		Run("studio formulas: a formula has at most 100 parts, 10 steps within each other, 20 fields and 20 joined texts", []
		{
			CHECK(Fresh({}));
			const std::string TooLong = "This formula has more than 100 parts. Work a piece of it out in a field of its own.";
			const std::string TooDeep = "This formula has more than 10 steps within each other. Work a piece of it out in a field of its own.";
			CHECK_EQ(Told("decimal", Part("plus", Ones(99))), "taken");
			CHECK_EQ(Told("decimal", Part("plus", Ones(100))), TooLong);
			for (const char* Word : {"plus", "times", "least", "most"})
			{
				CHECK_EQ(Word + Told("decimal", Part(Word, Ones(101))), Word + TooLong);
				CHECK_EQ(Word + Told("decimal", Part(Word, Ones(1000))), Word + TooLong);
			}
			CHECK_EQ(Told("decimal", Part("plus", {Part("plus", Ones(49)), Part("times", Ones(48))})), "taken");
			CHECK_EQ(Told("decimal", Part("plus", {Part("plus", Ones(49)), Part("times", Ones(49))})), TooLong);
			CHECK_EQ(Told("decimal", Nested(10)), "taken");
			CHECK_EQ(Told("decimal", Nested(11)), TooDeep);
			// The conditions of an "if" and the values they list count as parts.
			const auto Among = [](size_t Values)
			{ return If(FDocument::array({FDocument::array({"pieces", "in", std::vector<int>(Values, 1)})}).dump(), Number("1"), Number("2")); };
			CHECK_EQ(Told("decimal", Among(96)), "taken");
			CHECK_EQ(Told("decimal", Among(97)), TooLong);

			FPretendModels Models;
			std::vector<FDocument> Many;
			for (int Nth = 0; Nth < 21; ++Nth)
			{
				const std::string Name = "n" + std::to_string(Nth);
				Models.Fields["shop.order"][Name] = Kept({.Type = ST_F_INT, .Label = Name});
				Many.push_back(Field(Name));
			}
			CHECK_EQ(Told(WorkedOutBy("whole", Part("plus", Many)), Models), "A formula reads at most 20 fields.");
			Many.back() = Field("n0"); // read twice, counted once
			CHECK_EQ(Told(WorkedOutBy("whole", Part("plus", Many)), Models), "taken");
			CHECK_EQ(Told("text", Part("joined", std::vector<FDocument>(20, Text("a")))), "taken");
			CHECK_EQ(Told("text", Part("joined", std::vector<FDocument>(21, Text("a")))), "At most 20 texts are joined at once.");
		});
	}

	void KindTests()
	{
		// Every part that takes two, held against every pair of kinds. N a number, M money, T a text, Y yes or no, D a date, C a choice.
		Run("studio formulas: every operator takes the kinds it is for, and no other", []
		{
			CHECK(Fresh({}));
			const std::vector<std::pair<char, const char*>> Kinds = {{'N', "pieces"}, {'M', "total"}, {'T', "number"}, {'Y', "urgent"}, {'D', "ordered"}, {'C', "state"}};
			const std::vector<std::pair<const char*, std::string>> Taking = {{"plus", "NN MM "}, {"minus", "NN MM "}, {"least", "NN MM "}, {"most", "NN MM "}, {"times", "NN NM MN "}, {"divided", "NN MN MM "}, {"joined", "TT "}, {"days_after", "DN "}, {"days_between", "DD "}, {"if", "NN MM TT YY DD CC "}};
			for (const auto& [Word, Pairs] : Taking)
			{
				std::string Taken;
				for (const auto& [Left, LeftField] : Kinds)
				{
					for (const auto& [Right, RightField] : Kinds)
					{
						const bool bIf = std::string_view(Word) == "if";
						if (IsTaken(bIf ? If(R"([["pieces", "=", 1]])", Field(LeftField), Field(RightField)) : Part(Word, {Field(LeftField), Field(RightField)})))
						{
							Taken += std::string{Left, Right, ' '};
						}
					}
				}
				CHECK_EQ(Word + (": " + Taken), Word + (": " + Pairs));
			}
			for (const auto& [Kind, Name] : Kinds)
			{
				CHECK_EQ(IsTaken(Rounded(Field(Name), 2)), Kind == 'N' || Kind == 'M');
			}
		});
		Run("studio formulas: what is refused says why", []
		{
			CHECK(Fresh({}));
			const std::vector<std::pair<FDocument, std::string>> Cases = {
				{Part("plus", {Field("total"), Field("number")}), "Only numbers and amounts of money can be calculated with."},
				{Part("times", {Field("pieces"), Field("ordered")}), "Only numbers and amounts of money can be calculated with."},
				{Part("divided", {Field("pieces"), Field("urgent")}), "Only numbers and amounts of money can be calculated with."},
				{Rounded(Field("state"), 2), "Only numbers and amounts of money can be calculated with."},
				{Part("plus", {Field("total"), Field("pieces")}), "An amount of money and a number that is none cannot be put together."},
				{Part("times", {Field("total"), Field("pieces"), Field("paid")}), "An amount of money can be multiplied by a number, not by another amount."},
				{Part("divided", {Number("1"), Field("total")}), "A number cannot be divided by an amount of money."},
				{Part("joined", {Field("number"), Field("pieces")}), "Only texts can be joined."},
				{Part("days_after", {Field("ordered"), Field("weight")}), "Days are added to a date, and only whole days. Round the number first."},
				{Part("days_between", {Field("ordered"), Field("pieces")}), "Days are counted from one date to another."},
				{If(R"([["pieces", "=", 1]])", Field("number"), Field("ordered")), "Both answers of an \"if\" have to be of one kind: two numbers, two texts, two dates."},
			};
			for (const auto& [Formula, Why] : Cases)
			{
				CHECK_EQ(Told("money", Formula), Why);
			}
		});
		Run("studio formulas: a written number beside money is money, one read from a field is not", []
		{
			CHECK(Fresh({}));
			const FDocument Five = Part("times", {Number("2"), Number("2.5")});
			for (const FDocument& Money : {Part("plus", {Field("total"), Five}), Part("most", {Number("0"), Field("total")}), Part("plus", {Field("total"), Part("divided", {Number("1"), Number("2")})}), Part("plus", {Field("total"), Rounded(Number("1"), 2)}), Part("plus", {Field("total"), If(R"([["urgent", "=", true]])", Number("5"), Number("0"))})})
			{
				CHECK_EQ(Told("money", Money), "taken");
				CHECK_EQ(Told("decimal", Money), NoFit);
			}
			for (const FDocument& Mixed : {Part("times", {Number("2"), Field("pieces")}), Part("divided", {Field("weight"), Number("2")}), Part("divided", {Number("2"), Field("weight")}), Part("divided", {Field("total"), Field("paid")}), Part("days_between", {Field("ordered"), Field("sent")})})
			{
				CHECK_EQ(Told("decimal", Mixed), "taken");
				CHECK_EQ(Told("money", Part("plus", {Field("total"), Mixed})), "An amount of money and a number that is none cannot be put together.");
			}
		});
		Run("studio formulas: only a number that never has decimals counts days", []
		{
			CHECK(Fresh({}));
			const auto After = [](const FDocument& Days)
			{ return Told("date", Part("days_after", {Field("ordered"), Days})); };
			for (const FDocument& Whole : {Field("pieces"), Number("14"), Number("14.0"), Part("times", {Field("pieces"), Number("7")}), Part("minus", {Field("pieces"), Number("1")}), Rounded(Field("weight"), 0), Rounded(Field("pieces"), 2), Part("days_between", {Field("ordered"), Field("sent")})})
			{
				CHECK_EQ(After(Whole), "taken");
			}
			for (const FDocument& Broken : {Number("1.5"), Rounded(Field("weight"), 1), Part("times", {Field("pieces"), Number("0.5")}), Part("divided", {Field("pieces"), Number("2")}), Field("total"), Rounded(Field("total"), 0)})
			{
				CHECK_EQ(After(Broken), "Days are added to a date, and only whole days. Round the number first.");
			}
		});
		Run("studio formulas: a formula gives what its field holds", []
		{
			CHECK(Fresh({}));
			const std::vector<std::pair<const char*, std::string>> Fitting = {{"pieces", "whole decimal money "}, {"total", "money "}, {"number", "text "}, {"note", "text "}, {"urgent", "yes_no "}, {"ordered", "date "}, {"sent", "date "}, {"state", "choice "}};
			for (const auto& [Name, Kinds] : Fitting)
			{
				std::string Taken;
				for (const Studio::FFieldKind& Kind : Studio::FieldKinds)
				{
					const std::string Word(Kind.Word);
					const std::string Answer = Told(Word, Field(Name));
					Taken += Answer == "taken" ? Word + " " : "";
					const std::string Refusal = Kind.bWorkedOut ? NoFit : "A field of this kind cannot be worked out.";
					CHECK(Answer == "taken" || Answer == Refusal);
				}
				CHECK_EQ(Name + (": " + Taken), Name + (": " + Kinds));
			}
			FDocument Fewer = WorkedOutBy("choice", Field("state"));
			FDocument Branches = WorkedOutBy("choice", If(R"([["urgent", "=", true]])", Choice("big"), Field("state")));
			CHECK_EQ(Told(Branches), "taken");
			Fewer["choices"].erase(1);
			Branches["choices"].erase(1);
			CHECK_EQ(Told(Fewer), "'sale' is none of the choices.");
			CHECK_EQ(Told(Branches), "'sale' is none of the choices.");
		});
	}

	void ReadingTests()
	{
		Run("studio formulas: a field is read from the record and from one it links to, and no further", []
		{
			CHECK(Fresh({}));
			const std::vector<std::pair<std::string, std::string>> Cases = {
				{"customer_id.discount", "taken"},
				{"customer_id.parent_id.discount", "A formula reads the record itself and the records it links to, and no further."},
				{"customer_id", "'Customer' is a whole record. Choose one of its fields."},
				{"customer_id.parent_id", "'Parent' is a whole record. Choose one of its fields."},
				{"customer_id.credit", "'Credit' is money of another record, which can be in another currency."},
				{"pieces.discount", "'Pieces' does not link to one record."},
				{"lines.amount", "'Lines' does not link to one record."},
				{"lines", "'Lines' is nothing a formula can work with: it reads texts, numbers, amounts, dates, choices, and yes or no."},
				{"tags", "'Tags' is nothing a formula can work with: it reads texts, numbers, amounts, dates, choices, and yes or no."},
				{"picture", "'Picture' is nothing a formula can work with: it reads texts, numbers, amounts, dates, choices, and yes or no."},
				{"letter", "'Letter' is nothing a formula can work with: it reads texts, numbers, amounts, dates, choices, and yes or no."},
				{"age", "'Age' is worked out each time somebody looks at it. A formula reads only what is kept."},
				{"", "There is no field '' here."},
				{"nothing", "There is no field 'nothing' here."},
				{"password", "There is no field 'password' here."}, // the same words: that there is one is not said
				{"customer_id.nothing", "There is no field 'nothing' here."},
				{"customer_id.", "There is no field '' here."},
				{".discount", "There is no field '' here."},
				{std::string(1000, 'f'), "There is no field '" + std::string(80, 'f') + "' here."},
			};
			for (const auto& [Path, Why] : Cases)
			{
				CHECK_EQ(Told("decimal", Field(Path)), Why);
			}
		});
		Run("studio formulas: amounts of two currencies never meet in one formula", []
		{
			CHECK(Fresh({}));
			CHECK_EQ(Told("money", Part("minus", {Field("total"), Field("paid")})), "taken");
			CHECK_EQ(Told("money", Part("minus", {Field("total"), Field("cost")})), OtherMoney);
			CHECK_EQ(Told("decimal", Part("divided", {Field("total"), Field("cost")})), OtherMoney);
			CHECK_EQ(Told("decimal", If(R"(["&", ["total", ">", 5], ["cost", ">", 5]])", Number("1"), Number("2"))), OtherMoney);
			FDocument Home = WorkedOutBy("money", Field("total"));
			Home["currency_field"] = "home_currency_id";
			CHECK_EQ(Told(Home), OtherMoney);
			Home["formula"] = Field("cost");
			CHECK_EQ(Told(Home), "taken");
			Home["formula"] = Field("pieces");
			CHECK_EQ(Told(Home), "taken");
		});
		Run("studio formulas: a field of which the engine did not say everything is not read", []
		{
			CHECK(Fresh({}));
			FPretendModels Models;
			FDeclaredField& Other = Models.Fields["shop.order"]["other"];
			const auto Reading = [&](FDeclaredField Said)
			{
				Other = std::move(Said);
				return Told(WorkedOutBy("money", Field("other")), Models);
			};
			const FDeclaredField Whole = Kept({.Type = ST_F_MONETARY, .Label = "Other", .CurrencyField = "currency_id"});
			CHECK_EQ(Reading(Whole), "taken");
			CHECK_EQ(Reading({}), "There is no field 'other' here.");
			FDeclaredField Less = Whole;
			Less.Roles.reset();
			CHECK_EQ(Reading(Less), "There is no field 'other' here.");
			Less = Whole;
			Less.bSecret = FDeclaredField().bSecret;
			CHECK_EQ(Reading(Less), "There is no field 'other' here.");
			Less = Whole;
			Less.bStored = FDeclaredField().bStored;
			CHECK_EQ(Reading(Less), "'Other' is worked out each time somebody looks at it. A formula reads only what is kept.");
			Less = Whole;
			Less.CurrencyField.clear();
			CHECK_EQ(Reading(Less), "It is not known in which currency 'Other' is.");
			Less = Whole;
			Less.Type = FDeclaredField().Type;
			CHECK_EQ(Reading(Less), "'Other' is nothing a formula can work with: it reads texts, numbers, amounts, dates, choices, and yes or no.");
		});
		Run("studio formulas: the engine is told of every field once, and of the currency of an amount", []
		{
			CHECK(Fresh({}));
			const FDocument Formula = If(R"([["customer_id", "!=", false]])", Part("times", {Field("total"), Field("customer_id.discount")}), Field("total"));
			CHECK_EQ(Checked(WorkedOutBy("money", Formula), {}).DependsOn(), (FStrings{"customer_id", "total", "customer_id.discount", "currency_id"}));
			CHECK_EQ(Checked(WorkedOutBy("whole", Field("pieces")), {}).DependsOn(), (FStrings{"pieces"}));
			CHECK_EQ(Checked(WorkedOutBy("money", If(R"([["currency_id", "=", false]])", Number("0"), Field("total"))), {}).DependsOn(), (FStrings{"currency_id", "total"}));
		});
		Run("studio formulas: a result is kept for the roles of everything it is worked out from", []
		{
			CHECK(Fresh({}));
			const auto RolesOf = [](const FDocument& Formula)
			{ return Checked(WorkedOutBy("decimal", Formula), {}).Roles; };
			const FStrings Both = {"shop.boss", "shop.chief"};
			const FStrings Chief = {"shop.chief"};
			CHECK_EQ(RolesOf(Field("weight")), FStrings());
			CHECK_EQ(RolesOf(Part("plus", {Field("weight"), Field("margin"), Field("pieces")})), Both);
			CHECK_EQ(RolesOf(Part("plus", {Field("margin"), Field("bonus")})), Both); // the same roles, listed otherwise
			CHECK_EQ(RolesOf(If(R"([["margin", ">", 0]])", Number("1"), Number("2"))), Both);
			CHECK_EQ(RolesOf(Field("agent_id.discount")), Chief); // of the link
			CHECK_EQ(Told("decimal", Part("plus", {Field("agent_id.discount"), Field("margin")})), OtherRoles);

			// The roles the field is declared with: its own where it has some, else those of what it reads, else none.
			const auto SeenBy = [](const char* Name, const FStrings& Own)
			{
				FDocument Definition = WorkedOutBy("decimal", Field(Name));
				Definition["roles"] = Own;
				const FPretendModels Models;
				const Studio::FDeclarations Declared = Models.Declared();
				return Studio::FFieldCheck(Definition, Declared).Check("shop.order").SeenBy();
			};
			CHECK_EQ(SeenBy("margin", {}), Both);
			CHECK_EQ(SeenBy("margin", Chief), Chief);
			CHECK_EQ(SeenBy("weight", Chief), Chief);
			CHECK_EQ(SeenBy("weight", {}), FStrings());
			CHECK_EQ(Studio::FFieldDefinition{.Roles = Chief}.SeenBy(), Chief); // nothing is worked out
			CHECK_EQ(Studio::FFieldDefinition().SeenBy(), FStrings());

			FDocument Shown = WorkedOutBy("decimal", Field("margin"));
			for (const auto& [Roles, Why] : std::vector<std::pair<FStrings, std::string>>{{{}, "taken"}, {Chief, "taken"}, {Both, "taken"}, {{"shop.seller"}, SeenByMore}, {{"shop.chief", "shop.seller"}, SeenByMore}})
			{
				Shown["roles"] = Roles;
				CHECK_EQ(Told(Shown), Why);
			}
			Shown["formula"] = Field("weight");
			CHECK_EQ(Told(Shown), "taken"); // everybody sees the weight: one's own roles only make it less
		});
		Run("studio formulas: no field is worked out from itself, however many others are between", []
		{
			CHECK(Fresh({}));
			constexpr const char* Itself = "'Made' would be worked out from itself.";
			FPretendModels Models;
			std::map<std::string, FDeclaredField>& Order = Models.Fields["shop.order"];
			const auto Reading = [](std::vector<std::string> Reads)
			{ return Kept({.Type = ST_F_FLOAT, .Label = "Other", .Reads = std::move(Reads)}); };
			Order["x_made"] = Reading({"weight"});
			CHECK_EQ(Told(WorkedOutBy("decimal", Field("x_made")), Models), Itself);
			Order["x_one"] = Reading({"weight", "x_two"});
			Order["x_two"] = Reading({"pieces"});
			CHECK_EQ(Told(WorkedOutBy("decimal", Field("x_one")), Models), "taken");
			Order["x_two"] = Reading({"pieces", "x_made"});
			CHECK_EQ(Told(WorkedOutBy("decimal", Field("x_one")), Models), Itself);
			CHECK_EQ(Told(WorkedOutBy("decimal", If(R"([["x_one", ">", 0]])", Number("1"), Number("2"))), Models), Itself);
			Order["x_two"] = Reading({"x_one", "gone"}); // a circle this field is no part of is not followed for ever
			CHECK_EQ(Told(WorkedOutBy("decimal", Field("x_one")), Models), "taken");
			// Over a link: the customer's field reads the order's, and a customer's field reads that of the customer above.
			Order["x_two"] = Reading({"customer_id.x_made"}); // another model's field of the same name
			Models.Fields["shop.customer"]["x_made"] = Reading({"discount"});
			CHECK_EQ(Told(WorkedOutBy("decimal", Field("x_two")), Models), "taken");
			Models.Fields["shop.customer"]["order_id"] = Kept({.Type = ST_F_MANY2ONE, .Label = "Order", .LinkedModel = "shop.order"});
			Models.Fields["shop.customer"]["x_made"] = Reading({"order_id.x_made"});
			CHECK_EQ(Told(WorkedOutBy("decimal", Field("x_two")), Models), Itself);
			CHECK_EQ(Told(WorkedOutBy("decimal", Field("parent_id.x_made")), Models, "shop.customer"), Itself);
		});
	}

	void ConditionTests()
	{
		Run("studio formulas: conditions that are not whole, or compare what cannot be, are refused", []
		{
			CHECK(Fresh({}));
			const std::string NoSuchTest = "An \"if\" compares the whole value of a field. It cannot look for a part of a text or into other records.";
			const auto Way = [](const std::string& Label)
			{ return "'" + Label + "' cannot be compared in this way."; };
			const auto Other = [](const std::string& Label)
			{ return "'" + Label + "' is compared with a value of another kind."; };
			const std::vector<std::pair<std::string, std::string>> Cases = {
				{R"("a")", Unreadable},
				{R"([])", Unreadable},
				{R"(["&"])", Unreadable},
				{R"(["!"])", Unreadable},
				{R"(["&", ["pieces", "=", 1]])", Unreadable},
				{R"(["|", ["pieces", "=", 1]])", Unreadable},
				{R"([["pieces", "=", 1], "!"])", Unreadable},
				{R"(["-", ["pieces", "=", 1], ["pieces", "=", 1]])", Unreadable},
				{R"([5])", Unreadable},
				{R"([["pieces", "="]])", Unreadable},
				{R"([["pieces", "=", 1, 1]])", Unreadable},
				{R"([[5, "=", 1]])", Unreadable},
				{R"([["pieces", 5, 1]])", Unreadable},
				{R"([["pieces", "=", [1]]])", Unreadable},
				{R"([["pieces", "in", 1]])", Unreadable},
				{R"([["pieces", "in", []]])", Unreadable},
				{R"([["number", "ilike", "S"]])", NoSuchTest},
				{R"([["customer_id", "any", [["name", "=", "Ada"]]]])", NoSuchTest},
				{R"([["gone", "=", 1]])", "There is no field 'gone' here."},
				{R"([["number", "<", "S"]])", Way("Number")},
				{R"([["state", ">=", "sale"]])", Way("State")},
				{R"([["urgent", "in", [true]]])", Way("Urgent")},
				{R"([["pieces", ">", false]])", Way("Pieces")},
				{R"([["ordered", "in", [false]]])", Way("Ordered")},
				{R"([["customer_id", "=", 7]])", Way("Customer")},
				{R"([["customer_id", "in", [7]]])", Way("Customer")},
				{R"([["customer_id", ">", false]])", Way("Customer")},
				{R"([["pieces", "=", "1"]])", Other("Pieces")},
				{R"([["pieces", "=", true]])", Other("Pieces")},
				{R"([["pieces", "=", null]])", Other("Pieces")},
				{R"([["pieces", "=", 1000000000000000000]])", Other("Pieces")},
				{R"([["weight", "=", 1e18]])", Other("Weight")},
				{R"([["number", "=", 5]])", Other("Number")},
				{R"([["urgent", "=", 1]])", Other("Urgent")},
				{R"([["ordered", "=", 5]])", Other("Ordered")},
				{R"([["ordered", "=", "soon"]])", "'soon' is no date. Write it like 2026-12-31."},
				{R"([["state", "=", "gone"]])", "'gone' is none of the choices."},
				{R"([["state", "in", ["sale", "gone"]]])", "'gone' is none of the choices."},
			};
			for (const auto& [Conditions, Why] : Cases)
			{
				CHECK_EQ(Conditions + Told("yes_no", If(Conditions, Yes(true), Yes(false))), Conditions + Why);
			}
		});
		Run("studio formulas: a text in a condition is one line of at most 250 characters, as one in a formula", []
		{
			CHECK(Fresh({}));
			const std::string NoLine = "A text in a formula is one line of at most 250 characters.";
			const auto Comparing = [](const std::string& Words, bool bAmong)
			{
				const FDocument Value = bAmong ? FDocument::array({"a", Words}) : FDocument(Words);
				return Told("yes_no", If(FDocument::array({FDocument::array({"note", bAmong ? "in" : "=", Value})}).dump(), Yes(true), Yes(false)));
			};
			for (const bool bAmong : {false, true})
			{
				CHECK_EQ(Comparing(std::string(250, 'a'), bAmong), "taken");
				CHECK_EQ(Comparing("", bAmong), "taken");
				for (const std::string& Wrong : {std::string(251, 'a'), std::string("a\nb"), std::string("a\0b", 3)})
				{
					CHECK_EQ(Comparing(Wrong, bAmong), NoLine);
				}
			}
		});
		Run("studio formulas: conditions are joined as a filter joins them", []
		{
			CHECK(Fresh({}));
			// Three yes-or-no's, tried in all eight ways: the first joins, the second and third are what is joined.
			FNamedValues Record;
			for (unsigned Way = 0; Way < 8; ++Way)
			{
				const bool bFirst = (Way & 1U) != 0;
				const bool bSecond = (Way & 2U) != 0;
				const bool bThird = (Way & 4U) != 0;
				Record = {{"pieces", bFirst ? 1 : 0}, {"weight", bSecond ? 1.0 : 0.0}, {"urgent", bThird}};
				const std::string First = R"(["pieces", "=", 1])";
				const std::string Second = R"(["weight", "=", 1])";
				const std::string Third = R"(["urgent", "=", true])";
				const auto Word = [](bool bYes)
				{ return std::string(bYes ? "yes" : "no"); };
				CHECK_EQ(Decides("[" + First + "," + Second + "," + Third + "]", Record), Word(bFirst && bSecond && bThird));
				CHECK_EQ(Decides(R"(["|",)" + First + "," + Second + "," + Third + "]", Record), Word((bFirst || bSecond) && bThird));
				CHECK_EQ(Decides("[" + First + R"(,"|",)" + Second + "," + Third + "]", Record), Word(bFirst && (bSecond || bThird)));
				CHECK_EQ(Decides(R"(["|","&",)" + First + "," + Second + "," + Third + "]", Record), Word((bFirst && bSecond) || bThird));
				CHECK_EQ(Decides(R"(["!","|",)" + First + "," + Second + R"(,"!",)" + Third + "]", Record), Word(!(bFirst || bSecond) && !bThird));
			}
		});
		Run("studio formulas: every test on every kind of value, below it, at it and above it", []
		{
			CHECK(Fresh({}));
			struct FCase
			{
				std::string Field{}, Value{};
				std::vector<Strata::FValue> Below{}, At{}, Above{};
			};
			const auto Day = [](int Number)
			{ return Strata::FDateValue::Of(2026, 12, Number); };
			const std::vector<FCase> Ordered = {
				{"pieces", "5", {4, -5}, {5}, {6}},
				{"weight", "0.3", {0.29}, {0.3, 0.1 + 0.2}, {0.31}},
				{"total", "0", {-0.01}, {0.0, Strata::FValue()}, {0.01}},
				{"ordered", R"("2026-12-24")", {Day(23)}, {Day(24)}, {Day(25)}},
				{"sent", R"("2026-12-24")", {Strata::FDatetimeValue::Of(2026, 12, 23, 23, 59, 59)}, {Strata::FDatetimeValue::Of(2026, 12, 24), Strata::FDatetimeValue::Of(2026, 12, 24, 23, 59, 59)}, {Strata::FDatetimeValue::Of(2026, 12, 25)}},
			};
			const std::vector<std::pair<std::string, std::string>> Tests = {{"=", "at"}, {"!=", "below above"}, {"<", "below"}, {"<=", "below at"}, {">", "above"}, {">=", "at above"}};
			for (const FCase& Case : Ordered)
			{
				for (const auto& [Test, Passing] : Tests)
				{
					for (const auto& [Where, Values] : {std::pair{"below", &Case.Below}, std::pair{"at", &Case.At}, std::pair{"above", &Case.Above}})
					{
						for (const Strata::FValue& Value : *Values)
						{
							const std::string Name = Case.Field + " " + Test + " " + Where + ": ";
							CHECK_EQ(Name + Decides(R"([[")" + Case.Field + R"(",")" + Test + R"(",)" + Case.Value + "]]", {{Case.Field, Value}}), Name + (Has(Passing, Where) ? "yes" : "no"));
						}
					}
				}
			}
		});
		Run("studio formulas: texts, choices, links and lists are compared, and nothing is before or among anything", []
		{
			CHECK(Fresh({}));
			const std::vector<std::tuple<std::string, FNamedValues, std::string>> Cases = {
				{R"([["number", "=", "S1"]])", {{"number", "S1"}}, "yes"},
				{R"([["number", "=", "s1"]])", {{"number", "S1"}}, "no"},
				{R"([["number", "=", false]])", {}, "yes"},
				{R"([["number", "=", false]])", {{"number", ""}}, "yes"},
				{R"([["number", "!=", false]])", {{"number", "S1"}}, "yes"},
				{R"([["state", "=", "sale"]])", {{"state", "sale"}}, "yes"},
				{R"([["state", "!=", "sale"]])", {}, "yes"},
				{R"([["state", "=", false]])", {{"state", ""}}, "yes"},
				{R"([["state", "=", false]])", {{"state", "sale"}}, "no"},
				{R"([["state", "in", ["draft", "sale"]]])", {{"state", "sale"}}, "yes"},
				{R"([["state", "not in", ["draft", "sale"]]])", {{"state", "sale"}}, "no"},
				{R"([["state", "in", ["draft", "sale"]]])", {}, "no"},
				{R"([["state", "not in", ["draft", "sale"]]])", {}, "yes"},
				{R"([["pieces", "in", [1, 2, 3]]])", {{"pieces", 3}}, "yes"},
				{R"([["pieces", "in", [1, 2, 3]]])", {{"pieces", 4}}, "no"},
				{R"([["pieces", "=", 999999999999999999]])", {{"pieces", int64_t{999999999999999999}}}, "yes"},
				{R"([["pieces", "=", 999999999999999999]])", {{"pieces", int64_t{999999999999999998}}}, "no"},
				{R"([["pieces", "=", false]])", {}, "yes"},
				{R"([["ordered", "<", "2026-12-24"]])", {}, "no"},
				{R"([["ordered", "<=", "2026-12-24"]])", {}, "no"},
				{R"([["ordered", ">", "2026-12-24"]])", {}, "no"},
				{R"([["ordered", ">=", "2026-12-24"]])", {}, "no"},
				{R"([["ordered", "=", false]])", {}, "yes"},
				{R"([["ordered", "!=", false]])", {{"ordered", Strata::FDateValue::Of(2026, 1, 1)}}, "yes"},
				{R"([["customer_id", "=", false]])", {}, "yes"},
				{R"([["customer_id", "=", false]])", {{"customer_id", Strata::FValue::Ref(0)}}, "yes"},
				{R"([["customer_id", "!=", false]])", {{"customer_id", Strata::FValue::Ref(7)}}, "yes"},
				{R"([["urgent", "=", false]])", {}, "yes"},
				{R"([["urgent", "!=", false]])", {{"urgent", true}}, "yes"},
				{R"([["customer_id.name", "=", "Ada"]])", {{"customer_id.name", "Ada"}}, "yes"},
				{R"([["pieces", "=", false]])", {{"pieces", 0}}, "yes"},
				// A number another formula left empty is no 0.
				{R"([["each", "=", false]])", {}, "yes"},
				{R"([["each", "=", false]])", {{"each", 0.0}}, "no"},
				{R"([["each", "!=", false]])", {}, "no"},
				{R"([["each", "!=", false]])", {{"each", 0.0}}, "yes"},
				{R"([["each", "=", 0]])", {}, "no"},
				{R"([["each", "=", 0]])", {{"each", 0.0}}, "yes"},
				{R"([["each", "in", [0, 1]]])", {}, "no"},
				{R"([["each", "<", 5]])", {}, "no"},
				{R"([["each", ">", -5]])", {}, "no"},
				{R"(["&", ["each", "!=", false], ["each", "<", 5]])", {{"each", 4.0}}, "yes"},
				{R"(["&", ["each", "!=", false], ["each", "<", 5]])", {}, "no"},
			};
			for (const auto& [Conditions, Record, Answer] : Cases)
			{
				CHECK_EQ(Conditions + Decides(Conditions, Record), Conditions + Answer);
			}
			// A long text is compared to its end, though no more of it is looked at than that takes.
			const std::string Full(250, 'a');
			const std::string Longer = Full + "b";
			const std::string IsFull = R"([["note", "=", ")" + Full + R"("]])";
			CHECK_EQ(Decides(IsFull, {{"note", Full}}), "yes");
			CHECK_EQ(Decides(IsFull, {{"note", Longer}}), "no");
		});
	}

	void ResultTests()
	{
		const FNamedValues Order = {{"total", 420.0}, {"paid", 120.5}, {"pieces", 3}, {"weight", 0.1}, {"number", "S1"}, {"note", "Fragile"}, {"urgent", true}, {"state", "sale"}, {"ordered", Strata::FDateValue::Of(2026, 12, 31)}, {"sent", Strata::FDatetimeValue::Of(2027, 1, 2, 23, 59)}, {"customer_id.discount", 7.5}};
		Run("studio formulas: numbers and money are worked out exactly and rounded once, at the end", [Order]
		{
			CHECK(Fresh({}));
			CHECK_EQ(Result("money", Part("times", {Field("total"), Number("0.3")}), Order), "126");
			CHECK_EQ(Result("money", Part("times", {Field("total"), Number("0.3")}), {{"total", 2.35}}), "0.71");
			CHECK_EQ(Result("money", Part("times", {Field("total"), Number("0.3")}), {{"total", -2.35}}), "-0.71");
			CHECK_EQ(Result("money", Field("total"), {{"total", 2.675}}), "2.68");
			CHECK_EQ(Result("money", Field("total"), {{"total", 2.675}}, 0), "3");
			CHECK_EQ(Result("money", Field("total"), {{"total", 2.6754}}, 3), "2.675");
			CHECK_EQ(Result("decimal", Part("plus", {Number("0.1"), Number("0.2")})), "0.3");
			CHECK_EQ(Result("money", Part("minus", {Field("total"), Field("paid")}), Order), "299.5");
			CHECK_EQ(Result("money", Part("divided", {Field("paid"), Number("3")}), Order), "40.17");
			CHECK_EQ(Result("decimal", Part("divided", {Field("total"), Field("paid")}), Order), "3.49");
			CHECK_EQ(Result("decimal", Part("times", {Part("divided", {Number("1"), Number("3")}), Number("3")})), "1");
			CHECK_EQ(Result("decimal", Part("plus", {Rounded(Number("0.005"), 2), Rounded(Number("0.005"), 2)})), "0.02");
			CHECK_EQ(Result("decimal", Part("plus", {Number("0.004"), Number("0.004")})), "0.01");
			CHECK_EQ(Result("decimal", Part("least", {Field("pieces"), Number("5"), Number("-1.5")}), Order), "-1.5");
			CHECK_EQ(Result("decimal", Part("most", {Field("pieces"), Number("5"), Number("-1.5")}), Order), "5");
			CHECK_EQ(Result("decimal", Part("times", {Field("customer_id.discount"), Field("pieces"), Number("2")}), Order), "45");
			FDocument Fine = WorkedOutBy("decimal", Part("divided", {Number("2"), Number("3")}));
			Fine["digits"] = 6;
			CHECK_EQ(Said(ResultOf(Checked(Fine, {}), {}, 0)), "0.666667");
			CHECK_EQ(Result("whole", Part("times", {Field("pieces"), Number("0.5")}), {{"pieces", 5}}), "whole 3");
			CHECK_EQ(Result("whole", Part("times", {Field("pieces"), Number("0.5")}), {{"pieces", -5}}), "whole -3");
			CHECK_EQ(Result("whole", Field("pieces"), {{"pieces", int64_t{999999999999999999}}}), "whole 999999999999999999");
		});
		Run("studio formulas: an empty number is 0, and what has no answer gives an empty field", [Order]
		{
			CHECK(Fresh({}));
			CHECK_EQ(Result("money", Part("plus", {Field("total"), Number("5")})), "5");
			CHECK_EQ(Result("decimal", Field("customer_id.discount")), "0"); // a link that leads nowhere
			const FDocument Each = Part("divided", {Field("total"), Field("pieces")});
			CHECK_EQ(Result("money", Each, Order), "140");
			CHECK_EQ(Result("money", Each, {{"total", 420.0}}), "nothing");
			CHECK_EQ(Result("money", Part("plus", {Number("5"), Each}), {{"total", 420.0}}), "nothing");
			CHECK_EQ(Result("money", Part("plus", {Each, Number("5")}), {{"total", 420.0}}), "nothing");
			CHECK_EQ(Result("money", Rounded(Each, 2), {{"total", 420.0}}), "nothing");
			CHECK_EQ(Result("money", If(R"([["pieces", "!=", 0]])", Each, Number("0")), {{"total", 420.0}}), "0"); // what is not taken is not worked out
			CHECK_EQ(Result("money", If(R"([["pieces", "!=", 0]])", Each, Number("0")), Order), "140");
			const FNamedValues Full = {{"pieces", int64_t{999999999999999999}}, {"weight", 1e300}};
			CHECK_EQ(Result("whole", Part("minus", {Field("pieces"), Number("1")}), Full), "whole 999999999999999998");
			CHECK_EQ(Result("whole", Part("plus", {Field("pieces"), Number("1")}), Full), "nothing");
			CHECK_EQ(Result("whole", Part("plus", {Field("pieces"), Number("0.5")}), Full), "nothing"); // too large once it is rounded
			CHECK_EQ(Result("decimal", Part("times", {Field("pieces"), Field("pieces")}), Full), "nothing");
			CHECK_EQ(Result("whole", Field("pieces"), {{"pieces", INT64_MIN}}), "nothing");
			CHECK_EQ(Result("decimal", Field("weight"), Full), "nothing");
			CHECK_EQ(Decides(R"([["weight", ">", 0]])", Full), "nothing");
		});
		Run("studio formulas: what one formula could not work out is no 0 in the next one", [Order]
		{
			CHECK(Fresh({}));
			// "Total / Pieces + 10", first in one formula and then with "Total / Pieces" in a field of its own.
			const FDocument Ten = Number("10");
			const FDocument Whole = Part("plus", {Part("divided", {Field("total"), Field("pieces")}), Ten});
			const FDocument Next = Part("plus", {Field("each"), Ten});
			const Studio::FFormula Each = Checked(WorkedOutBy("money", Part("divided", {Field("total"), Field("pieces")})), {});
			for (const auto& [Pieces, Gives] : std::vector<std::pair<int, std::string>>{{3, "150"}, {0, "nothing"}})
			{
				FNamedValues Record = {{"total", 420.0}, {"pieces", Pieces}};
				CHECK_EQ(Result("money", Whole, Record), Gives);
				const Studio::FWorkedOut First = ResultOf(Each, Record);
				const double* Amount = std::get_if<double>(&First);
				Record["each"] = Amount ? Strata::FValue(*Amount) : Strata::FValue();
				CHECK_EQ(Result("money", Next, Record), Gives);
			}
			CHECK_EQ(Result("money", Next, {{"each", 0.0}}), "10");
			CHECK_EQ(Result("money", Field("each")), "nothing");
			CHECK_EQ(Result("money", Rounded(Field("each"), 2)), "nothing");
			CHECK_EQ(Result("money", Part("most", {Ten, Field("each")})), "nothing");
			CHECK_EQ(Result("date", Part("days_after", {Date("2026-12-31"), Rounded(Part("divided", {Field("each"), Field("each")}), 0)})), "nothing");
			CHECK_EQ(Result("money", If(R"([["each", "!=", false]])", Next, Number("0"))), "0"); // somebody who wants 0 says so
			CHECK_EQ(Result("decimal", Field("customer_id.rate")), "nothing");                   // over a link as well
			CHECK_EQ(Result("decimal", Field("customer_id.rate"), {{"customer_id.rate", 7.5}}), "7.5");
		});
		Run("studio formulas: days are counted from the dates there are", [Order]
		{
			CHECK(Fresh({}));
			const auto After = [](const FDocument& Day, const std::string& Days, const FNamedValues& Record)
			{ return Result("date", Part("days_after", {Day, Number(Days)}), Record); };
			CHECK_EQ(After(Field("ordered"), "14", Order), "2027-01-14");
			CHECK_EQ(After(Field("ordered"), "-31", Order), "2026-11-30");
			CHECK_EQ(After(Field("sent"), "0", Order), "2027-01-02");
			CHECK_EQ(After(Field("ordered"), "14", {}), "nothing");
			CHECK_EQ(After(Date("9999-12-30"), "1", {}), "9999-12-31");
			CHECK_EQ(After(Date("9999-12-30"), "2", {}), "nothing");
			CHECK_EQ(After(Date("0001-01-02"), "-1", {}), "0001-01-01");
			CHECK_EQ(After(Date("0001-01-02"), "-2", {}), "nothing");
			CHECK_EQ(After(Date("2026-01-01"), EighteenNines, {}), "nothing");
			CHECK_EQ(Result("date", Part("days_after", {Field("ordered"), Rounded(Part("divided", {Number("1"), Field("pieces")}), 0)})), "nothing");
			CHECK_EQ(Result("date", Field("ordered"), {{"ordered", Strata::FDateValue{4000000}}}), "nothing"); // a year of five digits
			CHECK_EQ(Result("whole", Part("days_between", {Field("ordered"), Field("sent")}), Order), "whole 2");
			CHECK_EQ(Result("whole", Part("days_between", {Field("sent"), Field("ordered")}), Order), "whole -2");
			CHECK_EQ(Result("whole", Part("days_between", {Field("ordered"), Field("sent")}), {{"ordered", Strata::FDateValue::Of(2026, 1, 1)}}), "nothing");
			CHECK_EQ(Result("whole", Part("days_between", {Field("ordered"), Field("sent")}), {{"sent", Strata::FDatetimeValue::Of(2026, 1, 1)}}), "nothing");
		});
		Run("studio formulas: texts are joined and cut at 250 characters, choices and yes or no come through", [Order]
		{
			CHECK(Fresh({}));
			CHECK_EQ(Result("text", Part("joined", {Field("number"), Text(" / "), Field("note")}), Order), "'S1 / Fragile'");
			CHECK_EQ(Result("text", Part("joined", {Field("number"), Text("!")})), "'!'");
			std::string Umlauts;
			for (int Count = 0; Count < 249; ++Count)
			{
				Umlauts += "\xC3\xA4";
			}
			CHECK_EQ(Result("text", Part("joined", {Field("note"), Text("bc")}), {{"note", Umlauts}}), "'" + Umlauts + "b'");
			const std::string Long(100000, 'a');
			CHECK_EQ(Result("text", Field("note"), {{"note", Long}}), "'" + Long.substr(0, 250) + "'");
			CHECK_EQ(Result("text", Part("joined", {Field("note"), Field("note")}), {{"note", Long}}), "'" + Long.substr(0, 250) + "'");
			CHECK_EQ(Result("choice", If(R"([["total", ">=", 420]])", Choice("big"), Field("state")), Order), "'big'");
			CHECK_EQ(Result("choice", If(R"([["total", ">", 420]])", Choice("big"), Field("state")), Order), "'sale'");
			CHECK_EQ(Result("choice", Field("state")), "nothing");
			CHECK_EQ(Result("choice", Field("state"), {{"state", ""}}), "nothing");
			CHECK_EQ(Result("choice", Field("state"), {{"state", "gone"}}), "nothing"); // a choice that was taken away since
			CHECK_EQ(Result("yes_no", Field("urgent"), Order), "yes");
			CHECK_EQ(Result("yes_no", Field("urgent")), "no");
			CHECK_EQ(Result("text", Field("number")), "''");
		});
		Run("studio formulas: whatever an editor sends is refused, or gives what the field can hold", []
		{
			CHECK(Fresh({}));
			// Each part around each other one, for a field of each kind, on an empty record, an ordinary one and an extreme one.
			const std::vector<FDocument> Leaves = {Field("pieces"), Field("weight"), Field("total"), Field("number"), Field("note"), Field("urgent"), Field("ordered"), Field("sent"), Field("state"), Field("customer_id"), Field("customer_id.discount"), Field("each"), Number("-0.5"), Number(EighteenNines), Text("a"), Yes(true), Date("9999-12-31"), Choice("sale"), FDocument(5)};
			std::vector<FDocument> Formulas = Leaves;
			for (const char* Word : {"plus", "minus", "times", "divided", "least", "most", "joined", "days_after", "days_between"})
			{
				for (const FDocument& Left : Leaves)
				{
					for (const FDocument& Right : Leaves)
					{
						Formulas.push_back(Part(Word, {Left, Right}));
					}
				}
			}
			size_t Taken = 0;
			for (const FDocument& Formula : Formulas)
			{
				try
				{
					CHECK_EQ(Formula.dump() + TryAnything(Formula.dump()), Formula.dump());
					++Taken;
				}
				catch (const Strata::FError&)
				{
					continue; // refused: allowed as well
				}
			}
			CHECK(Taken > 100);
			CHECK_EQ(TryAnything(WorkedOutBy("money", Field("total")).dump()), "");
			CHECK_ERROR("This arrangement cannot be read.", TryAnything("{"));
			CHECK_ERROR("This arrangement cannot be read.", TryAnything(std::string(33, '[') + std::string(33, ']')));
		});
	}

	void AppsStudioFormulaTestsEach()
	{
		ShapeTests();
		KindTests();
		ReadingTests();
		ConditionTests();
		ResultTests();
	}
} // namespace

extern const FArea AppsStudioFormulaTests;
constinit const FArea AppsStudioFormulaTests("studio formulas", {}, AppsStudioFormulaTestsEach);
