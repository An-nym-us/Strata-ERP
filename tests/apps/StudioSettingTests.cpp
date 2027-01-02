// Studio: the small settings of a screen, each on a screen people open: a second row of steps, where the messages stand, rows that are put
// in order by dragging, what is bold on a card, and what a table of numbers counts and opens.
#include "Harness.h"
#include "Strata/Server.h"
#include "StudioWorld.h"

#include <cstddef>
#include <string>

using namespace Strata;
using namespace StudioTests;

namespace
{
	void SettingTests()
	{
		Run("studio settings: a second row of steps, messages in a tab or off the form, a grip, bold words and counted records are taken, and elsewhere refused", []
		{
			const FStudioWorld World;
			const FJsonDoc Chatter = ElementAt("chatter");
			const FJsonDoc Steps = AddTo("group", "studio_steps", "after", ElementAt("header"));
			const FJsonDoc Policy = FieldAt("picking_policy");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({Steps, MoveTo(Policy, "inside", ElementAt("group", "studio_steps")), SetAttribute(Policy, "widget", "statusbar")}), 0, "", World.OrderForm), 1);

			const FJsonDoc Tab = AddTo("page", "studio_messages", "inside", ElementAt("notebook", "studio_messages_tabs"));
			const FJsonDoc InTab = FJsonDoc::array({AddTo("notebook", "studio_messages_tabs", "inside", ElementAt("sheet")), Tab, MoveTo(Chatter, "inside", ElementAt("page", "studio_messages"))});
			CHECK(Has(FStudioWorld::ScreenOf(World.Seller), "<chatter"));
			CHECK_EQ(World.Publish(World.Admin, InTab, 0), 1);
			const std::string Moved = FStudioWorld::ScreenOf(World.Seller);
			const size_t Tabs = Moved.find("studio_messages_tabs"); // another app has tabs there too
			CHECK(Tabs != std::string::npos);
			CHECK(Moved.find("<chatter") > Tabs && Moved.find("<chatter") < Moved.find("</notebook>", Tabs));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({FJsonDoc{{"do", "remove"}, {"what", Chatter}}}), 1), 2);
			CHECK(!Has(FStudioWorld::ScreenOf(World.Seller), "<chatter"));

			const auto Takes = [&](const char* View, const FJsonDoc& Change)
			{ CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({Change}), 0, "", FStudioWorld::ViewCalled(View)), 1); };
			Takes("sale.view_pricelist_list", SetAttribute(FieldAt("sequence"), "widget", "handle"));
			Takes("contacts.view_partner_kanban", SetAttribute(FieldAt("email"), "bold", "1"));
			Takes("sale.view_sale_order_pivot", SetAttribute(ElementAt("pivot"), "display_quantity", "1"));
			Takes("sale.view_sale_order_graph", SetAttribute(ElementAt("graph"), "disable_linking", "1"));

			const auto Refused = [&](const char* View, const FJsonDoc& Changes)
			{ CHECK_EQ(World.Keep(World.Admin, Changes.dump(), 0, FStudioWorld::ViewCalled(View)).Error(), std::string("This is no change Studio can make.")); };
			Refused("contacts.view_partner_list", FJsonDoc::array({SetAttribute(FieldAt("email"), "widget", "handle")}));
			Refused("contacts.view_partner_list", FJsonDoc::array({SetAttribute(FieldAt("email"), "bold", "1")}));
			Refused("sale.view_order_form", FJsonDoc::array({Steps, Steps}));
			Refused("sale.view_order_form", FJsonDoc::array({MoveTo(Chatter, "after", ElementAt("header"))}));
		});
	}

	void AppsStudioSettingTestsEach()
	{
		SettingTests();
	}
} // namespace

extern const FArea AppsStudioSettingTests;
constinit const FArea AppsStudioSettingTests("studio settings", {}, AppsStudioSettingTestsEach);
