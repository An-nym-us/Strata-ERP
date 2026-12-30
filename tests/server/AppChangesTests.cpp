// Which app changes what (POST /api/apps/<app>/changes): the models of others an app extends, the methods it overrides in the
// order the apps' versions run, the apps that extend its own models, and the screens of others it changes with their anchors.
#include "worlds/MailWorld.h"
#include "Harness.h"
#include "Strata/Server.h"

#include "views/InheritedViews.h"

#include <algorithm>
#include <string>

using namespace Strata;

namespace
{
	FJsonDoc ChangesOf(const Server::FHeaders& Who, const std::string& App)
	{
		return AskAs(Who, "POST", "/api/apps/" + App + "/changes", FJsonDoc::object()).Body;
	}
	// The entry of `List` whose `Key` is `Value`, or null.
	FJsonDoc Entry(const FJsonDoc& List, const char* Key, const std::string& Value)
	{
		for (const FJsonDoc& One : List)
		{
			if (One[Key] == Value)
			{
				return One;
			}
		}
		return nullptr;
	}

	void AppChangesTests()
	{
		Run("app changes: what sale adds to a contact and which of its methods run before the contacts app's", []
		{
			FMailWorld const World;
			const FJsonDoc Sale = ChangesOf(World.AsAdmin, "sale");
			CHECK_EQ(Sale["app"], "sale");
			// The contact is the base app's; sale adds three fields to it and one more choice to a field of the contacts app.
			const FJsonDoc Partner = Entry(Sale["models"], "model", "res.partner");
			CHECK_EQ(Partner["made_by"], "base");
			CHECK_EQ(Entry(Partner["fields"], "name", "credit_limit"), ParseJson(R"({"name": "credit_limit", "added": true, "apps": ["sale"]})"));
			CHECK_EQ(Entry(Partner["fields"], "name", "kind"), ParseJson(R"({"name": "kind", "added": false, "apps": ["contacts", "sale"]})"));
			CHECK(Entry(Partner["fields"], "name", "t_remark").is_null() && Entry(Partner["fields"], "name", "name").is_null()); // thide's, base's
			// Its greeting runs first and calls the contacts app's; a method only one app has is not a change.
			CHECK_EQ(Entry(Partner["methods"], "name", "greeting")["apps"], ParseJson(R"(["sale", "contacts"])"));
			CHECK_EQ(Entry(Partner["methods"], "name", "write")["apps"][0], "sale");
			CHECK(Entry(Partner["methods"], "name", "sale_compute_revenue").is_null());
			for (const FJsonDoc& Method : Partner["methods"])
			{ // only those of which it has a version
				CHECK(std::ranges::find(Method["apps"], "sale") != Method["apps"].end());
			}
			// Its own models are not among those it changes; the apps that extend them are told of apart.
			CHECK(Entry(Sale["models"], "model", "sale.order").is_null());
			const FJsonDoc ByMail = Entry(Sale["changed_by"], "app", "tmail");
			CHECK(ByMail["model"] == "sale.order" && ByMail["made_by"] == "sale" && !Entry(ByMail["fields"], "name", "t_margin").is_null());
			FStrings ChangedBy;
			for (const FJsonDoc& One : Sale["changed_by"])
			{
				ChangedBy.push_back(One["app"].get<std::string>() + " " + One["model"].get<std::string>());
			}
			CHECK_EQ(ChangedBy, FStrings{"tmail sale.order"}); // not the mail app, whose thread an order is
			// The base app's contact is extended three times by thide: thide is told of once.
			const FJsonDoc Base = ChangesOf(World.AsAdmin, "base");
			CHECK(Base["models"].empty());
			CHECK_EQ(std::ranges::count_if(Base["changed_by"], [](const FJsonDoc& One)
			{ return One["app"] == "thide" && One["model"] == "res.partner"; }),
			         1);
			// The screens of the contacts app it changes, with what each change is anchored on: by name, or only by what it is.
			const FJsonDoc Form = Entry(Sale["screens"], "view", "sale.view_partner_form_sale");
			CHECK_EQ(Form, ParseJson(R"({"view": "sale.view_partner_form_sale", "changes": "contacts.view_partner_form", "model": "res.partner", "anchors": [
			{"at": "//div[@name='button_box']", "position": "inside", "named": true}, {"at": "//group[@name='contact']", "position": "inside", "named": true}, {"at": "//sheet", "position": "inside", "named": false}]})"));
			CHECK(Entry(Sale["screens"], "view", "sale.view_order_form").is_null()); // its own screen
			// Contacts is changed by sale, and changes the base app's contact.
			const FJsonDoc Contacts = ChangesOf(World.AsAdmin, "contacts");
			CHECK(!Entry(Contacts["models"], "model", "res.partner").is_null() && Contacts["screens"].empty());
			// Only administrators are told; to others there is no such path. An app that is not there has nothing to tell.
			CHECK_EQ(AskAs(World.AsSal, "POST", "/api/apps/sale/changes", FJsonDoc::object()).Status, 404);
			const FRemote Missing = AskAs(World.AsAdmin, "POST", "/api/apps/nowhere/changes", FJsonDoc::object());
			CHECK(Missing.Status == 422 && Has(Missing.Error(), "'nowhere' is not installed"));
			CHECK(Has(AskAs(World.AsAdmin, "POST", "/api/apps/loyalty/changes", FJsonDoc::object()).Error(), "'loyalty' is not installed")); // in the folder only
			CHECK_EQ(AskAs(World.AsAdmin, "POST", "/api/apps/changes", FJsonDoc::object()).Status, 404);
		});

		Run("app changes: an anchor is named only by a name or an id, never by its place", []
		{
			const auto Read = [](std::string_view Arch)
			{
				FStrings Out;
				for (const Core::FChangeAnchor& Anchor : Core::ChangeAnchors(Arch))
				{
					Out.push_back(Anchor.At + " " + Anchor.Position + (Anchor.bNamed ? " named" : ""));
				}
				return Out;
			};
			CHECK_EQ(Read(R"(<field name="email" position="replace" version="7"/>)"), (FStrings{"//field[@name='email'] replace named"}));
			CHECK_EQ(Read(R"(<data><group string="A" col="2"/><!-- a remark --><xpath expr="//page[@id='p']"/></data>)"), (FStrings{"//group[@string='A'][@col='2'] inside", "//page[@id='p'] inside named"}));
			CHECK_EQ(Read(R"(<data><xpath expr="//group[@name='a']/field[3]" position="after"/><xpath expr="//group[12]"/></data>)"), (FStrings{"//group[@name='a']/field[3] after", "//group[12] inside"}));
			CHECK_EQ(Read(R"(<data><xpath expr="//field[@name='a'][x]"/><xpath expr="//field[@name='b'][4"/><xpath expr="//field[@name='c'][]"/></data>)"),
			         (FStrings{"//field[@name='a'][x] inside named", "//field[@name='b'][4 inside named", "//field[@name='c'][] inside named"}));
			CHECK_EQ(Read("<data><field"), FStrings{});
			CHECK_EQ(Read("<data/>"), FStrings{});
			CHECK_EQ(Read(R"(<data>a word<xpath expr="//field[@name='d'][1=1]"/></data>)"), FStrings{"//field[@name='d'][1=1] inside named"}); // no place, and no text
		});
	}

	void ServerAppChangesTestsEach()
	{
		AppChangesTests();
	}
} // namespace

extern const FArea ServerAppChangesTests;
constinit const FArea ServerAppChangesTests("app changes", {}, ServerAppChangesTestsEach);
