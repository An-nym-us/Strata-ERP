// What turns into what without a word: a text, a number, a yes or no and a record into a value and into a field, and what does not.
// Apps are written so (Order.State = "draft"); the two warnings about such turning are shown and do not stop the build, so it is held here.
#include "Harness.h"
#include "Strata/Host.h"
#include "Strata/Model.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

using namespace Strata;

struct FTTurned : TModel<FTTurned>
{
	STRATA_MODEL_CLASS(FTTurned)
	static constexpr auto _name = "t.turned";
	static constexpr auto _description = "Turned";

	FChar Name = Char("name");
	FBoolean Ready = Boolean("ready");
	FInteger Count = Integer("count");
	FFloat Weight = Float("weight");
	FDate Day = Date("day");
	FDatetime Moment = Datetime("moment");
	TMany2one<FTTurned> NextId = Many2one("next_id", "t.turned");
	FMany2many OtherIds = Many2many("other_ids", "t.turned").Relation("t_turned_other_rel", "one_id", "other_id");
};

STRATA_STATIC_APP(AppTturned, "tturned", "1.0", "")
{
	App.Register<FTTurned>();
}

namespace
{
	struct FNothing
	{
	};
	enum class EChoice : uint8_t
	{
		One
	};

	// Whether a value is made of each of these, and whether a field takes each: what is refused here does not compile in an app.
	template <class... Types>
	constexpr bool bNoValue = !(std::is_constructible_v<FValue, Types> || ...);
	template <class... Types>
	constexpr bool bValue = (std::is_convertible_v<Types, FValue> && ...);
	template <class FieldType, class... Types>
	constexpr bool bTakesNone = !(std::is_assignable_v<const FieldType&, Types> || ...);
	template <class FieldType, class... Types>
	constexpr bool bTakes = (std::is_assignable_v<const FieldType&, Types> && ...);
	template <class T, class OtherType>
	concept CIsSet = requires(FVals Vals, const FRecordset& Record, const TField<T>& Field, const OtherType& Value) { Vals.Set(Field, Value); Record.Set(Field, Value); };

	using FWritten = decltype("ab"); // a text written in the code

	// An address is no yes, and none is no text: C++ alone would make both.
	static_assert(bValue<bool, int, int64_t, double, const char*, char*, std::string, std::string_view, FDateValue, FDatetimeValue>);
	static_assert(bNoValue<std::nullptr_t, int*, const void*, const FNothing*, const FValue*, bool FNothing::*, void (*)(), const FRecordset*>);
	static_assert(bNoValue<FNothing, EChoice, std::vector<st_id>, FRecordset, const FMany2one&, const FMany2many&>); // records say how: Ref(), Ids()

	static_assert(bTakes<FBoolean, bool, const FBoolean&>);
	static_assert(bTakesNone<FBoolean, FWritten, const char*, std::string, std::string_view, std::nullptr_t, int*, const void*, FRecordset, FNothing, EChoice, FDateValue, const FChar&, const FMany2one&>);
	static_assert(bTakes<FChar, FWritten, const char*, std::string, std::string_view, const FChar&>);
	static_assert(bTakesNone<FChar, bool, int, double, std::nullptr_t, FRecordset, FDateValue, const FBoolean&, const FInteger&, const FMany2one&>);
	static_assert(bTakes<FInteger, int, int64_t> && bTakes<FFloat, int, double>);
	static_assert(bTakesNone<FInteger, const char*, std::string, std::nullptr_t, int*, FRecordset, EChoice, FDateValue, const FChar&, const FMany2one&>);
	static_assert(bTakesNone<FFloat, const char*, std::string, std::nullptr_t, double*, FRecordset, EChoice, FDateValue, const FChar&, const FMany2one&>);
	static_assert(bTakes<FDate, FDateValue> && bTakesNone<FDate, const char*, std::string, int, int64_t, bool, FDatetimeValue, FRecordset>);
	static_assert(bTakes<FMany2one, FRecordset, const FMany2one&> && bTakesNone<FMany2one, int, st_id, bool, const char*, std::nullptr_t, FValue, const FInteger&>); // a number is no record
	static_assert(bTakes<FMany2many, FRecordset> && bTakesNone<FMany2many, int, bool, const char*, std::nullptr_t, FValue, std::vector<st_id>>);

	static_assert(CIsSet<bool, bool> && !CIsSet<bool, FWritten> && !CIsSet<bool, const char*> && !CIsSet<bool, std::nullptr_t> && !CIsSet<bool, int*>);
	static_assert(CIsSet<std::string_view, FWritten> && CIsSet<std::string_view, std::string> && !CIsSet<std::string_view, std::nullptr_t> && !CIsSet<std::string_view, int>);
	static_assert(CIsSet<double, double> && !CIsSet<double, const char*> && !CIsSet<double, FRecordset>);

	uint32_t KindOf(const FValue& Value) noexcept // taken as an app gives one: turned on the way in
	{
		return Value.Raw.type;
	}

	void ConversionTests()
	{
		Run("turning: a text, a number, a yes or no, a day and a moment become a value of their own kind that holds them", []
		{
			CHECK_EQ(KindOf(true), uint32_t{ST_BOOL});
			CHECK_EQ(KindOf(1), uint32_t{ST_INT});
			CHECK_EQ(KindOf(int64_t{1}), uint32_t{ST_INT});
			CHECK_EQ(KindOf(1.0), uint32_t{ST_FLOAT});
			CHECK_EQ(KindOf("no"), uint32_t{ST_STR}); // not a yes
			CHECK_EQ(KindOf(std::string("no")), uint32_t{ST_STR});
			CHECK_EQ(KindOf(std::string_view()), uint32_t{ST_STR});
			CHECK_EQ(KindOf(FDateValue{3}), uint32_t{ST_DATE});
			CHECK_EQ(KindOf(FDatetimeValue{3}), uint32_t{ST_DATETIME});
			CHECK(KindOf({}) == ST_NULL && FValue().IsNull());

			CHECK(FValue(true).AsBool() && !FValue(false).AsBool() && FValue(true).AsInt() == 1);
			CHECK(FValue(INT64_MIN).AsInt() == INT64_MIN && FValue(INT64_MAX).AsInt() == INT64_MAX && FValue(-1).AsInt() == -1);
			CHECK_EQ(FValue(0.25).AsFloat(), 0.25);
			CHECK(FValue(0.25).AsBool() && FValue(0.25).AsInt() == 0);
			CHECK_EQ(std::string(FValue(std::string_view("a\0b", 3)).AsStr()), std::string("a\0b", 3));
			CHECK(FValue("").IsText() && FValue("").AsStr().empty() && !FValue("").IsNull());
			CHECK(FValue("1").AsInt() == 0 && !FValue("true").AsBool() && FValue(1).AsStr().empty()); // a text is no number, and the other way neither
			CHECK(FValue(FDateValue{3}).AsDate().Days == 3 && FValue(FDatetimeValue{3}).AsDatetime().Micros == 3);
			CHECK(FValue::Ref(7).Raw.type == ST_REF && FValue::Ref(7).AsInt() == 7);
		});

		Run("turning: a field takes a text, a number, a yes or no and a record as they are", []
		{
			CHECK(Fresh({"tturned"}));
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const auto All = Cast<FTTurned>(Env["t.turned"]);
			const FTTurned One = All.Create({{"name", "One"}, {"ready", true}, {"count", 2}, {"weight", 3}});
			const FTTurned Two = All.Create({{"name", std::string("Two")}, {"next_id", FValue::Ref(One.Id())}});
			CHECK(One.Name == "One" && One.Ready && One.Count == 2 && One.Weight == 3.0 && !One.NextId);
			CHECK(Two.Name == "Two" && !Two.Ready && Two.Count == 0 && Two.NextId.Id() == One.Id() && Two.OtherIds.IsEmpty());

			One.Name = std::string("Uno");
			One.Ready = false;
			constexpr int64_t Large = int64_t{1024} * 1024 * 1024 * 1024; // more than four bytes hold
			One.Count = Large;
			One.Weight = 1;
			One.Day = FDateValue{5};
			One.NextId = Two;
			One.OtherIds = One | Two;
			const std::string Name = One.Name;
			const FRecordset Next = One.NextId;
			CHECK(Name == "Uno" && !One.Ready && One.Count == Large && One.Weight == 1.0 && One.Day.Get().Days == 5);
			CHECK(Next.Id() == Two.Id() && One.OtherIds.Num() == 2);
			One.NextId = FRecordset(); // none empties it
			One.OtherIds = FRecordset();
			CHECK(!One.NextId && One.OtherIds.IsEmpty());
			CHECK_ERROR("expected one record of 't.turned', got 2", One.NextId = One | Two); // two are not one
			One.Ready = One.Count == Two.Count;
			CHECK(!One.Ready);
		});

		Run("turning: a day or moment worked out to lie past the year 9999, or before the first year, is the last or the first there is; a text of one is refused (936)", []
		{
			CHECK(Fresh({"tturned"}));
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset One = Base::Create(Env["t.turned"], Env.Vals({{"name", "One"}}));
			const auto Kept = [&](const char* Field, const FValue& Value)
			{
				Base::Write(One, Env.Vals({{Field, Value}}));
				Env.Commit();
				const auto Later = Host::NewEnv(); // as storage gives it back
				const FEnv Anew(Later.get());
				const FValue Read = Anew["t.turned"].Browse({One.Id()}).Get(Field);
				return Read.IsNull() ? std::string("none") : Read.Raw.type == ST_DATE ? Read.AsDate().ToString()
				                                                                      : Read.AsDatetime().ToString();
			};
			const FDatetimeValue Began = FDatetimeValue::Of(2026, 12, 31);
			const std::string Last = "9999-12-31 23:59:59.999999";
			CHECK_EQ(Kept("moment", FValue(Began.AddDays(9999999999.0))), Last);
			CHECK_EQ(Kept("moment", FValue(Began.AddDays(-9999999999.0))), "0001-01-01 00:00:00");
			CHECK_EQ(Kept("moment", FValue(FDatetimeValue::Of(10000, 1, 1))), Last); // one too many
			CHECK_EQ(Kept("moment", FValue(FDatetimeValue::Of(10000, 1, 1).AddSeconds(-1))), "9999-12-31 23:59:59");
			CHECK_EQ(Kept("moment", FValue(FDateValue{INT64_MAX})), "9999-12-31 00:00:00");
			CHECK_EQ(Kept("moment", FValue(FDateValue{INT64_MIN})), "0001-01-01 00:00:00");
			CHECK_EQ(Kept("day", FValue(FDatetimeValue{INT64_MIN})), "0001-01-01");
			CHECK_EQ(Kept("day", FValue(FDatetimeValue{INT64_MAX})), "9999-12-31");
			CHECK_EQ(Kept("day", FValue(FDateValue::Of(10000, 1, 1))), "9999-12-31");
			CHECK_EQ(Kept("day", FValue(FDateValue::Of(1, 1, 1) - 1)), "0001-01-01");
			CHECK_EQ(Kept("day", "0001-01-01") + Kept("moment", "0001-01-01 00:00:00"), "0001-01-010001-01-01 00:00:00");
			CHECK_ERROR("expects a date, like", Kept("day", "0000-12-31"));
			CHECK_ERROR("expects a date and time, like", Kept("moment", "0000-12-31 23:59:59"));
			// A number that is none is refused where it is written: every total over it would be none (567).
			for (const double None : {std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
			{
				CHECK_ERROR("expects a finite number", Base::Write(One, Env.Vals({{"weight", None}})));
			}
			Base::Write(One, Env.Vals({{"weight", std::numeric_limits<double>::max()}}));
			// Sought by a moment as far away, everything before it is found.
			Base::Write(One, Env.Vals({{"moment", FValue(Began)}}));
			CHECK_EQ(Base::Search(Env["t.turned"], FDomain{{.Field = "moment", .OperatorCode = ST_LE, .Value = FValue(Began.AddDays(1e300))}}).Num(), 1U);
		});
	}

	void ModelsConversionTestsEach()
	{
		ConversionTests();
	}
} // namespace

extern const FArea ModelsConversionTests;
constinit const FArea ModelsConversionTests("conversions", {&AppTturned}, ModelsConversionTestsEach);
