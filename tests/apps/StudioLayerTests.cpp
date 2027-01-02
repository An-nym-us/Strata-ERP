// Drafts and versions that were made before buttons could print, write and count: each change the tests of Studio make gives the same
// layer, letter for letter (StudioLayersBefore.h).
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "StudioLayersBefore.h"
#include "StudioWorld.h"

#include <cstddef>
#include <string>
#include <vector>

using namespace Strata;
using namespace StudioTests;

namespace
{
	// A document of orders that holds all the changes of paper are about.
	st_id MakePaper()
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{
			const std::string Arch = R"(<document string="Note"><title string="Order"/><p>First</p><p name="thanks">Second</p><field name="note"/><field name="amount"/><field name="date_order"/><field name="validity_date"/><field name="partner_id.create_date"/><field name="line_ids"><list><field name="name"/><field name="price"/></list></field></document>)";
			Out = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "an app's"}, {"model", "sale.order"}, {"type", "document"}, {"arch_db", Arch}})).Id();
			Env.Commit();
		});
		return Out;
	}

	// The layer of one change on the first of these screens that takes it, and why the last one did not where none does.
	std::string LayerAmong(const FStudioWorld& World, const std::vector<st_id>& Views, const std::string& Change)
	{
		std::string Out;
		for (const st_id View : Views)
		{
			const FRemote Got = FStudioWorld::Ask(World.Admin, "written", FJsonDoc::array({View, "[" + Change + "]"}));
			if (Got.Status == 200)
			{
				const std::string Written = Got.Body.at("result").get<std::string>();
				const FJsonDoc Layers = FJsonDoc::parse(Written);
				Out = Layers.at("studio").get<std::string>();
				break;
			}
			Out = "no screen takes it: " + Got.Error();
		}
		return Out;
	}

	void LayerTests()
	{
		Run("studio layers: every change there was gives the layer it gave", []
		{
			const FStudioWorld World;
			MakeNight(); // one of the changes keeps something to this role
			const std::vector<st_id> Papers{MakePaper()};
			const std::vector<st_id> Forms{World.Form, World.OrderForm};
			const std::string Orders = std::to_string(FStudioWorld::ViewCalled("sale.action_orders"));
			for (const FLayerBefore& One : LayersBefore)
			{
				const std::string Change = One.Change;
				std::string Layer = One.Layer;
				const std::string Opened = "{action}";
				if (const size_t At = Layer.find(Opened); At != std::string::npos)
				{
					Layer.replace(At, Opened.size(), Orders);
				}
				CHECK_EQ(Change + " " + LayerAmong(World, One.Kind == std::string("form") ? Forms : Papers, Change), Change + " <data>" + Layer + "</data>");
			}
		});
	}

	void AppsStudioLayerTestsEach()
	{
		LayerTests();
	}
} // namespace

extern const FArea AppsStudioLayerTests;
constinit const FArea AppsStudioLayerTests("studio layers", {}, AppsStudioLayerTestsEach);
