// App dependencies: order, "after", versions, circles, and what a library was built against.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "access/Access.h"
#include "basics/Crypto.h"
#include "basics/KeptToTheEnd.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

using namespace Strata;

// The one method these apps' models have: which of them answers.
static constexpr TMethod<std::string_view()> Who{"t_who"};

STRATA_STATIC_APP(AppDq, "dq", "1.0", "=00000000000000aa")
{
	App.Model("d.q").Field("name", Char()).Method(Who, [](TCall<std::string_view()>&)
	{ return std::string_view("Q"); });
}
STRATA_STATIC_APP(AppDz, "dz", "1.0", "dq")
{
	App.Extend("d.q").Method(Who, [](TCall<std::string_view()>& Self)
	{ return Self.Env().Hold("Z>" + std::string(Self.Super())); });
}
STRATA_STATIC_APP(AppDa, "da", "1.0", "dq, after dz, after nowhere") // dz and nowhere are not needed
{
	App.Extend("d.q").Method(Who, [](TCall<std::string_view()>& Self)
	{ return Self.Env().Hold("A>" + std::string(Self.Super())); });
}
STRATA_STATIC_APP(AppDm, "dm", "1.0", "dq")
{
	App.Extend("d.q").Method(Who, [](TCall<std::string_view()>& Self)
	{ return Self.Env().Hold("M>" + std::string(Self.Super())); });
}
STRATA_EMPTY_APP(AppDcy1, "dcy1", "1.0", "dcy2")
STRATA_EMPTY_APP(AppDcy2, "dcy2", "1.0", "dcy1")
STRATA_EMPTY_APP(AppDcy3, "dcy3", "1.0", "dq, after dcy4") // a circle only once dcy4 is installed
STRATA_EMPTY_APP(AppDcy4, "dcy4", "1.0", "dcy3")
STRATA_EMPTY_APP(AppDmiss, "dmiss", "1.0", "nowhere")
// dlate has come to need dalong2, which needs dalong: a database from before has neither (see "installed along").
STRATA_STATIC_APP(AppDalong, "dalong", "1.0", "")
{
	App.Model("d.along").Field("name", Char());
	App.Data("data/friend.xml", R"(<odoo><record id="friend" model="res.partner"><field name="name">Along's friend</field></record></odoo>)");
	App.OnInstall([](FEnv Env)
	{ Base::Create(Env["d.along"], Env.Vals({{"name", "made when installed"}})); });
}
STRATA_EMPTY_APP(AppDalong2, "dalong2", "1.0", "dalong")
STRATA_EMPTY_APP(AppDlate, "dlate", "1.0", "dalong2")
STRATA_EMPTY_APP(AppDold, "dold", "1.0", "dq 1.5")
STRATA_EMPTY_APP(AppDmajor, "dmajor", "1.0", "dq 0.5")
STRATA_EMPTY_APP(AppDok, "dok", "1.0", "dq 1.0")
STRATA_EMPTY_APP(AppDbreak, "dbreak", "1.0", "dq @2.0:00000000000000aa") // built against another major version
STRATA_EMPTY_APP(AppDdrift, "ddrift", "1.0", "dq @1.0:00000000000000bb") // the same version, other headers
STRATA_EMPTY_APP(AppDqnew, "dqnew", "1.1", "=00000000000000ee")
STRATA_EMPTY_APP(AppDgrew, "dgrew", "1.0", "dqnew @1.0:00000000000000dd")      // the app it needs went on to 1.1
STRATA_EMPTY_APP(AppDahead, "dahead", "1.0", "dq @1.1:00000000000000aa")       // it saw a later dq than is mounted
STRATA_EMPTY_APP(AppDplain, "dplain", "1.0", "dq @1.0")                        // what it was built against has no fingerprint
STRATA_EMPTY_APP(AppDfaceless, "dfaceless", "1.0", "dz @1.0:00000000000000bb") // dz says none of itself
STRATA_EMPTY_APP(AppDsame, "dsame", "1.0", "dq 1.0 @1.0:00000000000000aa, =00000000000000cc")
// Dependencies written in ways Strata does not read.
STRATA_EMPTY_APP(AppDbad1, "dbad1", "1.0", "dq 1.x")
STRATA_EMPTY_APP(AppDbad2, "dbad2", "1.0", "Dq")
STRATA_EMPTY_APP(AppDbad3, "dbad3", "1.0", "dq, dq")
STRATA_EMPTY_APP(AppDbad4, "dbad4", "1.0", "dq @1.0:XYZ")
STRATA_EMPTY_APP(AppDbad5, "dbad5", "1.0", "after")
STRATA_EMPTY_APP(AppDbad6, "dbad6", "1.0", "dq 1.0 2.0")
STRATA_EMPTY_APP(AppDbad7, "dbad7", "1.0", "dbad7")
STRATA_EMPTY_APP(AppDbad8, "Dbad8", "1.0", "")
STRATA_EMPTY_APP(AppDbad9, "dbad9", "1.0", "dq @")
STRATA_EMPTY_APP(AppDbad10, "dbad10", "1.0", "dq, =")
STRATA_EMPTY_APP(AppDbad11, "dbad11", "1.0", "dq 99999999999999999999999999999999999.0")
STRATA_EMPTY_APP(AppDodd, "dodd", "1.0", " , dq  01.0 ,,") // empty entries, two spaces and a leading zero are fine
STRATA_EMPTY_APP(AppDbad12, "dbad12", "1.0-beta", "")      // the apps built against it could not say what they saw
STRATA_EMPTY_APP(AppDbad13, "dbad13", "1 0", "")

// Where only names decide besides methods and fields: an event, a record two apps give, two changes to one view.
STRATA_STATIC_APP(AppDv, "dv", "1.0", "")
{
	App.Model("d.v").Field("name", Char()).Field("x", Char()).Field("y", Char()).Field("z", Char());
	App.Data("data/dv.xml", R"(<odoo>
	<record id="view_v_form" model="ir.ui.view">
		<field name="name">d.v.form</field>
		<field name="model">d.v</field>
		<field name="arch" type="xml"><form><field name="name"/></form></field>
	</record>
	<record id="v_one" model="d.v"><field name="name">one</field></record>
</odoo>)");
}
namespace
{
	// What dvx, dvy and dvz each do to dv, `Field` naming which: a subscriber, a change to its form
	// that adds that field, a new name for its record (the field in capitals), a menu.
	void DvChanges(FApp& App, const std::string& Field)
	{
		static Core::TKeptToTheEnd<std::map<std::string, std::string>> const Files; // the bytes must outlive the app
		const std::string Upper = Ascii::Upper(Field);
		(*Files)[Field] = R"(<odoo>
	<record id="view_v_form_)" +
		                  Field + R"(" model="ir.ui.view">
		<field name="name">d.v.form.)" +
		                  Field + R"(</field>
		<field name="model">d.v</field>
		<field name="inherit_id" ref="dv.view_v_form"/>
		<field name="arch" type="xml"><field name="name" position="after"><field name=")" +
		                  Field + R"("/></field></field>
	</record>
	<record id="dv.v_one" model="d.v"><field name="name">)" +
		                  Upper + R"(</field></record>
	<menuitem id="menu_)" +
		                  Field + R"(" name=")" + Upper + R"( things"/>
</odoo>)";
		App.Subscribe("d.v.ping", [](FEnv, const FValue*, uint32_t) noexcept {});
		App.Data("data/dv" + Field + ".xml", (*Files)[Field]);
	}
} // namespace
STRATA_STATIC_APP(AppDvx, "dvx", "1.0", "dv")
{
	DvChanges(App, "x");
}
STRATA_STATIC_APP(AppDvy, "dvy", "1.0", "dv")
{
	DvChanges(App, "y");
}
STRATA_STATIC_APP(AppDvz, "dvz", "1.0", "dv, after dvx")
{
	DvChanges(App, "z");
}

namespace
{
	bool HasProblem(const std::vector<Host::FAppProblem>& Problems, Host::FAppProblem::EKind Kind, const std::string& App, std::string_view Part)
	{
		return std::ranges::any_of(Problems, [&](const Host::FAppProblem& Found) noexcept
		{ return Found.Kind == Kind && Found.App == App && Has(Found.Text, Part); });
	}
	std::vector<Host::FAppProblem> Problems(const std::string& Storage = "")
	{
		std::vector<Host::FAppProblem> Out;
		std::string ErrorText;
		if (!Host::CheckApps(Storage, Out, ErrorText))
		{
			std::cout << "    check: " << ErrorText << "\n";
		}
		return Out;
	}
	size_t Count(const std::vector<Host::FAppProblem>& Problems, Host::FAppProblem::EKind Kind)
	{
		return NumberAs<size_t>(std::ranges::count_if(Problems, [&](const Host::FAppProblem& Found) noexcept
		{ return Found.Kind == Kind; }));
	}
	std::string Choose(const std::string& Storage, const std::string& App, const std::string& Choice, FStrings* Changed = nullptr)
	{
		FStrings Done;
		std::string ErrorText;
		Host::ChooseForApp(Storage, App, Choice, Done, ErrorText);
		if (Changed != nullptr)
		{
			std::ranges::stable_sort(Done);
			*Changed = Done;
		}
		return ErrorText;
	}
	std::string WhoOfQ()
	{
		auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		return std::string(Who(Base::Create(Env["d.q"], Env.Vals({{"name", "x"}}))));
	}

	void DependencyTests()
	{
		Run("app dependencies are read as the library writes them, and refused when they are not", []
		{
			std::string ErrorText;
			for (st_entry_fn Bad : {&AppDbad1, &AppDbad2, &AppDbad3, &AppDbad4, &AppDbad5, &AppDbad6, &AppDbad7, &AppDbad9, &AppDbad10, &AppDbad11})
			{
				ErrorText.clear();
				CHECK(!Host::RegisterStatic(Bad, ErrorText) && Has(ErrorText, "its dependencies are not written as Strata reads them"));
			}
			CHECK(!Host::RegisterStatic(&AppDbad8, ErrorText) && Has(ErrorText, "its name 'Dbad8' is not lowercase letters"));
			// An app's own version too: the apps built against it carry it in their build notes.
			CHECK(!Host::RegisterStatic(&AppDbad12, ErrorText) && Has(ErrorText, "its version '1.0-beta' is not numbers and dots"));
			CHECK(!Host::RegisterStatic(&AppDbad13, ErrorText) && Has(ErrorText, "its version '1 0' is not numbers and dots"));
			for (const Host::FAppInfo& Info : Host::Apps())
			{
				CHECK(Info.Name.rfind("dbad", 0) != 0 && Info.Name != "Dbad8"); // nothing of them stays
				if (Info.Name == "dsame")
				{
					CHECK_EQ(Info.Needs, (FStrings{"dq 1.0 @1.0:00000000000000aa"}));
					CHECK_EQ(Info.Depends, (FStrings{"dq"}));
					CHECK_EQ(Info.Interface, std::string("00000000000000cc"));
				}
				if (Info.Name == "dodd")
				{
					CHECK_EQ(Info.Needs, (FStrings{"dq 01.0"}));
				}
				if (Info.Name == "da")
				{
					CHECK_EQ(Info.After, (FStrings{"dz", "nowhere"}));
					CHECK_EQ(Info.Depends, (FStrings{"dq"}));
				}
			}
		});

		Run("apps are set up after what they need, then by name; \"after\" counts only when that app is installed", []
		{
			CHECK(Fresh({"da"})); // after dz and after nowhere: neither is installed, neither is needed
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dq", "da"}));
			CHECK_EQ(WhoOfQ(), std::string("A>Q"));
			CHECK(Install({"dz"}));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dq", "dz", "da"})); // by name da would come first
			CHECK_EQ(Host::Chain("d.q", "t_who"), (FStrings{"da", "dz", "dq"}));
			CHECK_EQ(WhoOfQ(), std::string("A>Z>Q"));
			CHECK(Host::NameDecided().empty()); // dz before da is said by "after"
			CHECK(Fresh({"dz", "dm"}));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dq", "dm", "dz"}));
			CHECK_EQ(Host::NameDecided(), (FStrings{"d.q, method t_who: 'dm' comes before 'dz' only because of their names"}));
			CHECK(Fresh({"da", "dz", "dm"}));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dq", "dm", "dz", "da"}));
			CHECK_EQ(Host::NameDecided(), (FStrings{"d.q, method t_who: 'dm' comes before 'da' only because of their names",
			                                        "d.q, method t_who: 'dm' comes before 'dz' only because of their names"}));
		});

		Run("apps that depend on each other in a circle are refused, with the circle named", []
		{
			std::string Why;
			CHECK(Fresh({"dq"}));
			CHECK(!Install({"dcy1"}, &Why));
			CHECK(Has(Why, "app 'dcy1' depends on itself through other apps: dcy1 -> dcy2 -> dcy1"));
			CHECK(Install({"dcy3"})); // its "after" names an app that is not installed: no circle
			CHECK(!Install({"dcy4"}, &Why));
			CHECK(Has(Why, "app 'dcy3' depends on itself through other apps: dcy3 -> dcy4 -> dcy3"));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dq", "dcy3"})); // nothing changed
		});

		Run("a dependency that is missing, or at a version it does not take, is refused", []
		{
			std::string Why;
			CHECK(Fresh({"dq"}));
			CHECK(!Install({"dmiss"}, &Why) && Has(Why, "app 'dmiss' depends on 'nowhere', which is not mounted"));
			CHECK(!Install({"dold"}, &Why) && Has(Why, "app 'dold' needs dq 1.5 or newer, below 2.0, and dq 1.0 is mounted"));
			CHECK(!Install({"dmajor"}, &Why) && Has(Why, "app 'dmajor' needs dq 0.5 or newer, below 1.0, and dq 1.0 is mounted"));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dq"}));
			CHECK(Install({"dok", "dodd"}));
		});

		Run("a library built against another major version is refused; one built against other code of the same major warns", []
		{
			std::string Why;
			CHECK(Fresh({"dsame"}));
			CHECK(!HasProblem(Problems(), Host::FAppProblem::Warning, "dsame", "")); // built against the dq that is mounted
			CHECK(!Install({"dbreak"}, &Why));
			CHECK(Has(Why, "app 'dbreak' was built against dq 2.0 (headers 00000000000000aa), and dq 1.0 (headers 00000000000000aa) is mounted: a new major version"));
			CHECK(Install({"ddrift"}));
			const std::vector<Host::FAppProblem> Found = Problems();
			CHECK_EQ(Count(Found, Host::FAppProblem::Error), size_t{0});
			CHECK(Install({"dqnew", "dgrew"})); // built against an earlier version of the same major one: nothing to say
			CHECK(!HasProblem(Problems(), Host::FAppProblem::Warning, "dgrew", ""));
			CHECK(Install({"dplain", "dz", "dfaceless"})); // one fingerprint and none: nothing to compare
			CHECK(!HasProblem(Problems(), Host::FAppProblem::Warning, "dplain", "") && !HasProblem(Problems(), Host::FAppProblem::Warning, "dfaceless", ""));
			CHECK(Install({"dahead"}));
			CHECK(HasProblem(Problems(), Host::FAppProblem::Warning, "dahead", "was built against dq 1.1 (headers 00000000000000aa), and dq 1.0 (headers 00000000000000aa) is mounted"));
			CHECK(HasProblem(Found, Host::FAppProblem::Warning, "ddrift", "was built against dq 1.0 (headers 00000000000000bb), and dq 1.0 (headers 00000000000000aa) is mounted"));
			// With no database open there is none to check, as for every other call: refused, and nothing is opened in its place.
			std::string ErrorText;
			Host::Close(ErrorText);
			std::vector<Host::FAppProblem> None;
			CHECK(!Host::CheckApps("", None, ErrorText) && None.empty());
			CHECK(Has(ErrorText, "no database is open"));
			CHECK_ERROR("no database is open", Host::NewEnv());
			// Asked for, every mounted app is looked at as if all were installed.
			const std::vector<Host::FAppProblem> All = Host::CheckMountedApps();
			CHECK(HasProblem(All, Host::FAppProblem::Error, "dbreak", "a new major version"));
			CHECK(HasProblem(All, Host::FAppProblem::Error, "dcy1", "depends on itself"));
			CHECK(HasProblem(All, Host::FAppProblem::Error, "dmiss", "which is not mounted"));
			CHECK(HasProblem(All, Host::FAppProblem::Warning, "ddrift", "headers 00000000000000bb"));
		});

		// Stopping and starting again: the store keeps the list of installed apps and their versions.
		const std::string Storage = Program().Postgres.empty() ? std::string("memory:dependencies") : FreshSchema("deps");
		const auto Reopen = [&](std::string* Why = nullptr)
		{
			std::string ErrorText;
			Host::Close(ErrorText);
			ErrorText.clear();
			const bool bOk = Host::Open(Storage, ErrorText);
			if (Why)
			{
				*Why = ErrorText;
			}
			else if (!bOk)
			{
				std::cout << "    open: " << ErrorText << "\n";
			}
			return bOk;
		};
		const auto Shut = []
		{
			std::string ErrorText;
			Host::Close(ErrorText);
		};

		// A database with dq, ddrift (built against other headers of dq) and dz installed, closed again.
		const auto Prepare = [&]
		{
			CHECK(Reopen() && Install({"ddrift", "dz"}));
			Shut();
		};

		Run("at start: the admin runs a mismatch anyway, or switches an app off, and it holds across restarts", [&]
		{
			Prepare();
			CHECK(HasProblem(Problems(Storage), Host::FAppProblem::Warning, "ddrift", "rebuild it, run it anyway or switch it off"));
			FStrings Changed;
			CHECK(Has(Choose(Storage, "dq", "run anyway"), "app 'dq' was built against what is mounted now: there is nothing to accept"));
			CHECK(Has(Choose(Storage, "nope", "off"), "app 'nope' is not installed in this database"));
			CHECK(Has(Choose(Storage, "base", "off"), "the base app always runs"));
			CHECK(Has(Choose(Storage, "dz", "maybe"), "the choices are"));
			CHECK_EQ(Choose(Storage, "ddrift", "run anyway", &Changed), std::string());
			CHECK_EQ(Changed, (FStrings{"ddrift"}));
			std::vector<Host::FAppProblem> Found = Problems(Storage);
			CHECK(HasProblem(Found, Host::FAppProblem::Note, "ddrift", "runs anyway, as the admin chose"));
			CHECK(!HasProblem(Found, Host::FAppProblem::Warning, "ddrift", ""));
			CHECK(Reopen());
			CHECK(HasProblem(Problems(), Host::FAppProblem::Note, "ddrift", "runs anyway")); // the open database says the same
			CHECK(Has(Choose(Storage, "dz", "off"), "close the database first"));
			Shut();
			// Switching off dq takes what needs it along; their records stay.
			CHECK_EQ(Choose(Storage, "dq", "off", &Changed), std::string());
			CHECK_EQ(Changed, (FStrings{"ddrift", "dq", "dz"}));
			CHECK(Reopen());
			CHECK_EQ(Host::Installed(), (FStrings{"base"}));
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				CHECK_ERROR("no model 'd.q'", Env["d.q"]);
				CHECK(Base::Search(Env["ir.module.module"], FDomain{{"name", ST_EQ, "dq"}}).Get("state").AsStr() == "installed");
			}
			Found = Problems();
			CHECK(HasProblem(Found, Host::FAppProblem::Note, "dq", "switched off by the admin"));
			CHECK(HasProblem(Found, Host::FAppProblem::Note, "dz", "switched off by the admin"));
			std::string Why;
			CHECK(!Install({"dz"}, &Why) && Has(Why, "app 'dz' is switched off: bring it back with strata apps check --on dz"));
			Shut();
			// Switching dz on brings what it needs, and nothing else.
			CHECK_EQ(Choose(Storage, "dz", "on", &Changed), std::string());
			CHECK_EQ(Changed, (FStrings{"dq", "dz"}));
			CHECK(Reopen());
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dq", "dz"}));
			CHECK_EQ(WhoOfQ(), std::string("Z>Q"));
			CHECK(!Host::Uninstall("dq", Why) && Has(Why, "app 'dq' is still needed by")); // ddrift, switched off, still needs it
			Shut();
			CHECK_EQ(Choose(Storage, "ddrift", "on", &Changed), std::string());
			CHECK_EQ(Changed, (FStrings{"ddrift"}));
			CHECK(Reopen());
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dq", "ddrift", "dz"}));
			CHECK(HasProblem(Problems(), Host::FAppProblem::Warning, "ddrift", "headers 00000000000000bb")); // switching it off ended the "run anyway"
			// A "run anyway" holds for the mismatch it was given for, no other. Only the host writes it.
			const auto Accept = [](const char* What)
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const Core::FKeepingHostSettings AsTheHost;
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("strata.apps.ddrift", What);
				Env.Commit();
			};
			Accept("run anyway: dq 1.0:0000000000000099");
			CHECK(HasProblem(Problems(), Host::FAppProblem::Warning, "ddrift", "headers 00000000000000bb"));
			Accept("run anyway: dq 1.0:00000000000000aa");
			CHECK(HasProblem(Problems(), Host::FAppProblem::Note, "ddrift", "runs anyway"));
			Shut();
		});

		Run("at start: a missing, stale or older library, or a real break, keeps the database shut and every problem is listed", [&]
		{
			Prepare();
			std::string Why;
			CHECK(!Host::LoadApp(STRATA_FIXTURES_DIR "/oldabi" STRATA_LIB_EXT, Why));
			CHECK(Has(Why, "it was built for Strata interface v" + std::to_string(STRATA_ABI_OLDEST - 1) + ", this host speaks v" + std::to_string(STRATA_ABI_VERSION) + ": it has to be rebuilt for this one"));
			// A stale library is an error with no database too: installed, it keeps the database shut.
			CHECK(HasProblem(Host::CheckMountedApps(), Host::FAppProblem::Error, "oldabi", "it has to be rebuilt for this one"));
			const std::vector<std::string> Kept = Core::MakeStore(Storage)->LoadApps();
			std::set<std::string> Broken(Kept.begin(), Kept.end());
			Broken.insert({"ghost", "oldabi", "dbreak"});
			Core::MakeStore(Storage)->SaveApps(Broken);
			CHECK(!Reopen(&Why));
			CHECK(Has(Why, "the database was not opened, because of its apps:"));
			CHECK(Has(Why, "app 'ghost' is not mounted: no library for it was found"));
			CHECK(Has(Why, "app 'oldabi' is not mounted: its library was refused: "));
			CHECK(Has(Why, "it has to be rebuilt for this one"));
			CHECK(Has(Why, "app 'dbreak' was built against dq 2.0"));
			const std::vector<Host::FAppProblem> Found = Problems(Storage);
			CHECK_EQ(Count(Found, Host::FAppProblem::Error), size_t{3});
			CHECK(Has(Choose(Storage, "dbreak", "run anyway"), "A real break cannot be run anyway"));
			// Switched off, none of them keeps the database shut: an app whose library is lost for good can be
			// left out, and its records stay (the owner, 2026-12-11).
			CHECK(Has(Why, "open the database without the app: strata apps check --off ghost"));
			CHECK_EQ(Choose(Storage, "ghost", "off"), std::string());
			CHECK_EQ(Choose(Storage, "oldabi", "off"), std::string());
			CHECK_EQ(Choose(Storage, "dbreak", "off"), std::string());
			CHECK(Reopen());
			CHECK(HasProblem(Problems(), Host::FAppProblem::Note, "ghost", "no library for it was found. It is switched off, so the database opens without it"));
			CHECK(HasProblem(Problems(), Host::FAppProblem::Note, "oldabi", "It is switched off, so the database opens without it"));
			const std::vector<std::string> Still = Core::MakeStore(Storage)->LoadApps(); // and stays installed, for the day it is back
			CHECK(std::ranges::count(Still, "ghost") == 1);
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dq", "ddrift", "dz"}));
			Shut();
			Core::MakeStore(Storage)->SaveApps(std::set<std::string>(Kept.begin(), Kept.end()));
			// A library older than what the database was last set up with, switched off or not.
			const auto SetDqVersion = [&](const char* Version)
			{
				const std::unique_ptr<Core::IStore> Store = Core::MakeStore(Storage);
				Core::FStoreTerm Dq;
				Dq.Column = "name";
				Dq.OperatorCode = ST_EQ;
				Dq.Value = Core::FVal::OfStr("dq");
				Store->Update("ir_module_module", Store->Search("ir_module_module", {Dq}, {}), Core::FRow{{"latest_version", Core::FVal::OfStr(Version)}});
			};
			SetDqVersion("1.5");
			CHECK(!Reopen(&Why));
			CHECK(Has(Why, "app 'dq' is at version 1.0 in its library, older than the database, which has it at 1.5"));
			CHECK_EQ(Choose(Storage, "dq", "off"), std::string());
			CHECK(!Reopen(&Why));
			CHECK(Has(Why, "app 'dq' is at version 1.0 in its library, older than the database"));
			SetDqVersion("1.0"); // as if dq 1.5 had been mounted: the way back in is the right library
			CHECK(!HasProblem(Problems(Storage), Host::FAppProblem::Error, "dq", ""));
			CHECK_EQ(Choose(Storage, "dz", "on"), std::string());
			CHECK_EQ(Choose(Storage, "ddrift", "on"), std::string());
			CHECK(Reopen());
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dq", "ddrift", "dz"}));
			// A choice written by hand, without the apps that need it: they are kept out with it, and said so.
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const Core::FKeepingHostSettings AsTheHost;
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("strata.apps.dq", "off");
				Env.Commit();
			}
			CHECK(Reopen());
			CHECK_EQ(Host::Installed(), (FStrings{"base"}));
			const std::vector<Host::FAppProblem> Found2 = Problems();
			CHECK(HasProblem(Found2, Host::FAppProblem::Note, "dz", "app 'dz' is switched off too: it needs 'dq', which is switched off"));
			CHECK(HasProblem(Found2, Host::FAppProblem::Note, "ddrift", "switched off too"));
			Shut();
			FStrings Changed;
			CHECK_EQ(Choose(Storage, "dq", "on", &Changed), std::string());
			CHECK_EQ(Changed, (FStrings{"dq"}));
			CHECK(Reopen());
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dq", "ddrift", "dz"}));
			Shut();
		});

		Run("at start: an app whose classes cannot be put together keeps the database shut, and the check says so before", [&]
		{
			Prepare();
			// It was fine when it was installed, and was built anew with a stored total of records that are not its own parts.
			const std::vector<std::string> Kept = Core::MakeStore(Storage)->LoadApps();
			std::set<std::string> Broken(Kept.begin(), Kept.end());
			Broken.insert("trg58");
			Core::MakeStore(Storage)->SaveApps(Broken);
			const char* const Wrong = "'t.bad.total' is stored and worked out from 'child_ids.weight'";
			const std::vector<Host::FAppProblem> Found = Problems(Storage);
			CHECK(HasProblem(Found, Host::FAppProblem::Error, "", Wrong));
			CHECK_EQ(Count(Found, Host::FAppProblem::Error), size_t(1));
			std::string Why;
			CHECK(!Reopen(&Why) && Has(Why, Wrong));
			CHECK_EQ(Choose(Storage, "trg58", "off"), std::string());
			CHECK_EQ(Count(Problems(Storage), Host::FAppProblem::Error), size_t(0));
			CHECK(Reopen());
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dq", "ddrift", "dz"}));
			Shut();
			Core::MakeStore(Storage)->SaveApps(std::set<std::string>(Kept.begin(), Kept.end()));
		});

		Run("at start: an app that an installed one has come to need is installed along", [&]
		{
			CHECK(Reopen() && Install({"dlate"}));
			{ // as before a newer dlate came to need them: never installed
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				for (const char* Name : {"dalong", "dalong2"})
				{
					Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Name}}), Env.Vals({{"state", "uninstalled"}}));
				}
				Env.Commit();
			}
			Shut();
			const std::vector<std::string> Kept = Core::MakeStore(Storage)->LoadApps();
			std::set<std::string> Before(Kept.begin(), Kept.end());
			CHECK_EQ(Before.erase("dalong") + Before.erase("dalong2"), size_t{2});
			Core::MakeStore(Storage)->SaveApps(Before);
			CHECK(HasProblem(Problems(Storage), Host::FAppProblem::Note, "dalong", "app 'dalong' is installed along: 'dalong2' needs it"));
			CHECK(HasProblem(Problems(Storage), Host::FAppProblem::Note, "dalong2", "app 'dalong2' is installed along: 'dlate' needs it"));
			CHECK_EQ(Choose(Storage, "dlate", "off"), std::string()); // switched off, it needs nothing
			CHECK_EQ(Count(Problems(Storage), Host::FAppProblem::Note), size_t{1});
			CHECK_EQ(Choose(Storage, "dlate", "on"), std::string());
			CHECK(Reopen());
			CHECK_EQ(Host::Installed(), (FStrings{"base", "dalong", "dalong2", "dlate"}));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Base::SearchCount(Env["d.along"], FDomain()), 2); // set up once more, as a new app is
			}
			Shut();
			CHECK(Reopen()); // and from now on it is one of the installed ones
			CHECK(!HasProblem(Problems(), Host::FAppProblem::Note, "dalong", ""));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Base::SearchCount(Env["d.along"], FDomain()), 2);
			}
			Shut();
		});

		Run("apps: one is installed after the database server dropped every connection there was", [&]
		{
			CHECK(Reopen());
			{
				auto Handle = Host::NewEnv(); // one that waits in the pool afterwards
				const FEnv Env(Handle.get());
				CHECK_EQ(Base::SearchCount(Env["res.users"], FDomain()) > 0, true);
			}
			DropConnections(Storage);
			std::string Why;
			CHECK_EQ(Install({"dalong"}, &Why) ? "" : Why, std::string());
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Base::SearchCount(Env["d.along"], FDomain()), 1);
			}
			Shut();
		});

		Run("requests: after the database server dropped every connection that waited, each goes on as if nothing had happened", [&]
		{
			CHECK(Reopen());
			{
				auto One = Host::NewEnv();
				auto Two = Host::NewEnv();
				auto Three = Host::NewEnv(); // three that wait in the pool afterwards
				for (st_env* Each : {One.get(), Two.get(), Three.get()})
				{
					CHECK_EQ(Base::SearchCount(FEnv(Each)["res.users"], FDomain()) > 0, true);
				}
			}
			DropConnections(Storage);
			for (int Request = 0; Request < 4; ++Request)
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Base::Create(Env["res.partner"], Env.Vals({{"name", "After the restart"}}));
				Env.Commit();
				CHECK_EQ(Base::SearchCount(Env["res.partner"], FDomain{{"name", ST_EQ, "After the restart"}}), NumberAs<int64_t>(Request) + 1);
			}
			Shut();
		});

		Run("at start: an app whose removal stopped before its deletion was saved is installed as it was, and can be removed again (272)", [&]
		{
			CHECK(Reopen() && Install({"dalong"}));
			const auto State = [&]
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				return std::string(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "dalong"}}).Get("state").AsStr());
			};
			const auto Friends = [&]
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				return Base::SearchCount(Env["res.partner"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Along's friend"}}) + (Env.Ref("dalong.friend", false).IsEmpty() ? 0 : 10);
			};
			CHECK_EQ(State(), std::string("installed"));
			CHECK_EQ(Friends(), 11);
			Shut();
			// As a server leaves it that stopped after the list of apps was saved and before the deletion was.
			const std::vector<std::string> Kept = Core::MakeStore(Storage)->LoadApps();
			std::set<std::string> Without(Kept.begin(), Kept.end());
			CHECK_EQ(Without.erase("dalong"), size_t{1});
			Core::MakeStore(Storage)->SaveApps(Without);
			CHECK(Reopen());
			CHECK(Host::Installed() == (FStrings{"base", "dalong"}));
			CHECK_EQ(State(), std::string("installed"));
			CHECK_EQ(Friends(), 11); // what it brought along is there, once
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Base::SearchCount(Env["d.along"], FDomain{}), int64_t{1});
			}
			std::string ErrorText;
			CHECK(Host::Uninstall("dalong", ErrorText));
			CHECK_EQ(Host::Installed(), (FStrings{"base"}));
			CHECK_EQ(State(), std::string("uninstalled"));
			CHECK_EQ(Friends(), 0);
			Shut();
		});

		Run("at start: an app written down as installed whose setting-up was cut short is set up as a new one", [&]
		{
			CHECK(Reopen());
			Shut();
			// As a server leaves it that stopped after the list of apps was saved and before the app's data was.
			const std::vector<std::string> Kept = Core::MakeStore(Storage)->LoadApps();
			std::set<std::string> With(Kept.begin(), Kept.end());
			With.insert("dalong");
			Core::MakeStore(Storage)->SaveApps(With);
			CHECK(Reopen());
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Base::SearchCount(Env["d.along"], FDomain()), 1); // what its install makes
			}
			Shut();
			CHECK(Reopen()); // once, not at every start
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Base::SearchCount(Env["d.along"], FDomain()), 1);
			}
			Shut();
		});

		Run("at start: a library without the protections runs when the admin says so, for what it lacks, across restarts", [&]
		{
			Prepare();
			std::string Why;
			CHECK(!Host::LoadApp(STRATA_FIXTURES_DIR "/weak" STRATA_LIB_EXT, Why));
			CHECK(Has(Why, std::string("built without protections this server has (") + FirstLackedByWeak));
			CHECK(Has(Choose(Storage, "weak", "off"), "app 'weak' is not installed in this database"));
			const std::vector<std::string> Kept = Core::MakeStore(Storage)->LoadApps();
			std::set<std::string> With(Kept.begin(), Kept.end());
			With.insert({"contacts", "weak", "lost"});
			Core::MakeStore(Storage)->SaveApps(With);
			CHECK(Has(Choose(Storage, "lost", "run anyway"), "app 'lost' is not mounted: there is nothing to run"));
			CHECK_EQ(Choose(Storage, "lost", "off"), std::string());
			// A choice made when it lacked something else counts for nothing.
			const auto Store = Core::MakeStore(Storage);
			Store->Insert("ir_config_parameter", {{"key", Core::FVal::OfStr("strata.apps.weak")}, {"value", Core::FVal::OfStr("run without: something else")}});
			CHECK(HasProblem(Problems(Storage), Host::FAppProblem::Error, "weak", "built without protections this server has"));
			CHECK(!Reopen(&Why));
			FStrings Changed;
			CHECK_EQ(Choose(Storage, "weak", "run anyway", &Changed), std::string());
			CHECK_EQ(Changed, (FStrings{"weak"}));
			CHECK(HasProblem(Problems(Storage), Host::FAppProblem::Note, "weak", std::string("runs anyway, as the admin chose, though it was built without ") + FirstLackedByWeak));
			CHECK(Reopen());
			CHECK(std::ranges::count(Host::Installed(), "weak") == 1);
			// Asked for once more, or not allowed any more, it is refused; the one that runs is still the one that was accepted.
			Host::LoadOnlyListed("no such list");
			CHECK(!Host::LoadApp(STRATA_FIXTURES_DIR "/weak" STRATA_LIB_EXT, Why) && Has(Why, "there is no list"));
			Host::LoadOnlyListed("");
			CHECK(!Host::LoadApp(STRATA_FIXTURES_DIR "/weak" STRATA_LIB_EXT, Why) && Has(Why, "built without protections"));
			Shut();
			CHECK(HasProblem(Problems(Storage), Host::FAppProblem::Note, "weak", "runs anyway, as the admin chose"));
			CHECK(Has(Choose(Storage, "weak", "run anyway"), "there is nothing to accept"));
		});

		Run("at start: opening the database mounts the library without the protections that its admin accepted", [&]
		{
			CHECK(Reopen());
			Shut();
			Core::MakeStore(Storage)->SaveApps(std::set<std::string>{"base", "contacts", "weak"});
			std::string Why;
			CHECK(!Host::LoadApp(STRATA_FIXTURES_DIR "/weak" STRATA_LIB_EXT, Why));
			CHECK(!Reopen(&Why) && Has(Why, "built without protections this server has"));
			CHECK_EQ(Choose(Storage, "weak", "run anyway"), std::string());
			CHECK(Reopen()); // with nothing asked in between: "apps check" mounts it too
			CHECK(std::ranges::count(Host::Installed(), "weak") == 1);
			Shut();
		});

		Run("at start: a versioned weak library is accepted by its file name, as the web action names it", [&]
		{
			Prepare();
			const std::filesystem::path Folder = OwnTempPath("weakversion");
			std::filesystem::create_directories(Folder);
			std::filesystem::copy_file(std::filesystem::path(STRATA_FIXTURES_DIR) / ("weak" STRATA_LIB_EXT), Folder / ("weak-1.3" STRATA_LIB_EXT));
			FStrings Errors;
			CHECK(Host::MountDir(Folder.string(), Errors).empty());
			CHECK_EQ(Host::Refused().size(), size_t{1});
			CHECK_EQ(Host::Refused().at(0).Name, std::string("weak-1.3"));
			CHECK(Host::Refused().at(0).bWeak);
			// The file name says which installed app it is about.
			CHECK(Has(Choose(Storage, "weak-1.3", "run anyway"), "app 'weak' is not installed in this database"));
			const std::vector<std::string> Kept = Core::MakeStore(Storage)->LoadApps();
			std::set<std::string> With(Kept.begin(), Kept.end());
			With.insert({"contacts", "weak"});
			Core::MakeStore(Storage)->SaveApps(With);
			CHECK(HasProblem(Problems(Storage), Host::FAppProblem::Error, "weak", "built without protections this server has"));
			FStrings Changed;
			CHECK_EQ(Choose(Storage, "weak-1.3", "run anyway", &Changed), std::string());
			CHECK_EQ(Changed, (FStrings{"weak"}));
			CHECK(HasProblem(Problems(Storage), Host::FAppProblem::Note, "weak", std::string("runs anyway, as the admin chose, though it was built without ") + FirstLackedByWeak));
			CHECK(Reopen());
			CHECK(std::ranges::count(Host::Installed(), "weak") == 1);
			Shut();
			CHECK(Has(Choose(Storage, "weak-1.3", "run anyway"), "there is nothing to accept"));
			CHECK(Has(Choose(Storage, "weak", "run anyway"), "there is nothing to accept")); // the app's own name works too
			std::error_code Ignored;
			std::filesystem::remove_all(Folder, Ignored);
		});

		Run("at start: a versioned weak library's web choice is kept under its app's name", [&]
		{
			Prepare();
			const std::filesystem::path Folder = OwnTempPath("weakversion");
			std::filesystem::create_directories(Folder);
			std::filesystem::copy_file(std::filesystem::path(STRATA_FIXTURES_DIR) / ("weak" STRATA_LIB_EXT), Folder / ("weak-1.3" STRATA_LIB_EXT));
			FStrings Errors;
			CHECK(Host::MountDir(Folder.string(), Errors).empty());
			CHECK(Reopen());
			std::string Why;
			CHECK(Host::RunWeak("weak-1.3", Why));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Base::Search(Env["ir.config_parameter"], FDomain{{"key", ST_EQ, "strata.apps.weak"}}).Get("value").AsStr().substr(0, 31), ("run without: " + std::string(FirstLackedByWeak)).substr(0, 31));
			}
			CHECK(Host::Refused().empty());
			Shut();
			std::error_code Ignored;
			std::filesystem::remove_all(Folder, Ignored);
		});

		Run("libraries on disk: built against another contacts, or needing a newer one", [&]
		{
			std::string Why;
			CHECK(Host::LoadApp(STRATA_FIXTURES_DIR "/stalemajor" STRATA_LIB_EXT, Why));
			CHECK(Host::LoadApp(STRATA_FIXTURES_DIR "/staleheaders" STRATA_LIB_EXT, Why));
			CHECK(Host::LoadApp(STRATA_FIXTURES_DIR "/needsnewer" STRATA_LIB_EXT, Why));
			std::string Face;
			std::string StockVersion;
			for (const Host::FAppInfo& Info : Host::Apps())
			{
				Face = Info.Name == "contacts" ? Info.Interface : Face;
				StockVersion = Info.Name == "stock" ? Info.Version : StockVersion;
			}
			// The build's fingerprint, worked out again here as cmake/StrataApp.cmake does: SHA-256 of each
			// header's path in the app and contents, in its subfolders too, then of the fingerprints of the apps it builds on.
			const auto Fingerprint = [](const std::string& App, const std::string& Below)
			{
				const std::filesystem::path Folder = STRATA_SOURCE_DIR "/apps/" + App;
				std::vector<std::string> Headers;
				for (const auto& Entry : std::filesystem::recursive_directory_iterator(Folder))
				{
					if (Entry.path().extension() == ".h")
					{
						Headers.push_back(Entry.path().lexically_relative(Folder).generic_string());
					}
				}
				std::ranges::stable_sort(Headers);
				std::string Text;
				for (const std::string& Header : Headers)
				{
					std::ifstream const In(Folder / Header, std::ios::binary);
					std::stringstream Bytes;
					Bytes << In.rdbuf();
					Text += Header + ":" + Core::Crypto::Sha256Hex(Bytes.str()) + ";";
				}
				return Core::Crypto::Sha256Hex(Text + Below).substr(0, 16);
			};
			CHECK_EQ(Face, Fingerprint("contacts", "mail:" + Fingerprint("mail", "") + ";")); // the build gave it a fingerprint of its headers' contents
			// And the apps built on it saw the same: one on it alone, and one on another of them too.
			const std::string OnContacts = "contacts:" + Face + ";";
			const std::string StockFace = Fingerprint("stock", OnContacts);
			for (const Host::FAppInfo& Info : Host::Apps())
			{
				if (Info.Name == "loyalty")
				{
					CHECK_EQ(Info.Needs, (FStrings{"contacts @1.0:" + Face}));
					CHECK_EQ(Info.Interface, Fingerprint(Info.Name, OnContacts));
				}
				if (Info.Name == "sale")
				{
					CHECK_EQ(Info.Needs, (FStrings{"contacts @1.0:" + Face, std::string("stock @").append(StockVersion).append(":").append(StockFace)}));
					CHECK_EQ(Info.Interface, Fingerprint(Info.Name, std::string(OnContacts).append("stock:").append(StockFace).append(";")));
				}
			}
			CHECK(Fresh({"sale", "loyalty"}));
			const std::vector<Host::FAppProblem> Found = Problems();
			CHECK(!HasProblem(Found, Host::FAppProblem::Warning, "sale", "") && !HasProblem(Found, Host::FAppProblem::Warning, "loyalty", ""));
			CHECK_EQ(Count(Found, Host::FAppProblem::Error), size_t{0});
			CHECK_EQ(Host::NameDecided(), FStrings()); // loyalty says that it comes after sale
			CHECK(!Install({"stalemajor"}, &Why) && Has(Why, "app 'stalemajor' was built against contacts 0.9 (headers 00000000000000aa), and contacts 1.0 (headers " + Face + ") is mounted"));
			CHECK(!Install({"needsnewer"}, &Why) && Has(Why, "app 'needsnewer' needs contacts 1.5 or newer, below 2.0, and contacts 1.0 is mounted"));
			CHECK(Install({"staleheaders"}));
			CHECK(HasProblem(Problems(), Host::FAppProblem::Warning, "staleheaders", "was built against contacts 1.0 (headers 00000000000000bb)"));
		});

		Run("where only names decide: also an event, a record two apps give, and two changes to one view", []
		{
			const auto Form = []
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				return std::string(Base::GetView(Env["d.v"], 0, "form").Get("arch").AsStr()) + " " + std::string(Env.Ref("dv.v_one").Get("name").AsStr());
			};
			CHECK(Fresh({"dvx", "dvy"}));
			CHECK_EQ(Host::NameDecided(), (FStrings{"event d.v.ping: 'dvx' comes before 'dvy' only because of their names",
			                                        "record dv.v_one: 'dvx' comes before 'dvy' only because of their names, or which was installed or upgraded last",
			                                        "view dv.view_v_form: 'dvx' comes before 'dvy' only because their changes were made in that order (by their names, or which was installed first)"}));
			CHECK_EQ(Form(), std::string(R"(<form><field name="name"/><field name="y"/><field name="x"/></form> Y)"));
			CHECK(Fresh({"dvx", "dvz"})); // dvz names dvx in "after"
			CHECK(Host::NameDecided().empty());
			CHECK_EQ(Form(), std::string(R"(<form><field name="name"/><field name="z"/><field name="x"/></form> Z)"));
			// Installed one after the other, the view changes follow the order they were made in.
			CHECK(Fresh({"dvy"}));
			CHECK(Install({"dvx"}));
			const FStrings Spots = Host::NameDecided();
			CHECK(std::ranges::any_of(Spots, [](const std::string& Spot) noexcept
			{ return Has(Spot, "view dv.view_v_form: 'dvy' comes before 'dvx'"); }));
			CHECK_EQ(Form(), std::string(R"(<form><field name="name"/><field name="x"/><field name="y"/></form> X)"));
		});

		Run("a switched-off app shows nothing: its changes to other apps' screens, its menus and its records are out of sight until it is back", [&]
		{
			const std::string Shop = Program().Postgres.empty() ? std::string("memory:switchedoff") : FreshSchema("switchedoff");
			const auto Open = [&]
			{
				std::string ErrorText;
				Host::Close(ErrorText);
				ErrorText.clear();
				const bool bOk = Host::Open(Shop, ErrorText);
				if (!bOk)
				{
					std::cout << "    open: " << ErrorText << "\n";
				}
				return bOk;
			};
			// The contact form, every menu, and how many order sequences a search finds.
			const auto Seen = []
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				std::string Text(Base::GetView(Env["res.partner"], 0, "form").Get("arch").AsStr());
				const FRecordset Menus = Base::Search(Env["ir.ui.menu"], FDomain().OrderBy("id"));
				for (uint32_t Index = 0; Index < Menus.Num(); ++Index)
				{
					Text += " menu:" + std::string(Menus[Index].Get("name").AsStr());
				}
				return Text + " sequences:" + std::to_string(Base::Search(Env["ir.sequence"], FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = "sale.order"}}).Num());
			};
			CHECK(Open());
			CHECK(Install({"sale"}));
			const std::string On = Seen();
			CHECK(Has(On, "credit_limit") && Has(On, "menu:Orders") && Has(On, "menu:Sales") && Has(On, "sequences:1"));
			Shut();
			CHECK_EQ(Choose(Shop, "sale", "off"), std::string());
			CHECK(Open());
			const std::string Off = Seen();
			CHECK(!Has(Off, "credit_limit") && !Has(Off, "menu:Orders") && !Has(Off, "menu:Sales") && !Has(Off, "menu:Customers") && Has(Off, "sequences:0"));
			CHECK(Has(Off, "menu:Contacts")); // what the apps that run made stays
			// The row of a model that both extend belongs to the apps that run as well: it is found, and they can be set up again (956).
			const auto RowsOf = [](const char* Model)
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				return Base::Search(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}}).Num();
			};
			CHECK_EQ(RowsOf("res.partner"), 1U);
			CHECK_EQ(RowsOf("sale.order"), 0U);
			std::string ErrorText;
			CHECK(Host::Upgrade({"base"}, ErrorText));
			CHECK_EQ(ErrorText, std::string());
			Shut();
			CHECK_EQ(Choose(Shop, "sale", "on"), std::string());
			CHECK(Open());
			CHECK_EQ(Seen(), On); // the same records, back
			Shut();
		});
	}

	void MountingDependencyTestsEach()
	{
		DependencyTests();
	}
} // namespace

extern const FArea MountingDependencyTests;
constinit const FArea MountingDependencyTests("dependencies", {&AppDq, &AppDz, &AppDa, &AppDm, &AppDcy1, &AppDcy2, &AppDcy3, &AppDcy4, &AppDmiss, &AppDalong, &AppDalong2, &AppDlate, &AppDold, &AppDmajor, &AppDok, &AppDbreak, &AppDdrift, &AppDqnew, &AppDgrew, &AppDahead, &AppDplain, &AppDfaceless, &AppDsame, &AppDodd, &AppDv, &AppDvx, &AppDvy, &AppDvz}, MountingDependencyTestsEach);
