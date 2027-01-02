// What Studio arranges in a search (apps/studio, Filters.h): the rules of an app's filter, lines between filters and filters by a date;
// and that what a link offers cannot be narrowed while the engine does not know of it.
#include "StudioWorld.h"
#include "Harness.h"

#include <string>

using namespace StudioTests;

namespace
{
	constexpr const char* NoChange = "This is no change Studio can make.";

	// What the server says to these changes of the search of orders: the search as it would be, or why not.
	std::string Looked(const FStudioWorld& World, const std::string& Changes)
	{
		const FRemote Got = FStudioWorld::Ask(World.Admin, "look", FJsonDoc::array({FStudioWorld::ViewCalled("sale.view_order_search"), Changes}));
		return Got.Status == 200 ? Got.Body["result"].get<std::string>() : Got.Error();
	}
	std::string RulesFor(const std::string& Filter)
	{
		return R"([{"do": "rules", "what": {"tag": "filter", "name": ")" + Filter + R"(", "nth": 1}, "conditions": [["state", "=", "sent"]]}])";
	}
	// A filter by a date behind the one for cancelled orders.
	std::string ByDay(const std::string& Field, const std::string& Months)
	{
		return R"([{"do": "add", "new": {"tag": "filter", "name": "studio_d", "date": ")" + Field + R"(", "months": )" + Months + R"(, "years": [-2, 0]}, "where": "after", "at": {"tag": "filter", "name": "cancelled", "nth": 1}}])";
	}

	void SearchTests()
	{
		Run("studio searches: the rules of an app's filter are written anew, and its name and words stay", []
		{
			const FStudioWorld World;
			CHECK(Has(Looked(World, RulesFor("confirmed")), R"(<filter name="confirmed" string="Sales Orders" domain="[('state', '=', 'sent')]")"));
			CHECK(Has(Looked(World, RulesFor("expired")), R"(<filter name="expired" string="Expired" domain="[('state', '=', 'sent')]")")); // it named today
			CHECK_EQ(Looked(World, RulesFor("by_customer")), std::string(NoChange));
			CHECK_EQ(Looked(World, RulesFor("nowhere")), std::string(NoChange));
		});

		Run("studio searches: a line stands between filters, and a filter goes by a day the records keep", []
		{
			const FStudioWorld World;
			CHECK(Has(Looked(World, R"([{"do": "add", "new": {"tag": "separator", "name": "studio_s1"}, "where": "after", "at": {"tag": "filter", "name": "draft", "nth": 1}}])"), R"(<separator name="studio_s1")"));
			CHECK_EQ(Looked(World, R"([{"do": "remove", "what": {"tag": "separator", "nth": 1}}])"), std::string(NoChange)); // one of an app's
			const std::string Dated = Looked(World, ByDay("date_order", "[-3, 1]"));
			for (const char* const Said : {R"(date="date_order")", R"(start_month="-3")", R"(end_month="1")", R"(start_year="-2")", R"(end_year="0")"})
			{
				CHECK(Has(Dated, Said));
			}
			CHECK_EQ(Looked(World, ByDay("state", "[-2, 0]")), std::string("'state' is no day these records keep."));
			for (const char* const Months : {"[1, 0]", "[-25, 0]", "[0, 25]", "[0]", "[0.5, 1]", "\"all\""})
			{
				CHECK_EQ(std::string(Months) + " " + Looked(World, ByDay("date_order", Months)), std::string(Months) + " " + NoChange);
			}
		});

		Run("studio searches: a window that starts with a filter is named, and what a link offers is not narrowed yet", []
		{
			const FStudioWorld World;
			const FRemote Told = FStudioWorld::Ask(World.Admin, "filters_at_start", FJsonDoc::array({FStudioWorld::ViewCalled("sale.view_order_search")}));
			CHECK_EQ(Told.Error(), std::string());
			CHECK(Has(Told.Body["result"].get<std::string>(), R"("filter":"draft")"));
			const FJsonDoc Limit = FJsonDoc::parse(R"([{"do": "limit", "what": {"tag": "field", "name": "partner_id", "nth": 1}, "conditions": [["name", "ilike", "a"]]}])");
			CHECK_EQ(FStudioWorld::Ask(World.Admin, "look", FJsonDoc::array({World.OrderForm, Limit.dump()})).Error(), std::string("Limits of links are not possible yet."));
		});
	}
} // namespace

extern const FArea AppsStudioSearchTests;
constinit const FArea AppsStudioSearchTests("studio searches", {}, SearchTests);
