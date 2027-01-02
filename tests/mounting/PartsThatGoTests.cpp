// What goes from the database with an app (FWhatGoes): what it declared, and not what somebody declared in this database's own
// records that only waits for it.
#include "Harness.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "mounting/PartsThatGo.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

STRATA_STATIC_APP(AppTgoshop, "tgoshop", "1.0", "")
{
	App.Model("t.goorder").Field("name", Char());
	App.Model("t.goremark").Abstract().Field("text", Char());
	App.Extend("res.partner").Field("shop_mark", Char()).Field("shop_picture", Many2one("ir.attachment"));
}
// Gives whoever takes from another app's mixin a list more, kept in a table of its own.
STRATA_STATIC_APP(AppTgomixes, "tgomixes", "1.0", "")
{
	App.Model("t.goevery").Abstract();
	App.Model("t.goline").Abstract().Field("text", Char());
}
STRATA_STATIC_APP(AppTgolists, "tgolists", "1.0", "tgomixes")
{
	App.Extend("t.goevery").Field("listed_ids", One2many("t.goline", "res_id").OwnTable());
}
// Stands for what people declared: the tests mark a copy of it so.
STRATA_STATIC_APP(AppTgomade, "tgomade", "1.0", "tgoshop,tgolists")
{
	App.Model("x_talked").Inherit("t.goevery").Field("name", Char());
	App.Model("x_bare").LogAccess(false).Field("order_id", Many2one("t.goorder").OnDelete(Cascade));
	App.Model("t.goshape").Abstract().Field("text", Char());
	App.Model("x_line").Field("under_id", Many2one("x_under").Required().OnDelete(Cascade)).Field("order_id", Many2one("t.goorder").Required().OnDelete(Cascade)); // each lives by the other, and the first by the shop's too
	App.Model("x_under").Attr("access_through", "line_id").Field("line_id", Many2one("x_line").Required());
	App.Model("x_visit").Field("name", Char()).Field("asked_id", Many2one("t.goorder").Required()).Field("remark_ids", One2many("t.goremark", "res_id").OwnTable()).Field("shape_ids", One2many("t.goshape", "res_id").OwnTable());
	App.Extend("t.goorder").Field("x_place", Char()).Field("x_shape_ids", One2many("t.goshape", "res_id").OwnTable());
	App.Extend("res.partner")
		.Field("x_note", Char())
		.Field("x_order", Many2one("t.goorder"))
		.Field("x_orders", Many2many("t.goorder").Relation("x_partner_order", "partner_id", "order_id"))
		.Field("x_visits", Many2many("x_visit").Relation("x_partner_visit", "partner_id", "visit_id"))
		.Field("x_about", Reference({{"t.goorder", "Order"}, {"res.partner", "Contact"}}))
		.Field("x_picture", Many2one("ir.attachment"));
}

namespace
{
	const Core::FAppDef& Mounted(const Core::FRegistry& All, const std::string& Name)
	{
		const auto Found = std::ranges::find(All.AllApps(), Name, &Core::FAppDef::Name);
		CHECK(Found != All.AllApps().end());
		return **Found;
	}

	// Has all parts of this copy of an app count as declared in records.
	void MarkDeclared(Core::FAppDef& App) noexcept
	{
		for (Core::FModelDef& Model : App.Models)
		{
			Model.App = &App;
			Model.bFromRecords = true;
		}
	}

	std::shared_ptr<Core::FRegistry> ClassesOf(const std::vector<const Core::FAppDef*>& Apps)
	{
		auto Made = std::make_shared<Core::FRegistry>();
		for (const Core::FAppDef* const App : Apps)
		{
			Made->AddApp(RequirePointed(App));
		}
		Made->Setup();
		return Made;
	}

	FStrings Named(const std::vector<std::pair<const Core::FModelClass*, const Core::FField*>>& Fields)
	{
		FStrings Out;
		for (const auto& [Model, Field] : Fields)
		{
			Out.push_back(Model->NameText + "." + Core::NameToText(Field->Name));
		}
		return Sorted(Out);
	}

	// The tables that go, and the columns of tables that stay; a list, a worked out field and what a user has from its contact are named too, and have none.
	FStrings Places(const Core::FWhatGoes& Goes)
	{
		const Core::FStoredParts Parts = Goes.Parts();
		FStrings Out = Parts.Tables;
		for (const auto& [Table, Column] : Parts.Columns)
		{
			Out.push_back(Table + "." + Column);
		}
		return Sorted(Out);
	}

	void MountingPartsThatGoTestsEach()
	{
		Run("what goes with an app: what was declared in records and only waits for it stays with all it holds", []
		{
			Begin({"tgomade"});
			const std::shared_ptr<Core::FRegistry> All = Core::MakeRegistry({"base", "tgoshop", "tgomixes", "tgolists", "tgomade"});
			const Core::FAppDef& Base = Mounted(*All, "base");
			const Core::FAppDef& Shop = Mounted(*All, "tgoshop");
			const Core::FAppDef& Mixes = Mounted(*All, "tgomixes");
			const Core::FAppDef& Lists = Mounted(*All, "tgolists");
			Core::FAppDef Made = Mounted(*All, "tgomade");
			MarkDeclared(Made);
			const std::shared_ptr<Core::FRegistry> With = ClassesOf({&Base, &Shop, &Mixes, &Lists, &Made});
			const std::shared_ptr<Core::FRegistry> Alone = ClassesOf({&Base, &Mixes, &Lists});
			const std::shared_ptr<Core::FRegistry> WithShop = ClassesOf({&Base, &Shop, &Mixes, &Lists});

			// The shop goes, and nothing of what was declared could be made without it: that alone takes nothing of it.
			const Core::FWhatGoes Goes(*With, *Alone, "tgoshop");
			CHECK_EQ(Sorted(Goes.ModelNames()), (FStrings{"t.goorder", "t.goorder.goshape", "x_line", "x_under", "x_visit.goremark"}));
			CHECK_EQ(Places(Goes), (FStrings{"res_partner.shop_mark", "res_partner.shop_picture", "res_partner.x_order", "res_partner.x_orders", "res_users.shop_mark", "res_users.shop_picture", "res_users.x_order", "res_users.x_orders", "t_goorder", "t_goorder_goshape", "x_bare.order_id", "x_line", "x_partner_order", "x_under", "x_visit.asked_id", "x_visit_goremark"}));
			CHECK_EQ(Named(Goes.FileFields()), FStrings{"res.partner.shop_picture"});

			// A model whose only field goes has its table still.
			Core::FAppDef Fewer = Made;
			for (Core::FModelDef& Model : Fewer.Models)
			{
				Model.App = &Fewer;
				if (Core::NameToText(Model.Name) == "x_bare")
				{
					Model.Fields.clear();
				}
			}
			const std::shared_ptr<Core::FRegistry> WithFewer = ClassesOf({&Base, &Shop, &Mixes, &Lists, &Fewer});
			CHECK_EQ(Places(Core::FWhatGoes(*With, *WithFewer, "tgomade")), FStrings{"x_bare.order_id"});

			// The list one app gave another one's mixin goes with it, whoever takes from the mixin.
			const std::shared_ptr<Core::FRegistry> WithoutLists = ClassesOf({&Base, &Shop, &Mixes, &Made});
			const Core::FWhatGoes OfLists(*With, *WithoutLists, "tgolists");
			CHECK_EQ(OfLists.ModelNames(), FStrings{"x_talked.goline"});

			// Whoever declared them goes: they go, also from the models of others.
			const Core::FWhatGoes OfMade(*With, *WithShop, "tgomade");
			CHECK_EQ(Sorted(OfMade.ModelNames()), (FStrings{"t.goorder.goshape", "x_bare", "x_line", "x_talked", "x_talked.goline", "x_under", "x_visit", "x_visit.goremark", "x_visit.goshape"}));
			CHECK_EQ(Places(OfMade), (FStrings{"res_partner.x_about", "res_partner.x_note", "res_partner.x_order", "res_partner.x_orders", "res_partner.x_picture", "res_partner.x_visits", "res_users.x_about", "res_users.x_note", "res_users.x_order", "res_users.x_orders", "res_users.x_picture", "res_users.x_visits", "t_goorder.x_place", "t_goorder.x_shape_ids", "t_goorder_goshape", "x_bare", "x_line", "x_partner_order", "x_partner_visit", "x_talked", "x_talked_goline", "x_under", "x_visit", "x_visit_goremark", "x_visit_goshape"}));
			CHECK_EQ(Named(OfMade.FileFields()), FStrings{"res.partner.x_picture"});

			// The same parts in an app's code: what the classes that stay have no more is gone, whose ever it was.
			const Core::FWhatGoes OfCode(*All, *Alone, "tgoshop");
			CHECK_EQ(OfCode.ModelNames().size(), size_t{10});
			CHECK_EQ(Named(OfCode.FileFields()), (FStrings{"res.partner.shop_picture", "res.partner.x_picture"}));
			CHECK(std::ranges::count(Places(OfCode), "res_partner.x_note") == 1);
		});
	}
} // namespace

extern const FArea MountingPartsThatGoTests;
constinit const FArea MountingPartsThatGoTests("what goes with an app", {&AppTgoshop, &AppTgomixes, &AppTgolists, &AppTgomade}, MountingPartsThatGoTestsEach);
