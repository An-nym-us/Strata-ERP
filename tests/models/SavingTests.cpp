// What saving does to be fast and must not be noticed: records wait in memory and go to the
// database together, in its own number format, and fields are read several at a time.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "records/Cache.h"
#include "records/Environment.h"

#include "storage/PostgresWire.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <ios>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

static constexpr TMethod<void()> ComputeLoud{"_compute_loud"}, ComputeBest{"_compute_best"};

STRATA_STATIC_APP(AppTsave, "tsave", "1.0", "")
{
	// Its first field is the one that archives: a place of 0 is a place like any other.
	App.Model("t.kind").Field("active", Boolean().Default(true)).Field("name", Char()).Field("plain_ids", One2many("t.plain", "best_id"));
	const auto Values = [&](const char* Name)
	{
		return App.Model(Name)
		    .Field("kind_ids", Many2many("t.kind"))
		    .Field("name", Char())
		    .Field("code", Char())
		    .Field("body", Text())
		    .Field("doc", Json())
		    .Field("data", Binary())
		    .Field("yes", Boolean())
		    .Field("number", Integer())
		    .Field("size", Float())
		    .Field("price", Float().Digits(4))
		    .Field("day", Date())
		    .Field("moment", Datetime())
		    .Field("kind_id", Many2one("t.kind"))
		    .Field("next_id", Many2one(Name));
	};
	// The database checks something in the one and nothing in the other: that one's records wait in
	// memory and go out together, the other's one by one.
	Values("t.value").Unique("code_uniq", {"code"}, "That code is taken");
	Values("t.plain")
		.Field("loud", Char().Compute(ComputeLoud).Depends({"name"}).Stored())
		.Field("best_id", Many2one("t.kind").Compute(ComputeBest).Depends({"kind_id"}).Stored())
		.Method(ComputeLoud, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("loud", std::string(One.Get("name").AsStr()) + "!");
		}
	}).Method(ComputeBest, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("best_id", One.Get("kind_id"));
		}
	});
}

namespace
{
	constexpr auto ValueModels = std::to_array<const char*>({"t.value", "t.plain"});

	// One value of each kind that a number format, a text format or a database could get wrong.
	std::vector<std::vector<std::pair<std::string_view, FValue>>> OddValues()
	{
		std::vector<std::vector<std::pair<std::string_view, FValue>>> Out;
		for (const std::string_view Text : {"", " ", "a\tb\nc\r\n", "\\N", "\\.", "\"quoted\", 'too'", "\\\\x41 %s $1", "\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80"})
		{
			Out.push_back({{"name", Text}, {"body", Text}});
		}
		for (const int64_t Number : {int64_t{0}, int64_t{-1}, int64_t{255}, int64_t{-32769}, int64_t{2147483647}, int64_t{INT32_MIN}})
		{
			Out.push_back({{"number", Number}});
		}
		for (const double Size : {0.0, 0.1, -0.1, 1e300, -1e-300, 123456789.987654321, 1.0 / 3.0, 5e-324})
		{
			Out.push_back({{"size", Size}});
		}
		for (const double Price : {0.0, 0.0001, -0.0001, 1.0, -1.0, 9999.0, 10000.0, 10000.0001, -123456789.4321, 99999999999.9999, 0.05, 100.0, 0.1, 5000000.5})
		{
			Out.push_back({{"price", Price}});
		}
		for (const char* Day : {"1970-01-01", "1969-12-31", "2000-01-01", "1999-12-31", "0001-01-01", "9999-12-31", "2024-02-29"})
		{
			Out.push_back({{"day", Day}, {"moment", Day}});
		}
		Out.push_back({{"moment", "1969-12-31 23:59:59.999999"}});
		Out.push_back({{"moment", "2026-12-12 02:30:15.000001"}});
		Out.push_back({{"yes", true}});
		Out.push_back({{"yes", false}});
		Out.push_back({{"doc", R"({"a": [1, null, "é\\"], "b": {}})"}});
		Out.push_back({{"data", "AAECA/8="}});
		Out.emplace_back(); // nothing at all
		return Out;
	}

	// Bytes as pairs of hexadecimal digits.
	std::string Hex(const std::string& Bytes)
	{
		std::ostringstream Out;
		for (const char Byte : Bytes)
		{
			Out << std::hex << std::setw(2) << std::setfill('0') << Strata::NumberAs<int>(Strata::NumberCutTo<unsigned char>(Byte));
		}
		return Out.str();
	}

	void SavingTests()
	{
		Run("saving: each value's binary form is the one PostgreSQL's own functions write", []
		{
			using namespace Core::Wire;
			const auto Of = [](uint32_t Type, int64_t Whole, double Number = 0, const std::string& Text = {})
			{
				Core::FVal Out;
				Out.Type = Type;
				Out.IntValue = Whole;
				Out.FloatValue = Number;
				Out.StringValue = Text;
				return Out;
			};
			const auto Put = [](EForm Form, const Core::FVal& Value)
			{
				std::string Out;
				return PutValue(Out, Form, Value) ? Hex(Out) : std::string("no such form");
			};
			const std::vector<std::pair<EForm, std::pair<Core::FVal, std::string>>> Forms{
				{EForm::Bool, {Of(ST_BOOL, 1), "0000000101"}},
				{EForm::Int8, {Of(ST_INT, 258), "000000080000000000000102"}},
				{EForm::Float8, {Of(ST_FLOAT, 0, 1.0), "000000083ff0000000000000"}},
				{EForm::Numeric, {Of(ST_FLOAT, 0, 10000.5), "0000000e000300010000000100010000"
			                                                "1388"}},
				{EForm::Date, {Of(ST_DATE, 10958), "0000000400000001"}}, // 2000-01-02
				{EForm::Timestamp, {Of(ST_DATETIME, 946684800000001), "000000080000000000000001"}},
				{EForm::Text, {Of(ST_STR, 0, 0, "ab"), "000000026162"}},
				{EForm::Json, {Of(ST_STR, 0, 0, "{}"), "00000003017b7d"}},
				{EForm::Bytes, {Of(ST_BYTES, 0, 0, "ab"), "000000026162"}}};
			for (const auto& [Form, Case] : Forms)
			{
				CHECK_EQ(Put(Form, Case.first), Case.second);
				CHECK_EQ(Put(Form, Core::FVal{}), std::string("ffffffff"));
				for (const auto& [Other, Wrong] : Forms)
				{ // a value of another kind is sent as text, never in this form
					const bool bSame = Wrong.first.Type == Case.first.Type;
					CHECK_EQ(Put(Form, Wrong.first) == "no such form", !bSame);
				}
			}
			CHECK_EQ(Put(EForm::Int8, Of(ST_REF, 7)), std::string("000000080000000000000007"));
			CHECK_EQ(Put(EForm::Other, Of(ST_INT, 7)), std::string("no such form"));
			CHECK_EQ(Put(EForm::Numeric, Of(ST_FLOAT, 0, std::nan(""))), std::string("no such form"));
			CHECK_EQ(Put(EForm::Numeric, Of(ST_FLOAT, 0, 0.0)), std::string("000000080000000000000000"));
			CHECK_EQ(Put(EForm::Numeric, Of(ST_FLOAT, 0, -0.0001)), std::string("0000000a0001ffff400000040001"));
			for (const double Number : {0.0, 0.5, -10000.0001, 123456789.25, 1e300})
			{
				std::string Out;
				PutNumeric(Out, Number);
				CHECK_EQ(TakeNumeric(std::string_view(Out).substr(4)), Number);
			}
			CHECK(std::isnan(TakeNumeric({"\0\0\0\0\xC0\0\0\0", 8}))); // PostgreSQL's NaN
			// What PostgreSQL never sends is refused, not read beyond its end: too short, fewer groups than it says, a negative
			// count, a group that is no four digits (found by the DatabaseAnswers fuzz target).
			CHECK_ERROR("a number Strata cannot read", TakeNumeric({"\0\0\0\0\0\0\0", 7}));
			CHECK_ERROR("a number Strata cannot read", TakeNumeric({"\0\x02\0\0\0\0\0\0\0\x01", 10}));
			CHECK_ERROR("a number Strata cannot read", TakeNumeric({"\xff\xff\0\0\0\0\0\0", 8}));
			CHECK_ERROR("a number Strata cannot read", TakeNumeric({"\0\x01\0\0\0\0\0\0\x27\x10", 10})); // 10000
			CHECK_ERROR("a number Strata cannot read", TakeNumeric({"\0\x01\0\0\0\0\0\0\xff\xff", 10})); // -1
			CHECK_EQ(TakeNumeric({"\0\x01\0\0\0\0\0\0\x27\x0f", 10}), 9999.0);
			CHECK_EQ(Hex(Core::Wire::Ids({})), std::string("000000000000000000000014"));
			CHECK_EQ(Hex(Core::Wire::Ids({7})), std::string("000000010000000000000014"
			                                                "0000000100000001"
			                                                "00000008"
			                                                "0000000000000007"));
		});

		Run("text: lines of values, and what is UTF-8", []
		{
			const auto Lines = [](std::string_view Text, bool bEmpty = false)
			{ return Core::ParseCsv(Text, ',', bEmpty); };
			using FLines = std::vector<std::vector<std::string>>;
			CHECK(Lines(",\na,\"b\"\"c\"") == (FLines{{"", ""}, {"a", "b\"c"}}));
			CHECK(Lines("\"a") == (FLines{{"a"}}) && Lines("\"a\"\"") == (FLines{{"a\""}}));
			CHECK(Lines("a\n\n\r\nb\n") == (FLines{{"a"}, {"b"}}) && Lines("a\n\nb", true) == (FLines{{"a"}, {}, {"b"}}));
			CHECK(Lines("").empty() && Lines("\xEF\xBB\xBF").empty());
			using FPieces = std::vector<std::string>;
			CHECK(Core::Split("a, b,,c", ',') == (FPieces{"a", "b", "c"}) && Core::Split(" , ,", ',').empty() && Core::Split("", ',').empty());
			CHECK(Core::Split("C:\\Program Files\\x; y z ;", ';') == (FPieces{"C:\\Program Files\\x", "y z"}));
			// The last code of each length and the first of the next; then what stands for none.
			for (const std::string_view Good : {"", "\x7F", "\xC2\x80", "\xDF\xBF", "\xE0\xA0\x80", "\xED\x9F\xBF", "\xEE\x80\x80", "\xEF\xBF\xBF", "\xF0\x90\x80\x80", "\xF4\x8F\xBF\xBF"})
			{
				CHECK(Core::IsUtf8(Good));
			}
			for (const std::string_view Bad : {"\x80", "\xC1\xBF", "\xE0\x9F\xBF", "\xED\xA0\x80", "\xED\xBF\xBF", "\xF0\x8F\xBF\xBF", "\xF4\x90\x80\x80", "\xF8\x88\x80\x80\x80", "\xE2\x82", "\xC3(", "\xFF"})
			{
				CHECK(!Core::IsUtf8(Bad));
			}
		});

		Run("saving: every kind of value comes back as it was given, one record saved or many", [&]
		{
			for (const std::string Model : ValueModels)
			{
				Begin({"tsave"});
				const auto Given = OddValues();
				const std::vector<std::string> Fields{"name", "body", "doc", "data", "yes", "number", "size", "price", "day", "moment", "kind_id"};
				const auto Saved = [&](const std::vector<st_id>& Ids)
				{ return Post("/api/models/" + Model + "/read", {{"ids", Ids}, {"fields", Fields}}).Body.at("records"); };
				std::vector<st_id> Alone;
				std::vector<st_id> Together;
				std::vector<st_id> Changed;
				for (const auto& Values : Given)
				{
					AsSystem([&](FEnv& Env)
					{
						FVals One = Env.Vals({});
						for (const auto& Each : Values)
						{
							One.Set(Each.first, Each.second);
						}
						Alone.push_back(Base::Create(Env[Model], One).Id());
						Env.Commit();
					});
				}
				AsSystem([&](FEnv& Env)
				{
					const st_id Kind = Base::Create(Env["t.kind"], Env.Vals({{"name", "k"}})).Id();
					std::vector<FVals> Rows;
					for (int Round = 0; Round < 3; ++Round)
					{
						for (const auto& Values : Given)
						{
							FVals One = Env.Vals({});
							for (const auto& Each : Values)
							{
								One.Set(Each.first, Each.second);
							}
							Rows.push_back(One);
						}
					}
					Rows.push_back(Env.Vals({{"kind_id", FValue::Ref(Kind)}}));
					Together = Env[Model].CreateMany(Rows).Ids();
					Env.Commit();
				});
				AsSystem([&](FEnv& Env) { // the same values given to records that are there, one after the other
					for (size_t Index = 0; Index < Given.size(); ++Index)
					{
						Changed.push_back(Base::Create(Env[Model], Env.Vals({{"name", "old"}, {"number", 5}})).Id());
					}
					Env.Commit();
					for (size_t Index = 0; Index < Given.size(); ++Index)
					{
						FVals One = Env.Vals({{"name", FValue()}, {"number", FValue()}});
						for (const auto& Each : Given.at(Index))
						{
							One.Set(Each.first, Each.second);
						}
						Base::Write(Env[Model].Browse({Changed.at(Index)}), One);
					}
					Env.Commit();
				});
				const FJsonDoc One = Saved(Alone);
				const FJsonDoc Many = Saved(Together);
				const FJsonDoc After = Saved(Changed);
				CHECK_EQ(Many.size(), (Given.size() * 3) + 1);
				CHECK(!Many.back()["kind_id"].is_null());
				for (size_t Index = 0; Index < Given.size(); ++Index)
				{
					for (const auto& Each : Given.at(Index))
					{
						const std::string_view Name = Each.first;
						const FValue& Value = Each.second;
						const FJsonDoc Back = One[Index][std::string(Name)];
						if (Value.Raw.type == ST_FLOAT)
						{
							CHECK_EQ(Back.get<double>(), Value.AsFloat());
						}
						else if (Value.Raw.type == ST_INT)
						{
							CHECK_EQ(Back.get<int64_t>(), Value.AsInt());
						}
						else if (Value.Raw.type == ST_STR && Name != "doc" && Name != "data" && Name != "moment")
						{
							CHECK_EQ(Back.get<std::string>(), std::string(Value.AsStr()));
						}
					}
					for (const std::string& Field : Fields)
					{
						CHECK_EQ(Many[Index][Field], One[Index][Field]);
						CHECK_EQ(After[Index][Field], One[Index][Field]);
						CHECK_EQ(Many[Index + Given.size()][Field], One[Index][Field]);
					}
				}
			}
		});

		Run("saving: what waits in memory is seen by every question asked meanwhile", [&]
		{
			for (const std::string Model : ValueModels)
			{
				Begin({"tsave"});
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Values = Env[Model];
					const FRecordset Kind = Base::Create(Env["t.kind"], Env.Vals({{"name", "k"}}));
					const FRecordset First = Base::Create(Values, Env.Vals({{"name", "first"}, {"number", 3}}));
					CHECK_EQ(Base::SearchCount(Values, FDomain{{"number", ST_EQ, 3}}), 1);
					const FRecordset Second = Base::Create(Values, Env.Vals({{"name", "second"}, {"kind_id", FValue::Ref(Kind.Id())}, {"next_id", FValue::Ref(First.Id())}, {"kind_ids", FValue::Ids({Kind.Id()})}}));
					CHECK(Second.Id() > First.Id());
					CHECK_EQ(Base::Search(Values, FDomain{{"next_id.name", ST_EQ, "first"}, {"kind_ids", ST_IN, FValue::Ids({Kind.Id()})}}).Ids(), Second.Ids());
					// An earlier record linked to a later one, both waiting.
					const FRecordset Third = Base::Create(Values, Env.Vals({{"name", "third"}}));
					Base::Write(First, Env.Vals({{"next_id", FValue::Ref(Third.Id())}, {"number", 4}}));
					CHECK_EQ(Base::Search(Values, FDomain{{"next_id", ST_EQ, Third.Id()}}).Ids(), First.Ids());
					// And to one of another model, made after it.
					const FRecordset Late = Base::Create(Env["t.kind"], Env.Vals({{"name", "late"}}));
					Base::Write(Third, Env.Vals({{"kind_id", FValue::Ref(Late.Id())}}));
					Env.Commit();
					CHECK_EQ(Third.Related("kind_id").Get("name").AsStr(), std::string_view("late"));
					CHECK_EQ(First.Related("next_id").Get("name").AsStr(), std::string_view("third"));
					CHECK_EQ(First.Get("number").AsInt(), 4);
				});
			}
		});

		Run("saving: what the database refuses is refused, wherever it waited", [&]
		{
			Begin({"tsave"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Values = Env["t.value"];
				const FRecordset Kind = Base::Create(Env["t.kind"], Env.Vals({{"name", "k"}}));
				Base::Create(Values, Env.Vals({{"code", "A"}}));
				Env.Commit();
				CHECK_ERROR("That code is taken", Base::Create(Values, Env.Vals({{"code", "A"}})));
				Env.Rollback();
				std::vector<FVals> Rows;
				Rows.reserve(60);
				for (int Index = 0; Index < 60; ++Index)
				{
					Rows.push_back(Env.Vals({{"code", Index == 59 ? std::string("A") : "B" + std::to_string(Index)}}));
				}
				CHECK_ERROR("That code is taken", Values.CreateMany(Rows));
				Env.Rollback();
				CHECK_EQ(Base::SearchCount(Values, FDomain()), 1);
				if (Program().Postgres.empty())
				{
					Skip("in memory nothing knows what a link points at");
					return; // the rest is the database's: it knows what a link points at
				}
				// A link to a record that is not there, or not there any more.
				const st_id Gone = Kind.Id();
				Base::Unlink(Kind);
				// In words for whoever asked: the database's own name the table and the column.
				CHECK_ERROR("'Kind' links to a record that does not exist", Base::Create(Values, Env.Vals({{"kind_id", FValue::Ref(Gone)}})));
				Env.Rollback();
				CHECK_ERROR("This points to a record that is not there", Base::Create(Values, Env.Vals({{"kind_ids", FValue::Ids({st_id(987654)})}})));
				Env.Rollback();
				CHECK_EQ(Base::SearchCount(Values, FDomain()), 1);
			});
		});

		Run("saving: a link to a record that is gone is refused where it is written, not later", [&]
		{
			for (const std::string Model : ValueModels)
			{
				Begin({"tsave"});
				AsSystem([&](FEnv& Env)
				{
					const auto NewKind = [&]
					{ return Base::Create(Env["t.kind"], Env.Vals({{"name", "k"}})); };
					const FRecordset Value = Base::Create(Env[Model], Env.Vals({{"name", "v"}}));
					const auto LinkTo = [&](st_id Id)
					{ Base::Write(Value, Env.Vals({{"kind_id", FValue::Ref(Id)}})); };
					const FRecordset Known = NewKind();
					LinkTo(Known.Id());
					LinkTo(NewKind().Id());
					Env.Commit();
					CHECK_EQ(Base::SearchCount(Env[Model], FDomain{{"kind_id.name", ST_EQ, "k"}}), 1);
					if (Program().Postgres.empty())
					{
						Skip("in memory nothing knows what a link points at");
						return; // the rest is the database's: it knows what a link points at
					}
					AsSystem([&](FEnv& Other) { // someone else meanwhile
						Base::Unlink(Other["t.kind"].Browse({Known.Id()}));
						Other.Commit();
					});
					CHECK_ERROR("", LinkTo(Known.Id()));
					Env.Rollback();
					const st_id Undone = NewKind().Id();
					Env.Rollback();
					CHECK_ERROR("", LinkTo(Undone));
					Env.Rollback();
					const FRecordset Deleted = NewKind();
					Base::Unlink(Deleted);
					CHECK_ERROR("", LinkTo(Deleted.Id()));
					Env.Rollback();
					CHECK_ERROR("", LinkTo(987654));
					Env.Rollback();
					LinkTo(NewKind().Id());
					Env.Commit();
					CHECK_EQ(Base::SearchCount(Env[Model], FDomain{{"kind_id.name", ST_EQ, "k"}}), 1);
				});
			}
		});

		Run("saving: a step taken back leaves nothing of it behind, and keeps what was there", [&]
		{
			for (const std::string Model : ValueModels)
			{
				Begin({"tsave"});
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Values = Env[Model];
					// Records that wait go with the step they were made in; those made before it stay.
					const FRecordset Before = Base::Create(Values, Env.Vals({{"name", "before"}}));
					try
					{
						Env.Atomic([&]
						{
							const FRecordset Within = Base::Create(Values, Env.Vals({{"name", "within"}}));
							Base::Write(Before, Env.Vals({{"next_id", FValue::Ref(Within.Id())}}));
							throw std::runtime_error("not after all");
						});
					}
					catch (const std::runtime_error&)
					{
						CHECK(true);
					}
					Env.Commit();
					CHECK_EQ(Base::SearchCount(Values, FDomain()), 1);
					CHECK(Before.Related("next_id").IsEmpty());
					CHECK_EQ(Base::SearchCount(Values, FDomain{{"name", ST_EQ, "before"}}), 1);
				});
			}
		});

		Run("saving: records that wait go out in an order the database can take, and are changed and deleted as if they were there", [&]
		{
			Begin({"tsave"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Plain = Env["t.plain"];
				const FRecordset Kinds = Env["t.kind"];
				const auto NewKind = [&](const char* Name)
				{ return Base::Create(Kinds, Env.Vals({{"name", Name}})); };
				const FRecordset Lone = Base::Create(Plain, Env.Vals({{"name", "lone"}}));
				const FRecordset One = NewKind("one");
				const FRecordset Linked = Base::Create(Plain, Env.Vals({{"name", "linked"}, {"kind_id", FValue::Ref(One.Id())}})); // after its kind, not with the lone one
				Base::Write(Lone, Env.Vals({{"kind_id", FValue::Ref(One.Id())}}));                                                 // the lone one waits before that kind
				Base::Write(Linked, Env.Vals({{"name", "changed"}, {"number", 7}}));
				const FRecordset Two = NewKind("two");
				Base::Write(Linked, Env.Vals({{"kind_ids", FValue::Ids({One.Id(), Two.Id()})}}));
				Env.Commit();
				CHECK_EQ(Base::Search(Plain, FDomain{{"kind_id.name", ST_EQ, "one"}}).Ids(), (std::vector<st_id>{Lone.Id(), Linked.Id()}));
				CHECK_EQ(Base::Search(Plain, FDomain{{"name", ST_EQ, "changed"}, {"number", ST_EQ, 7}, {"kind_ids.name", ST_EQ, "two"}}).Ids(), Linked.Ids());
				// Links of two lists that wait together.
				const FRecordset Value = Base::Create(Env["t.value"], Env.Vals({{"name", "v"}}));
				Base::Write(Value, Env.Vals({{"kind_ids", FValue::Ids({Two.Id()})}}));
				Base::Write(Lone, Env.Vals({{"kind_ids", FValue::Ids({Two.Id()})}}));
				Env.Commit();
				CHECK_EQ(Base::SearchCount(Plain, FDomain{{"kind_ids.name", ST_EQ, "two"}}), 2);
				CHECK_EQ(Base::SearchCount(Env["t.value"], FDomain{{"kind_ids.name", ST_EQ, "two"}}), 1);
				// Gone again before it was ever sent.
				Base::Unlink(Base::Create(Plain, Env.Vals({{"name", "brief"}})));
				Env.Commit();
				CHECK_EQ(Base::SearchCount(Plain, FDomain()), 2);
				// What was held when the transaction was given up is not sent with the next one.
				Base::Create(Plain, Env.Vals({{"name", "given up"}}));
				Env.Rollback();
				const FRecordset Next = Base::Create(Plain, Env.Vals({{"name", "next"}}));
				Env.Commit();
				CHECK_EQ(Base::SearchCount(Plain, FDomain()), 3);
				CHECK(Next.Id() > Linked.Id());
				if (!Program().Postgres.empty())
				{ // nothing the database refuses waits: the line that gives it is the one that fails
					CHECK_ERROR("", Base::Create(Plain, Env.Vals({{"kind_id", FValue::Ref(987654)}, {"moment", "2026-01-01"}})));
					Env.Rollback();
				}
			});
			// Ids rise in the order records were made, whoever made them.
			AsSystem([&](FEnv& Env)
			{
				const FRecordset First = Base::Create(Env["t.plain"], Env.Vals({{"name", "first"}}));
				Env.Commit();
				st_id Between = 0;
				AsSystem([&](FEnv& Other)
				{
					Between = Base::Create(Other["t.plain"], Other.Vals({{"name", "between"}})).Id();
					Other.Commit();
				});
				const FRecordset Last = Base::Create(Env["t.plain"], Env.Vals({{"name", "last"}}));
				Env.Commit();
				CHECK(First.Id() < Between && Between < Last.Id());
				// A batch that fails takes with it all that waited in it, and the next starts afresh.
				Env.Rollback();
				std::vector<FVals> Rows(3, Env.Vals({{"name", "good"}}));
				Rows.push_back(Env.Vals({{"name", std::string_view("\xFF")}}));
				CHECK_ERROR("takes UTF-8 text", Env["t.plain"].CreateMany(Rows));
				Env.Rollback();
				Rows.pop_back();
				CHECK_EQ(Env["t.plain"].CreateMany(Rows).Num(), 3U);
				Env.Commit();
				CHECK_EQ(Base::SearchCount(Env["t.plain"], FDomain{{"name", ST_EQ, "good"}}), 3);
			});
		});

		Run("reading: a worked-out value that is out of date is never read along, and lists by worked-out links are up to date", [&]
		{
			Begin({"tsave"});
			std::vector<st_id> Ids;
			st_id One = 0;
			st_id Two = 0;
			AsSystem([&](FEnv& Env)
			{
				One = Base::Create(Env["t.kind"], Env.Vals({{"name", "one"}})).Id();
				Two = Base::Create(Env["t.kind"], Env.Vals({{"name", "two"}})).Id();
				for (const char* Name : {"a", "b"})
				{
					Ids.push_back(Base::Create(Env["t.plain"], Env.Vals({{"name", Name}, {"kind_id", FValue::Ref(One)}})).Id());
				}
				Env.Commit();
				CHECK_EQ(Env["t.plain"].Browse({Ids.at(0)}).Get("loud").AsStr(), std::string_view("a!")); // known to be wanted from now on
			});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Both = Env["t.plain"].Browse(Ids);
				Base::Write(Both[0], Env.Vals({{"name", "c"}}));
				CHECK_EQ(Both[0].Get("number").AsInt(), 0);
				CHECK_EQ(Both[0].Get("loud").AsStr(), std::string_view("c!"));
				const FRecordset First = Env["t.kind"].Browse({One});
				const FRecordset Second = Env["t.kind"].Browse({Two});
				CHECK_EQ(First.Related("plain_ids").Ids(), Ids);
				CHECK(Second.Related("plain_ids").IsEmpty());
				Base::Write(Both[1], Env.Vals({{"kind_id", FValue::Ref(Two)}}));
				CHECK_EQ(First.Related("plain_ids").Ids(), (std::vector<st_id>{Ids.at(0)}));
				CHECK_EQ(Second.Related("plain_ids").Ids(), (std::vector<st_id>{Ids.at(1)}));
				const FRecordset Third = Base::Create(Env["t.plain"], Env.Vals({{"name", "d"}, {"kind_id", FValue::Ref(Two)}}));
				CHECK_EQ(Second.Related("plain_ids").Ids(), (std::vector<st_id>{Ids.at(1), Third.Id()}));
				// Totals see what still waits to be worked out.
				Base::Write(Third, Env.Vals({{"name", "e"}}));
				const auto By = Env["t.plain"].ReadGroup(FDomain(), {"loud"}, {"__count"});
				CHECK(std::ranges::any_of(By, [](const std::vector<FValue>& Row)
				{ return Row.at(0).AsStr() == "e!"; }));
				Base::Write(Third, Env.Vals({{"name", "f"}}));
				size_t Seen = 0;
				Env["t.plain"].ForEachBatch(FDomain{{.Field = "loud", .OperatorCode = ST_EQ, .Value = "f!"}}, 0, [&](const FRecordset& Batch) noexcept
				{ Seen += Batch.Num(); });
				CHECK_EQ(Seen, size_t(1));
			});
		});

		Run("reading: archived records are left out of a list, unless the work says otherwise", [&]
		{
			Begin({"tsave"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Kept = Base::Create(Env["t.kind"], Env.Vals({{"name", "kept"}}));
				const FRecordset Old = Base::Create(Env["t.kind"], Env.Vals({{"name", "old"}, {"active", false}}));
				const std::vector<st_id> Both{Kept.Id(), Old.Id()};
				const FRecordset Value = Base::Create(Env["t.plain"], Env.Vals({{"kind_ids", FValue::Ids(Both)}}));
				Env.Commit();
				CHECK_EQ(Value.Related("kind_ids").Ids(), Kept.Ids());
				CHECK_EQ(Value.Get("kind_ids").Count(), 1U);
				const FContextScope All = Env.WithContext({{"active_test", false}});
				CHECK_EQ(Value.Related("kind_ids").Ids(), Both);
				CHECK_EQ(Value.Get("kind_ids").Count(), 2U);
				// Work done batch by batch is done in the same way.
				Env["t.plain"].ForEachBatch(FDomain(), 10, [&](const FRecordset& Batch)
				{ CHECK_EQ(Batch[0].Related("kind_ids").Ids(), Both); });
			});
			AsSystem([&](FEnv& Env)
			{
				const FContextScope Asked = Env.WithContext({{"active_test", true}});
				CHECK_EQ(Base::Search(Env["t.plain"], FDomain().Limit(1)).Related("kind_ids").Num(), 1U);
			});
			// Only false asks for archived records, in a list as in a search: a 0 asks for nothing (F14).
			AsSystem([&](FEnv& Env)
			{
				const FContextScope Zero = Env.WithContext({{"active_test", 0}});
				CHECK_EQ(Base::Search(Env["t.plain"], FDomain().Limit(1)).Related("kind_ids").Num(), 1U);
				CHECK_EQ(Base::SearchCount(Env["t.kind"], FDomain()), int64_t(1));
			});
		});

		Run("saving: a text no database or client could hold is refused", [&]
		{
			Begin({"tsave"});
			AsSystem([&](FEnv& Env)
			{
				for (const std::string_view Text : {std::string_view("a\0b", 3), std::string_view("\xFF"), std::string_view("\xC3"), std::string_view("\xED\xA0\x80"), std::string_view("\xC0\x80")})
				{
					for (const char* Field : {"name", "body"})
					{
						CHECK_ERROR("takes UTF-8 text", Base::Create(Env["t.value"], Env.Vals({{Field, Text}})));
					}
				}
				Env.Rollback();
				CHECK_EQ(Base::SearchCount(Env["t.value"], FDomain()), 0);
			});
		});

		Run("reading: fields that were read before come along with the first one asked for", [&]
		{
			Begin({"tsave"});
			std::vector<st_id> Ids;
			AsSystem([&](FEnv& Env)
			{
				Ids = Env["t.value"].CreateMany({Env.Vals({{"name", "one"}, {"number", 1}, {"body", "long"}}), Env.Vals({{"name", "two"}, {"number", 2}, {"body", "long"}})}).Ids();
				Env.Commit();
			});
			AsSystem([&](FEnv& Env) { // from now on both are known to be wanted
				const FRecordset Both = Env["t.value"].Browse(Ids);
				CHECK(Both[0].Get("name").AsStr() == "one" && Both[0].Get("number").AsInt() == 1 && Both[0].Get("body").AsStr() == "long");
			});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Both = Env["t.value"].Browse(Ids);
				Base::Write(Both[1], Env.Vals({{"number", 20}})); // what this one wrote is not read over
				CHECK_EQ(Both[0].Get("name").AsStr(), std::string_view("one"));
				AsSystem([&](FEnv& Other) { // someone else meanwhile
					Base::Write(Other["t.value"].Browse({Ids.at(0)}), Other.Vals({{"number", 10}, {"body", "longer"}}));
					Other.Commit();
				});
				CHECK_EQ(Both[0].Get("number").AsInt(), 1); // it came with the name
				CHECK_EQ(Both[1].Get("number").AsInt(), 20);
			});
		});

		Run("links: the records that a list of records leads to are read together, with the first one followed", [&]
		{
			Begin({"tdoc"});
			std::vector<st_id> Docs;
			std::vector<st_id> Lines;
			AsSystem([&](FEnv& Env)
			{
				Docs = Env["t.doc"].CreateMany({Env.Vals({{"name", "First"}}), Env.Vals({{"name", "Second"}}), Env.Vals({{"name", "Third"}})}).Ids();
				Lines = Env["t.line"].CreateMany({Env.Vals({{"doc_id", FValue::Ref(Docs.at(0))}}), Env.Vals({{"doc_id", FValue::Ref(Docs.at(1))}}), Env.Vals({{"doc_id", FValue::Ref(Docs.at(2))}})}).Ids();
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset All = Env["t.line"].Browse(Lines);
				CHECK_EQ(All[1].Related("doc_id").Get("name").AsStr(), std::string_view("Second"));
				AsSystem([&](FEnv& Other) { // someone else meanwhile
					Base::Write(Other["t.doc"].Browse(Docs), Other.Vals({{"name", "Changed"}}));
					Other.Commit();
				});
				CHECK_EQ(All[2].Related("doc_id").Get("name").AsStr(), std::string_view("Third"));   // it came with the one before it
				CHECK_EQ(All[0].Related("doc_id").Get("name").AsStr(), std::string_view("Changed")); // only those behind it do
			});
			AsSystem([&](FEnv& Env) { // the same of lists
				const FRecordset All = Env["t.doc"].Browse(Docs);
				CHECK_EQ(All[1].Related("line_ids").Get("amount").AsFloat(), 0.0);
				AsSystem([&](FEnv& Other)
				{
					Base::Write(Other["t.line"].Browse(Lines), Other.Vals({{"amount", 5.0}}));
					Other.Commit();
				});
				CHECK_EQ(All[2].Related("line_ids").Get("amount").AsFloat(), 0.0);
				CHECK_EQ(All[0].Related("line_ids").Get("amount").AsFloat(), 5.0);
			});
		});

		Run("links: a list brings the records of the lists behind it, and no number that none of them holds", [&]
		{
			Begin({"tdoc"});
			AsSystem([&](FEnv& Env)
			{
				constexpr size_t InEach = 4; // as much room as the cache takes to note one of them: a list let go too early is written over
				const std::vector<st_id> Docs = Env["t.doc"].CreateMany({Env.Vals({{"name", "First"}}), Env.Vals({{"name", "Second"}}), Env.Vals({{"name", "Third"}})}).Ids();
				std::vector<FVals> Rows;
				for (const st_id Doc : Docs)
				{
					for (size_t Index = 0; Index < InEach; ++Index)
					{
						Rows.push_back(Env.Vals({{"doc_id", FValue::Ref(Doc)}}));
					}
				}
				const std::vector<st_id> Lines = Env["t.line"].CreateMany(Rows).Ids();
				Env.Commit();
				AsSystem([&](FEnv& Fresh)
				{
					CHECK_EQ(Fresh["t.doc"].Browse(Docs)[0].Related("line_ids").Num(), InEach);
					CHECK_EQ(Core::CacheOf(Fresh["t.line"].Raw().cache)->Ids, Lines);
				});
			});
		});

		Run("counting stops where it is told to", [&]
		{
			Begin({"tsave"});
			AsSystem([&](FEnv& Env)
			{
				std::vector<FVals> Rows;
				Rows.reserve(30);
				for (int Index = 0; Index < 30; ++Index)
				{
					Rows.push_back(Env.Vals({{"number", Index % 2}}));
				}
				Env["t.value"].CreateMany(Rows);
				Env.Commit();
			});
			const auto Count = [](const FJsonDoc& In)
			{ return Post("/api/models/t.value/count", In).Body.at("count"); };
			CHECK_EQ(Count(FJsonDoc::object()), 30);
			CHECK_EQ(Count({{"limit", 7}}), 7);
			CHECK_EQ(Count({{"limit", 20}, {"domain", FJsonDoc::array({FJsonDoc::array({"number", "=", 1})})}}), 15);
			REFUSED("/api/models/t.value/count", R"({"limit": 0})", 400, "stop counting");
			REFUSED("/api/models/t.value/count", R"({"limit": -1})", 400, "stop counting");
			REFUSED("/api/models/t.value/count", R"({"limit": "9"})", 400, "stop counting");
		});
	}

	void ModelsSavingTestsEach()
	{
		SavingTests();
	}
} // namespace

extern const FArea ModelsSavingTests;
constinit const FArea ModelsSavingTests("saving", {&AppTsave}, ModelsSavingTestsEach);
