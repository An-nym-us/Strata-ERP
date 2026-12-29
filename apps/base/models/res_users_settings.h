// What each user chooses for themselves.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// class ResUsersSettings(models.Model):
	//     _name = 'res.users.settings'
	//
	// What each user chooses for themselves: the same as res.config.settings, kept per user.
	struct FResUsersSettings : TModel<FResUsersSettings>
	{
		STRATA_MODEL_CLASS(FResUsersSettings)
		static constexpr auto _name = "res.users.settings";
		static constexpr auto _description = "User Settings";
		static constexpr auto _abstract = true;

		FSelection Theme = Selection("theme", {{"dark", "Dark"}, {"light", "Light"}}).String("Colours").Help("How the screens look, wherever you log in.").Default("dark").Required();
		// Empty: as the company has it (res.config.settings' date_format, time_format, number_format).
		FSelection OwnDateFormat = Selection("own_date_format", {{"mdy", "12/31/2026"}, {"dmy", "31/12/2026"}, {"dmy_dot", "31.12.2026"}, {"iso", "2026-12-31"}}).String("Dates").Help("Empty: as your company has it.");
		FSelection OwnTimeFormat = Selection("own_time_format", {{"12", "02:05:37 PM"}, {"24", "14:05:37"}}).String("Times").Help("Empty: as your company has it.");
		FSelection OwnNumberFormat = Selection("own_number_format", {{"comma_dot", "1,000.00"}, {"dot_comma", "1.000,00"}, {"space_comma", "1 000,00"}, {"apostrophe_dot", "1'000.00"}}).String("Numbers").Help("Empty: as your company has it.");
		// The home screen's background. Empty: as the company has it. The moving waves keep the key "fluid", and their
		// settings the names home_fluid_*, from when they were a fluid: both are stored.
		FSelection OwnHomeBackground = Selection("own_home_background", {{"fluid", "Moving waves"}, {"plain", "Plain"}, {"strata", "Rock strata"}, {"copper_glow", "Copper glow"}, {"dusk", "Dusk"}, {"picture", "A picture of the company's"}}).String("Home screen background").Help("Empty: as your company has it.");
		FMany2one OwnHomePictureId = Many2one("own_home_picture_id", "res.company.background").String("Picture").Help("One of your company's pictures.");
		FSelection HomeFluidColours = Selection("home_fluid_colours", {{"dreaming", "Dreaming City"}, {"copper", "Copper"}, {"ocean", "Ocean"}, {"aurora", "Aurora"}}).String("Wave colours").Default("dreaming").Required();
		FSelection HomeFluidSpeed = Selection("home_fluid_speed", {{"calm", "Calm"}, {"normal", "Normal"}, {"lively", "Lively"}}).String("Wave speed").Default("calm").Required();
		// The switch over a Gantt chart with links: off, only the record that is dragged moves.
		FBoolean GanttMovesWaiting = Boolean("gantt_moves_waiting").String("Move what waits along").Help("In a Gantt chart, what waits for something moves with it, each keeping its gap.").Default(true);
		FBoolean HomeFluidFollowsMouse = Boolean("home_fluid_follows_mouse").String("The waves follow the mouse").Default(false);
		// Odoo's res.users.tz: a name like America/Chicago. Empty: the clock of the browser.
		FChar TimeZone = Char("tz").String("Time zone").Help("Times are shown on this clock, such as America/Chicago. Empty: your browser's.");
	};

} // namespace Strata
