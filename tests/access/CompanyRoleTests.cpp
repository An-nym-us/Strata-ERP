// Roles that count in chosen companies only (res.groups.limit): every record is held to the roles that count in its own
// company, and what belongs to no company to those that count in every company worked in.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "basics/Values.h"
#include "login/Sessions.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "sale/Sale.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

// Records whose company is told in every way there is. A depot's is its own, and no rule looks at it but to keep one
// from being deleted.
struct FTDepot : TModel<FTDepot>
{
	STRATA_MODEL_CLASS(FTDepot)
	static constexpr auto _name = "t.depot";
	static constexpr auto _description = "Depot";

	FChar Name = Char("name");
	FChar Remark = Char("remark");
	FMany2one CompanyId = Many2one("company_id", "res.company");

	FRecordRule Fixed = Rule("t_depot_fixed", NSLOCTEXT("TDepot", "Fixed", "Depots that are not fixed"), FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "fixed"}}).Global().Perms(EPerm::Unlink);

	STRATA_ONCHANGE("_onchange_depot_company", OnchangeCompany, "company_id")
	void OnchangeCompany_Implementation()
	{
		Remark = "moved";
	}
};

// A crate's is the one of the depot it is made of.
struct FTCrate : TModel<FTCrate>
{
	STRATA_MODEL_CLASS(FTCrate)
	static constexpr auto _name = "t.crate";
	static constexpr auto _description = "Crate";
	static constexpr std::pair _inherits{"t.depot", "depot_id"};

	FMany2one DepotId = Many2one("depot_id", "t.depot");
	FChar Label = Char("label");
};

// A stack's is worked out from its order and kept.
struct FTStack : TModel<FTStack>
{
	STRATA_MODEL_CLASS(FTStack)
	static constexpr auto _name = "t.stack";
	static constexpr auto _description = "Stack";

	FChar Name = Char("name");
	FMany2one OrderId = Many2one("order_id", "sale.order");
	FMany2one CompanyId = Many2one("company_id", "res.company").Related("order_id.company_id").Store();
};

// A load's is not kept, so the rule for everybody tells it: what else that rule looks at does not, nor does a role's rule.
struct FTLoad : TModel<FTLoad>
{
	STRATA_MODEL_CLASS(FTLoad)
	static constexpr auto _name = "t.load";
	static constexpr auto _description = "Load";

	FChar Name = Char("name");
	FInteger Size = Integer("size");
	FMany2one KeeperId = Many2one("keeper_id", "res.users");
	FMany2one OrderId = Many2one("order_id", "sale.order");
	FMany2one ForId = Many2one("for_id", "res.company");
	FMany2one CompanyId = Many2one("company_id", "res.company").Related("order_id.company_id");

	FRecordRule Meant = Rule("t_load_for", NSLOCTEXT("TDepot", "Meant", "Loads for the companies worked in"), FDomain{{.Field = "for_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}} || FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "unseen"}}).OnFor({"base.group_user"});
	FRecordRule Ours = Rule("t_load_ours", NSLOCTEXT("TDepot", "Ours", "Loads of the companies worked in"), FDomain{{.Field = "size", .OperatorCode = ST_EQ, .Value = int64_t{ST_ENVREF_COMPANIES}}} || FDomain{{.Field = "keeper_id", .OperatorCode = ST_EQ, .Value = Strata::UserId}} || FDomain{{.Field = "order_id.company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
};

// A seal has no company at all.
struct FTSeal : TModel<FTSeal>
{
	STRATA_MODEL_CLASS(FTSeal)
	static constexpr auto _name = "t.seal";
	static constexpr auto _description = "Seal";

	FChar Name = Char("name");

	FRecordRule Closed = Rule("t_seal_closed", NSLOCTEXT("TDepot", "Closed", "Closed seals"), FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "closed"}}).ForbidFor({"sale.group_sale_manager"});
};

STRATA_STATIC_APP(AppTdepot, "tdepot", "1.0", "sale")
{
	App.Register<FTDepot, FTCrate, FTStack, FTLoad, FTSeal>();
}

namespace
{
	// Ann works in two companies of three. She may look at orders in all of them and is the sales manager in the first.
	struct FLimitWorld : FLoginWorld
	{
		st_id West = 0, Far = 0, Ann = 0, Viewer = 0, Manager = 0, Limit = 0;
		st_id Here = 0, There = 0, HereLine = 0, ThereLine = 0; // an order of the first company, and one of the second, with a line each
		st_id OfHere = 0, OfBoth = 0, OfAll = 0;                // contacts: of the first company, of both, of every one

		explicit FLimitWorld(const FStrings& Apps = {"sale", "thide"}) noexcept(false)
			: FLoginWorld(true, Apps)
		{
			MultiCompany(true);
			AsSystem([&](FEnv& Env)
			{
				const auto Made = [&](const char* Name)
				{ return Base::Create(Env["res.company"], Env.Vals({{"name", Name}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id(); };
				West = Made("West");
				Far = Made("Far");
				Manager = Env.Ref("sale.group_sale_manager").Id();
				Viewer = Base::Create(Env["res.groups"], Env.Vals({{"name", "Viewer"}})).Id();
				for (const char* Model : {"sale.model_sale_order", "sale.model_sale_order_line", "base.model_res_partner"})
				{
					Base::Create(Env["ir.model.access"], Env.Vals({{"name", Model}, {"model_id", FValue::Ref(Env.Ref(Model).Id())}, {"group_id", FValue::Ref(Viewer)}, {"perm_read", true}}));
				}
				Ann = Base::Create(Env["res.users"], Env.Vals({{"name", "ann"}, {"login", "ann"}, {"password", SalPw}, {"group_ids", FValue::Ids({Viewer, Manager})}, {"company_id", FValue::Ref(Company)}, {"company_ids", FValue::Ids({Company, West})}})).Id();
				Limit = Base::Create(Env["res.groups.limit"], Env.Vals({{"user_id", FValue::Ref(Ann)}, {"group_id", FValue::Ref(Manager)}, {"company_ids", FValue::Ids({Company})}})).Id();
				const auto Order = [&](const char* Name, st_id Whose, st_id& Line)
				{
					const st_id Id = Base::Create(Env["sale.order"], Env.Vals({{"name", Name}, {"partner_id", FValue::Ref(Partner)}, {"user_id", FValue::Ref(Sam)}, {"company_id", FValue::Ref(Whose)}})).Id();
					Line = Base::Create(Env["sale.order.line"], Env.Vals({{"name", "line"}, {"order_id", FValue::Ref(Id)}, {"price", 5.0}})).Id();
					return Id;
				};
				Here = Order("O-here", Company, HereLine);
				There = Order("O-there", West, ThereLine);
				const auto Contact = [&](const char* Name, const std::vector<st_id>& Whose)
				{ return Base::Create(Env["res.partner"], Env.Vals({{"name", Name}, {"company_ids", FValue::Ids(Whose)}})).Id(); };
				OfHere = Contact("of here", {Company});
				OfBoth = Contact("of both", {Company, West});
				OfAll = Contact("of all", {});
				Env.Commit();
			});
		}
		FLimitWorld(const FLimitWorld&) = delete;
		FLimitWorld& operator=(const FLimitWorld&) = delete;
		FLimitWorld(FLimitWorld&&) = delete;
		FLimitWorld& operator=(FLimitWorld&&) = delete;
		~FLimitWorld() = default;
		// Runs `Body` as Ann working in these companies (none: in both of hers); nothing of it is kept.
		void AsAnn(const std::vector<st_id>& In, const std::function<void(FEnv&)>& Body) const
		{
			const Host::FEnvPtr Handle = Host::NewEnvAs(Ann);
			Core::WorkIn(Core::Owner(Handle.get()), In);
			FEnv Env(Handle.get());
			Body(Env);
		}
		// Lets both of Ann's roles look at these records, and the manager's do everything else with them.
		void Give(const std::vector<const char*>& Models) const
		{
			AsSystem([&](FEnv& Env)
			{
				for (const char* Model : Models)
				{
					for (const bool bAll : {false, true})
					{
						Base::Create(Env["ir.model.access"], Env.Vals({{"name", Model}, {"model_id", FValue::Ref(Env.Ref(Model).Id())}, {"group_id", FValue::Ref(bAll ? Manager : Viewer)}, {"perm_read", true}, {"perm_write", bAll}, {"perm_create", bAll}, {"perm_unlink", bAll}}));
					}
				}
				Env.Commit();
			});
		}
		// Changes the one line that limits Ann's role.
		void Change(std::initializer_list<std::pair<std::string_view, FValue>> Vals) const
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.groups.limit"].Browse({Limit}), Env.Vals(Vals));
				Env.Commit();
			});
		}
	};

	const char* const OutOfReach = "does not exist, or you may not";

	// Whether `Try` passes, leaving nothing behind; a refusal must be one of access.
	bool May(const FEnv& Env, const std::function<void()>& Try)
	{
		try
		{
			Env.Atomic([&]
			{
				Try();
				throw FError("taken back");
			});
		}
		catch (const FAccessError&)
		{
			return false;
		}
		catch (const FError& Problem)
		{
			CHECK_EQ(std::string(Problem.what()), std::string("taken back"));
		}
		return true;
	}
	bool MayWrite(FEnv& Env, const char* Model, st_id Id)
	{
		return May(Env, [&]
		{ Base::Write(Env[Model].Browse({Id}), Env.Vals({{"name", "changed"}})); });
	}

	void CompanyRoleTests()
	{
		Run("company roles: a role held in one company does nothing to the records of another", []
		{
			const FLimitWorld World;
			const auto Orders = [&](FEnv& Env)
			{ return Sorted(Base::Search(Env["sale.order"], FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids({World.Here, World.There})}}).Ids()); };
			World.AsAnn({}, [&](FEnv& Env)
			{
				const auto Make = [&](st_id Company)
				{ return May(Env, [&]
				  { Base::Create(Env["sale.order"], Env.Vals({{"name", "new"}, {"partner_id", FValue::Ref(World.Partner)}, {"company_id", FValue::Ref(Company)}})); }); };
				const auto Delete = [&](const char* Model, st_id Id)
				{ return May(Env, [&]
				  { Base::Unlink(Env[Model].Browse({Id})); }); };
				CHECK_EQ(Orders(Env), Sorted({World.Here, World.There})); // looked at in both
				CHECK_EQ(Env["sale.order"].Browse({World.There}).Get("name").AsStr(), std::string_view("O-there"));
				CHECK(MayWrite(Env, "sale.order", World.Here) && !MayWrite(Env, "sale.order", World.There));
				CHECK(Make(World.Company) && !Make(World.West));
				CHECK(Delete("sale.order", World.Here) && !Delete("sale.order", World.There));
				CHECK_ACCESS(OutOfReach, Base::Write(Env["sale.order"].Browse({World.Here, World.There}), Env.Vals({{"name", "both"}})));
				// A line is of its order's company, which the rule of the lines says.
				CHECK(MayWrite(Env, "sale.order.line", World.HereLine) && !MayWrite(Env, "sale.order.line", World.ThereLine));
				CHECK(Delete("sale.order.line", World.HereLine) && !Delete("sale.order.line", World.ThereLine));
				// Nor is a record moved there, or through what it belongs to.
				const auto Move = [&](const char* Model, st_id Id, const char* Field, st_id To)
				{ return May(Env, [&]
				  { Base::Write(Env[Model].Browse({Id}), Env.Vals({{Field, FValue::Ref(To)}})); }); };
				CHECK(!Move("sale.order", World.Here, "company_id", World.West) && Move("sale.order", World.Here, "company_id", World.Company));
				CHECK(!Move("sale.order.line", World.HereLine, "order_id", World.There));
				CHECK_ACCESS(OutOfReach, Base::Write(Env["sale.order"].Browse({World.Here}), Env.Vals({{"company_id", FValue::Ref(World.West)}}))); // with nobody there to undo it
				CHECK_EQ(Env["sale.order"].Browse({World.Here}).Related("company_id").Id(), World.Company);
			});
			World.AsAnn({World.Company}, [&](FEnv& Env)
			{
				CHECK_EQ(Orders(Env), std::vector<st_id>{World.Here});
				CHECK(MayWrite(Env, "sale.order", World.Here) && !MayWrite(Env, "sale.order", World.There));
			});
			World.AsAnn({World.West}, [&](FEnv& Env)
			{
				CHECK_EQ(Orders(Env), std::vector<st_id>{World.There});
				CHECK_ACCESS("you may not write", Base::Write(Env["sale.order"].Browse({World.There}), Env.Vals({{"name", "x"}})));
				CHECK_ACCESS("you may not create", Base::Create(Env["sale.order"], Env.Vals({{"name", "x"}})));
			});
		});

		Run("company roles: a record is of the company its model says, in whatever way it says it", []
		{
			const FLimitWorld World({"sale", "thide", "tdepot"});
			World.Give({"tdepot.model_t_depot", "tdepot.model_t_crate", "tdepot.model_t_stack", "tdepot.model_t_load", "thide.model_t_shared", "base.model_res_company", "sale.model_sale_order_activity"});
			struct FPair
			{
				const char *Model, *Field;
				st_id Ours = 0, Theirs = 0;
			};
			std::vector<FPair> Pairs;
			st_id Fixed = 0;
			st_id Activity = 0;
			AsSystem([&](FEnv& Env)
			{
				const auto Pair = [&](const char* Model, const char* Field, const std::function<FVals(bool)>& Values)
				{ Pairs.push_back({.Model = Model, .Field = Field, .Ours = Base::Create(Env[Model], Values(true)).Id(), .Theirs = Base::Create(Env[Model], Values(false)).Id()}); };
				const auto Whose = [&](bool bOurs) noexcept
				{ return FValue::Ref(bOurs ? World.Company : World.West); };
				const auto Order = [&](bool bOurs) noexcept
				{ return FValue::Ref(bOurs ? World.Here : World.There); };
				Pair("t.depot", "name", [&](bool bOurs)
				{ return Env.Vals({{"name", "depot"}, {"company_id", Whose(bOurs)}}); });
				Pair("t.crate", "label", [&](bool bOurs)
				{ return Env.Vals({{"name", "crate"}, {"company_id", Whose(bOurs)}}); });
				Pair("t.stack", "name", [&](bool bOurs)
				{ return Env.Vals({{"name", "stack"}, {"order_id", Order(bOurs)}}); });
				Pair("t.load", "name", [&](bool bOurs)
				{ return Env.Vals({{"name", "load"}, {"order_id", Order(bOurs)}, {"for_id", Whose(!bOurs)}}); });
				Pair("t.shared", "name", [&](bool bOurs)
				{ return Env.Vals({{"name", "shared"}, {"company_ids", FValue::Ids({bOurs ? World.Company : World.West})}}); });
				Fixed = Base::Create(Env["t.depot"], Env.Vals({{"name", "fixed"}, {"company_id", Whose(true)}})).Id();
				Activity = Base::Create(Env["sale.order.activity"], Env.Vals({{"res_id", FValue::Ref(World.Here)}, {"summary", "call"}, {"user_id", FValue::Ref(World.Ann)}})).Id();
				Env.Commit();
			});
			World.AsAnn({}, [&](FEnv& Env)
			{
				const auto Writes = [&](const char* Model, const char* Field, st_id Id, const FValue& Value)
				{ return May(Env, [&]
				  { Base::Write(Env[Model].Browse({Id}), Env.Vals({{Field, Value}})); }); };
				std::string Wrong;
				for (const FPair& One : Pairs)
				{
					Wrong += Writes(One.Model, One.Field, One.Ours, "changed") ? "" : std::string(One.Model) + " of ours refused ";
					Wrong += Writes(One.Model, One.Field, One.Theirs, "changed") ? std::string(One.Model) + " of theirs changed " : "";
					CHECK_EQ(Env[One.Model].Browse({One.Ours, One.Theirs}).Exists().Num(), 2U); // looked at in both
				}
				CHECK_EQ(Wrong, std::string());
				const FValue Dollars = FValue::Ref(Env.Ref("base.USD").Id());
				CHECK(Writes("res.company", "currency_id", World.Company, Dollars) && !Writes("res.company", "currency_id", World.West, Dollars));
				// What hangs on an order goes by the order, whatever rows its own model has.
				CHECK(Writes("sale.order.activity", "summary", Activity, "write"));
				// The system's part of somebody's work is held to nobody's roles.
				CHECK(MayWrite(Env, "sale.order", World.Here) && !MayWrite(Env, "sale.order", World.There));
				Base::Write(Env.Sudo()["sale.order"].Browse({World.There}), Env.Vals({{"name", "by the system"}}));
				// A rule about deleting hides nothing and keeps nothing from being changed.
				CHECK(Writes("t.depot", "remark", Fixed, "seen") && !May(Env, [&]
				{ Base::Unlink(Env["t.depot"].Browse({Fixed})); }));
				// A form is only asked when it is saved, also when what is filled in would move the record out of reach.
				const FRecordset Ours = Env["t.depot"].Browse({Pairs.at(0).Ours});
				CHECK_EQ(Base::Onchange(Ours, Env.Vals({{"company_id", FValue::Ref(World.West)}}), "company_id").Get("remark").AsStr(), std::string_view("moved"));
				CHECK(!Writes("t.depot", "company_id", Pairs.at(0).Ours, FValue::Ref(World.West)));
			});
		});

		Run("company roles: the rules of a role hold for what has no company wherever the role counts", []
		{
			const FLimitWorld World({"sale", "tdepot"});
			World.Give({"tdepot.model_t_seal"});
			st_id Open = 0;
			st_id Closed = 0;
			AsSystem([&](FEnv& Env)
			{
				Open = Base::Create(Env["t.seal"], Env.Vals({{"name", "open"}})).Id();
				Closed = Base::Create(Env["t.seal"], Env.Vals({{"name", "closed"}})).Id();
				Env.Commit();
			});
			const auto Seen = [&](const std::vector<st_id>& In)
			{
				std::vector<st_id> Out;
				World.AsAnn(In, [&](FEnv& Env)
				{ Out = Sorted(Base::Search(Env["t.seal"], FDomain()).Ids()); });
				return Out;
			};
			CHECK_EQ(Seen({World.Company}), std::vector<st_id>{Open});
			CHECK_EQ(Seen({World.West}), Sorted({Open, Closed}));
			CHECK_EQ(Seen({}), std::vector<st_id>{Open});
			// A rule that no app declares any more tells nobody's company either, and lets nothing through.
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.rule"], Env.Vals({{"name", "imported"}, {"model_id", FValue::Ref(Env.Ref("tdepot.model_t_seal").Id())}, {"global", true}}));
				Env.Commit();
			});
			CHECK(Seen({World.Company}).empty() && Seen({World.West}).empty());
		});

		Run("company roles: what belongs to no company asks for the role in every company worked in, and what belongs to several in each of them", []
		{
			const FLimitWorld World;
			const auto Writes = [&](const std::vector<st_id>& In)
			{
				std::string Out;
				World.AsAnn(In, [&](FEnv& Env)
				{
					for (const st_id Contact : {World.OfHere, World.OfBoth, World.OfAll})
					{
						Out += MayWrite(Env, "res.partner", Contact) ? "yes " : "no ";
					}
				});
				return Out;
			};
			CHECK_EQ(Writes({World.Company}), std::string("yes no yes "));
			CHECK_EQ(Writes({World.Company, World.West}), std::string("yes no no "));
			CHECK_EQ(Writes({World.West, World.Company}), std::string("yes no no "));
			CHECK_EQ(Writes({World.West}), std::string("no no no "));
			World.AsAnn({World.Company}, [&](FEnv& Env)
			{ CHECK(!May(Env, [&]
			  { Base::Write(Env["res.partner"].Browse({World.OfHere}), Env.Vals({{"company_ids", FValue::Ids({World.Company, World.West})}})); })); });
		});

		Run("company roles: fields, menus and buttons kept for a role go by the companies worked in", []
		{
			const FLimitWorld World;
			const auto Says = [&](const std::vector<st_id>& In)
			{
				std::string Out;
				World.AsAnn(In, [&](FEnv& Env)
				{
					Core::FEnv* const Own = Core::Owner(Env.Raw());
					const Core::FModelClass* const Partners = Own->ModelRegistry->Get(Core::MakePermanentName("res.partner"));
					const auto Shown = [&](const char* Field)
					{ return Core::FieldShown(Own, Partners, *Partners->FieldNamed(Core::MakePermanentName(Field))); };
					for (const bool bHolds : {Env.HasGroup("sale.group_sale_manager"), Env.Sudo().HasGroup("sale.group_sale_salesman"), Core::HoldsNamed(Own, {"sale.group_sale_manager"}), Core::HoldsNamed(Own, {"!sale.group_sale_manager"}), Core::HoldsAny(Own, {World.Manager}), Base::IsRoleHeldAnywhere(Env["res.groups"].Browse({World.Manager})), Shown("t_remark"), Shown("t_house")})
					{
						Out += bHolds ? 'y' : '-';
					}
				});
				return Out;
			};
			CHECK_EQ(Says({World.Company}), std::string("yyy-yyy-"));
			CHECK_EQ(Says({World.West}), std::string("---y---y"));
			CHECK_EQ(Says({World.Company, World.West}), std::string("----yy--")); // a menu opens what is checked record by record
			CHECK_EQ(Says({}), Says({World.West, World.Company}));
			World.AsAnn({World.West}, [&](FEnv& Env)
			{
				const FRecordset Roles = Env["res.groups"];
				CHECK(!Base::IsRoleHeldAnywhere(Roles) && !Base::IsRoleHeldAnywhere(Roles.Browse({World.Manager})) && Base::IsRoleHeldAnywhere(Roles.Sudo().Browse({World.Manager})));
			});
			// A branch is shown what its parent shares, so a field kept for a role asks for it there too.
			st_id Branch = 0;
			AsSystem([&](FEnv& Env)
			{
				Branch = Base::Create(Env["res.company"], Env.Vals({{"name", "Branch"}, {"parent_id", FValue::Ref(World.West)}})).Id();
				Base::Write(Env["res.users"].Browse({World.Ann}), Env.Vals({{"company_ids", FValue::Ids({World.Company, World.West, Branch})}}));
				Env.Commit();
			});
			World.Change({{"company_ids", FValue::Ids({Branch})}});
			CHECK_EQ(Says({Branch}), std::string("yyy-yy--"));
			World.Change({{"company_ids", FValue::Ids({Branch, World.West})}});
			CHECK_EQ(Says({Branch}), std::string("yyy-yyy-"));
		});

		Run("company roles: a change counts at once, and a company that goes leaves a role that counts nowhere", []
		{
			const FLimitWorld World;
			const Server::FHeaders Ann = LogIn("ann", SalPw);
			const auto Write = [&](st_id Order)
			{ return On(Ann, "sale.order", "write", {{"ids", {Order}}, {"values", {{"name", "by request"}}}, {"context", {{"allowed_company_ids", {World.Company, World.West}}}}}).Status; };
			CHECK(Write(World.Here) == 200 && Write(World.There) == 403);
			World.Change({{"company_ids", FValue::Ids({World.West})}});
			CHECK(Write(World.Here) == 403 && Write(World.There) == 200);
			// A company put away and brought back is worked in as before, whoever asked in between and how.
			const auto PutAway = [&](bool bAway)
			{ AsSystem([&](FEnv& Env)
			  {
				  Base::Write(Env["res.company"].Browse({World.West}), Env.Vals({{"active", !bAway}}));
				  Env.Commit();
			  }); };
			PutAway(true);
			const FRemote Archived = On(Ann, "sale.order", "count", {{"context", {{"active_test", false}}}});
			CHECK_EQ(Archived.Status, 200);
			CHECK(On(Ann, "sale.order", "count", {{"context", {{"allowed_company_ids", {World.West}}}}}).Status == 403);
			PutAway(false);
			CHECK(Write(World.Here) == 403 && Write(World.There) == 200);
			World.Change({{"company_ids", FValue::Ids({World.Far})}});
			CHECK(Write(World.Here) == 403 && Write(World.There) == 403);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.company"].Browse({World.Far}), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			CHECK(Write(World.Here) == 403 && Write(World.There) == 403);
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["res.company"].Browse({World.Far}));
				Env.Commit();
			});
			CHECK(Write(World.Here) == 403 && Write(World.There) == 403);
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["res.groups.limit"].Browse({World.Limit}));
				Env.Commit();
			});
			CHECK(Write(World.Here) == 200 && Write(World.There) == 200);
		});

		Run("company roles: what a role forbids, and the rules it switches on, hold in its companies alone", []
		{
			const FLimitWorld World;
			st_id Careful = 0;
			AsSystem([&](FEnv& Env)
			{
				// The manager everywhere, but in West no order is deleted, and no confirmed one touched.
				Careful = Base::Create(Env["res.groups"], Env.Vals({{"name", "Careful"}, {"forbid_rule_ids", FValue::Ids({Env.Ref("sale.sale_order_confirmed").Id()})}, {"session_days", int64_t{2}}})).Id();
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "never"}, {"model_id", FValue::Ref(Env.Ref("sale.model_sale_order").Id())}, {"group_id", FValue::Ref(Careful)}, {"mode", "forbid"}, {"perm_unlink", true}}));
				Base::Write(Env["res.users"].Browse({World.Ann}), Env.Vals({{"group_ids", FValue::Ids({World.Viewer, World.Manager, Careful})}}));
				Base::Write(Env["sale.order"].Browse({World.Here, World.There}), Env.Vals({{"state", "sale"}}));
				Env.Commit();
			});
			World.Change({{"group_id", FValue::Ref(Careful)}, {"company_ids", FValue::Ids({World.West})}});
			World.AsAnn({}, [&](FEnv& Env)
			{
				const FRecordset Orders = Env["sale.order"];
				CHECK(MayWrite(Env, "sale.order", World.Here) && !MayWrite(Env, "sale.order", World.There));
				// Nor are the lines of one that may not be touched, which its amounts are made of (548).
				const FRecordset Lines = Env["sale.order.line"];
				const auto MayAdd = [&](st_id Order)
				{ return May(Env, [&]
				  { Base::Create(Lines, Env.Vals({{"name", "more"}, {"order_id", FValue::Ref(Order)}})); }); };
				CHECK(May(Env, [&]
				{ Base::Write(Lines.Browse({World.HereLine}), Env.Vals({{"price", 6.0}})); }));
				CHECK(!May(Env, [&]
				{ Base::Write(Lines.Browse({World.ThereLine}), Env.Vals({{"price", 6.0}})); }));
				CHECK(!May(Env, [&]
				{ Base::Write(Lines.Browse({World.HereLine, World.ThereLine}), Env.Vals({{"route_ids", FValue::Ids({})}})); }));
				CHECK(!May(Env, [&]
				{ Base::Unlink(Lines.Browse({World.ThereLine})); }));
				CHECK(MayAdd(World.Here) && !MayAdd(World.There));
				// Nobody deletes a confirmed one
				for (const char* State : {"cancel", "draft"})
				{
					Base::Write(Env.Sudo()["sale.order"].Browse({World.Here}), Env.Vals({{"state", State}}));
				}
				CHECK(May(Env, [&]
				{ Base::Unlink(Orders.Browse({World.Here})); }));
				for (const char* State : {"cancel", "draft"})
				{
					Base::Write(Env.Sudo()["sale.order"].Browse({World.There}), Env.Vals({{"state", State}}));
				}
				CHECK(MayWrite(Env, "sale.order", World.There));
				CHECK(!May(Env, [&]
				{ Base::Unlink(Orders.Browse({World.There})); }));
				CHECK(MayAdd(World.There));
				CHECK(May(Env, [&]
				{ Base::Write(Lines.Browse({World.ThereLine}), Env.Vals({{"price", 7.0}})); }));
				CHECK(Sale::Confirm(Orders.Browse({World.There}))); // with its lines, and is then out of their hands
				CHECK(!MayAdd(World.There));
			});
			CHECK_EQ(Core::Auth::SessionLife(World.Ann), int64_t{2} * 24 * 3600); // a login is one, wherever its person works
		});

		Run("company roles: only who manages users limits a role, never one that manages users, and a copy of a person is held to the same", []
		{
			const FLimitWorld World;
			AddFrench("res.groups.limit,rule.user_group_uniq", "This role has a line for this person already: add the company to it.", "Ce rôle a déjà une ligne pour cette personne : ajoutez-y la société.");
			const Server::FHeaders Ann = LogIn("ann", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			CHECK_EQ(On(Ann, "res.groups.limit", "search_read").Status, 404);
			CHECK_EQ(On(Ann, "res.groups.limit", "unlink", {{"ids", {World.Limit}}}).Status, 404);
			CHECK_EQ(On(Eva, "res.users", "write", {{"ids", {World.Ann}}, {"values", {{"role_limit_ids", {{0, 0, {{"group_id", World.Viewer}, {"company_ids", {World.West}}}}}}}}}).Status, 200);
			const FRemote Twice = On(Eva, "res.groups.limit", "create", {{"values", {{"user_id", World.Ann}, {"group_id", World.Viewer}, {"company_ids", {World.West}}}}, {"context", {{"lang", "fr"}}}});
			CHECK(Twice.Status == 422 && Has(Twice.Body.dump(), "une ligne pour cette personne"));
			World.AsAnn({}, [&](FEnv& Env)
			{
				CHECK(MayWrite(Env, "sale.order", World.Here)); // the manager's role reads them too
				CHECK_EQ(Sorted(Base::Search(Env["sale.order"], FDomain{{"id", ST_IN, FValue::Ids({World.Here, World.There})}}).Ids()), Sorted({World.Here, World.There}));
			});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Limits = Env["res.groups.limit"];
				const FRecordset Roles = Env["res.groups"];
				const auto Limited = [&](st_id Role, const std::vector<st_id>& Companies)
				{ Env.Atomic([&]
				  { Base::Create(Limits, Env.Vals({{"user_id", FValue::Ref(World.Sal)}, {"group_id", FValue::Ref(Role)}, {"company_ids", FValue::Ids(Companies)}})); }); };
				const st_id Managers = Env.Ref("base.group_erp_manager").Id();
				const st_id Settings = Env.Ref("base.group_system").Id();
				const st_id Clerk = Base::Create(Roles, Env.Vals({{"name", "Clerk"}})).Id();
				const st_id Chief = Base::Create(Roles, Env.Vals({{"name", "Chief"}, {"implied_ids", FValue::Ids({World.Viewer})}})).Id();
				const FRecordset Row = Base::Create(Env["ir.model.access"], Env.Vals({{"name", "people"}, {"model_id", FValue::Ref(Env.Ref("base.model_res_users").Id())}, {"group_id", FValue::Ref(Clerk)}, {"perm_read", true}, {"perm_create", true}}));
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids({Managers, Settings, Clerk, Chief})}}));
				CHECK_ERROR("this line would limit nothing", Limited(World.Viewer, {World.West})); // it comes with Chief
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids({Managers, Settings, Clerk, World.Viewer})}}));
				// Whoever may change who may do what could free themselves: such a role is not limited, by whatever name.
				CHECK_ERROR("it cannot count in some companies only", Limited(Clerk, {World.West}));
				Base::Write(Row, Env.Vals({{"perm_create", false}}));
				Limited(Clerk, {World.West});
				for (const char* May : {"perm_write", "perm_create", "perm_unlink"})
				{
					CHECK_ERROR("it cannot count in some companies only", Env.Atomic([&]
					{ Base::Write(Row, Env.Vals({{May, true}})); }));
				}
				CHECK_ERROR("it cannot count in some companies only", Limited(Managers, {World.West}));
				CHECK_ERROR("it cannot count in some companies only", Env.Atomic([&] { // also when an administrator took away what the role is given here: it lets its person into the list of users
					Base::Unlink(Base::Search(Env["ir.model.access"], FDomain{{"group_id", ST_EQ, FValue::Ref(Managers)}}));
					Limited(Managers, {World.West});
				}));
				CHECK_ERROR("it cannot count in some companies only", Limited(Settings, {World.West}));
				CHECK_ERROR("Say in which companies the role counts", Limited(World.Viewer, {}));
				Limited(World.Viewer, {World.West});
				CHECK_ERROR("a line for this person already", Limited(World.Viewer, {World.Far}));
				// Nor does a role that is limited somewhere come to manage users, from either side.
				CHECK_ERROR("it cannot count in some companies only", Env.Atomic([&]
				{ Base::Write(Roles.Browse({World.Viewer}), Env.Vals({{"implied_ids", FValue::Ids({Managers})}})); }));
				CHECK_ERROR("it cannot count in some companies only", Env.Atomic([&]
				{ Base::Create(Roles, Env.Vals({{"name", "Above"}, {"implied_ids", FValue::Ids({Managers})}, {"implied_by_ids", FValue::Ids({World.Viewer})}})); }));
				// Nor does one come along with another role that counts everywhere, whichever came first.
				const FRecordset Sal = Env["res.users"].Browse({World.Sal});
				const auto Holds = [&](const std::vector<st_id>& Given)
				{ Env.Atomic([&]
				  { Base::Write(Sal, Env.Vals({{"group_ids", FValue::Ids(Given)}})); }); };
				CHECK_ERROR("as it comes with their role 'Chief'", Holds({Managers, Settings, Clerk, World.Viewer, Chief}));
				CHECK_ERROR("as it comes with their role 'Chief'", Env.Atomic([&]
				{ Base::Write(Roles.Browse({Chief}), Env.Vals({{"user_ids", FValue::Ids({World.Sal})}})); }));
				Base::Unlink(Base::Search(Limits, FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}, {.Field = "group_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Viewer)}}));
				Holds({Managers, Settings, Clerk, World.Viewer, Chief});
				CHECK_ERROR("as it comes with their role 'Chief'", Limited(World.Viewer, {World.West}));
				Limited(Chief, {World.West});
				Limited(World.Viewer, {World.Far}); // both are limited: it counts in either's companies
				const FRecordset Copy = Base::Copy(Env["res.users"].Browse({World.Ann}), Env.Vals({{"login", "ann2"}}));
				CHECK(Copy.Related("partner_id").Id() != Env["res.users"].Browse({World.Ann}).Related("partner_id").Id()); // a contact of its own
				CHECK_EQ(Copy.Related("role_limit_ids").Num(), 2U);
				CHECK_EQ(Copy.Related("role_limit_ids").Mapped("company_ids").Num(), 2U);
			});
		});

		Run("company roles: a copy of a role has the same people, held to the same companies", []
		{
			const FLimitWorld World;
			const FRemote Copied = On(LogIn("eva", EvaPw), "res.groups", "copy", {{"ids", {World.Manager}}});
			CHECK_EQ(Copied.Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Copy = Env["res.groups"].Browse({Copied.Body["ids"][0].get<st_id>()});
				CHECK(Copy.Related("user_ids").Contains(World.Ann));
				CHECK_EQ(Copy.Related("limit_ids").Num(), 1U);
				CHECK_EQ(Copy.Related("limit_ids").Related("company_ids").Ids(), std::vector<st_id>{World.Company});
			});
			World.AsAnn({}, [&](FEnv& Env)
			{ CHECK(MayWrite(Env, "sale.order", World.Here) && !MayWrite(Env, "sale.order", World.There)); });
		});

		Run("company roles: work done for a company asks for the roles that count there, though it is not ticked", []
		{
			const FLimitWorld World;
			World.AsAnn({World.Company}, [&](FEnv& Env)
			{
				CHECK(Env.HasGroup("sale.group_sale_manager"));
				{
					const auto Scope = Env.WithCompany(Env["res.company"].Browse({World.West}));
					CHECK(!Env.HasGroup("sale.group_sale_manager") && !MayWrite(Env, "res.partner", World.OfAll));
				}
				const auto Scope = Env.WithCompany(Env["res.company"].Browse(nullptr, 0)); // for none
				CHECK(Env.HasGroup("sale.group_sale_manager") && Env.Company().IsEmpty());
			});
			// A setting of a company is that company's: the one ticked does not stand in for it.
			st_id Keeper = 0;
			AsSystem([&](FEnv& Env)
			{
				Keeper = Base::Create(Env["res.groups"], Env.Vals({{"name", "Keeper"}})).Id();
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "settings"}, {"model_id", FValue::Ref(Env.Ref("base.model_res_config_settings").Id())}, {"group_id", FValue::Ref(Keeper)}, {"perm_read", true}, {"perm_write", true}}));
				Base::Write(Env["res.users"].Browse({World.Ann}), Env.Vals({{"group_ids", FValue::Ids({World.Viewer, Keeper})}}));
				Env.Commit();
			});
			World.Change({{"group_id", FValue::Ref(Keeper)}});
			const auto Keeps = [&](st_id For)
			{
				bool bMay = false;
				World.AsAnn({World.Company}, [&](FEnv& Env)
				{
					const auto Scope = Env.WithCompany(Env["res.company"].Browse({For}));
					bMay = May(Env, [&]
					{ Env["res.config.settings"].CheckAccess(EPerm::Write); });
				});
				return bMay;
			};
			CHECK(Keeps(World.Company) && !Keeps(World.West));
		});

		Run("company roles: a refusal does not tell that a record is also a hidden company's", []
		{
			const FLimitWorld World;
			st_id WithFar = 0;
			st_id BothFar = 0;
			AsSystem([&](FEnv& Env)
			{
				const auto Contact = [&](const std::vector<st_id>& Whose)
				{ return Base::Create(Env["res.partner"], Env.Vals({{"name", "shared"}, {"company_ids", FValue::Ids(Whose)}})).Id(); };
				WithFar = Contact({World.Company, World.Far});
				BothFar = Contact({World.West, World.Far});
				Env.Commit();
			});
			World.AsAnn({}, [&](FEnv& Env)
			{
				CHECK(MayWrite(Env, "res.partner", WithFar) && MayWrite(Env, "res.partner", World.OfHere));
				CHECK(!MayWrite(Env, "res.partner", BothFar));
			});
			// What is shared by a company above theirs is asked of the roles that count there.
			st_id Branch = 0;
			st_id Shared = 0;
			AsSystem([&](FEnv& Env)
			{
				Branch = Base::Create(Env["res.company"], Env.Vals({{"name", "Branch"}, {"parent_id", FValue::Ref(World.Far)}})).Id();
				Shared = Base::Create(Env["res.partner"], Env.Vals({{"name", "from above"}, {"company_ids", FValue::Ids({World.Far})}})).Id();
				Base::Write(Env["res.users"].Browse({World.Ann}), Env.Vals({{"company_ids", FValue::Ids({World.Company, Branch})}}));
				Env.Commit();
			});
			World.Change({{"company_ids", FValue::Ids({Branch})}});
			World.AsAnn({Branch}, [&](FEnv& Env)
			{ CHECK(Env["res.partner"].Browse({Shared}).Get("name").AsStr() == "from above" && !MayWrite(Env, "res.partner", Shared)); });
			World.Change({{"company_ids", FValue::Ids({Branch, World.Far})}});
			World.AsAnn({Branch}, [&](FEnv& Env)
			{ CHECK(MayWrite(Env, "res.partner", Shared)); });
		});

		Run("company roles: a record whose company cannot be told asks for the role in every company worked in", []
		{
			const FLimitWorld World;
			st_id Unsent = 0;
			st_id Sent = 0;
			AsSystem([&](FEnv& Env)
			{
				for (const st_id Role : {World.Viewer, World.Manager})
				{
					Base::Create(Env["ir.model.access"], Env.Vals({{"name", "parcels"}, {"model_id", FValue::Ref(Env.Ref("thide.model_t_parcel").Id())}, {"group_id", FValue::Ref(Role)}, {"perm_read", true}, {"perm_write", Role == World.Manager}}));
				}
				Unsent = Base::Create(Env["t.parcel"], Env.Vals({{"name", "loose"}})).Id();
				Sent = Base::Create(Env["t.parcel"], Env.Vals({{"name", "sent"}, {"order_id", FValue::Ref(World.Here)}})).Id();
				Env.Commit();
			});
			World.AsAnn({}, [&](FEnv& Env)
			{
				CHECK_EQ(Base::SearchCount(Env["t.parcel"], FDomain()), int64_t{2});
				CHECK(!MayWrite(Env, "t.parcel", Unsent) && MayWrite(Env, "t.parcel", Sent));
			});
			World.AsAnn({World.Company}, [&](FEnv& Env)
			{ CHECK(MayWrite(Env, "t.parcel", Unsent)); });
		});

		Run("company roles: batches keep to the companies ticked, and a check of records looks at those records", []
		{
			const FLimitWorld World;
			World.AsAnn({World.Company}, [&](FEnv& Env)
			{
				std::vector<st_id> Met;
				Env["sale.order"].ForEachBatch(FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids({World.Here, World.There})}}, 10, [&](const FRecordset& Batch)
				{ Met = Batch.Ids(); });
				CHECK_EQ(Met, std::vector<st_id>{World.Here});
			});
			World.AsAnn({}, [&](FEnv& Env)
			{
				const FRecordset Orders = Env["sale.order"];
				Orders.CheckAccess(EPerm::Write);
				Orders.Browse({World.Here}).CheckAccess(EPerm::Write);
				Orders.Browse({World.Here, World.There}).CheckAccess(EPerm::Read);
				CHECK_ACCESS(OutOfReach, Orders.Browse({World.Here, World.There}).CheckAccess(EPerm::Write));
			});
			// The companies of one call of a batch are not the next one's.
			const auto Read = [&](st_id Order, const std::vector<st_id>& In)
			{
				FJsonDoc Params{{"ids", {Order}}, {"fields", {"name"}}};
				if (!In.empty())
				{
					Params["context"] = {{"allowed_company_ids", In}};
				}
				return FJsonDoc{{"jsonrpc", "2.0"}, {"id", In.size()}, {"method", "sale.order.read"}, {"params", Params}};
			};
			const FRemote Both = AskAs(LogIn("ann", SalPw), "POST", "/api/rpc/atomic", FJsonDoc::array({Read(World.There, {World.West}), Read(World.There, {})}));
			CHECK(!Has(Both.Body.dump(), "O-there"));
			CHECK(Has(Both.Body[1]["error"]["message"], OutOfReach));
		});

		Run("company roles: with one company worked in by everybody, the role counts where its person is", []
		{
			const FLimitWorld World;
			MultiCompany(false);
			World.AsAnn({}, [&](FEnv& Env)
			{ CHECK(Env.HasGroup("sale.group_sale_manager") && MayWrite(Env, "sale.order", World.Here) && MayWrite(Env, "res.partner", World.OfAll)); });
			World.Change({{"company_ids", FValue::Ids({World.West})}});
			World.AsAnn({}, [&](FEnv& Env)
			{ CHECK(!Env.HasGroup("sale.group_sale_manager") && !MayWrite(Env, "sale.order", World.Here) && !MayWrite(Env, "res.partner", World.OfAll)); });
		});

		Run("company roles: rights changed by somebody else in the middle of a question leave its answer whole", []
		{
			const FLimitWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Scope = Env.WithCompany(Env["res.company"].Browse({World.West}));
				Env.SetSetting("date_format", "iso");
				Env.Commit();
			});
			World.AsAnn({}, [&](FEnv& Env)
			{
				// As if changes of rights were committed all the time: whatever asks for the rights again gets new ones, and the
				// ones it had are freed.
				std::atomic<bool> bDone{false};
				std::thread Others([&, Database = Core::Owner(Env.Raw())->OwningDatabase]() noexcept
				{
					while (!bDone)
					{
						Database->Access.NoteChange();
					}
				});
				size_t Whole = 0;
				for (int Round = 0; Round < 20; ++Round)
				{
					const auto Scope = Env.WithCompany(Env["res.company"].Browse({World.West}));
					const bool bFound = Sorted(Base::Search(Env["sale.order"], FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids({World.Here, World.There})}}).Ids()) == Sorted({World.Here, World.There});
					Whole += bFound && !MayWrite(Env, "sale.order", World.There) && Env.Setting("date_format").AsStr() == "iso";
				}
				bDone = true;
				Others.join();
				CHECK_EQ(Whole, size_t{20});
			});
		});
	}
} // namespace

extern const FArea AccessCompanyRoleTests;
constinit const FArea AccessCompanyRoleTests("company roles", {&AppTdepot}, CompanyRoleTests);
