// What a user may do and see, tried through every way in to a record.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "basics/Values.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"
#include "sale/Sale.h"
#include "storage/Store.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"

#include "access/Access.h"

#include <base/models/ir_config_parameter.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

// A vault with an owner, values that may be empty, and notes pointing at it: for rules over
// empty values, and for a link to a record the rules hide. It has no access rows, so only
// administrators reach it; the rules hold for them like for anyone.
struct FTVault : TModel<FTVault>
{
	STRATA_MODEL_CLASS(FTVault)
	static constexpr auto _name = "t.vault";
	static constexpr auto _description = "Vault";

	FChar Name = Char("name");
	FChar Tag = Char("tag");
	FChar Mark = Char("mark");
	FMany2one OwnerId = Many2one("owner_id", "res.users");
	FOne2many NoteIds = One2many("note_ids", "t.note", "vault_id");

	FRecordRule NotSecret = Rule("t_vault_not_secret", NSLOCTEXT("TVault", "NotSecret", "Vaults not tagged secret"), FDomain{{.Field = "tag", .OperatorCode = ST_NE, .Value = "secret"}}).Global();
	FRecordRule Own = Rule("t_vault_own", NSLOCTEXT("TVault", "Own", "The user's own vaults"), FDomain{{.Field = "owner_id", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).OnFor({"base.group_user"});
	FRecordRule Marked = Rule("t_vault_marked", NSLOCTEXT("TVault", "Marked", "Vaults marked x"), FDomain{{.Field = "mark", .OperatorCode = ST_EQ, .Value = "x"}}).ForbidFor({"base.group_erp_manager"});
};

struct FTNote : TModel<FTNote>
{
	STRATA_MODEL_CLASS(FTNote)
	static constexpr auto _name = "t.note";
	static constexpr auto _description = "Note";

	FChar Name = Char("name");
	FMany2one VaultId = Many2one("vault_id", "t.vault");
};

// A key is called by the vault it opens.
struct FTKey : TModel<FTKey>
{
	STRATA_MODEL_CLASS(FTKey)
	static constexpr auto _name = "t.key";
	static constexpr auto _description = "Key";
	static constexpr auto _rec_name = "vault_id";

	FMany2one VaultId = Many2one("vault_id", "t.vault");
};

// A badge is its contact's alone: a rule over the user's own contact.
struct FTBadge : TModel<FTBadge>
{
	STRATA_MODEL_CLASS(FTBadge)
	static constexpr auto _name = "t.badge";
	static constexpr auto _description = "Badge";

	FMany2one ContactId = Many2one("contact_id", "res.partner");

	FRecordRule Theirs = Rule("t_badge_theirs", NSLOCTEXT("TVault", "Theirs", "The user's own badge"), FDomain{{.Field = "contact_id", .OperatorCode = ST_EQ, .Value = Strata::UserPartner}}).Global();
};

namespace
{
	// What a test does while a right is being written and is not all there yet.
	constinit TOfTest<std::function<void()>> GWhileWriting;
} // namespace

struct FTAccessWatched : TModel<FTAccessWatched>
{
	STRATA_MODEL_CLASS(FTAccessWatched)
	static constexpr auto _inherit = "ir.model.access";

	STRATA_CONSTRAINS("_t_check_watched", CheckWatched, "name")
	void CheckWatched_Implementation()
	{
		if (*GWhileWriting)
		{
			(*GWhileWriting)();
		}
	}
};

STRATA_STATIC_APP(AppTwatched, "twatched", "1.0", "tvault")
{
	App.Register<FTAccessWatched>();
}

STRATA_STATIC_APP(AppTvault, "tvault", "1.0", "")
{
	App.Register<FTNote, FTVault, FTKey, FTBadge>();
}

// A parcel is of its order's company, and may have no order.
struct FTParcel : TModel<FTParcel>
{
	STRATA_MODEL_CLASS(FTParcel)
	static constexpr auto _name = "t.parcel";
	static constexpr auto _description = "Parcel";

	FChar Name = Char("name");
	FMany2one OrderId = Many2one("order_id", "sale.order");

	FRecordRule Ours = Rule("t_parcel_company", NSLOCTEXT("THide", "Ours", "Parcels of the companies worked in, or of no order"), FDomain{{.Field = "order_id.company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}} || FDomain{{.Field = "order_id", .OperatorCode = ST_EQ, .Value = FValue()}}).Global();
};

// What the tests of hidden things add to a contact: a remark with a default, kept for the sales
// roles, and the parent's remark read through the link, which is kept with it unless it says for whom. Then three fields
// kept from roles ("!"): from the sales roles, from the sales administrator among the sales
// roles, and from a role nobody holds. And models whose records have several companies, and all of them.
STRATA_STATIC_APP(AppThide, "thide", "1.0", "sale")
{
	App.Extend("res.partner").Field("t_remark", Char().Default("in house").Groups("sale.group_sale_salesman")).Field("t_parent_remark", Related("parent_id.t_remark")).Field("t_told_remark", Related("parent_id.t_remark").Groups("!sale.group_sale_salesman"));
	App.Extend("res.partner").Field("t_house", Char().Groups("!sale.group_sale_salesman")).Field("t_floor", Char().Groups("sale.group_sale_salesman, ! sale.group_sale_manager")).Field("t_open", Char().Groups("!sale.group_no_such")).Field("t_day", Date().Groups("sale.group_sale_salesman"));
	App.Extend("res.partner").Field("t_job", Many2one("ir.cron")); // a link to records only an administrator may read
	// A record of several companies with a link that must stay inside them.
	App.Model("t.shared").Field("name", Char()).Field("company_ids", Many2many("res.company")).Field("partner_id", Many2one("res.partner").CheckCompany());
	// A company's own link must lead to what the company shares: the company is the record itself (412).
	App.Extend("res.company").Field("t_partner_id", Many2one("res.partner").CheckCompany());
	// Nothing says whose these are: the mark does nothing.
	App.Model("t.everyone").Field("name", Char()).Field("partner_id", Many2one("res.partner").CheckCompany());
	App.Register<FTParcel>();
}

// Records ordered by links (problem 326): to records ordered by a field kept from the sales roles, to records under a
// rule, and to records with nothing hidden. Each target's rank runs against its number.
struct FTSortTarget : TModel<FTSortTarget>
{
	STRATA_MODEL_CLASS(FTSortTarget)
	static constexpr auto _name = "t.sort_target";
	static constexpr auto _description = "Sort target";
	static constexpr auto _order = "rank";

	FInteger Rank = Integer("rank");
};

struct FTSortSecret : TModel<FTSortSecret>
{
	STRATA_MODEL_CLASS(FTSortSecret)
	static constexpr auto _name = "t.sort_secret";
	static constexpr auto _description = "Sort secret";
	static constexpr auto _order = "rank";

	FInteger Rank = Integer("rank").Groups("!sale.group_sale_salesman");
};

struct FTSortRuled : TModel<FTSortRuled>
{
	STRATA_MODEL_CLASS(FTSortRuled)
	static constexpr auto _name = "t.sort_ruled";
	static constexpr auto _description = "Sort ruled";
	static constexpr auto _order = "rank";

	FInteger Rank = Integer("rank");
	FRecordRule Ranked = Rule("t_sort_ruled_ranked", NSLOCTEXT("TSort", "Ranked", "Ranked ones"), FDomain{{.Field = "rank", .OperatorCode = ST_GT, .Value = 0}}).Global();
};

struct FTSorted : TModel<FTSorted>
{
	STRATA_MODEL_CLASS(FTSorted)
	static constexpr auto _name = "t.sorted";
	static constexpr auto _description = "Sorted";
	static constexpr auto _order = "secret_id";

	FChar Name = Char("name");
	FMany2one OpenId = Many2one("open_id", "t.sort_target");
	FMany2one SecretId = Many2one("secret_id", "t.sort_secret");
	FMany2one RuledId = Many2one("ruled_id", "t.sort_ruled");
};

STRATA_STATIC_APP(AppTsort, "tsort", "1.0", "sale")
{
	App.Register<FTSortTarget, FTSortSecret, FTSortRuled, FTSorted>();
}

// A drop box: the sales roles may put records in and change them, never read them (problem 75), as an audit log is
// written by everyone and read by few. It has money kept to its currency and a value worked out from another.
static constexpr TMethod<void()> MakeDropRank{"_t_make_drop_rank"};
STRATA_STATIC_APP(AppTdrop, "tdrop", "1.0", "sale")
{
	App.Model("t.drop").Field("name", Char()).Field("size", Integer()).Field("currency_id", Many2one("res.currency")).Field("worth", Monetary()).Field("kept", Integer().Compute(MakeDropRank).Stored().Depends({"size"})).Method(MakeDropRank, [](TCall<void()>& Self)
	{
		for (uint32_t At = 0; At < Self.Num(); ++At)
		{
			Self[At].Set("kept", Self[At].Get("size").AsInt() * 10);
		}
	});
}

namespace
{
	// The ids of the sales world the tests below start from: two companies, one customer, four
	// orders (the salesperson's own, a colleague's, nobody's, and one of the other company), and a
	// user for each kind of reach.
	struct FSalesWorld
	{
		st_id CompanyA = 0, CompanyB = 0, Partner = 0;
		st_id Sal = 0, Sam = 0, Lea = 0, Max = 0, Bob = 0, Duo = 0, Nia = 0; // salespeople, all-documents, manager, the other company's, both companies, no role
		st_id Own = 0, Other = 0, Nobody = 0, Abroad = 0;                    // orders: Sal's, Sam's, nobody's (company A), Bob's (company B)
		st_id Salesman = 0, AllDocs = 0, Manager = 0, OrderModel = 0;        // roles and sale.order's ir.model row
	};

	// Runs `Body` as that user, in an environment of its own.
	void As(st_id Uid, const std::function<void(FEnv&)>& Body)
	{
		auto Handle = Host::NewEnvAs(Uid);
		FEnv Env(Handle.get());
		Body(Env);
	}

	st_id MakeUser(const FEnv& Env, const char* Login, const std::vector<st_id>& Roles, st_id Company, const std::vector<st_id>& Companies)
	{
		return Base::Create(Env["res.users"], Env.Vals({{"name", Login}, {"login", Login}, {"group_ids", FValue::Ids(Roles)}, {"company_id", FValue::Ref(Company)}, {"company_ids", FValue::Ids(Companies)}})).Id();
	}

	st_id MakeOrder(const FEnv& Env, const char* Name, st_id Partner, st_id User, st_id Company, double Extra, std::initializer_list<double> Prices)
	{
		const FRecordset Order = Base::Create(Env["sale.order"], Env.Vals({{"name", Name}, {"partner_id", FValue::Ref(Partner)}, {"user_id", (User != 0) ? FValue::Ref(User) : FValue()}, {"company_id", FValue::Ref(Company)}, {"amount", Extra}}));
		for (const double Price : Prices)
		{
			Base::Create(Env["sale.order.line"], Env.Vals({{"name", "line"}, {"order_id", FValue::Ref(Order.Id())}, {"price", Price}}));
		}
		return Order.Id();
	}

	FSalesWorld Build(const char* Name)
	{
		FSalesWorld World;
		if (!Start(Storage(Name)) || !Install({"sale", "loyalty", "tvault"}))
		{
			throw FError("the sales world could not be set up");
		}
		MultiCompany(true); // with it off everyone works in one company, whatever else is theirs
		AsSystem([&](FEnv& Env)
		{
			World.CompanyA = Env.Ref("base.main_company").Id();
			World.CompanyB = Cast<FResCompany>(Env["res.company"]).Create({{"name", "Branch"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}}).Id();
			World.Salesman = Env.Ref("sale.group_sale_salesman").Id();
			World.AllDocs = Env.Ref("sale.group_sale_salesman_all_leads").Id();
			World.Manager = Env.Ref("sale.group_sale_manager").Id();
			World.OrderModel = Env.Ref("sale.model_sale_order").Id();
			World.Partner = Base::Create(Env["res.partner"], Env.Vals({{"name", "Customer"}, {"credit_limit", 5000.0}})).Id();
			World.Sal = MakeUser(Env, "sal", {World.Salesman}, World.CompanyA, {World.CompanyA});
			World.Sam = MakeUser(Env, "sam", {World.Salesman}, World.CompanyA, {World.CompanyA});
			World.Lea = MakeUser(Env, "lea", {World.AllDocs}, World.CompanyA, {World.CompanyA});
			World.Max = MakeUser(Env, "max", {World.Manager}, World.CompanyA, {World.CompanyA});
			World.Bob = MakeUser(Env, "bob", {World.Salesman}, World.CompanyB, {World.CompanyB});
			World.Duo = MakeUser(Env, "duo", {World.AllDocs}, World.CompanyA, {World.CompanyA, World.CompanyB});
			World.Nia = MakeUser(Env, "nia", {}, World.CompanyA, {World.CompanyA});
			World.Own = MakeOrder(Env, "O-own", World.Partner, World.Sal, World.CompanyA, 0, {10, 5});
			World.Other = MakeOrder(Env, "O-other", World.Partner, World.Sam, World.CompanyA, 900, {100});
			World.Nobody = MakeOrder(Env, "O-nobody", World.Partner, 0, World.CompanyA, 0, {7});
			World.Abroad = MakeOrder(Env, "O-abroad", World.Partner, World.Bob, World.CompanyB, 0, {1000});
			Env.Commit();
		});
		return World;
	}

	// A role an administrator made: built on `Bases`, with one access row on sale.order in `Mode` for `Perm`.
	st_id MakeRole(const FEnv& Env, const FSalesWorld& World, const char* Name, const std::vector<st_id>& Bases, const char* Mode, const char* Perm)
	{
		const st_id Role = Base::Create(Env["res.groups"], Env.Vals({{"name", Name}, {"implied_ids", FValue::Ids(Bases)}})).Id();
		if (Mode != nullptr)
		{
			Base::Create(Env["ir.model.access"], Env.Vals({{"name", Name}, {"model_id", FValue::Ref(World.OrderModel)}, {"group_id", FValue::Ref(Role)}, {"mode", Mode}, {"perm_read", false}, {"perm_write", false}, {"perm_create", false}, {"perm_unlink", false}, {Perm, true}}));
		}
		return Role;
	}

	// The orders a user's search finds.
	std::vector<st_id> Finds(st_id Uid)
	{
		std::vector<st_id> Ids;
		As(Uid, [&](FEnv& Env)
		{ Ids = Sorted(Base::Search(Env["sale.order"], FDomain()).Ids()); });
		return Ids;
	}

	constexpr FFixedText OutOfReach = "does not exist, or you may not";

	void EnforcementTests()
	{
		Run("access: a role that may create and change records but not read them does so, and reads nothing of them", []
		{
			FLoginWorld const World(true, {"sale", "tdrop"});
			st_id Usd = 0;
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "drop"}, {"model_id", FValue::Ref(Env.Ref("tdrop.model_t_drop").Id())}, {"group_id", FValue::Ref(Env.Ref("sale.group_sale_salesman").Id())}, {"perm_create", true}, {"perm_write", true}}));
				Usd = Env.Ref("base.USD").Id();
				Env.Commit();
			});
			st_id Made = 0;
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				const FRecordset Drops = Env["t.drop"];
				Made = Base::Create(Drops, Env.Vals({{"name", "first"}, {"size", 2}, {"currency_id", FValue::Ref(Usd)}, {"worth", 1.234}})).Id();
				CHECK(Made > 0);
				Base::Write(Drops.Browse({Made}), Env.Vals({{"name", "kept secret"}, {"size", 3}, {"worth", 2.505}}));
				CHECK_ACCESS("you may not read", Drops.Browse({Made}).Get("name")); // nothing the write held stays to be read
				CHECK_ACCESS("you may not read", Drops.Browse({Made}).Get("worth"));
				CHECK_ACCESS("you may not read", Drops.Browse({Made}).Get(TField<double>{"worth"})); // nor directly (596)
				CHECK_ACCESS("you may not read", Drops.Browse({Made}).Sum(TField<double>{"worth"}));
				CHECK_ACCESS("you may not read", Base::Search(Drops, FDomain()));
				Env.Commit();
			}
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Drop = Env["t.drop"].Browse({Made});
				CHECK_EQ(std::string(Drop.Get("name").AsStr()), std::string("kept secret"));
				CHECK_EQ(Drop.Get("kept").AsInt(), int64_t{30});
				CHECK_EQ(Drop.Get("worth").AsFloat(), 2.51); // to the cent of its currency
			});
			{ // a record made earlier, written in a new transaction: what the write loads is not read back either
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				const FRecordset Drop = Env["t.drop"].Browse({Made});
				Base::Write(Drop, Env.Vals({{"name", "written again"}}));
				CHECK_ACCESS("you may not read", Drop.Get("name"));
				Env.Commit();
			}
			// Over the server: the answer is that it is done, and the new id; nothing of the record comes back.
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FRemote Made2 = On(Sal, "t.drop", "create", FJsonDoc{{"values", {{"name", "by the server"}, {"size", 4}}}});
			CHECK(Made2.Status == 200 && Made2.Body.size() == 1 && Made2.Body["id"].get<st_id>() > Made);
			const FRemote Changed = On(Sal, "t.drop", "write", FJsonDoc{{"ids", {Made}}, {"values", {{"size", 5}}}});
			CHECK(Changed.Status == 200 && Changed.Body.size() == 1 && Changed.Body["ok"] == true);
			CHECK_EQ(On(Sal, "t.drop", "read", FJsonDoc{{"ids", {Made}}}).Status, 403);
			CHECK_EQ(On(Sal, "t.drop", "search_read", FJsonDoc::object()).Status, 403);
		});

		Run("access: an order by a link follows the order of the records it leads to only where nothing of it is hidden", []
		{
			FLoginWorld const World(true, {"sale", "tsort"});
			AsSystem([&](FEnv& Env)
			{
				for (const char* Model : {"t_sort_target", "t_sort_secret", "t_sort_ruled", "t_sorted"})
				{
					Base::Create(Env["ir.model.access"], Env.Vals({{"name", Model}, {"model_id", FValue::Ref(Env.Ref(std::string("tsort.model_") + Model).Id())}, {"group_id", FValue::Ref(Env.Ref("sale.group_sale_salesman").Id())}, {"perm_read", true}}));
				}
				std::vector<FValue> Low;
				std::vector<FValue> High; // the first made ranks last
				for (const char* Model : {"t.sort_target", "t.sort_secret", "t.sort_ruled"})
				{
					Low.push_back(FValue::Ref(Base::Create(Env[Model], Env.Vals({{"rank", 2}})).Id()));
					High.push_back(FValue::Ref(Base::Create(Env[Model], Env.Vals({{"rank", 1}})).Id()));
				}
				for (const auto& [Name, To] : std::vector<std::pair<const char*, const std::vector<FValue>*>>{{"first", &Low}, {"second", &High}})
				{
					Base::Create(Env["t.sorted"], Env.Vals({{"name", Name}, {"open_id", (*To).at(0)}, {"secret_id", (*To).at(1)}, {"ruled_id", (*To).at(2)}}));
				}
				Env.Commit();
			});
			const auto Names = [](FEnv& Env, const char* Order)
			{
				std::string Out;
				for (const FRecordset&& One : Base::Search(Env["t.sorted"], Order ? FDomain().OrderBy(Order) : FDomain()))
				{
					Out += std::string(One.Get("name").AsStr()) + " ";
				}
				return Out;
			};
			AsSystem([&](FEnv& Env) { // nothing is hidden from the system: each goes by the rank it leads to
				for (const char* Order : {"open_id", "secret_id", "ruled_id", static_cast<const char*>(nullptr)})
				{
					CHECK_EQ(Names(Env, Order), std::string("second first "));
				}
			});
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			FEnv Env(Handle.get());
			CHECK_EQ(Names(Env, "open_id"), std::string("second first "));   // nothing hidden there
			CHECK_EQ(Names(Env, "secret_id"), std::string("first second ")); // the rank is kept from her: by the link
			CHECK_EQ(Names(Env, "secret_id desc"), std::string("second first "));
			CHECK_EQ(Names(Env, "ruled_id"), std::string("first second "));           // a rule stands over them: by the link
			CHECK_EQ(Names(Env, nullptr), std::string("first second "));              // the model's own order, the same
			CHECK_EQ(Names(Env, "open_id, secret_id"), std::string("second first ")); // each part on its own
			// A model's own order by a field kept from her goes without it, by number (S3); the system's goes by rank.
			const std::vector<st_id> Hers = Base::Search(Env["t.sort_secret"], FDomain()).Ids();
			CHECK(Hers.size() == 2 && Hers.at(0) < Hers.at(1));
			AsSystem([&](FEnv& System)
			{
				const std::vector<st_id> All = Base::Search(System["t.sort_secret"], FDomain()).Ids();
				CHECK(All.size() == 2 && All.at(0) > All.at(1));
			});
			// A page from a record on (243): one the rules keep from the user starts nothing, and tells nothing of where it stands.
			st_id Hidden = 0;
			st_id Shown = 0;
			st_id First = 0;
			AsSystem([&](FEnv& System)
			{
				Hidden = Base::Create(System["t.sort_ruled"], System.Vals({{"rank", 0}})).Id(); // the rule shows only those ranked
				Shown = Base::Search(System["t.sort_ruled"], FDomain{{.Field = "rank", .OperatorCode = ST_EQ, .Value = 2}}).Id();
				First = Base::Search(System["t.sort_ruled"], FDomain{{.Field = "rank", .OperatorCode = ST_EQ, .Value = 1}}).Id();
				System.Commit();
			});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Ids = [&](const FJsonDoc& Body)
			{ return On(Sal, "t.sort_ruled", "search", Body).Body.at("ids"); };
			CHECK(Ids(FJsonDoc{{"from", Hidden}}).empty());
			CHECK(Ids(FJsonDoc{{"until", Hidden}}).empty());
			CHECK(Ids(FJsonDoc{{"from", Shown}, {"order", "rank"}}) == FJsonDoc::array({Shown}));  // ranked 1 and 2: 2 is the last
			CHECK(Ids(FJsonDoc{{"until", Shown}, {"order", "rank"}}) == FJsonDoc::array({First})); // those before it, not it
			CHECK_EQ(On(Sal, "t.sort_ruled", "search", FJsonDoc{{"from", Shown}, {"offset", 1}}).Status, 400);
			// The last page: those the rules keep from her are not among it, and one more than asked says there are more.
			CHECK(Ids(FJsonDoc{{"last", true}, {"order", "rank"}, {"limit", 5}}) == FJsonDoc::array({First, Shown}));
			CHECK(Ids(FJsonDoc{{"last", true}, {"order", "rank desc"}, {"limit", 1}}) == FJsonDoc::array({First}));
			const FJsonDoc LastOne = On(Sal, "t.sort_ruled", "search", FJsonDoc{{"last", true}, {"order", "rank"}, {"limit", 1}}).Body;
			CHECK(LastOne["ids"] == FJsonDoc::array({Shown}) && LastOne["more"] == true);
			// Grouping sets in one pass: the rules hold for each set, a limit cuts the lines in all, and a wrong shape is refused.
			const auto Sets = [&](FJsonDoc Body)
			{
				Body["groupby"] = {"rank"};
				Body["aggregates"] = {"__count"};
				return On(Sal, "t.sort_ruled", "read_group", Body);
			};
			const FJsonDoc Both = Sets(FJsonDoc{{"grouping_sets", {FJsonDoc::array(), {"rank"}}}}).Body;
			CHECK(Both["sets"] == FJsonDoc::array({FJsonDoc::array({FJsonDoc::array({2})}), FJsonDoc::array({FJsonDoc::array({1, 1}), FJsonDoc::array({2, 1})})}) && Both["more"] == false);
			const FJsonDoc Cut = Sets(FJsonDoc{{"grouping_sets", {{"rank"}, FJsonDoc::array()}}, {"limit", 2}}).Body;
			CHECK(Cut["sets"] == FJsonDoc::array({FJsonDoc::array({FJsonDoc::array({1, 1}), FJsonDoc::array({2, 1})}), FJsonDoc::array()}) && Cut["more"] == true);
			CHECK(Sets(FJsonDoc{{"grouping_sets", {FJsonDoc::array()}}, {"limit", 1}}).Body.at("more") == false);
			FJsonDoc TooMany = FJsonDoc::array();
			for (int Index = 0; Index < 65; ++Index)
			{
				TooMany.push_back(FJsonDoc::array());
			}
			for (const FJsonDoc& Wrong : {FJsonDoc{{"grouping_sets", FJsonDoc::array()}}, FJsonDoc{{"grouping_sets", "rank"}}, FJsonDoc{{"grouping_sets", {"rank"}}},
			                              FJsonDoc{{"grouping_sets", {{"name"}}}}, FJsonDoc{{"grouping_sets", {{1}}}}, FJsonDoc{{"grouping_sets", TooMany}},
			                              FJsonDoc{{"grouping_sets", {{"rank"}}}, {"order", "rank"}}, FJsonDoc{{"grouping_sets", {{"rank"}}}, {"offset", 0}},
			                              FJsonDoc{{"grouping_sets", {{"rank"}}}, {"expand", false}}})
			{
				CHECK_EQ(Sets(Wrong).Status, 400);
			}
			CHECK_EQ(Sets(FJsonDoc{{"grouping_sets", {{"rank"}, {"rank"}}}}).Status, 422); // the same set twice: the records' layer refuses it
			TooMany.erase(TooMany.begin());
			CHECK_EQ(Sets(FJsonDoc{{"grouping_sets", TooMany}}).Status, 422); // 64 are not too many, but the same set twice
			for (const FJsonDoc& Wrong : {FJsonDoc{{"last", false}}, FJsonDoc{{"last", 1}}, FJsonDoc{{"last", true}, {"offset", 0}}, FJsonDoc{{"last", true}, {"from", Shown}},
			                              FJsonDoc{{"last", true}, {"until", Shown}}})
			{
				CHECK_EQ(On(Sal, "t.sort_ruled", "search", Wrong).Status, 400);
			}
		});

		Run("access: the database notes every change of what rights are worked out from, and of a user or a company only what counts", []
		{
			FLoginWorld const World;
			const auto Told = []
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{ Out = Core::Owner(Env.Raw())->Transaction.NotedChanges(); });
				return Out;
			};
			if (!OnPostgres())
			{ // in memory there is nobody else to hear of
				CHECK(Told().empty());
				Skip("in memory there is nobody else to hear of");
				return;
			}
			std::string Last = Told();
			const auto Noted = [&](const char* Model, st_id Id, const char* Field, const FValue& Value)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env[Model].Browse({Id}), Env.Vals({{Field, Value}}));
					Env.Commit();
				});
				return std::exchange(Last, Told()) != Last;
			};
			st_id Role = 0;
			AsSystem([&](FEnv& Env)
			{
				Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "A role"}})).Id();
				Env.Commit();
			});
			Last = Told();
			CHECK(Noted("res.groups", Role, "name", "Another name")); // a role's table counts as a whole
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("group_company_branches", true);
				Env.Commit();
			});
			CHECK(std::exchange(Last, Told()) != Last);
			CHECK(Noted("res.users", World.Nia, "active", false));
			CHECK(Noted("res.users", World.Nia, "active", true));
			CHECK(Noted("res.users", World.Nia, "group_ids", FValue::Ids({Role})));
			CHECK(!Noted("res.users", World.Nia, "login", "nia-too"));
			CHECK(!Noted("res.company", World.Company, "name", "Another name"));
			CHECK(!Noted("res.partner", World.Partner, "name", "Another name"));
			// Past the models, as a database program does it: a role given a number, which is no field of it, and a role built on another, which is a row in their links alone.
			PutRaw("res_groups", Role, "id", Role);
			CHECK(std::exchange(Last, Told()) != Last);
			AsSystem([&](FEnv& Env)
			{
				Core::Owner(Env.Raw())->Store().RelAdd({.Table = "res_groups_implied_rel", .HolderColumn = "gid", .LinkedColumn = "hid"}, Role, {Env.Ref("base.group_user").Id()});
				Env.Commit();
			});
			CHECK(std::exchange(Last, Told()) != Last);
		});

		Run("access: rights given and taken back are gone again, for whoever gave them and for everybody, however they end", []
		{
			const FLoginWorld World;
			st_id Salesman = 0;
			st_id Manager = 0;
			st_id Role = 0;
			AsSystem([&](FEnv& Env)
			{
				Salesman = Env.Ref("sale.group_sale_salesman").Id();
				Manager = Env.Ref("base.group_erp_manager").Id();
				Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "A role"}})).Id();
				Env.Commit();
			});
			const auto OthersAskAgain = [&](int Nth) // somebody else changes rights meanwhile: everyone's are worked out again
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["res.groups"].Browse({Role}), Env.Vals({{"name", "A role " + std::to_string(Nth)}}));
					Env.Commit();
				});
			};
			const auto Reads = [](const FEnv& Env)
			{
				try
				{
					std::ignore = Base::SearchCount(Env["sale.order"], FDomain());
					return true;
				}
				catch (const FError&)
				{
					return false;
				}
			};
			const auto NiaReads = [&]
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Nia);
				return Reads(FEnv(Handle.get()));
			};
			const auto Give = [&](const FEnv& Env, st_id User, const std::vector<st_id>& Roles)
			{ Base::Write(Env["res.users"].Browse({User}), Env.Vals({{"group_ids", FValue::Ids(Roles)}})); };
			CHECK(!NiaReads());
			for (int Ending = 0; Ending < 3; ++Ending) // taken back, left without a commit, back to a savepoint
			{
				{
					const Host::FEnvPtr Handle = Host::NewEnvAs(World.Eva);
					const FEnv Eva(Handle.get());
					Core::FEnv& Own = RequirePointed(Core::Owner(Eva.Raw()));
					const uint32_t Mark = Ending == 2 ? Own.Savepoint() : 0;
					CHECK(!Reads(Eva));
					Give(Eva, World.Eva, {Manager, Salesman});
					CHECK(Reads(Eva));
					Give(Eva, World.Nia, {Salesman});
					OthersAskAgain(Ending);
					CHECK(!NiaReads()); // nobody else reads what is not committed, on either storage (338)
					if (Ending == 0)
					{
						Eva.Rollback();
					}
					if (Ending == 2)
					{
						Own.SavepointEnd(Mark, false);
					}
					CHECK(Ending == 1 || !Reads(Eva));
					CHECK(Ending == 1 || !NiaReads()); // also while the one who gave them goes on
				}
				CHECK(!NiaReads());
			}
		});

		Run("access: a user with no role is refused every way in, and a model nobody is given is the administrators' alone (A1, A2)", [&]
		{
			const FSalesWorld World = Build("norole");
			As(World.Nia, [&](FEnv& Env)
			{
				const FRecordset Orders = Env["sale.order"];
				const FRecordset One = Orders.Browse({World.Own});
				CHECK_ACCESS("you may not read Sales order records (sale.order)", Base::Search(Orders, FDomain()));
				CHECK_ACCESS("you may not read", Base::SearchCount(Orders, FDomain()));
				CHECK_ACCESS("you may not read", One.Get("name"));
				CHECK_ACCESS("you may not read", One.Get(Sale::Amount));
				CHECK_ACCESS("you may not read", One.Get("total_amount"));
				CHECK_ACCESS("you may not read", One.Get("partner_email"));
				CHECK_ACCESS("you may not read", One.Related("line_ids"));
				CHECK_ACCESS("you may not read", One.Related("partner_id"));
				CHECK_ACCESS("you may not read", One.Sum(Sale::Amount));
				CHECK_ACCESS("you may not read", Orders.ReadGroup(FDomain(), {}, {"__count"}));
				CHECK_ACCESS("you may not read", Orders.ForEachBatch(FDomain(), 10, [](const FRecordset&) {}));
				CHECK_ACCESS("you may not read", Base::NameSearch(Orders, "O", FDomain(), 10));
				CHECK_ACCESS("you may not read", One.Exists());
				CHECK_ACCESS("you may not", Base::Create(Orders, Env.Vals({{"partner_id", FValue::Ref(World.Partner)}})));
				CHECK_ACCESS("you may not create", Orders.CreateMany({Env.Vals({{"name", "X"}, {"partner_id", FValue::Ref(World.Partner)}})}));
				CHECK_ACCESS("you may not write", Base::Write(One, Env.Vals({{"amount", 1.0}})));
				CHECK_ACCESS("you may not unlink", Base::Unlink(One));
				CHECK_ACCESS("you may not", Base::Copy(One, Env.Vals({})));
				CHECK_ACCESS("you may not", Sale::Confirm(One));
				CHECK_ACCESS("you may not", Sale::Total(One));
				CHECK_ACCESS("(res.partner)", Env["res.partner"].Browse({World.Partner}).Get("name"));
				CHECK_ACCESS("(sale.order.line)", Base::Search(Env["sale.order.line"], FDomain{{"order_id.name", ST_EQ, "O-own"}}));
			});
			// Nothing the refused calls tried was kept.
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Base::SearchCount(Env["sale.order"], FDomain()), int64_t{4});
				CHECK_EQ(Env["sale.order"].Browse({World.Own}).Get("amount").AsFloat(), 0.0);
			});
			// Scheduled jobs and the test's vaults have no access rows: an administrator works with
			// them, nobody else does, whatever else they may do.
			As(2, [&](FEnv& Env)
			{
				CHECK(Base::SearchCount(Env["ir.cron"], FDomain()) >= 0);
				CHECK(!Base::Create(Env["t.note"], Env.Vals({{"name", "an administrator's"}})).IsEmpty());
			});
			for (const st_id Uid : {World.Lea, World.Max})
			{
				As(Uid, [&](FEnv& Env)
				{
					CHECK_ACCESS("(ir.cron)", Base::Search(Env["ir.cron"], FDomain()));
					CHECK_ACCESS("you may not create Note records (t.note)", Base::Create(Env["t.note"], Env.Vals({{"name", "x"}})));
					CHECK_ACCESS("(ir.model.data)", Base::Search(Env["ir.model.data"], FDomain()));
					CHECK(!Env.Ref("base.main_company").IsEmpty()); // an external id is still found: the lookup is the system's
				});
			}
		});

		Run("access: records the rules hide are in no search, count, sum, batch or name search, and each company's stay its own (B1, B11, X2)", [&]
		{
			const FSalesWorld World = Build("hidden");
			CHECK_EQ(Finds(World.Sal), Sorted({World.Own, World.Nobody})); // their own, and nobody's
			// An order shows its customer's address also to whom may look at orders and not at contacts (as in Odoo).
			st_id Clerk = 0;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.partner"].Browse({World.Partner}), Env.Vals({{"email", "customer@example.com"}}));
				Clerk = MakeUser(Env, "clerk", {MakeRole(Env, World, "Orders alone", {}, "allow", "perm_read")}, World.CompanyA, {World.CompanyA});
				Env.Commit();
			});
			As(Clerk, [&](FEnv& Env)
			{
				CHECK_ACCESS("(res.partner)", Env["res.partner"].Browse({World.Partner}).Get("name"));
				CHECK_EQ(Env["sale.order"].Browse({World.Own}).Get("partner_email").AsStr(), std::string_view("customer@example.com"));
			});
			CHECK_EQ(Finds(World.Sam), Sorted({World.Other, World.Nobody}));
			CHECK_EQ(Finds(World.Lea), Sorted({World.Own, World.Other, World.Nobody})); // all of company A
			CHECK_EQ(Finds(World.Max), Sorted({World.Own, World.Other, World.Nobody}));
			CHECK_EQ(Finds(World.Bob), (std::vector<st_id>{World.Abroad}));                           // company B's salesperson: nothing of A
			CHECK_EQ(Finds(World.Duo), Sorted({World.Own, World.Other, World.Nobody, World.Abroad})); // works in both
			As(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Orders = Env["sale.order"];
				CHECK_EQ(Base::SearchCount(Orders, FDomain()), int64_t{2});
				const auto Total = Orders.ReadGroup(FDomain(), {}, {"__count", "total_amount:sum"});
				CHECK_EQ(Total.size(), size_t{1});
				CHECK_EQ(Total.at(0).at(0).AsInt(), int64_t{2});
				CHECK_EQ(Total.at(0).at(1).AsFloat(), 22.0);
				CHECK_EQ(Orders.ReadGroup(FDomain(), {"user_id"}, {"__count"}).size(), size_t{2});
				uint32_t Batched = 0;
				Orders.ForEachBatch(FDomain(), 1, [&](const FRecordset& Batch)
				{
					Batched += Batch.Num();
					CHECK(!Batch.Contains(World.Other) && !Batch.Contains(World.Abroad));
				});
				CHECK_EQ(Batched, 2U);
				CHECK_EQ(Sorted(Base::NameSearch(Orders, "O-", FDomain(), 100).Ids()), Sorted({World.Own, World.Nobody}));
				// Asking for a hidden record by what it is finds nothing.
				CHECK(Base::Search(Orders, FDomain{{"id", ST_EQ, static_cast<int64_t>(World.Other)}}).IsEmpty());
				CHECK(Base::Search(Orders, FDomain{{"name", ST_EQ, "O-other"}}).IsEmpty());
				CHECK(Base::Search(Orders, FDomain{{"id", ST_IN, FValue::Ids({World.Other, World.Abroad})}}.WithArchived()).IsEmpty());
				CHECK(Base::Search(Orders, FDomain{{"user_id", ST_EQ, FValue::Ref(World.Sam)}} || FDomain{{"company_id", ST_EQ, FValue::Ref(World.CompanyB)}}).IsEmpty());
				CHECK_EQ(Base::SearchCount(Orders, !FDomain{{"id", ST_EQ, static_cast<int64_t>(World.Own)}}), int64_t{1});
				CHECK_EQ(Base::SearchCount(Env["sale.order.line"], FDomain()), int64_t{3}); // a line goes with its order
			});
			// The context's company must be one of the user's; with it, the same records are seen.
			As(World.Duo, [&](FEnv& Env)
			{
				const FContextScope Scope = Env.WithContext({{"company_id", FValue::Ref(World.CompanyB)}});
				CHECK_EQ(Base::SearchCount(Env["sale.order"], FDomain()), int64_t{4});
			});
			// The loyalty app's rule, as its library declares it: a card is seen by who handed it out.
			st_id Theirs = 0;
			st_id Mine = 0;
			st_id Loy = 0;
			AsSystem([&](FEnv& Env)
			{
				Theirs = Base::Create(Env["loyalty.card"], Env.Vals({{"name", "Cy"}, {"points", 5}})).Id();
				Loy = MakeUser(Env, "loy", {Env.Ref("loyalty.group_loyalty_user").Id()}, World.CompanyA, {World.CompanyA});
				Env.Commit();
			});
			As(World.Sal, [&](FEnv& Env)
			{ CHECK_ACCESS("(loyalty.card)", Base::Search(Env["loyalty.card"], FDomain())); });
			As(Loy, [&](FEnv& Env)
			{
				const FRecordset Cards = Env["loyalty.card"];
				Mine = Base::Create(Cards, Env.Vals({{"name", "Lo"}, {"points", 3}})).Id();
				Env.Commit();
				CHECK_EQ(Base::Search(Cards, FDomain()).Ids(), (std::vector<st_id>{Mine}));
				CHECK_EQ(std::string(Cards.Browse({Mine}).Get("label").AsStr()), std::string("Lo (3)"));
				CHECK_ACCESS(OutOfReach, Cards.Browse({Theirs}).Get("points"));
				// A search on a model they may read (contacts) cannot look into one they may not (orders).
				CHECK_ERROR("model 'res.partner' has no field 'order_ids'", Base::Search(Env["res.partner"], FDomain{{"order_ids.name", ST_EQ, "O-own"}}));
				CHECK_ACCESS(OutOfReach, Base::Write(Cards.Browse({Theirs}), Env.Vals({{"points", 99}})));
			});
			As(2, [&](FEnv& Env)
			{ CHECK_EQ(Sorted(Base::Search(Env["loyalty.card"], FDomain()).Ids()), Sorted({Theirs, Mine})); });
		});

		Run("access: reading a hidden record by its id is refused like reading one that does not exist; holding it is not (B2)", [&]
		{
			const FSalesWorld World = Build("byid");
			const auto Without = [](std::string Text, st_id Id)
			{
				const std::string Number = "(" + std::to_string(Id) + ")";
				const size_t At = Text.find(Number);
				return At == std::string::npos ? Text : Text.replace(At, Number.size(), "(#)");
			};
			As(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Orders = Env["sale.order"];
				const FRecordset Both = Orders.Browse({World.Own, World.Other}); // holding a hidden record refuses nothing
				CHECK_EQ(Both.Num(), 2U);
				CHECK_EQ(std::string(Both[0].Get("name").AsStr()), std::string("O-own"));
				std::string Hidden;
				std::string Missing;
				try
				{
					std::ignore = Both[1].Get("name");
				}
				catch (const FAccessError& Why)
				{
					Hidden = Why.what();
				}
				try
				{
					std::ignore = Orders.Browse({999999}).Get("name");
				}
				catch (const FAccessError& Why)
				{
					Missing = Why.what();
				}
				CHECK(!Hidden.empty() && !Strata::HasPart(Hidden, "O-other"));
				CHECK_EQ(Without(Hidden, World.Other), Without(Missing, 999999));
				CHECK_EQ(Orders.Browse({World.Other, 999999, World.Own}).Exists().Ids(), (std::vector<st_id>{World.Own}));
				// Every way of reading one value of it.
				const FRecordset Theirs = Both[1];
				CHECK_ACCESS(OutOfReach, Theirs.Get(Sale::Amount));
				CHECK_ACCESS(OutOfReach, Theirs.Get("total_amount"));  // stored, worked out
				CHECK_ACCESS(OutOfReach, Theirs.Get("partner_email")); // read through a link
				CHECK_ACCESS(OutOfReach, Theirs.Get("user_id"));
				CHECK_ACCESS(OutOfReach, Theirs.Related("line_ids"));
				CHECK_ACCESS(OutOfReach, Theirs.Related("partner_id"));
				CHECK_ACCESS(OutOfReach, Theirs.Get("line_ids"));
				CHECK_ACCESS(OutOfReach, Both.Sum(Sale::TotalAmount)); // a sum over a set with a hidden record in it
				CHECK_ACCESS(OutOfReach, Both.Sum(Sale::Amount));
				CHECK_ACCESS(OutOfReach, Base::Copy(Theirs, Env.Vals({})));
				CHECK_EQ(Both[0].Sum(Sale::Amount), 0.0);
				// A read that failed did not leave the record readable.
				CHECK_ACCESS(OutOfReach, Theirs.Get("name"));
				// Nor does a change that brought it into reach and was taken back.
				Base::Write(Theirs.Sudo(), Env.Vals({{"user_id", FValue::Ref(World.Sal)}}));
				CHECK_EQ(std::string(Theirs.Get("name").AsStr()), std::string("O-other"));
				Env.Rollback();
				CHECK_ACCESS(OutOfReach, Theirs.Get("name"));
			});
			// To the system a missing record is just missing.
			AsSystem([&](FEnv& Env)
			{ CHECK_ERROR("record sale.order(999999) does not exist", Env["sale.order"].Browse({999999}).Get("name")); });
		});

		Run("access: a line is out of reach as soon as its order is, within one request, and back with it", [&]
		{
			const FSalesWorld World = Build("main");
			As(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Order = Env["sale.order"].Browse({World.Own});
				const FRecordset Line = Order.Related("line_ids")[0];
				const auto Ask = [&]
				{ Core::RequireReadable(Core::Owner(Env.Raw()), Core::CacheOf(Line.Raw().cache), Line.Raw()); };
				Ask();
				Base::Write(Order.Sudo(), Env.Vals({{"user_id", FValue::Ref(World.Sam)}}));
				CHECK_ACCESS("sale.order.line", Ask());
				Base::Write(Order.Sudo(), Env.Vals({{"user_id", FValue::Ref(World.Sal)}}));
				Ask();
				CHECK_EQ(std::string(Line.Get("name").AsStr()), std::string("line"));
				// The same for the record that is changed itself.
				const auto AskOrder = [&]
				{ Core::RequireReadable(Core::Owner(Env.Raw()), Core::CacheOf(Order.Raw().cache), Order.Raw()); };
				AskOrder();
				Base::Write(Order.Sudo(), Env.Vals({{"user_id", FValue::Ref(World.Sam)}}));
				CHECK_ACCESS("sale.order", AskOrder());
			});
		});

		Run("access: a search cannot look through a link at records the rules hide; a list shows the readable ones; a hidden target is an id and no more (B3, B4)", [&]
		{
			const FSalesWorld World = Build("links");
			st_id Mine = 0;
			st_id Theirs = 0;
			st_id OnMine = 0;
			st_id OnTheirs = 0;
			AsSystem([&](FEnv& Env)
			{
				Mine = Base::Create(Env["t.vault"], Env.Vals({{"name", "mine"}, {"owner_id", FValue::Ref(2)}})).Id();
				Theirs = Base::Create(Env["t.vault"], Env.Vals({{"name", "theirs"}, {"owner_id", FValue::Ref(World.Sal)}})).Id();
				OnMine = Base::Create(Env["t.note"], Env.Vals({{"name", "on mine"}, {"vault_id", FValue::Ref(Mine)}})).Id();
				OnTheirs = Base::Create(Env["t.note"], Env.Vals({{"name", "on theirs"}, {"vault_id", FValue::Ref(Theirs)}})).Id();
				Env.Commit();
			});
			As(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Partners = Env["res.partner"];
				const std::vector<st_id> Customer{World.Partner};
				// The customer has a hidden order with an extra amount of 900, sold by sam: none of it can be found out.
				CHECK(Base::Search(Partners, FDomain{{"order_ids.amount", ST_GT, 500.0}}).IsEmpty());
				CHECK(Base::Search(Partners, FDomain{{"order_ids.name", ST_EQ, "O-other"}}).IsEmpty());
				CHECK(Base::Search(Partners, FDomain{{"order_ids.user_id.login", ST_EQ, "sam"}}).IsEmpty());
				CHECK(Base::Search(Partners, FDomain{{"order_ids.line_ids.price", ST_GE, 100.0}}).IsEmpty());
				CHECK(Base::Search(Partners, FDomain{{"order_ids", ST_IN, FValue::Ids({World.Other, World.Abroad})}}).IsEmpty());
				CHECK(Base::Search(Env["sale.order.line"], FDomain{{"order_id.name", ST_EQ, "O-other"}}).IsEmpty());
				CHECK(Base::Search(Env["sale.order.line"], FDomain{{"order_id", ST_EQ, FValue::Ref(World.Other)}}).IsEmpty());
				// What they may read is found the same ways.
				CHECK_EQ(Base::Search(Partners, FDomain{{"order_ids.name", ST_EQ, "O-own"}}).Ids(), Customer);
				CHECK_EQ(Base::Search(Partners, FDomain{{"order_ids.line_ids.price", ST_EQ, 7.0}}).Ids(), Customer);
				CHECK_EQ(Base::Search(Partners, FDomain{{"order_ids", ST_IN, FValue::Ids({World.Other, World.Own})}}).Ids(), Customer);
				// The customer's list of orders shows the readable ones, however it is read.
				CHECK_EQ(Sorted(Partners.Browse({World.Partner}).Related("order_ids").Ids()), Sorted({World.Own, World.Nobody}));
				CHECK_EQ(Partners.Browse({World.Partner}).Related("order_ids").Sum(Sale::TotalAmount), 22.0);
			});
			As(World.Lea, [&](FEnv& Env)
			{
				CHECK_EQ(Base::Search(Env["res.partner"], FDomain{{"order_ids.amount", ST_GT, 500.0}}).Ids(), (std::vector<st_id>{World.Partner}));
				CHECK_EQ(Sorted(Env["res.partner"].Browse({World.Partner}).Related("order_ids").Ids()), Sorted({World.Own, World.Other, World.Nobody}));
			});
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["res.partner"].Browse({World.Partner}).Related("order_ids").Num(), 4U); });
			// A note on someone else's vault: the administrator reads the note, and gets the vault's id from it, no more.
			As(2, [&](FEnv& Env)
			{
				const FRecordset Notes = Env["t.note"];
				CHECK_EQ(std::string(Notes.Browse({OnMine}).Related("vault_id").Get("name").AsStr()), std::string("mine"));
				const FRecordset Target = Notes.Browse({OnTheirs}).Related("vault_id");
				CHECK_EQ(Target.Id(), Theirs);
				CHECK_ACCESS(OutOfReach, Target.Get("name"));
				CHECK_ACCESS(OutOfReach, Target.Related("note_ids"));
				CHECK(Base::Search(Notes, FDomain{{"vault_id.name", ST_EQ, "theirs"}}).IsEmpty());
				CHECK_EQ(Base::Search(Notes, FDomain{{"vault_id.name", ST_EQ, "mine"}}).Ids(), (std::vector<st_id>{OnMine}));
				CHECK_EQ(std::string(Target.Sudo().Get("name").AsStr()), std::string("theirs")); // sudo is how code shows its name
			});
		});

		Run("access: a record named by a link has that name for whoever reads it, as the link shows it to them; what it leads to stays out of reach", [&]
		{
			const FSalesWorld World = Build("links");
			st_id Key = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Theirs = Base::Create(Env["t.vault"], Env.Vals({{"name", "theirs"}, {"owner_id", FValue::Ref(World.Sal)}}));
				Key = Base::Create(Env["t.key"], Env.Vals({{"vault_id", FValue::Ref(Theirs.Id())}})).Id();
				Env.Commit();
			});
			As(2, [&](FEnv& Env)
			{
				const FRecordset Mine = Env["t.key"].Browse({Key});
				CHECK_EQ(std::string(Base::DisplayName(Mine)), std::string("theirs"));
				CHECK_ACCESS(OutOfReach, Mine.Related("vault_id").Get("name"));
			});
			As(World.Sal, [&](FEnv& Env)
			{ CHECK_ACCESS("", Base::DisplayName(Env["t.key"].Browse({Key}))); }); // who may not read keys learns no name from one
		});

		Run("access: any and not any count only the linked records the user may read", [&]
		{
			const FSalesWorld World = Build("any");
			const FDomain Large{{.Field = "amount", .OperatorCode = ST_GT, .Value = 500.0}};
			const FDomain OnlyTheCustomer{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Partner)}};
			As(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Partners = Env["res.partner"];
				const std::vector<st_id> Customer{World.Partner};
				// The customer's hidden order of 900, sold by sam, is no order of theirs for "any" nor for "not any".
				CHECK(Base::Search(Partners, FDomain::SomeLinked("order_ids", Large)).IsEmpty());
				CHECK_EQ(Base::Search(Partners, OnlyTheCustomer && FDomain::NoLinked("order_ids", Large)).Ids(), Customer);
				CHECK(Base::Search(Partners, FDomain::SomeLinked("order_ids", FDomain::Any({{{"name", ST_EQ, "O-other"}}, {{"user_id.login", ST_EQ, "sam"}}}))).IsEmpty());
				CHECK(Base::Search(Partners, FDomain::SomeLinked("order_ids", FDomain::SomeLinked("line_ids", {{"price", ST_GE, 100.0}}))).IsEmpty());
				CHECK(Base::Search(Env["sale.order.line"], FDomain::SomeLinked("order_id", {{"name", ST_EQ, "O-other"}})).IsEmpty());
				// What they may read is found the same ways.
				CHECK_EQ(Base::Search(Partners, FDomain::SomeLinked("order_ids", {{"name", ST_EQ, "O-own"}})).Ids(), Customer);
				CHECK_EQ(Base::Search(Partners, FDomain::SomeLinked("order_ids.line_ids", {{"price", ST_EQ, 7.0}})).Ids(), Customer);
				CHECK(Base::Search(Partners, OnlyTheCustomer && FDomain::NoLinked("order_ids", {{"name", ST_EQ, "O-own"}})).IsEmpty());
			});
			As(World.Lea, [&](FEnv& Env)
			{
				CHECK_EQ(Base::Search(Env["res.partner"], FDomain::SomeLinked("order_ids", Large)).Ids(), (std::vector<st_id>{World.Partner}));
				CHECK(Base::Search(Env["res.partner"], OnlyTheCustomer && FDomain::NoLinked("order_ids", Large)).IsEmpty());
			});
		});

		Run("access: a hidden record cannot be changed or deleted, one out of reach cannot be made, and a write is checked before the change only (B5, B6, B7)", [&]
		{
			const FSalesWorld World = Build("writes");
			st_id Del = 0;
			st_id Made = 0;
			AsSystem([&](FEnv& Env) { // a salesperson who may also delete: the rules still say which orders
				Del = MakeUser(Env, "del", {MakeRole(Env, World, "Deleter", {World.Salesman}, "allow", "perm_unlink")}, World.CompanyA, {World.CompanyA});
				Env.Commit();
			});
			As(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Orders = Env["sale.order"];
				const FRecordset Own = Orders.Browse({World.Own});
				const FValue Customer = FValue::Ref(World.Partner);
				CHECK_ACCESS(OutOfReach + " change it", Base::Write(Orders.Browse({World.Other}), Env.Vals({{"amount", 1.0}})));
				CHECK_ACCESS(OutOfReach, Base::Write(Orders.Browse({World.Own, World.Other}), Env.Vals({{"amount", 1.0}}))); // one hidden among them: none is written
				CHECK_ACCESS(OutOfReach, Base::Write(Orders.Browse({World.Abroad}), Env.Vals({{"company_id", FValue::Ref(World.CompanyA)}})));
				CHECK_ACCESS(OutOfReach, Sale::Confirm(Orders.Browse({World.Other}))); // a method's own write is checked (B13)
				CHECK_ACCESS("you may not unlink", Base::Unlink(Own));                 // salespeople delete nothing
				CHECK(Base::Write(Own, Env.Vals({{"amount", 3.0}})));
				// A new order must be one they may make: not a colleague's, not the other company's.
				CHECK_ACCESS("you may not create this Sales order record", Base::Create(Orders, Env.Vals({{"partner_id", Customer}, {"user_id", FValue::Ref(World.Sam)}})));
				CHECK_ACCESS("you may not create", Base::Create(Orders, Env.Vals({{"partner_id", Customer}, {"company_id", FValue::Ref(World.CompanyB)}})));
				CHECK_ACCESS("you may not create", Orders.CreateMany({Env.Vals({{"partner_id", Customer}}), Env.Vals({{"partner_id", Customer}, {"user_id", FValue::Ref(World.Sam)}})})); // all, or none
				{
					const FContextScope Scope = Env.WithContext({{"default_user_id", FValue::Ref(World.Sam)}});
					CHECK_ACCESS("you may not create", Base::Create(Orders, Env.Vals({{"partner_id", Customer}})));
				}
				{ // working "for" a company that is not theirs is refused wherever the company is asked for
					const FContextScope Scope = Env.WithContext({{"company_id", FValue::Ref(World.CompanyB)}});
					CHECK_ACCESS("is not one of the companies you work in", Base::Create(Orders, Env.Vals({{"partner_id", Customer}})));
					CHECK_ACCESS("is not one of the companies you work in", Env.Company());
				}
				const FRecordset New = Base::Create(Orders, Env.Vals({{"partner_id", Customer}, {"line_ids", FCommand::List({FCommand::Create(Env.Vals({{"name", "pen"}, {"price", 2.0}}))})}}));
				Made = New.Id();
				CHECK_EQ(New.Get("user_id").AsInt(), static_cast<int64_t>(World.Sal)); // theirs by default
				CHECK_EQ(New.Get("company_id").AsInt(), static_cast<int64_t>(World.CompanyA));
				const FRecordset Two = Orders.CreateMany({Env.Vals({{"partner_id", Customer}}), Env.Vals({{"partner_id", Customer}})});
				CHECK_EQ(Two.Num(), 2U);
				// As in Odoo, a write is checked before the change only: they may hand an order of theirs
				// to a colleague, and it is out of their reach from then on.
				const FRecordset Given = Two[0];
				CHECK(Base::Write(Given, Env.Vals({{"user_id", FValue::Ref(World.Sam)}})));
				CHECK(Base::Search(Orders, FDomain{{"id", ST_EQ, Given.Id()}}).IsEmpty());
				CHECK_ACCESS(OutOfReach + " change it", Base::Write(Given, Env.Vals({{"user_id", FValue::Ref(World.Sal)}})));
				Env.Commit();
			});
			As(Del, [&](FEnv& Env)
			{
				const FRecordset Orders = Env["sale.order"];
				CHECK_ACCESS(OutOfReach + " delete it", Base::Unlink(Orders.Browse({World.Other})));
				CHECK_ACCESS(OutOfReach, Base::Unlink(Orders.Browse({World.Nobody, World.Other})));
				CHECK(Base::Unlink(Orders.Browse({World.Nobody}))); // nobody's is in reach, and its lines go with it
				Env.Commit();
			});
			AsSystem([&](FEnv& Env) { // what was refused left nothing, read back from storage
				const FRecordset Orders = Env["sale.order"];
				CHECK_EQ(Base::SearchCount(Orders, FDomain()), int64_t{6}); // 4, less nobody's, plus the three sal made
				const FRecordset Other = Orders.Browse({World.Other});
				const FRecordset Own = Orders.Browse({World.Own});
				CHECK_EQ(Other.Get("amount").AsFloat(), 900.0);
				CHECK_EQ(std::string(Other.Get("state").AsStr()), std::string("draft"));
				CHECK_EQ(Own.Get("user_id").AsInt(), static_cast<int64_t>(World.Sal));
				CHECK_EQ(Own.Get("company_id").AsInt(), static_cast<int64_t>(World.CompanyA));
				CHECK_EQ(Own.Get("amount").AsFloat(), 3.0);
				CHECK_EQ(Orders.Browse({World.Abroad}).Get("company_id").AsInt(), static_cast<int64_t>(World.CompanyB));
				CHECK_EQ(Orders.Browse({Made}).Get("total_amount").AsFloat(), 2.0);
				CHECK(Base::Search(Env["sale.order.line"], FDomain{{"order_id", ST_EQ, FValue::Ref(World.Nobody)}}).IsEmpty());
				CHECK_EQ(Base::SearchCount(Orders, FDomain{{"user_id", ST_EQ, FValue::Ref(World.Sam)}, {"id", ST_NE, static_cast<int64_t>(World.Other)}}), int64_t{1}); // the one sal handed over
			});
		});

		Run("access: a forbid wins over every allow, a remove stays with its role, and a rule forbidden to a role takes its records out (A3, A4, B10)", [&]
		{
			const FSalesWorld World = Build("combine");
			st_id Ina = 0;
			st_id Nod = 0;
			st_id Nod2 = 0;
			st_id Jus = 0;
			st_id Jus2 = 0;
			st_id Lok = 0;
			st_id MakePermanentName = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Personal = Env.Ref("sale.sale_order_personal_rule").Id();
				const st_id Confirmed = Env.Ref("sale.sale_order_confirmed").Id();
				MakePermanentName = MakeRole(Env, World, "MakePermanentName", {World.Salesman}, "forbid", "perm_create");
				const st_id NoDelete = MakeRole(Env, World, "NoDelete", {World.Manager}, "remove", "perm_unlink");
				const st_id JustAll = MakeRole(Env, World, "JustAll", {World.Salesman}, nullptr, nullptr);
				Base::Write(Env["res.groups"].Browse({JustAll}), Env.Vals({{"remove_rule_ids", FValue::Ids({Personal})}}));
				const st_id Locked = MakeRole(Env, World, "Locked", {}, nullptr, nullptr);
				Base::Write(Env["res.groups"].Browse({Locked}), Env.Vals({{"forbid_rule_ids", FValue::Ids({Confirmed})}}));
				Ina = MakeUser(Env, "ina", {MakePermanentName, World.Manager}, World.CompanyA, {World.CompanyA});
				Nod = MakeUser(Env, "nod", {NoDelete}, World.CompanyA, {World.CompanyA});
				Nod2 = MakeUser(Env, "nod2", {NoDelete, World.Manager}, World.CompanyA, {World.CompanyA});
				Jus = MakeUser(Env, "jus", {JustAll}, World.CompanyA, {World.CompanyA});
				Jus2 = MakeUser(Env, "jus2", {JustAll, World.Salesman}, World.CompanyA, {World.CompanyA});
				Lok = MakeUser(Env, "lok", {World.Manager, Locked}, World.CompanyA, {World.CompanyA});
				Base::Write(Env["sale.order"].Browse({World.Other}), Env.Vals({{"state", "sale"}})); // one confirmed order
				Env.Commit();
			});
			const auto NewOrder = [&](FEnv& Env)
			{ return Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(World.Partner)}})); };
			// MakePermanentName forbids making orders: holding Manager as well does not give it back, but gives the rest.
			As(Ina, [&](FEnv& Env)
			{
				CHECK_ACCESS("you may not create Sales order records", NewOrder(Env));
				CHECK(Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"amount", 1.0}})));
			});
			// A role built on MakePermanentName cannot be given what MakePermanentName forbids.
			As(2, [&](FEnv& Env)
			{
				const st_id Plus = Base::Create(Env["res.groups"], Env.Vals({{"name", "InternPlus"}, {"implied_ids", FValue::Ids({MakePermanentName})}})).Id();
				CHECK_ERROR("forbidden by", Base::Create(Env["ir.model.access"], Env.Vals({{"name", "back in"}, {"model_id", FValue::Ref(World.OrderModel)}, {"group_id", FValue::Ref(Plus)}, {"perm_create", true}})));
			});
			// NoDelete takes deleting away from what it is built on; Manager held directly still gives it.
			As(Nod, [&](FEnv& Env)
			{
				CHECK(Base::Write(Env["sale.order"].Browse({World.Nobody}), Env.Vals({{"amount", 2.0}})));
				CHECK_ACCESS("you may not unlink Sales order records", Base::Unlink(Env["sale.order"].Browse({World.Nobody})));
			});
			As(Nod2, [&](FEnv& Env)
			{ CHECK(Base::Unlink(NewOrder(Env))); });
			// JustAll takes the "own orders" rule off: with no rule switched on, the company's orders are all in reach.
			// Holding Salesman as well switches it on again (Odoo: the rules of all held roles, one of them enough).
			CHECK_EQ(Finds(Jus), Sorted({World.Own, World.Other, World.Nobody}));
			CHECK_EQ(Finds(Jus2), (std::vector<st_id>{World.Nobody}));
			// "Confirmed orders" forbidden to Locked: its holders read them, and change or delete only the others.
			As(Lok, [&](FEnv& Env)
			{
				const FRecordset Orders = Env["sale.order"];
				CHECK_EQ(Sorted(Base::Search(Orders, FDomain()).Ids()), Sorted({World.Own, World.Other, World.Nobody}));
				CHECK_EQ(std::string(Orders.Browse({World.Other}).Get("state").AsStr()), std::string("sale"));
				CHECK_ACCESS(OutOfReach + " change it", Base::Write(Orders.Browse({World.Other}), Env.Vals({{"amount", 1.0}})));
				CHECK_ACCESS("sale.order(" + std::to_string(World.Other) + ")", Base::Write(Orders.Browse({World.Own, World.Other}), Env.Vals({{"amount", 1.0}}))); // names the one in the way
				CHECK_ACCESS(OutOfReach + " delete it", Base::Unlink(Orders.Browse({World.Other})));
				CHECK(Base::Write(Orders.Browse({World.Own}), Env.Vals({{"amount", 4.0}})));
				CHECK(Sale::Confirm(Orders.Browse({World.Own})));                                                              // a draft may be confirmed: the check is before the change
				CHECK_ACCESS(OutOfReach + " change it", Base::Write(Orders.Browse({World.Own}), Env.Vals({{"amount", 5.0}}))); // and is then out of their hands
				CHECK_EQ(std::string(Orders.Browse({World.Own}).Get("state").AsStr()), std::string("sale"));
				CHECK(Base::Unlink(NewOrder(Env)));
			});
			As(World.Max, [&](FEnv& Env)
			{ CHECK(Base::Write(Env["sale.order"].Browse({World.Other}), Env.Vals({{"amount", 901.0}}))); }); // not Locked: the rule is off for them
		});

		Run("access: a change to a role reaches its holders at once, in requests already open too, and not before it is committed (A5)", [&]
		{
			const FSalesWorld World = Build("regen");
			st_id Jobs = 0;
			auto Open = Host::NewEnvAs(World.Sal); // a request that stays open across the changes
			FEnv Sal(Open.get());
			CHECK_ACCESS("(ir.cron)", Base::Search(Sal["ir.cron"], FDomain()));
			AsSystem([&](FEnv& Env)
			{
				Jobs = Base::Create(Env["res.groups"], Env.Vals({{"name", "Jobs"}})).Id();
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "jobs"}, {"model_id", FValue::Ref(Env.Ref("base.model_ir_cron").Id())}, {"group_id", FValue::Ref(Jobs)}, {"perm_read", true}}));
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Link(Env["res.groups"].Browse({Jobs}))}}));
				CHECK_ACCESS("(ir.cron)", Base::Search(Sal["ir.cron"], FDomain())); // not committed: nobody else sees it
				Env.Commit();
			});
			CHECK(Base::SearchCount(Sal["ir.cron"], FDomain()) >= 0); // no restart, no new request
			// An administrator's own uncommitted change counts for the administrator's request, and is gone with a rollback.
			As(2, [&](FEnv& Env)
			{
				CHECK(Base::SearchCount(Env["sale.order"], FDomain()) > 0);
				const FRecordset Blind = Base::Create(Env["res.groups"], Env.Vals({{"name", "Blind"}}));
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "no orders"}, {"model_id", FValue::Ref(World.OrderModel)}, {"group_id", FValue::Ref(Blind.Id())}, {"mode", "forbid"}, {"perm_read", true}}));
				CHECK(Base::SearchCount(Env["sale.order"], FDomain()) > 0); // a role nobody holds changes nothing
				Base::Write(Env["res.users"].Browse({2, World.Max}), Env.Vals({{"group_ids", FValue::Link(Blind)}}));
				CHECK_ACCESS("you may not read Sales order records", Base::Search(Env["sale.order"], FDomain()));
				if (!Program().Postgres.empty())
				{ // what is not committed is nobody else's (the store in memory does not keep transactions apart)
					CHECK_EQ(Finds(World.Max).size(), size_t{3});
				}
				Env.Rollback();
				CHECK(Base::SearchCount(Env["sale.order"], FDomain()) > 0);
				CHECK_EQ(Finds(World.Max).size(), size_t{3});
			});
			AsSystem([&](FEnv& Env) { // the role loses its row; a user is archived
				Base::Unlink(Base::Search(Env["ir.model.access"], FDomain{{.Field = "group_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Jobs)}}));
				Base::Write(Env["res.users"].Browse({World.Sam}), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			CHECK_ACCESS("(ir.cron)", Base::Search(Sal["ir.cron"], FDomain()));
			As(World.Sam, [&](FEnv& Env)
			{ CHECK_ACCESS("you may not read", Base::Search(Env["sale.order"], FDomain())); }); // an archived user may do nothing
			// A record an open request has looked at is out of its reach as soon as it is out of its person's: it reads no more of it.
			const FRecordset Own = Sal["sale.order"].Browse({World.Own});
			CHECK_EQ(Own.Get("name").AsStr(), std::string_view("O-own"));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"company_id", FValue::Ref(World.CompanyB)}, {"company_ids", FValue::Ids({World.CompanyB})}}));
				Env.Commit();
			});
			CHECK_ACCESS(OutOfReach, Own.Related("line_ids"));
		});
	}

	void SudoAndRuleTests()
	{
		Run("access: the database decides: rights changed there by anyone else count from the next request on, a role taken away, a right given, a user archived", [&]
		{
			const FSalesWorld World = Build("truth");
			CHECK_EQ(Finds(World.Sal).size(), size_t{2}); // worked out, and kept in memory
			CHECK_EQ(Finds(World.Max).size(), size_t{3});
			if (Program().Postgres.empty())
			{ // the store in memory is this process's alone: nobody else can change it
				Skip("nobody else can change what this process keeps in memory");
				return;
			}
			// Another server, or somebody with a database program: nothing of this process is told.
			const auto Elsewhere = [](const std::function<void(Core::IStore&)>& Change, bool bKept = true)
			{
				const std::unique_ptr<Core::IStore> Other = Core::TheRuntime().OwningDatabase().Connections.Schema().Connect();
				Other->Begin();
				Change(*Other);
				bKept ? Other->Commit() : Other->Rollback();
			};
			const Core::FModelClass& Users = RequirePointed(Core::TheRuntime().OwningDatabase().ModelRegistry->Get(Core::MakePermanentName("res.users")));
			const Core::FField& Roles = RequirePointed(Users.FieldNamed(Core::MakePermanentName("group_ids")));
			const Core::FRelSpec Held{.Table = Roles.RelationTableName, .HolderColumn = Roles.RelationColumn1, .LinkedColumn = Roles.RelationColumn2};
			const std::vector<st_id> SalesRole{World.Salesman};
			Elsewhere([&](Core::IStore& Other)
			{ Other.RelRemove(Held, {World.Sal}, &SalesRole); }, false);
			CHECK_EQ(Finds(World.Sal).size(), size_t{2}); // taken back: nothing changed
			Elsewhere([&](Core::IStore& Other)
			{ Other.RelRemove(Held, {World.Sal}, &SalesRole); });
			As(World.Sal, [&](FEnv& Env)
			{ CHECK_ACCESS("you may not read", Base::Search(Env["sale.order"], FDomain())); });
			Elsewhere([&](Core::IStore& Other)
			{ Other.RelAdd(Held, World.Sal, {World.Manager}); });
			CHECK_EQ(Finds(World.Sal).size(), size_t{3});
			Elsewhere([&](Core::IStore& Other)
			{ Other.Update(Users.Table, {World.Max}, {{"active", Core::FVal::OfInt(0)}}); });
			As(World.Max, [&](FEnv& Env)
			{ CHECK_ACCESS("you may not read", Base::Search(Env["sale.order"], FDomain())); });
			// Also where it is the first thing asked in a piece of work: whom a record may be given to.
			const std::vector<st_id> AllDocumentsRole{World.AllDocs};
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = Env["sale.order"].Browse({World.Own});
				CHECK_EQ(Order.AllowedFor(World.Lea).Num(), 1U);
				Env.Commit();
				Elsewhere([&](Core::IStore& Other)
				{ Other.RelRemove(Held, {World.Lea}, &AllDocumentsRole); });
				CHECK(Order.AllowedFor(World.Lea).IsEmpty());
			});
		});

		Run("access: sudo reads what the rules hide and carries into links and methods; stored values are worked out over everything; what goes with a record goes (B12, B13, B14)", [&]
		{
			const FSalesWorld World = Build("sudo");
			st_id Ord = 0;
			AsSystem([&](FEnv& Env) { // may delete orders, and only read their lines; no rule is switched on for it, so the company's orders are all in reach
				const st_id OrderOnly = MakeRole(Env, World, "OrderOnly", {Env.Ref("base.group_user").Id()}, "allow", "perm_unlink");
				Base::Write(Base::Search(Env["ir.model.access"], FDomain{{.Field = "group_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(OrderOnly)}}), Env.Vals({{"perm_read", true}}));
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "lines"}, {"model_id", FValue::Ref(Env.Ref("sale.model_sale_order_line").Id())}, {"group_id", FValue::Ref(OrderOnly)}, {"perm_read", true}}));
				Ord = MakeUser(Env, "ord", {OrderOnly}, World.CompanyA, {World.CompanyA});
				Env.Commit();
			});
			As(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Orders = Env["sale.order"];
				const FRecordset Hidden = Orders.Browse({World.Other});
				CHECK_ACCESS(OutOfReach, Sale::Total(Hidden));
				CHECK_ACCESS(OutOfReach, Hidden.Get("name"));
				CHECK_EQ(std::string(Hidden.Sudo().Get("name").AsStr()), std::string("O-other"));
				CHECK(Hidden.Sudo().Related("partner_id").IsSudo() && Hidden.Sudo().Related("line_ids").IsSudo());
				CHECK_EQ(Hidden.Sudo().Related("line_ids").Num(), 1U);
				CHECK_EQ(Sale::Total(Hidden.Sudo()), 100.0);                        // a method called through sudo reads under it
				CHECK_ACCESS(OutOfReach, Hidden.Sudo().Sudo(false).Get("user_id")); // taken off again: checked again
				// What code under sudo read is its own: read again without sudo, the user is asked for (519).
				CHECK_ACCESS(OutOfReach, Hidden.Get("name"));
				CHECK_ACCESS(OutOfReach, Hidden.Get(Sale::Amount));
				CHECK_ACCESS(OutOfReach, Sale::Confirm(Hidden));
				CHECK_ACCESS(OutOfReach, Base::Write(Hidden, Env.Vals({{"amount", 0.0}})));
				// Their own order: a line more. The customer's revenue adds up the orders this user may see, when it is read:
				// the hidden one is not told of, not even as a part of a total.
				Base::Create(Env["sale.order.line"], Env.Vals({{"name", "more"}, {"order_id", FValue::Ref(World.Own)}, {"price", 20.0}}));
				CHECK_EQ(Orders.Browse({World.Own}).Get("total_amount").AsFloat(), 35.0);
				double Seen = 0;
				for (const FRecordset&& Order : Base::Search(Orders, FDomain{{.Field = "partner_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Partner)}}))
				{
					Seen += Order.Get("total_amount").AsFloat();
				}
				CHECK_EQ(Env["res.partner"].Browse({World.Partner}).Get("revenue").AsFloat(), Seen);
				CHECK(Seen + 100.0 <= 35.0 + 100.0 + 7.0 + 1000.0); // the hidden order's 100 is not in it
				CHECK(Sale::Confirm(Orders.Browse({World.Own})));
				Env.Commit();
			});
			As(World.Sal, [&](FEnv& Env) { // the amount is read along with the next fields from here on; under sudo it comes along only for rows the user may read (406)
				const FRecordset Orders = Env["sale.order"];
				const FRecordset Hidden = Orders.Browse({World.Other});
				const FRecordset Own = Orders.Browse({World.Own});
				CHECK(Own.Get(Sale::Amount) >= 0.0);
				CHECK_EQ(std::string(Hidden.Sudo().Get("name").AsStr()), std::string("O-other"));
				CHECK_ACCESS(OutOfReach, Hidden.Get(Sale::Amount));
				CHECK(!Own.Sudo().Get("name").AsStr().empty() && Own.Get(Sale::Amount) >= 0.0);
			});
			As(World.Sal, [&](FEnv& Env)
			{ CHECK_ACCESS(OutOfReach, Env["sale.order"].Browse({World.Other}).Get("name")); }); // nothing carries into the next request
			As(Ord, [&](FEnv& Env)
			{
				CHECK_ACCESS("you may not unlink Sales order line records", Base::Unlink(Env["sale.order"].Browse({World.Nobody}).Related("line_ids")));
				CHECK(Base::Unlink(Env["sale.order"].Browse({World.Nobody}))); // its lines go with it: that is the order's doing
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK(Base::Search(Env["sale.order.line"], FDomain{{"order_id", ST_EQ, FValue::Ref(World.Nobody)}}).IsEmpty());
				CHECK_EQ(Env["res.partner"].Browse({World.Partner}).Get("revenue").AsFloat(), 35.0 + 100.0 + 1000.0);
				CHECK_EQ(std::string(Env["sale.order"].Browse({World.Own}).Get("state").AsStr()), std::string("sale"));
			});
		});

		Run("access: a value code under sudo read is given to the user only when they may read its record, by every way of reading (519)", [&]
		{
			const FSalesWorld World = Build("sudokept");
			As(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Orders = Env["sale.order"];
				const FRecordset Own = Orders.Browse({World.Own});
				const FRecordset Hidden = Orders.Browse({World.Other});
				const FRecordset All = Orders.Browse({World.Own, World.Other});
				CHECK_EQ(All.Sudo().Sum(Sale::Amount), 900.0);
				CHECK_ACCESS(OutOfReach, Hidden.Get(Sale::Amount));
				CHECK_ACCESS(OutOfReach, Hidden.Get("amount"));
				CHECK_EQ(Own.Get(Sale::Amount), 0.0); // theirs, of the same column
				CHECK_EQ(Hidden.Sudo().Get(Sale::Amount), 900.0);
				CHECK_ACCESS(OutOfReach, All.Sum(Sale::Amount)); // a whole column, read directly by the app
				CHECK_EQ(All.Sudo().Sum(Sale::Amount), 900.0);
				CHECK_ACCESS(OutOfReach, Hidden.Get(Sale::Amount));
				// Worked out, linked, listed, and what is empty.
				CHECK_EQ(Hidden.Sudo().Get("total_amount").AsFloat(), 100.0);
				CHECK_ACCESS(OutOfReach, Hidden.Get("total_amount"));
				CHECK_EQ(Hidden.Sudo().Related("partner_id").Id(), World.Partner);
				CHECK_ACCESS(OutOfReach, Hidden.Related("partner_id"));
				CHECK_EQ(Hidden.Sudo().Related("line_ids").Num(), 1U);
				CHECK_ACCESS(OutOfReach, Hidden.Related("line_ids"));
				CHECK(Hidden.Sudo().Get("partner_email").IsNull());
				CHECK_ACCESS(OutOfReach, Hidden.Get("partner_email"));
				CHECK_ACCESS(OutOfReach, Base::Copy(Hidden, Env.Vals({})));
				// Of a model without rules everything is theirs still; of one they have no right to, nothing.
				const FRecordset Dollar = Env.Ref("base.USD");
				CHECK_EQ(std::string(Env["res.currency"].Browse({Dollar.Id()}).Sudo().Get("name").AsStr()), std::string(Env["res.currency"].Browse({Dollar.Id()}).Get("name").AsStr()));
				const FRecordset Job = Env["ir.cron"].Browse({1});
				(void)Job.Sudo().Exists();
				CHECK_ACCESS("(ir.cron)", Job.Get("name"));
			});
			As(World.Nia, [&](FEnv& Env) { // no right to read orders at all
				const FRecordset Own = Env["sale.order"].Browse({World.Own});
				CHECK_EQ(std::string(Own.Sudo().Get("name").AsStr()), std::string("O-own"));
				CHECK_ACCESS("you may not read Sales order records", Own.Get("name"));
				CHECK_EQ(Own.Sudo().Sum(Sale::Amount), 0.0);
				CHECK_ACCESS("you may not read Sales order records", Own.Sum(Sale::Amount));
			});
		});

		Run("access: a value read before its record was deleted is not read from it afterwards, by any way of reading (596)", [&]
		{
			const FSalesWorld World = Build("readgone");
			const auto Look = [&](FEnv& Env)
			{
				const FRecordset Order = Env["sale.order"].Browse({World.Own});
				CHECK_EQ(Order.Get(Sale::Amount), 0.0);
				CHECK_EQ(Order.Sum(Sale::Amount), 0.0);
				CHECK(Base::Unlink(Order.Sudo()));
				CHECK_ERROR("does not exist", Order.Get("amount"));
				CHECK_ERROR("does not exist", Order.Get(Sale::Amount));
				CHECK_ERROR("does not exist", Order.Sum(Sale::Amount));
			};
			As(World.Sal, Look);
			AsSystem(Look); // the first was not kept
		});

		Run("access: a record code under sudo found missing reads to the user as a hidden one does (519)", [&]
		{
			const FSalesWorld World = Build("sudogone");
			As(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Orders = Env["sale.order"];
				const FRecordset Missing = Orders.Browse({987654});
				const auto Said = [&](const FRecordset& One, const char* Field)
				{
					std::string Text;
					try
					{
						(void)One.Get(Field);
					}
					catch (const FError& Error)
					{
						Text = Error.what();
					}
					const std::string Number = std::to_string(One.Id());
					return Text.replace(std::min(Text.find(Number), Text.size()), Number.size(), "N");
				};
				const FRecordset Hidden = Orders.Browse({World.Other});
				(void)Hidden.Sudo().Get("name");
				CHECK_EQ(Said(Missing.Sudo(), "name"), std::string("record sale.order(N) does not exist"));
				CHECK_EQ(Said(Missing, "name"), std::string("record sale.order(N) does not exist, or you may not read it"));
				CHECK_EQ(Said(Missing, "name"), Said(Hidden, "name"));
				CHECK_EQ(Said(Missing, "amount"), Said(Hidden, "amount"));
			});
		});

		Run("access: what code under sudo changes out of the user's reach, and what it reads then, is not the user's (519)", [&]
		{
			const FSalesWorld World = Build("sudomoved");
			As(World.Sal, [&](FEnv& Env) { // the order goes to another salesperson: what was written is not told
				const FRecordset Own = Env["sale.order"].Browse({World.Own});
				CHECK_EQ(std::string(Own.Get("name").AsStr()), std::string("O-own"));
				Base::Write(Own.Sudo(), Env.Vals({{"user_id", FValue::Ref(World.Sam)}, {"amount", 12.0}}));
				CHECK_ACCESS(OutOfReach, Own.Get("user_id"));
				CHECK_ACCESS(OutOfReach, Own.Get(Sale::Amount));
				CHECK_EQ(Own.Sudo().Get(Sale::Amount), 12.0);
			});
			As(World.Sal, [&](FEnv& Env) { // a line goes with its order: it was theirs until the order changed
				const FRecordset Lines = Env["sale.order.line"];
				const FRecordset Line = Lines.Browse({Base::Search(Lines, FDomain{{.Field = "order_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Own)}}).Ids().front()});
				CHECK_EQ(std::string(Line.Get("name").AsStr()), std::string("line"));
				Base::Write(Env["sale.order"].Browse({World.Own}).Sudo(), Env.Vals({{"user_id", FValue::Ref(World.Sam)}}));
				CHECK(Line.Sudo().Get("price").AsFloat() > 0.0);
				CHECK_ACCESS("does not exist, or you may not", Line.Get("price"));
			});
			As(World.Sal, [&](FEnv& Env) { // and given to them: read under sudo first, theirs after
				const FRecordset Hidden = Env["sale.order"].Browse({World.Other});
				CHECK_EQ(std::string(Hidden.Sudo().Get("name").AsStr()), std::string("O-other"));
				CHECK_ACCESS(OutOfReach, Hidden.Get("name"));
				Base::Write(Hidden.Sudo(), Env.Vals({{"user_id", FValue::Ref(World.Sal)}}));
				CHECK_EQ(std::string(Hidden.Get("name").AsStr()), std::string("O-other"));
				CHECK_EQ(Hidden.Get(Sale::Amount), 900.0);
			});
			As(World.Sal, [&](FEnv& Env) { // the change is taken back: so is what it had put in reach
				const FRecordset Hidden = Env["sale.order"].Browse({World.Other});
				CHECK_ERROR("not kept", Env.Atomic([&]
				{
					Base::Write(Hidden.Sudo(), Env.Vals({{"user_id", FValue::Ref(World.Sal)}}));
					CHECK_EQ(Hidden.Get(Sale::Amount), 900.0);
					throw FError("not kept");
				}));
				CHECK_EQ(Hidden.Sudo().Get(Sale::Amount), 900.0);
				CHECK_ACCESS(OutOfReach, Hidden.Get(Sale::Amount));
			});
		});

		Run("access: what a record keeps on another one is read, searched, ordered and added up only by who may read that one (490)", [&]
		{
			const FSalesWorld World = Build("delegates");
			st_id Loy = 0;
			st_id Alpha = 0;
			st_id Beta = 0;
			st_id Hidden = 0;
			st_id Secret = 0;
			st_id Both = 0;
			AsSystem([&](FEnv& Env)
			{
				Loy = MakeUser(Env, "loy", {Env.Ref("loyalty.group_loyalty_manager").Id(), World.Salesman}, World.CompanyA, {World.CompanyA});
				const auto Card = [&](const char* Name, const char* Email)
				{ return Base::Create(Env["loyalty.card"], Env.Vals({{"name", Name}, {"email", Email}, {"points", 5}, {"parent_id", FValue::Ref(World.Partner)}})); };
				Alpha = Card("Al", "alpha@open").Id();
				Beta = Card("Be", "beta@open").Id();
				const FRecordset Kept = Card("Zeta", "aaa@hidden");
				Hidden = Kept.Id();
				Secret = Kept.Related("partner_id").Id();
				// Somebody of both companies, whose contact is the other company's.
				Both = MakeUser(Env, "both", {World.Salesman}, World.CompanyA, {World.CompanyA, World.CompanyB});
				const FRecordset Contact = Env["res.users"].Browse({Both}).Related("partner_id");
				Base::Write(Contact, Env.Vals({{"email", "both@hidden"}}));
				Base::Write(Env["res.partner"].Browse({Secret, Contact.Id()}), Env.Vals({{"company_ids", FValue::Ids({World.CompanyB})}}));
				Env.Commit();
			});
			As(Loy, [&](FEnv& Env)
			{
				const FRecordset Cards = Env["loyalty.card"];
				const FRecordset Kept = Cards.Browse({Hidden});
				const FRecordset Open = Cards.Browse({Alpha});
				CHECK_ACCESS(OutOfReach, Env["res.partner"].Browse({Secret}).Get("email"));
				CHECK_EQ(Kept.Get("points").AsInt(), int64_t{5}); // the card is theirs to read, what its contact keeps is not
				CHECK(Kept.Get("email").IsNull() && Kept.Get("name").IsNull());
				CHECK(Kept.Related("company_ids").IsEmpty() && Kept.Related("parent_id").IsEmpty());
				CHECK_EQ(Kept.Sudo().Get("email").AsStr(), std::string_view("aaa@hidden"));
				CHECK_EQ(Kept.Sudo().Related("company_ids").Ids(), std::vector<st_id>{World.CompanyB});
				CHECK(Kept.Get("email").IsNull() && Kept.Related("company_ids").IsEmpty());
				CHECK(Open.Get("email").AsStr() == "alpha@open" && Open.Related("parent_id").Id() == World.Partner);
				// Guessed at, a letter at a time.
				for (const FDomain& Guess : {FDomain{{.Field = "email", .OperatorCode = ST_LIKE, .Value = "aaa"}}, FDomain{{.Field = "email", .OperatorCode = ST_LT, .Value = "alpha"}}, FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Zeta"}}, FDomain{{.Field = "company_ids", .OperatorCode = ST_IN, .Value = FValue::Ids({World.CompanyB})}}, FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Hidden}, {.Field = "parent_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Partner)}}})
				{
					CHECK(Base::Search(Cards, Guess).IsEmpty());
					CHECK(!Base::Search(Cards.Sudo(), Guess).IsEmpty());
				}
				CHECK(Base::NameSearch(Cards, "Zet", FDomain(), 10).IsEmpty());
				CHECK_EQ(Sorted(Base::Search(Cards, FDomain{{"parent_id", ST_EQ, FValue::Ref(World.Partner)}}).Ids()), Sorted({Alpha, Beta}));
				// It stands where one without an address does, in any order.
				CHECK_EQ(Base::Search(Cards, FDomain().OrderBy("email")).Ids(), (std::vector<st_id>{Alpha, Beta, Hidden}));
				CHECK_EQ(Base::Search(Cards, FDomain().OrderBy("email desc")).Ids(), (std::vector<st_id>{Hidden, Beta, Alpha}));
				CHECK_EQ(Base::Search(Cards.Sudo(), FDomain().OrderBy("email")).Ids(), (std::vector<st_id>{Hidden, Alpha, Beta}));
				// Counted among those without one, in groups and totals.
				std::map<std::string, int64_t> Groups;
				for (const std::vector<FValue>& Group : Cards.ReadGroup(FDomain(), {"email"}, {"__count"}))
				{
					Groups[Group.at(0).IsNull() ? "none" : std::string(Group.at(0).AsStr())] = Group.at(1).AsInt();
				}
				CHECK(Groups == (std::map<std::string, int64_t>{{"alpha@open", 1}, {"beta@open", 1}, {"none", 1}}));
				const auto Totals = Cards.ReadGroup(FDomain(), {}, {"__count", "email:min", "email:count_distinct", "points:sum"});
				CHECK(Totals.at(0).at(0).AsInt() == 3 && Totals.at(0).at(1).AsStr() == "alpha@open" && Totals.at(0).at(2).AsInt() == 2 && Totals.at(0).at(3).AsInt() == 15);
				CHECK_EQ(Cards.Sudo().ReadGroup(FDomain(), {}, {"email:min"}).at(0).at(0).AsStr(), std::string_view("aaa@hidden"));
				for (const std::vector<FValue>& Group : Cards.ReadGroup(FDomain(), {"company_ids"}, {"__count"}))
				{
					CHECK(Group.at(0).IsNull());
				}
			});
			As(World.Sal, [&](FEnv& Env) { // a user, whose name and address are their contact's
				const FRecordset Users = Env["res.users"];
				const FRecordset One = Users.Browse({Both});
				CHECK_EQ(One.Get("login").AsStr(), std::string_view("both"));
				CHECK(One.Get("email").IsNull() && Users.Browse({World.Sam}).Get("name").AsStr() == "sam");
				CHECK(Base::Search(Users, FDomain{{"email", ST_LIKE, "both"}}).IsEmpty());
			});
			As(World.Nia, [&](FEnv& Env) { // no right to read contacts: of their own login, what its contact keeps is empty as well
				const FRecordset Own = Env["res.users"].Browse({World.Nia});
				CHECK_ACCESS("(res.partner)", Env["res.partner"].Browse({World.Partner}).Get("name"));
				CHECK_ACCESS("(res.users)", Own.Get("name"));
			});
		});

		Run("access: a row without a role holds for everyone, and only allows", [&]
		{
			const FSalesWorld World = Build("everyone");
			AsSystem([&](FEnv& Env)
			{
				const st_id Notes = Base::Search(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "t.note"}}).Id();
				// Storage itself takes no row that forbids something to everyone.
				const FRecordset Stay = Base::Create(Env["ir.model.access"], Env.Vals({{"name", "orders"}, {"model_id", FValue::Ref(World.OrderModel)}, {"mode", "allow"}, {"perm_read", true}, {"perm_write", false}, {"perm_create", false}, {"perm_unlink", false}}));
				std::string Broken;
				CHECK_ERROR("A value is not one that is allowed here", Env.Atomic([&]
				{
					try
					{
						Core::Owner(Env.Raw())->Store().Update("ir_model_access", {Stay.Id()}, {{"mode", Core::FVal::OfStr("forbid")}});
					}
					catch (const Core::FStoreRefusal& Refusal)
					{
						Broken = Refusal.Rule;
						throw;
					}
				}));
				CHECK_EQ(Broken, "ir_model_access_allow_only_for_all");
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "notes are read"}, {"model_id", FValue::Ref(Notes)}, {"mode", "allow"}, {"perm_read", true}, {"perm_write", false}, {"perm_create", false}, {"perm_unlink", false}}));
				Base::Create(Env["t.note"], Env.Vals({{"name", "for all"}}));
				const FRecordset Admin = Env["res.users"].Browse({2});
				Base::Create(Env["t.badge"], Env.Vals({{"contact_id", FValue::Ref(Admin.Related("partner_id").Id())}}));
				Base::Create(Env["t.badge"], Env.Vals({{"contact_id", FValue::Ref(World.Partner)}}));
				Env.Commit();
			});
			As(World.Nia, [&](FEnv& Env) { // a user with no role at all
				const FRecordset One = Env["sale.order"].Browse({World.Nobody});
				CHECK_EQ(One.Get("name").AsStr(), std::string_view("O-nobody"));
				CHECK_ACCESS("you may not write", Base::Write(One, Env.Vals({{"amount", 1.0}})));
				CHECK_EQ(Base::SearchCount(Env["t.note"], FDomain()), int64_t{1});
				CHECK_ACCESS("you may not create", Base::Create(Env["t.note"], Env.Vals({{"name", "x"}})));
			});
			As(2, [&](FEnv& Env)
			{
				// Somebody is given something on notes now, so they are no longer the administrators' to do all with.
				CHECK_ACCESS("you may not create", Base::Create(Env["t.note"], Env.Vals({{"name", "x"}})));
				const FRecordset Badges = Base::Search(Env["t.badge"], FDomain());
				CHECK(Badges.Num() == 1 && Badges.Related("contact_id").Id() == Env["res.users"].Browse({2}).Related("partner_id").Id());
			});
		});

		Run("access: a user's own company is theirs though the list leaves it out, and roles that go in a circle refuse instead of running on", [&]
		{
			const FSalesWorld World = Build("crooked");
			st_id Round = 0;
			AsSystem([&](FEnv& Env)
			{
				Core::IStore& Store = Core::Owner(Env.Raw())->Store();
				// As another program could have left the tables.
				Store.Update("res_users", {World.Sal}, {{"company_id", Core::FVal::From(FValue::Ref(World.CompanyB).Raw)}});
				const FRecordset Roles = Env["res.groups"];
				const st_id First = Base::Create(Roles, Env.Vals({{"name", "First"}, {"implied_ids", FValue::Ids({World.Salesman})}})).Id();
				const st_id Second = Base::Create(Roles, Env.Vals({{"name", "Second"}, {"implied_ids", FValue::Ids({First})}})).Id();
				Round = MakeUser(Env, "round", {Second}, World.CompanyA, {World.CompanyA});
				Store.RelAdd({.Table = "res_groups_implied_rel", .HolderColumn = "gid", .LinkedColumn = "hid"}, First, {Second});
				Env.Commit();
			});
			As(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Made = Base::Create(Env["sale.order"], Env.Vals({{"name", "O-new"}, {"partner_id", FValue::Ref(World.Partner)}, {"user_id", FValue::Ref(World.Sal)}, {"company_id", FValue::Ref(World.CompanyB)}}));
				CHECK_EQ(Made.Get("name").AsStr(), std::string_view("O-new"));
			});
			As(Round, [&](FEnv& Env)
			{ CHECK_ERROR("built on itself", Base::Search(Env["sale.order"], FDomain())); });
		});

		Run("access: as many roles as one likes may stand on one another, and the first is still read by whoever holds the last", [&]
		{
			const FSalesWorld World = Build("tower");
			st_id Climber = 0;
			AsSystem([&](FEnv& Env)
			{
				Core::IStore& Store = Core::Owner(Env.Raw())->Store();
				st_id Top = World.Salesman;
				for (int Floor = 0; Floor < 4000; ++Floor) // each a call within a call would be more than a thread's stack
				{
					const st_id Above = Base::Create(Env["res.groups"], Env.Vals({{"name", "Floor " + std::to_string(Floor)}})).Id();
					Store.RelAdd({.Table = "res_groups_implied_rel", .HolderColumn = "gid", .LinkedColumn = "hid"}, Above, {Top});
					Top = Above;
				}
				Climber = MakeUser(Env, "climber", {Top}, World.CompanyA, {World.CompanyA});
				Env.Commit();
			});
			As(Climber, [&](FEnv& Env)
			{ CHECK(!Base::Search(Env["sale.order"], FDomain()).IsEmpty()); });
		});

		Run("access: a rule no app declares chooses nothing (B16), and empty values read the same in every rule on both stores (B17)", [&]
		{
			const FSalesWorld World = Build("nulls");
			st_id Imported = 0;
			st_id Wid = 0;
			std::vector<st_id> Vaults;
			AsSystem([&](FEnv& Env)
			{
				// As an importer would leave it: a rule row with conditions nothing here can read.
				Imported = Base::Create(Env["ir.rule"], Env.Vals({{"name", "imported"}, {"model_id", FValue::Ref(World.OrderModel)}, {"global", true}, {"domain_force", "[(1, '=', 1)]"}})).Id();
				Env.Commit();
			});
			CHECK(Finds(World.Lea).empty() && Finds(World.Sal).empty() && Finds(2).empty()); // for everyone: it hides everything
			As(World.Max, [&](FEnv& Env)
			{ CHECK_ACCESS("you may not create this Sales order record", Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(World.Partner)}}))); });
			AsSystem([&](FEnv& Env) { // switched on for a role instead: it lets nothing more through than the role's other rules do
				Base::Write(Env["ir.rule"].Browse({Imported}), Env.Vals({{"global", false}}));
				const st_id Wide = Base::Create(Env["res.groups"], Env.Vals({{"name", "Wide"}, {"implied_ids", FValue::Ids({World.Salesman})}, {"rule_groups", FValue::Ids({Imported})}})).Id();
				Wid = MakeUser(Env, "wid", {Wide}, World.CompanyA, {World.CompanyA});
				// Six vaults of the administrator's: empty tag and mark, a secret one, one of nobody, a marked one, a plain one, someone else's.
				const FRecordset Made = Env["t.vault"];
				const FValue Admin = FValue::Ref(2);
				Vaults.push_back(Base::Create(Made, Env.Vals({{"name", "1"}, {"owner_id", Admin}})).Id());
				Vaults.push_back(Base::Create(Made, Env.Vals({{"name", "2"}, {"owner_id", Admin}, {"tag", "secret"}})).Id());
				Vaults.push_back(Base::Create(Made, Env.Vals({{"name", "3"}, {"tag", "a"}})).Id());
				Vaults.push_back(Base::Create(Made, Env.Vals({{"name", "4"}, {"owner_id", Admin}, {"tag", "a"}, {"mark", "x"}})).Id());
				Vaults.push_back(Base::Create(Made, Env.Vals({{"name", "5"}, {"owner_id", Admin}, {"tag", "a"}})).Id());
				Vaults.push_back(Base::Create(Made, Env.Vals({{"name", "6"}, {"owner_id", FValue::Ref(World.Sal)}, {"mark", "y"}})).Id());
				Env.Commit();
			});
			CHECK_EQ(Finds(World.Lea), Sorted({World.Own, World.Other, World.Nobody}));
			CHECK_EQ(Finds(Wid), (std::vector<st_id>{World.Nobody}));
			// The global rule (tag is not "secret") keeps the empty tag; the switched-on rule (owner is
			// the user) leaves out the vault of nobody; the forbidden one (mark is "x") takes out only the marked.
			As(2, [&](FEnv& Env)
			{
				const FRecordset Mine = Env["t.vault"];
				const std::vector<st_id> Readable = Sorted({Vaults.at(0), Vaults.at(4)});
				CHECK_EQ(Sorted(Base::Search(Mine, FDomain()).Ids()), Readable);
				CHECK_EQ(Sorted(Mine.Browse(Vaults.data(), NumberAs<uint32_t>(Vaults.size())).Exists().Ids()), Readable);
				CHECK_EQ(Base::SearchCount(Mine, FDomain{{"mark", ST_EQ, FValue()}}), int64_t{2});
				CHECK_EQ(Base::SearchCount(Mine, FDomain{{"mark", ST_NE, "x"}}), int64_t{2});
				for (const st_id Id : Vaults)
				{
					const bool bReadable = Id == Vaults.at(0) || Id == Vaults.at(4);
					bool bRead = true;
					try
					{
						std::ignore = Mine.Browse({Id}).Get("name");
					}
					catch (const FAccessError&)
					{
						bRead = false;
					}
					CHECK_EQ(bRead, bReadable);
				}
			});
		});

		Run("access: a rule no app of this server declares, forbidden to a role, takes every record of its model out for that role, and for no other (531)", [&]
		{
			const FSalesWorld World = Build("unknownforbid");
			st_id Rule = 0;
			st_id Role = 0;
			st_id Lok = 0;
			// As another server leaves it that has an app this one has not: the rule is there, what it forbids is not known.
			AsSystem([&](FEnv& Env)
			{
				Rule = Base::Create(Env["ir.rule"], Env.Vals({{"name", "of an app that is not here"}, {"model_id", FValue::Ref(World.OrderModel)}, {"perm_read", false}, {"perm_create", false}})).Id();
				Role = MakeRole(Env, World, "Locked", {}, nullptr, nullptr);
				Base::Write(Env["res.groups"].Browse({Role}), Env.Vals({{"forbid_rule_ids", FValue::Ids({Rule})}}));
				Lok = MakeUser(Env, "lok", {World.Manager, Role}, World.CompanyA, {World.CompanyA});
				Env.Commit();
			});
			const std::vector<st_id> All = Sorted({World.Own, World.Other, World.Nobody});
			const auto MayChange = [&](st_id Uid)
			{
				bool bMay = true;
				As(Uid, [&](FEnv& Env)
				{
					try
					{
						Env["sale.order"].Browse({World.Own}).CheckAccess(EPerm::Write);
					}
					catch (const FAccessError&)
					{
						bMay = false;
					}
				});
				return bMay;
			};
			CHECK(Finds(Lok) == All && !MayChange(Lok)); // for what the rule is about, and nothing else
			CHECK(Finds(World.Max) == All && MayChange(World.Max));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["ir.rule"].Browse({Rule}), Env.Vals({{"perm_read", true}}));
				Env.Commit();
			});
			CHECK(Finds(Lok).empty() && Finds(World.Max) == All);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.groups"].Browse({Role}), Env.Vals({{"forbid_rule_ids", FValue::Ids({})}}));
				Env.Commit();
			});
			CHECK(Finds(Lok) == All && MayChange(Lok));
		});
	}

	void HalfWrittenTests()
	{
		Run("access: a right that is being written, and is taken back, is nobody's in between nor after", []
		{
			const FLoginWorld World(true, {"sale", "twatched"});
			const auto Vaults = [](FEnv& Env)
			{ return Base::Search(Env["t.vault"], FDomain()); };
			st_id Admin = 0;
			st_id Role = 0;
			st_id Model = 0;
			AsSystem([&](FEnv& Env)
			{
				Admin = Env.Ref("base.user_admin").Id();
				Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "Of administrators"}})).Id(); // what an app's own role may do is not a person's to change
				Base::Write(Env["res.users"].Browse({Admin}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				Model = Base::Search(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "t.vault"}}).Id();
				const st_id Others = Base::Create(Env["res.groups"], Env.Vals({{"name", "Others"}})).Id(); // once somebody may read them, administrators may not
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "vaults of others"}, {"model_id", FValue::Ref(Model)}, {"group_id", FValue::Ref(Others)}, {"perm_read", true}}));
				Env.Commit();
			});
			for (const bool bChanged : {false, true}) // a new row, and one that is there
			{
				st_id Row = 0;
				if (bChanged)
				{
					AsSystem([&](FEnv& Env)
					{
						Row = Base::Create(Env["ir.model.access"], Env.Vals({{"name", "vaults"}, {"model_id", FValue::Ref(Model)}, {"group_id", FValue::Ref(Role)}})).Id();
						Env.Commit();
					});
				}
				{
					const auto Handle = Host::NewEnvAs(Admin); // who may change rights, and read no vault
					FEnv Env(Handle.get());
					CHECK_ERROR("you may not", Vaults(Env));
					int Seen = 0;
					*GWhileWriting = [&] { // others change rights at this very moment, so that this one's are worked out anew here
						Core::Owner(Env.Raw())->OwningDatabase->Access.NoteChange();
						Vaults(Env); // this transaction already has it
						++Seen;
					};
					const FVals Values = bChanged ? Env.Vals({{"name", "vaults read"}, {"perm_read", true}}) : Env.Vals({{"name", "vaults"}, {"model_id", FValue::Ref(Model)}, {"group_id", FValue::Ref(Role)}, {"perm_read", true}});
					if (bChanged)
					{
						Base::Write(Env["ir.model.access"].Browse({Row}), Values);
					}
					else
					{
						Base::Create(Env["ir.model.access"], Values);
					}
					*GWhileWriting = nullptr;
					CHECK_EQ(Seen, 1);
					const auto Meanwhile = Host::NewEnvAs(Admin);
					FEnv Other(Meanwhile.get());
					CHECK_ERROR("you may not", Vaults(Other));
					Env.Rollback();
				}
				const auto Handle = Host::NewEnvAs(Admin);
				FEnv Env(Handle.get());
				CHECK_ERROR("you may not", Vaults(Env));
			}
		});
	}

	void HostSettingTests()
	{
		Run("access: what the host keeps about the database itself is written and deleted by nobody else, and no user finds it", []
		{
			const FLoginWorld World;
			st_id Admin = 0;
			st_id Kept = 0;
			st_id Other = 0;
			AsSystem([&](FEnv& Env)
			{
				Admin = Env.Ref("base.user_admin").Id();
				const Core::FKeepingHostSettings AsTheHost;
				Kept = Base::Create(Env["ir.config_parameter"], Env.Vals({{"key", "database.tried"}, {"value", "kept"}})).Id();
				Other = Base::Create(Env["ir.config_parameter"], Env.Vals({{"key", "databases"}, {"value", "free"}})).Id();
				Env.Commit();
			});
			const auto Try = [&](const FRecordset& Parameters) { // as a user, under sudo or as the system
				FEnv Env = Parameters.Env();
				auto Named = Cast<FIrConfigParameter>(Parameters);
				const char* const Said = "written by Strata itself";
				CHECK_ACCESS(Said, Base::Create(Parameters, Env.Vals({{"key", "database.uuid"}, {"value", "mine"}})));
				CHECK_ACCESS(Said, Base::Create(Parameters, Env.Vals({{"key", "database."}, {"value", "mine"}})));
				CHECK_ACCESS(Said, Named.SetParam("database.other", "mine"));
				CHECK_ACCESS(Said, Named.SetParam("strata.apps.sale", "off")); // which apps run is chosen by whoever runs the server
				CHECK_ACCESS(Said, Base::Write(Parameters.Browse({Other}), Env.Vals({{"key", "strata."}})));
				CHECK_ACCESS(Said, Base::Write(Parameters.Browse({Other}), Env.Vals({{"key", "database.uuid"}})));
				Base::Write(Parameters.Browse({Other}), Env.Vals({{"value", "still free"}}));
				CHECK(!Base::Create(Parameters, Env.Vals({{"key", "my.database.x"}, {"value", "free"}})).IsEmpty());
				CHECK_ACCESS("", Base::Write(Parameters.Browse({Kept}), Env.Vals({{"value", "mine"}})));
				CHECK_ACCESS("", Base::Write(Parameters.Browse({Other, Kept}), Env.Vals({{"value", "mine"}})));
				CHECK_ACCESS("", Base::Unlink(Parameters.Browse({Kept})));
				CHECK_ACCESS("", Base::Unlink(Parameters.Browse({Other, Kept})));
			};
			{
				const auto Handle = Host::NewEnvAs(Admin);
				const FEnv Env(Handle.get());
				const FRecordset Parameters = Env["ir.config_parameter"];
				Try(Parameters);
				CHECK_EQ(Base::SearchCount(Parameters, FDomain{{"key", ST_EQ_LIKE, "database.%"}}), 0);
				CHECK_EQ(Cast<FIrConfigParameter>(Parameters).GetParam("database.tried", "none"), "none");
				CHECK_ACCESS("not exist", Parameters.Browse({Kept}).Get("value"));
				CHECK(Base::Search(Parameters, FDomain{{"key", ST_EQ, "databases"}}).Id() == Other);
			}
			{
				const auto Handle = Host::NewEnvAs(Admin);
				const FEnv Env(Handle.get());
				Try(Env.Sudo()["ir.config_parameter"]);
			}
			AsSystem([&](FEnv& Env)
			{ Try(Env["ir.config_parameter"]); });
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Cast<FIrConfigParameter>(Env["ir.config_parameter"]).GetParam("database.tried", ""), "kept"); });
		});
	}

	void AccessAccessTestsEach()
	{
		HalfWrittenTests();
		HostSettingTests();
		EnforcementTests();
		SudoAndRuleTests();
	}
} // namespace

extern const FArea AccessAccessTests;
constinit const FArea AccessAccessTests("access", {&AppTvault, &AppThide, &AppTsort, &AppTdrop, &AppTwatched}, AccessAccessTestsEach);
