// Studio: what is hidden from a role is not there for who holds it, and once that role is not the one it was said of any more, it is there
// for administrators alone.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "StudioWorld.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <string>

using namespace Strata;
using namespace StudioTests;

namespace
{
	// Hides an element from a role, by its number; the key is only for words.
	FJsonDoc HideFor(const FJsonDoc& What, st_id Role, const std::string& Key)
	{
		return KeepTo(What, {"studio.not." + std::to_string(Role) + "." + Key});
	}

	st_id RoleNumber(const char* Key)
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{ Out = Env.Ref(Key).Id(); });
		return Out;
	}

	void HiddenTests()
	{
		Run("studio hidden: a part hidden from a role is not there for who holds it, and is there for everybody else", []
		{
			const FStudioWorld World;
			const Server::FHeaders Cas = World.Colleague();
			const st_id Night = MakeNight();
			AsSystem([&](FEnv& Env)
			{
				GiveRole(Env, "sal", Night);
				Env.Commit();
			});
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({HideFor(FieldAt("phone"), Night, "own.night")}), 0), 1);
			CHECK_EQ(World.HiddenFrom(World.Seller), "phone ");
			CHECK_EQ(World.HiddenFrom(Cas), "");
			const std::string Layer = FStudioWorld::OnlyLayer().Arch;
			CHECK(Has(Layer, "!own.night") && !Has(Layer, "studio.not."));
			CHECK(!Has(FStudioWorld::ScreenOf(Cas), "own.night"));
			// Who cannot save without it is told by the role's name.
			const FJsonDoc Needs = World.Told("needed_by", FJsonDoc::array({HideFor(FieldAt("partner_id"), Night, "own.night")}), World.OrderForm);
			CHECK_EQ(Needs.at(0).at("not_roles"), FJsonDoc::array({"Night shift"}));
			CHECK_EQ(Needs.at(0).at("stops"), false);
			// Two things in one list, a word that is not whole, and roles that say nothing of one person.
			const std::string Word = "studio.not." + std::to_string(Night) + ".own.night";
			for (const FStrings& Roles : {FStrings{"base.group_system", Word}, FStrings{"studio.not.own.night"}, FStrings{"studio.not.0" + std::to_string(Night) + ".own.night"}})
			{
				CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({KeepTo(FieldAt("vat"), Roles)}).dump(), 1).Error(), std::string("This is no change Studio can make."));
			}
			CHECK(Has(World.Keep(World.Admin, FJsonDoc::array({HideFor(FieldAt("vat"), RoleNumber("base.group_user"), "base.group_user")}).dump(), 1).Error(), "so nobody would see this. Hide it instead."));
			CHECK(Has(World.Keep(World.Admin, FJsonDoc::array({HideFor(FieldAt("vat"), RoleNumber("sale.group_product_pricelist"), "sale.group_product_pricelist")}).dump(), 1).Error(), "is a setting, so it cannot be hidden from them alone."));
		});

		Run("studio hidden: once the role is deleted only administrators see the part, and they are told once", []
		{
			const FStudioWorld World;
			const st_id Night = MakeNight();
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({HideFor(FieldAt("phone"), Night, "own.night")}), 0), 1);
			CHECK_EQ(World.HiddenFrom(World.Seller), "");
			FStudioWorld::TakeAway("res.groups", Night);
			CHECK_EQ(World.HiddenFrom(World.Seller), "phone ");
			CHECK_EQ(World.HiddenFrom(World.Ada), "");
			CHECK(!Has(FStudioWorld::OnlyLayer().Arch, "own.night"));
			const std::string Told = Notices();
			CHECK(Has(Told, "To be safe only administrators see this now: Phone."));
			CHECK_EQ(Notices(), Told);
			// Somebody arranges something else: it stays closed.
			CHECK_EQ(World.Publish(World.Ada, FJsonDoc::array({SetAttribute(FieldAt("email"), "string", "Write to"), HideFor(FieldAt("phone"), Night, "own.night")}), 1), 2);
			CHECK_EQ(World.HiddenFrom(World.Seller), "phone ");
		});

		Run("studio hidden: a role that is there again with its app is another one, and the part stays closed until somebody says so", []
		{
			const FStudioWorld World;
			const Server::FHeaders Cas = World.Colleague();
			const char* const Key = "sale.group_sale_salesman";
			const st_id Before = RoleNumber(Key);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({HideFor(FieldAt("phone"), Before, Key)}), 0), 1);
			CHECK_EQ(World.HiddenFrom(World.Seller), "phone ");
			CHECK_EQ(World.HiddenFrom(Cas), "");
			std::string Why;
			CHECK(Host::Uninstall("sale", Why));
			CHECK_EQ(Why, std::string());
			CHECK_EQ(World.HiddenFrom(LogIn("cas", "cas's own password")), "phone ");
			CHECK(Install({"sale"}, &Why));
			CHECK_EQ(Why, std::string());
			const st_id After = RoleNumber(Key);
			CHECK(After != Before);
			CHECK_EQ(World.HiddenFrom(LogIn("cas", "cas's own password")), "phone "); // who has no role at all
			CHECK(!Has(FStudioWorld::OnlyLayer().Arch, Key));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({HideFor(FieldAt("phone"), After, Key)}), 1), 2);
			CHECK_EQ(World.HiddenFrom(LogIn("cas", "cas's own password")), "");
		});

		Run("studio hidden: the name an export gave a role closes the part when it goes, and the role itself is still there", []
		{
			const FStudioWorld World;
			st_id Early = 0, Named = 0;
			AsSystem([&](FEnv& Env)
			{
				Early = Base::Create(Env["res.groups"], Env.Vals({{"name", "Early shift"}})).Id();
				Named = Base::Create(Env["ir.model.data"], Env.Vals({{"module", "__export__"}, {"name", "early"}, {"model", "res.groups"}, {"res_id", Early}})).Id();
				Env.Commit();
			});
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({HideFor(FieldAt("phone"), Early, "__export__.early")}), 0), 1);
			CHECK_EQ(World.HiddenFrom(World.Seller), "");
			FStudioWorld::TakeAway("ir.model.data", Named);
			CHECK_EQ(World.HiddenFrom(World.Seller), "phone ");
			CHECK_EQ(World.HiddenFrom(World.Ada), "");
		});
	}

	void AppsStudioHiddenTestsEach()
	{
		HiddenTests();
	}
} // namespace

extern const FArea AppsStudioHiddenTests;
constinit const FArea AppsStudioHiddenTests("studio hidden", {}, AppsStudioHiddenTestsEach);
