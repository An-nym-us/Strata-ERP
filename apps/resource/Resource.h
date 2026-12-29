// Working hours, with Odoo's names: a calendar (resource.calendar) says which hours of which weekdays are worked and on whose
// clock, and when it is closed all the same. Other apps count with it: a promise to answer within eight working hours, say.
//   Cast<FResourceCalendar>(Team.Related("resource_calendar_id")).WorkingTime().After(Now(), 8.0)
#pragma once
#include "WorkingTime.h"

#include <Strata/BaseModels.h>

#include <tuple>

#define LOCTEXT_NAMESPACE "Resource"

namespace Resource
{
	// For the record rules of what is part of a calendar: those of the companies the user works in, and of none.
	inline Strata::FDomain OfSeenCalendar()
	{
		return Strata::FDomain{{.Field = "calendar_id.company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "calendar_id.company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}};
	}
} // namespace Resource

// The calendar: the hours of a week.
struct FResourceCalendar : Strata::TModel<FResourceCalendar>
{
	STRATA_MODEL_CLASS(FResourceCalendar)
	static constexpr auto _name = "resource.calendar";
	static constexpr auto _description = "Working Hours";
	static constexpr auto _order = "name, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").OnDelete(Strata::Cascade).Help("Empty: for every company.");
	Strata::FChar TimeZone = Char("tz").String("Time zone").Required().DefaultFrom("_default_tz").Help("On whose clock the hours are, such as America/Chicago.");
	Strata::FOne2many AttendanceIds = One2many("attendance_ids", "resource.calendar.attendance", "calendar_id").String("Hours");
	Strata::FOne2many LeaveIds = One2many("leave_ids", "resource.calendar.leaves", "calendar_id").String("Closed");
	Strata::FFloat HoursPerWeek = Float("hours_per_week").String("Hours per Week").Compute("_compute_hours_per_week").Depends({"attendance_ids.hour_from", "attendance_ids.hour_to", "attendance_ids.dayofweek"});

	Strata::FRecordRule CompanyRule = Rule("resource_calendar_comp_rule", LOCTEXT("RuleCalendar", "Working hours of the companies the user works in, and those of none"),
	                                       Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}})
	                                      .Global();

	// The clock of whoever makes it; for what the server makes by itself, the one of its own computer.
	STRATA_METHOD("_default_tz", DefaultTz)
	std::string_view DefaultTz_Implementation()
	{
		const std::string_view Theirs = Env().Context("tz").AsStr();
		return Theirs.empty() ? Env().Hold(std::string(std::chrono::current_zone()->name())) : Theirs;
	}

	STRATA_CONSTRAINS("_check_tz", CheckTz, "tz")
	void CheckTz_Implementation()
	{
		for (const FResourceCalendar& Calendar : *this)
		{
			try
			{
				std::ignore = Resource::FWorkingTime(Calendar.Get("tz").AsStr());
			}
			catch (const std::runtime_error&)
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("NoZone", "There is no time zone of the name \"{0}\"."), Calendar.Get("tz").AsStr()));
			}
		}
	}

	// What is worked in a week without closed days: hours that overlap count once.
	STRATA_METHOD("_compute_hours_per_week", ComputeHoursPerWeek)
	void ComputeHoursPerWeek_Implementation()
	{
		const Strata::FDatetimeValue Monday = Strata::FDatetimeValue::Of(2024, 1, 1);
		for (const FResourceCalendar& Calendar : *this)
		{
			Resource::FWorkingTime Week;
			Calendar.AddHoursTo(Week);
			Calendar.HoursPerWeek = Week.Between(Monday, Monday.AddSeconds(7.0 * 86400));
		}
	}

	// The hours and the closed times of this calendar; of none, every hour counts.
	[[nodiscard]] Resource::FWorkingTime WorkingTime() const
	{
		Resource::FWorkingTime Out(IsEmpty() ? std::string_view() : Get("tz").AsStr());
		if (!IsEmpty())
		{
			AddHoursTo(Out);
			// speed: every closed time there ever was is read; those of years ago need not be.
			for (const Strata::FRecordset&& Closed : Related("leave_ids"))
			{
				Out.AddClosed(Closed.Get("date_from").AsDatetime(), Closed.Get("date_to").AsDatetime());
			}
		}
		return Out;
	}

private:
	void AddHoursTo(Resource::FWorkingTime& Out) const
	{
		for (const Strata::FRecordset&& Hours : Related("attendance_ids"))
		{
			const std::string_view Day = Hours.Get("dayofweek").AsStr();
			if (!Day.empty() && Hours.Get("hour_to").AsFloat() > Hours.Get("hour_from").AsFloat()) // a line on the form can miss either
			{
				Out.AddHours(Day.front() - '0', Hours.Get("hour_from").AsFloat(), Hours.Get("hour_to").AsFloat());
			}
		}
	}
};

// One stretch of work on a weekday.
struct FResourceCalendarAttendance : Strata::TModel<FResourceCalendarAttendance>
{
	STRATA_MODEL_CLASS(FResourceCalendarAttendance)
	static constexpr auto _name = "resource.calendar.attendance";
	static constexpr auto _description = "Work Detail";
	static constexpr auto _order = "dayofweek, hour_from";
	static constexpr auto _rec_name = "dayofweek";

	Strata::FMany2one CalendarId = Many2one("calendar_id", "resource.calendar").String("Working Hours").Required().Index().OnDelete(Strata::Cascade);
	Strata::FRecordRule CompanyRule = Rule("resource_calendar_attendance_comp_rule", LOCTEXT("RuleAttendance", "Hours of the calendars the user sees"), Resource::OfSeenCalendar()).Global();
	Strata::FSelection Dayofweek = Selection("dayofweek", {{"0", "Monday"}, {"1", "Tuesday"}, {"2", "Wednesday"}, {"3", "Thursday"}, {"4", "Friday"}, {"5", "Saturday"}, {"6", "Sunday"}}).String("Day").Required().Default("0");
	Strata::FFloat HourFrom = Float("hour_from").String("From").Required().Default(8.0);
	Strata::FFloat HourTo = Float("hour_to").String("To").Required().Default(17.0);

	Strata::FConstraint InOrder = Check("check_hours", Strata::FDomain{{.Field = "hour_from", .OperatorCode = ST_GE, .Value = 0.0}, {.Field = "hour_from", .OperatorCode = ST_LT, .Value = 24.0}, {.Field = "hour_to", .OperatorCode = ST_GT, .Value = 0.0}, {.Field = "hour_to", .OperatorCode = ST_LE, .Value = 24.0}}, "Hours are from 0:00 to 24:00.");

	STRATA_CONSTRAINS("_check_order", CheckOrder, "hour_from", "hour_to")
	void CheckOrder_Implementation()
	{
		for (const FResourceCalendarAttendance& Hours : *this)
		{
			if (Hours.Get("hour_to").AsFloat() <= Hours.Get("hour_from").AsFloat())
			{
				throw Strata::FError(LOCTEXT("NoHours", "Work ends after it begins."));
			}
		}
	}
};

// A time nobody works, though the hours of the week say so: a holiday.
struct FResourceCalendarLeaves : Strata::TModel<FResourceCalendarLeaves>
{
	STRATA_MODEL_CLASS(FResourceCalendarLeaves)
	static constexpr auto _name = "resource.calendar.leaves";
	static constexpr auto _description = "Closed Days";
	static constexpr auto _order = "date_from desc, id desc";

	Strata::FChar Name = Char("name").String("Reason").Required();
	Strata::FMany2one CalendarId = Many2one("calendar_id", "resource.calendar").String("Working Hours").Required().Index().OnDelete(Strata::Cascade);
	Strata::FRecordRule CompanyRule = Rule("resource_calendar_leaves_comp_rule", LOCTEXT("RuleLeaves", "Closed days of the calendars the user sees"), Resource::OfSeenCalendar()).Global();
	Strata::FDatetime DateFrom = Datetime("date_from").String("From").Required();
	Strata::FDatetime DateTo = Datetime("date_to").String("To").Required();

	STRATA_CONSTRAINS("_check_dates", CheckDates, "date_from", "date_to")
	void CheckDates_Implementation()
	{
		for (const FResourceCalendarLeaves& Closed : *this)
		{
			if (Closed.Get("date_to").AsDatetime().Micros <= Closed.Get("date_from").AsDatetime().Micros)
			{
				throw Strata::FError(LOCTEXT("NoTime", "It is open again after it closed."));
			}
		}
	}
};

// Each company has its working hours.
struct FResourceCompany : Strata::TExtend<FResourceCompany, Strata::FResCompany>
{
	STRATA_MODEL_CLASS(FResourceCompany)
	static constexpr auto _inherit = "res.company";
	Strata::FMany2one ResourceCalendarId = Many2one("resource_calendar_id", "resource.calendar").String("Working Hours").OnDelete(Strata::Restrict).DefaultFrom("_default_resource_calendar");

	STRATA_METHOD("_default_resource_calendar", DefaultResourceCalendar)
	Strata::FValue DefaultResourceCalendar_Implementation()
	{
		const Strata::FRecordset Standard = Env().Sudo().Ref("resource.resource_calendar_std", false).Exists(); // it may be deleted
		return Standard.IsEmpty() ? Strata::FValue() : Strata::FValue::Ref(Standard.Id());
	}
};

#undef LOCTEXT_NAMESPACE
