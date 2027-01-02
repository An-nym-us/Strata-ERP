// Working hours (apps/resource): when so many hours of work are over, and how many lie between two moments.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "resource/WorkingTime.h"

#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include <resource/Resource.h>

using namespace Strata;

namespace
{
	constexpr FDatetimeValue At(int Day, int Hour, int Minute = 0, int Month = 1) noexcept
	{
		return FDatetimeValue::Of(2024, Month, Day, Hour, Minute); // 1 January 2024 is a Monday
	}
	std::string End(const Resource::FWorkingTime& Time, FDatetimeValue From, double Hours)
	{
		const std::optional<FDatetimeValue> Out = Time.After(From, Hours);
		return Out ? Out->ToString() : "never";
	}
	// Monday to Friday, eight to twelve and one to five.
	Resource::FWorkingTime Office(std::string_view Zone = {})
	{
		Resource::FWorkingTime Out(Zone);
		for (int Day = 0; Day < 5; ++Day)
		{
			Out.AddHours(Day, 13, 17);
			Out.AddHours(Day, 8, 12);
		}
		return Out;
	}

	void ArithmeticTests()
	{
		Run("resource: working hours run over lunch, over night and over the weekend", []
		{
			const Resource::FWorkingTime Week = Office();
			CHECK_EQ(End(Week, At(1, 9), 2), "2024-01-01 11:00:00");
			CHECK_EQ(End(Week, At(1, 9), 3), "2024-01-01 12:00:00"); // to the end of a stretch, not to the beginning of the next
			CHECK_EQ(End(Week, At(1, 9), 4), "2024-01-01 14:00:00");
			CHECK_EQ(End(Week, At(1, 6), 1), "2024-01-01 09:00:00");
			CHECK_EQ(End(Week, At(1, 12, 30), 1), "2024-01-01 14:00:00");
			CHECK_EQ(End(Week, At(1, 16, 30), 1), "2024-01-02 08:30:00");
			CHECK_EQ(End(Week, At(5, 16), 2), "2024-01-08 09:00:00"); // Friday
			CHECK_EQ(End(Week, At(6, 10), 8), "2024-01-08 17:00:00"); // Saturday
			CHECK_EQ(End(Week, At(1, 8), 80), "2024-01-12 17:00:00");
			CHECK_EQ(End(Week, At(1, 9), 0), "2024-01-01 09:00:00");
			CHECK_EQ(End(Week, At(1, 6), 0), "2024-01-01 06:00:00"); // nothing to do is over at once, worked or not
			CHECK_EQ(End(Week, At(1, 9), 0.25), "2024-01-01 09:15:00");
			CHECK_EQ(End(Week, At(1, 9), 40.0 * 52 * 11), "never");
			const Resource::FWorkingTime Always; // every hour of every day
			CHECK_EQ(End(Always, At(1, 9), 24.0 * 366), "2025-01-01 09:00:00");
			for (const double Far : {24.0 * 366 * 1000 + 1, 2.6e9, 1e300, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
			{ // more than a moment can be away: never, not a day long gone (615)
				CHECK_EQ(End(Always, At(1, 9), Far), "never");
				CHECK_EQ(End(Week, At(1, 9), Far), "never");
			}
			CHECK_EQ(End(Week, At(1, 9), -1e300).substr(0, 5), "1021-");
		});
		Run("resource: how many hours are worked between two moments", []
		{
			const Resource::FWorkingTime Week = Office();
			CHECK_EQ(Week.Between(At(1, 8), At(1, 17)), 8.0);
			CHECK_EQ(Week.Between(At(1, 11), At(1, 12, 30)), 1.0);
			CHECK_EQ(Week.Between(At(1, 0), At(8, 0)), 40.0);
			CHECK_EQ(Week.Between(At(5, 16), At(8, 9)), 2.0);
			CHECK_EQ(Week.Between(At(6, 8), At(7, 20)), 0.0);
			CHECK_EQ(Week.Between(At(2, 9), At(2, 9)), 0.0);
			CHECK_EQ(Week.Between(At(2, 9), At(1, 9)), 0.0);
		});
		Run("resource: without hours, every hour counts", []
		{
			const Resource::FWorkingTime Always;
			CHECK_EQ(End(Always, At(6, 23), 2.5), "2024-01-07 01:30:00");
			CHECK_EQ(Always.Between(At(6, 0), At(7, 12)), 36.0);
			CHECK_EQ(Always.Between(At(7, 0), At(6, 0)), 0.0);
		});
		Run("resource: closed days are skipped, whole ones and parts", []
		{
			Resource::FWorkingTime Week = Office();
			Week.AddClosed(At(3, 0), At(4, 0));
			Week.AddClosed(At(2, 10), At(2, 11));
			Week.AddClosed(At(2, 10, 30), At(2, 11, 30)); // the two overlap
			CHECK_EQ(End(Week, At(2, 8), 2), "2024-01-02 10:00:00");
			CHECK_EQ(End(Week, At(2, 8), 2.5), "2024-01-02 12:00:00");
			CHECK_EQ(End(Week, At(2, 10, 45), 0.25), "2024-01-02 11:45:00");
			CHECK_EQ(End(Week, At(2, 16), 2), "2024-01-04 09:00:00");
			CHECK_EQ(Week.Between(At(1, 0), At(8, 0)), 40.0 - 8.0 - 1.5);
			Week.AddClosed(At(1, 12), At(1, 13)); // nobody works then anyway
			CHECK_EQ(Week.Between(At(1, 0), At(8, 0)), 40.0 - 8.0 - 1.5);
		});
		Run("resource: closed times are told in any order, and one may lie in another", []
		{
			Resource::FWorkingTime Week = Office();
			Week.AddClosed(At(2, 11), At(2, 11, 30));
			Week.AddClosed(At(2, 9), At(2, 10));
			CHECK_EQ(End(Week, At(2, 8), 2), "2024-01-02 11:00:00");
			CHECK_EQ(End(Week, At(2, 8), 2.5), "2024-01-02 12:00:00");
			CHECK_EQ(Week.Between(At(2, 8), At(2, 12)), 2.5);
			Week.AddClosed(At(4, 8), At(4, 16));
			Week.AddClosed(At(4, 9), At(4, 10)); // inside the one before
			CHECK_EQ(End(Week, At(4, 7), 1), "2024-01-04 17:00:00");
			CHECK_EQ(Week.Between(At(4, 0), At(5, 0)), 1.0);
			CHECK_EQ(Week.Between(At(4, 0), At(4, 9, 30)), 0.0);
		});
		Run("resource: hours are on the clock of the place, in summer and in winter", []
		{
			const Resource::FWorkingTime Week = Office("America/Chicago");
			CHECK_EQ(End(Week, At(2, 0), 1), "2024-01-02 15:00:00"); // still Monday evening there
			CHECK_EQ(End(Week, At(1, 0, 0, 7), 1), "2024-07-01 14:00:00");
			CHECK_EQ(End(Week, At(8, 22, 0, 3), 2), "2024-03-11 14:00:00"); // the clocks went forward on that Sunday
			CHECK_EQ(Week.Between(At(1, 0), At(8, 0)), 40.0 - 0.0);
		});
	}

	void RecordTests()
	{
		Run("resource: a calendar counts its hours and refuses what makes no sense", []
		{
			const FLoginWorld World(true, {"sale", "resource"});
			st_id Nights = 0;
			AsSystem([&Nights](FEnv& Env)
			{
				const FRecordset Standard = Env.Ref("resource.resource_calendar_std");
				CHECK_EQ(Standard.Get("hours_per_week").AsFloat(), 40.0);
				CHECK(!Standard.Get("tz").AsStr().empty());
				const FRecordset Main = Env.Ref("base.main_company");
				CHECK_EQ(Main.Related("resource_calendar_id").Id(), Standard.Id());
				CHECK_EQ(Base::Create(Env["res.company"], Env.Vals({{"name", "Another"}, {"currency_id", Main.Get("currency_id")}})).Related("resource_calendar_id").Id(), Standard.Id());
				const FContextScope Clock = Env.WithContext({{"tz", "Europe/Paris"}});
				CHECK_EQ(Base::Create(Env["resource.calendar"], Env.Vals({{"name", "Paris"}})).Get("tz").AsStr(), "Europe/Paris");
				Nights = Base::Create(Env["resource.calendar"], Env.Vals({{"name", "Nights"}, {"tz", "UTC"}})).Id();
				Env.Commit();
			});
			const auto Add = [Nights](FEnv& Env, const char* Day, double From, double To)
			{
				return Base::Create(Env["resource.calendar.attendance"], Env.Vals({{"calendar_id", FValue::Ref(Nights)}, {"dayofweek", Day}, {"hour_from", From}, {"hour_to", To}}));
			};
			const auto Close = [Nights](FEnv& Env, int From, int To)
			{
				return Base::Create(Env["resource.calendar.leaves"], Env.Vals({{"name", "Holiday"}, {"calendar_id", FValue::Ref(Nights)}, {"date_from", At(From, 0)}, {"date_to", At(To, 0)}}));
			};
			AsSystem([&](FEnv& Env)
			{
				Add(Env, "0", 22, 24);
				Add(Env, "0", 20, 23); // overlaps: an hour is worked once
				Close(Env, 1, 2);
				const FRecordset Own = Env["resource.calendar"].Browse({Nights});
				CHECK_EQ(Own.Get("hours_per_week").AsFloat(), 4.0);
				CHECK_EQ(End(Cast<FResourceCalendar>(Own).WorkingTime(), At(1, 0), 1), "2024-01-08 21:00:00");
				CHECK_EQ(End(Cast<FResourceCalendar>(Env["resource.calendar"].Browse(nullptr, 0)).WorkingTime(), At(1, 0), 1), "2024-01-01 01:00:00");
				Env.Commit();
			});
			// On the form a line is there before its hours are: until then it is not worked, and the week stays one without hours.
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const auto Typed = [&Admin](double From, double To, const FJsonDoc& Day = "1")
			{
				const FJsonDoc Line{{"dayofweek", Day}, {"hour_from", From}, {"hour_to", To}};
				return On(Admin, "resource.calendar", "onchange", {{"values", {{"tz", "UTC"}, {"attendance_ids", {{0, 0, Line}}}}}, {"field", "attendance_ids"}}).Body.at("value").at("hours_per_week");
			};
			CHECK_EQ(Typed(8, 12), 4.0);
			CHECK_EQ(Typed(8, 8), 168.0);
			CHECK_EQ(Typed(8, 7), 168.0);
			CHECK_EQ(Typed(8, 12, nullptr), 168.0);
			// Each refusal ends its work, so each has one of its own.
			AsSystem([&](FEnv& Env)
			{ CHECK_ERROR("Work ends after it begins", Add(Env, "1", 12, 12)); });
			AsSystem([&](FEnv& Env)
			{ CHECK_ERROR("0:00 to 24:00", Add(Env, "1", 12, 25)); });
			AsSystem([&](FEnv& Env)
			{ CHECK_ERROR("0:00 to 24:00", Add(Env, "1", -1, 2)); });
			AsSystem([&](FEnv& Env)
			{ CHECK_ERROR("after it closed", Close(Env, 3, 3)); });
			AsSystem([&](FEnv& Env)
			{ CHECK_ERROR("no time zone of the name", Base::Write(Env["resource.calendar"].Browse({Nights}), Env.Vals({{"tz", "Mars/Olympus"}}))); });
		});

		Run("resource: a new company has no working hours once the ones the app came with are deleted", []
		{
			const FLoginWorld World(false, {"sale", "resource"});
			AsSystem([](FEnv& Env)
			{
				const FRecordset Main = Env.Ref("base.main_company");
				Base::Write(Main, Env.Vals({{"resource_calendar_id", FValue()}}));
				Base::Unlink(Env.Ref("resource.resource_calendar_std"));
				CHECK(Base::Create(Env["res.company"], Env.Vals({{"name", "Late"}, {"currency_id", Main.Get("currency_id")}})).Related("resource_calendar_id").IsEmpty());
			});
		});

		Run("resource: the hours and closed days of another company are not for everybody to read", []
		{
			FLoginWorld const World(true, {"sale", "resource"});
			AsSystem([&](FEnv& Env)
			{
				const st_id South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", FValue::Ref(Env.Company().Related("currency_id").Id())}})).Id();
				const st_id Theirs = Base::Create(Env["resource.calendar"], Env.Vals({{"name", "South's"}, {"company_id", FValue::Ref(South)}})).Id();
				for (const st_id Calendar : {Theirs, Env.Ref("resource.resource_calendar_std").Id()})
				{
					Base::Create(Env["resource.calendar.leaves"], Env.Vals({{"name", "Holiday"}, {"calendar_id", FValue::Ref(Calendar)}, {"date_from", At(1, 0)}, {"date_to", At(2, 0)}}));
				}
				Base::Create(Env["resource.calendar.attendance"], Env.Vals({{"calendar_id", FValue::Ref(Theirs)}, {"dayofweek", "0"}, {"hour_from", 8.0}, {"hour_to", 9.0}}));
				Env.Commit();
			});
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			const FEnv Env(Handle.get());
			CHECK_EQ(Base::SearchCount(Env["resource.calendar"], FDomain()), 1);
			CHECK_EQ(Base::SearchCount(Env["resource.calendar.leaves"], FDomain()), 1);
			CHECK_EQ(Base::SearchCount(Env["resource.calendar.attendance"], FDomain{{"hour_to", ST_EQ, 9.0}}), 0);
		});
	}

	void AppsResourceTestsEach()
	{
		ArithmeticTests();
		RecordTests();
	}
} // namespace

extern const FArea AppsResourceTests;
constinit const FArea AppsResourceTests("resource", {}, AppsResourceTestsEach);
