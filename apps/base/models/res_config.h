// What an administrator chooses: the settings of the whole database and of each company.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// class ResConfigSettings(models.TransientModel):
	//     _name = 'res.config.settings'
	//
	// What an administrator can choose, one field per setting: an app adds its own with a class that
	// extends this one. Each is kept per company, or once for the whole database (ForDatabase), as a
	// row of ir.setting; the model itself holds no records. Env().Setting("<name>") reads one,
	// default_get gives a screen all of them, set_values keeps what was changed (src/settings/Settings.cpp).
	struct FResConfigSettings : TModel<FResConfigSettings>
	{
		STRATA_MODEL_CLASS(FResConfigSettings)
		static constexpr auto _name = "res.config.settings";
		static constexpr auto _description = "Settings";
		static constexpr auto _abstract = true;

		// Odoo turns these fields on by itself once there is a second company; here it is a choice (the owner, 2026-12-10).
		FBoolean MultiCompany = Boolean("group_multi_company").String("Multi-company").Help("Work in several companies: shows who works where, and which company a record belongs to.").Default(false).ForDatabase().ImpliedGroup("base.group_multi_company");
		FBoolean CompanyBranches = Boolean("group_company_branches").String("Branches").Help("A company can be a branch of another: it has what its parent company shares, uses its settings and rates where it has none of its own, and keeps its own records apart.").Default(false).ForDatabase().ImpliedGroup("base.group_company_branches");
		// Odoo's auth_password_policy.minlength. Never under 8, whatever is kept (Auth::MinPassword).
		FInteger PasswordMinlength = Integer("password_minlength").String("Shortest password").Help("How many characters a password has at the least. 8 or more.").Default(8).Required().ForDatabase().Replaces("auth_password_policy.minlength");
		FInteger SessionDays = Integer("session_days").String("Days a login lasts").Help("A login that is not used for this many days ends. Any use starts the count again.").Default(7).Required().ForDatabase();
		// Files one person has added and no record holds yet (src/server/ServerFiles.cpp); they go after a day (the owner, 2026-12-15).
		FInteger UnsavedFilesMb = Integer("unsaved_files_mb").String("Files not yet saved, per person (MB)").Help("How much one person may have added, printed or uploaded without saving it on a record. What is not saved goes after a day.").Default(10240).Required().ForDatabase();
		// A delete of more records than this goes on in the background, so many at a time (src/records/EnvDelete.cpp).
		FInteger DeleteAtOnce = Integer("delete_at_once").String("Records deleted in one go").Help("Deleting more records than this at once goes on in the background, this many at a time, while everybody works on. The records are gone at once all the same.").Default(10000).Required().ForDatabase();
		FSelection TwoFactorFor = Selection("two_factor_for", {{"nobody", "Nobody"}, {"administrators", "Administrators"}, {"everyone", "Everyone"}}).String("Two-factor login is required of").Help("They set it up at their next login and reach nothing else before. Anybody may switch it on for themselves.").Default("nobody").Required().ForDatabase();
		FMany2one FrontPageId = Many2one("front_page_id", "ir.module.module").String("Front page").Help("The app whose page is shown at the server's own address, to everybody. Without one it is this program. This program is always at the same address with /web behind it.").ForDatabase();
		// The home screen's background in each company: what everyone starts with, and whether all must keep it. Rock strata,
		// copper glow and dusk are pictures that come with the client (client/public/backgrounds).
		FSelection HomeBackground = Selection("home_background", {{"fluid", "Moving waves"}, {"plain", "Plain"}, {"strata", "Rock strata"}, {"copper_glow", "Copper glow"}, {"dusk", "Dusk"}, {"picture", "A picture of the company's"}}).String("Home screen background").Help("What the home screen shows behind the apps, unless a person picks something else.").Default("fluid").Required();
		FMany2one HomeBackgroundPictureId = Many2one("home_background_picture_id", "res.company.background").String("Picture").Help("One of the company's pictures, shown when the background is a picture.");
		FBoolean HomeBackgroundForced = Boolean("home_background_forced").String("The same for everyone").Help("Everyone in the company sees this background, whatever they picked for themselves.").Default(false);
		FBoolean LiveScreens = Boolean("live_screens").String("Live Screens").Help("What others save shows by itself on the screens that are open, within a few seconds, and a form shows who else has the record open.").Default(true).ForDatabase();
		// Set by the database manager in a copy (src/databases), so that nobody outside hears of it twice.
		FBoolean DatabaseSilent = Boolean("database_silent").String("A silent copy").Help("It sends no mail, fetches none and starts no scheduled actions. For a copy of a database that others work in. When this is ended, the actions that are due and the letters written here go ahead. Letters and jobs that waited when the copy was made stay put aside, until somebody tries them again.").Default(false).ForDatabase();
		// How dates, times and numbers read for the company's people; each of them may choose their own.
		FSelection DateFormat = Selection("date_format", {{"mdy", "12/31/2026"}, {"dmy", "31/12/2026"}, {"dmy_dot", "31.12.2026"}, {"iso", "2026-12-31"}}).String("Dates").Default("mdy").Required();
		FSelection TimeFormat = Selection("time_format", {{"12", "02:05:37 PM"}, {"24", "14:05:37"}}).String("Times").Default("12").Required();
		FSelection NumberFormat = Selection("number_format", {{"comma_dot", "1,000.00"}, {"dot_comma", "1.000,00"}, {"space_comma", "1 000,00"}, {"apostrophe_dot", "1'000.00"}}).String("Numbers").Default("comma_dot").Required();
	};

} // namespace Strata
