// Branches: a company under a company. What the parent shares they have, what they keep is their own,
// and neither the people of a branch nor anyone else learns more of the tree than is theirs.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "records/Environment.h"

#include <cstddef>
#include <cstdint>
#include <vector>

using namespace Strata;

namespace
{
	// The login world with a company tree: Beta, its branches North and South, and North's own branch
	// Dock; and a person for each place in it.
	struct FBranchWorld : FLoginWorld
	{
		st_id Beta = 0, North = 0, South = 0, Dock = 0;
		st_id Bet = 0, Nor = 0, Doc = 0, All = 0;                           // salespeople: of Beta alone, of North alone, of Dock alone, of Beta and all below it
		st_id OfBeta = 0, OfNorth = 0, OfSouth = 0, OfDock = 0, OfMain = 0; // contacts, each of one company

		FBranchWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				const FValue Usd = FValue::Ref(Env.Ref("base.USD").Id());
				const auto Made = [&](const char* Name, st_id Parent)
				{ return Base::Create(Env["res.company"], Env.Vals({{"name", Name}, {"currency_id", Parent ? FValue() : Usd}, {"parent_id", Parent ? FValue::Ref(Parent) : FValue()}})).Id(); };
				Beta = Made("Beta", 0);
				North = Made("Beta North", Beta);
				South = Made("Beta South", Beta);
				Dock = Made("Beta Dock", North);
				const st_id Salesman = Env.Ref("sale.group_sale_manager").Id();
				const auto Person = [&](const char* Login, const std::vector<st_id>& In)
				{
					return Base::Create(Env["res.users"], Env.Vals({{"name", Login}, {"login", Login}, {"password", SalPw}, {"group_ids", FValue::Ids({Salesman})}, {"company_id", FValue::Ref(In.at(0))}, {"company_ids", FValue::Ids(In)}})).Id();
				};
				Bet = Person("bet", {Beta});
				Nor = Person("nor", {North});
				Doc = Person("doc", {Dock});
				All = Person("all", {Beta, North, South, Dock});
				const auto Contact = [&](const char* Name, st_id Whose)
				{ return Base::Create(Env["res.partner"], Env.Vals({{"name", Name}, {"company_ids", FValue::Ids({Whose})}})).Id(); };
				OfBeta = Contact("of Beta", Beta);
				OfNorth = Contact("of North", North);
				OfSouth = Contact("of South", South);
				OfDock = Contact("of Dock", Dock);
				OfMain = Contact("of Main", Company);
				Env.Commit();
			});
			MultiCompany(true);
		}
		FBranchWorld(const FBranchWorld&) = delete;
		FBranchWorld& operator=(const FBranchWorld&) = delete;
		FBranchWorld(FBranchWorld&&) = delete;
		FBranchWorld& operator=(FBranchWorld&&) = delete;
		~FBranchWorld() = default;
		// The contacts of the tree that person finds, working in `In` (none: in all of theirs).
		[[nodiscard]] std::vector<st_id> Finds(st_id Uid, const std::vector<st_id>& In = {}) const
		{
			const Host::FEnvPtr Handle = Host::NewEnvAs(Uid);
			Core::WorkIn(Core::Owner(Handle.get()), In);
			const FEnv Env(Handle.get());
			return Sorted(Base::Search(Env["res.partner"], FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids({OfBeta, OfNorth, OfSouth, OfDock, OfMain})}}).Ids());
		}
	};

	void BranchTests()
	{
		Run("branches: one has its parent's currency, never moves, and follows its parent's currency and end", [&]
		{
			FBranchWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Companies = Env["res.company"];
				const FValue Eur = FValue::Ref(Env.Ref("base.EUR").Id());
				const auto Money = [&](st_id Id)
				{ return Companies.Browse({Id}).Related("currency_id").Id(); };
				CHECK(Money(World.North) == Env.Ref("base.USD").Id() && Money(World.Dock) == Money(World.Beta)); // given none, it has the parent's
				CHECK_EQ(Cast<FResCompany>(Companies.Browse({World.Dock})).Root().Id(), World.Beta);
				CHECK_EQ(Cast<FResCompany>(Companies.Browse({World.Beta})).Root().Id(), World.Beta);
				CHECK_ERROR("The currency of a branch is its parent company's.", Env.Atomic([&]
				{ Base::Create(Companies, Env.Vals({{"name", "Odd"}, {"parent_id", FValue::Ref(World.Beta)}, {"currency_id", Eur}})); }));
				CHECK_ERROR("The currency of a branch is its parent company's.", Env.Atomic([&]
				{ Base::Write(Companies.Browse({World.North}), Env.Vals({{"currency_id", Eur}})); }));
				for (const FValue& Other : {FValue::Ref(World.South), FValue()})
				{
					CHECK_ERROR("The company hierarchy cannot be changed.", Env.Atomic([&]
					{ Base::Write(Companies.Browse({World.North}), Env.Vals({{"parent_id", Other}})); }));
				}
				CHECK_ERROR("The company hierarchy cannot be changed.", Env.Atomic([&]
				{ Base::Write(Companies.Browse({World.Beta}), Env.Vals({{"parent_id", FValue::Ref(World.Company)}})); }));
				CHECK(Base::Write(Companies.Browse({World.North}), Env.Vals({{"parent_id", FValue::Ref(World.Beta)}}))); // what it is already
				CHECK_ERROR("still refer to it through 'Parent Company'", Env.Atomic([&]
				{
					Base::Unlink(Env["res.partner"].Browse({World.OfBeta}));
					Base::Unlink(Companies.Browse({World.Beta}));
				}));

				// All the way down, the archived ones too, and no other company.
				Base::Write(Companies.Browse({World.South}), Env.Vals({{"active", false}}));
				Base::Write(Companies.Browse({World.Beta}), Env.Vals({{"currency_id", Eur}}));
				CHECK(Money(World.North) == Env.Ref("base.EUR").Id() && Money(World.South) == Money(World.North) && Money(World.Dock) == Money(World.North) && Money(World.Company) != Money(World.North));
				CHECK(Companies.Browse({World.North}).Get("active").AsBool());             // nothing but the currency went along
				Base::Write(Companies.Browse({World.Beta}), Env.Vals({{"active", true}})); // as it is: nothing is archived, or brought back, along
				CHECK(Companies.Browse({World.North}).Get("active").AsBool() && !Companies.Browse({World.South}).Get("active").AsBool());
				Base::Write(Companies.Browse({World.Beta}), Env.Vals({{"sequence", int64_t{30}}}));
				CHECK_EQ(Companies.Browse({World.North}).Get("sequence").AsInt(), int64_t{10});
				CHECK_ERROR("Beta cannot be archived. Active users who have it as their own company: 2", Env.Atomic([&]
				{ Base::Write(Companies.Browse({World.Beta}), Env.Vals({{"active", false}})); }));
				Base::Write(Env["res.users"].Browse({World.Bet, World.All}), Env.Vals({{"active", false}}));
				CHECK_ERROR("Beta North cannot be archived. Active users who have it as their own company: 1", Env.Atomic([&]
				{ Base::Write(Companies.Browse({World.Beta}), Env.Vals({{"active", false}})); }));
				CHECK(Companies.Browse({World.Beta}).Get("active").AsBool()); // all of the tree or none of it
				Base::Write(Env["res.users"].Browse({World.Nor, World.Doc}), Env.Vals({{"active", false}}));
				Base::Write(Companies.Browse({World.Beta}), Env.Vals({{"active", false}}));
				CHECK(!Companies.Browse({World.North}).Get("active").AsBool() && !Companies.Browse({World.Dock}).Get("active").AsBool() && Companies.Browse({World.Company}).Get("active").AsBool());
				Base::Write(Companies.Browse({World.Beta}), Env.Vals({{"active", true}}));
				CHECK(!Companies.Browse({World.North}).Get("active").AsBool()); // each is brought back by hand, as in Odoo
			});
		});

		Run("branches: a company that alone has contacts, numberings or rates is not deleted: they would be every company's", []
		{
			const FBranchWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset South = Env["res.company"].Browse({World.South});
				const FRecordset Contact = Env["res.partner"].Browse({World.OfSouth});
				const std::string OwnContacts = "A company with contacts of its own is archived, not deleted";
				Base::Write(Contact, Env.Vals({{"active", false}}));
				CHECK_ERROR(OwnContacts, Env.Atomic([&]
				{ Base::Unlink(South); }));
				Base::Write(Contact, Env.Vals({{"company_ids", FValue::Ids({World.South, World.Dock})}}));
				Base::Unlink(Env["res.partner"].Browse({World.OfDock}));
				CHECK_ERROR(OwnContacts, Env.Atomic([&]
				{ Base::Unlink(Env["res.company"].Browse({World.South, World.Dock})); })); // shared by nobody but the two
				const FRecordset Numbers = Base::Create(Env["ir.sequence"], Env.Vals({{"name", "Of South"}, {"company_id", FValue::Ref(World.South)}}));
				CHECK_ERROR("still refers to it through 'Company'", Env.Atomic([&]
				{ Base::Unlink(South); }));
				CHECK_EQ(Numbers.Related("company_id").Id(), World.South);
				Base::Unlink(Numbers);
				CHECK(Base::Unlink(South));
				CHECK_EQ(Contact.Related("company_ids").Ids(), (std::vector<st_id>{World.Dock}));
				Env.Commit();
			});
			// Who may delete no company is told that, and nothing of the contacts it has.
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Nor);
			const FEnv Env(Handle.get());
			CHECK_ACCESS("you may not unlink", Base::Unlink(Env["res.company"].Browse({World.North})));
		});

		Run("branches: what a parent shares its branches have, what a branch keeps is its own, up and down the tree", [&]
		{
			FBranchWorld World;
			CHECK_EQ(World.Finds(World.Bet), (std::vector<st_id>{World.OfBeta}));
			CHECK_EQ(World.Finds(World.Nor), Sorted({World.OfBeta, World.OfNorth}));
			CHECK_EQ(World.Finds(World.Doc), Sorted({World.OfBeta, World.OfNorth, World.OfDock}));
			CHECK_EQ(World.Finds(World.All), Sorted({World.OfBeta, World.OfNorth, World.OfSouth, World.OfDock}));
			CHECK_EQ(World.Finds(World.All, {World.South}), Sorted({World.OfBeta, World.OfSouth}));
			CHECK_EQ(World.Finds(World.All, {World.Beta}), (std::vector<st_id>{World.OfBeta}));
			CHECK_EQ(World.Finds(World.Sal), (std::vector<st_id>{World.OfMain}));

			// An order is its company's alone; its customer may be one the parent shares.
			const auto Order = [&](st_id Uid, st_id Company, st_id Customer)
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Uid);
				const FEnv Env(Handle.get());
				const st_id Id = Base::Create(Env["sale.order"], Env.Vals({{"name", "O"}, {"partner_id", FValue::Ref(Customer)}, {"company_id", FValue::Ref(Company)}})).Id();
				Env.Commit();
				return Id;
			};
			const st_id ByNor = Order(World.Nor, World.North, World.OfBeta);
			CHECK(Order(World.Doc, World.Dock, World.OfNorth) != 0);
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Bet);
			const FEnv Env(Handle.get());
			CHECK(Base::Search(Env["sale.order"], FDomain()).IsEmpty());
			CHECK_ACCESS("does not exist, or you may not read it", Env["sale.order"].Browse({ByNor}).Get("name"));
			// Downwards nothing is shared: the parent's order may not go to a branch's contact.
			CHECK_ERROR("is not shared with every company this record belongs to", Order(World.All, World.Beta, World.OfNorth));
			CHECK_ERROR("is not shared with every company this record belongs to", Order(World.All, World.South, World.OfNorth));
		});

		Run("branches: the session names a person's companies and those above them, and no other", [&]
		{
			FBranchWorld World;
			const auto Seen = [&](const char* Login)
			{ return AskAs(LogIn(Login, SalPw), "GET", "/api/session").Body; };
			const FJsonDoc Doc = Seen("doc");
			CHECK_EQ(Doc["companies"], (FJsonDoc::array({{{"id", World.Dock}, {"name", "Beta Dock"}, {"parent_id", World.North}}})));
			CHECK_EQ(Doc["parent_companies"], (FJsonDoc::array({{{"id", World.North}, {"name", "Beta North"}, {"parent_id", World.Beta}}, {{"id", World.Beta}, {"name", "Beta"}, {"parent_id", nullptr}}})));
			CHECK(!Has(Doc.dump(), "South") && !Has(Doc.dump(), "My Company"));
			const FJsonDoc Bet = Seen("bet");
			CHECK(Bet["parent_companies"].empty() && !Has(Bet.dump(), "North"));
			CHECK_EQ(Seen("all")["companies"].size(), size_t{4});
			// The company's own record stays out of reach, and so does working in it.
			const Server::FHeaders In = LogIn("doc", SalPw);
			CHECK_EQ(On(In, "res.company", "search").Body.at("ids"), IdList({World.Dock}));
			CHECK(AskAs(In, "POST", "/api/session/companies", FJsonDoc{{"ids", IdList({World.Beta})}}).Status == 403);
		});

		Run("branches: rates are the main company's, and a branch converts at them", [&]
		{
			FBranchWorld World;
			const auto Rate = [&](FEnv& Env, st_id Company, double Value)
			{ return Base::Create(Env["res.currency.rate"], Env.Vals({{"name", "2026-01-01"}, {"rate", Value}, {"currency_id", FValue::Ref(Env.Ref("base.EUR").Id())}, {"company_id", Company ? FValue::Ref(Company) : FValue()}})).Id(); };
			st_id OfMain = 0;
			st_id OfBeta = 0;
			st_id Shared = 0;
			AsSystem([&](FEnv& Env)
			{
				OfMain = Rate(Env, World.Company, 0.5);
				OfBeta = Rate(Env, World.Beta, 0.25);
				Shared = Rate(Env, 0, 2.0);
				CHECK_ERROR("Currency rates should only be created for main companies", Env.Atomic([&]
				{ Rate(Env, World.North, 1.0); }));
				Env.Commit();
				const FContextScope Working = Env.WithCompany(Env["res.company"].Browse({World.Dock}));
				CHECK_EQ(Base::Create(Env["res.currency.rate"], Env.Vals({{"name", "2026-02-01"}, {"currency_id", FValue::Ref(Env.Ref("base.GBP").Id())}})).Related("company_id").Id(), World.Beta);
			});
			const auto Euros = [&](st_id Uid, st_id Company)
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Uid);
				const FEnv Env(Handle.get());
				return Cast<FResCurrency>(Env.Ref("base.USD")).Convert(100.0, Env.Ref("base.EUR"), Env.Sudo()["res.company"].Browse({Company}), FValue("2026-03-01"), true);
			};
			CHECK_EQ(Euros(World.Doc, World.Dock), 25.0);
			CHECK_EQ(Euros(World.Nor, World.North), 25.0);
			CHECK_EQ(Euros(World.Sal, World.Company), 50.0);
			CHECK_EQ(Euros(World.Sal, World.Beta), 25.0); // right also for a company that is not theirs
			// The rates themselves: those of the companies one works in and above, and the shared ones.
			const auto Rates = [&](st_id Uid)
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Uid);
				const FEnv Env(Handle.get());
				return Sorted(Base::Search(Env["res.currency.rate"], FDomain{{.Field = "currency_id.name", .OperatorCode = ST_EQ, .Value = "EUR"}}.WithArchived()).Ids());
			};
			CHECK_EQ(Rates(World.Doc), Sorted({OfBeta, Shared}));
			CHECK_EQ(Rates(World.Sal), Sorted({OfMain, Shared}));
		});

		Run("branches: the form shows the parent's currency as soon as the parent is chosen, and a company of nobody's keeps its own", [&]
		{
			const FBranchWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			st_id Usd = 0;
			st_id Eur = 0;
			AsSystem([&](FEnv& Env)
			{
				Usd = Env.Ref("base.USD").Id();
				Eur = Env.Ref("base.EUR").Id();
				Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"company_ids", FValue::Ids({World.Company, World.Beta})}}));
				// Given a currency of its own, the parent's is not put in its place; the check then refuses it.
				CHECK_ERROR("currency", Env.Atomic([&]
				{ Base::Create(Env["res.company"], Env.Vals({{"name", "Odd"}, {"parent_id", FValue::Ref(World.Beta)}, {"currency_id", FValue::Ref(Eur)}})); }));
				Env.Commit();
			});
			const auto Typed = [&](const FJsonDoc& Parent)
			{ return AskAs(Admin, "POST", "/api/models/res.company/onchange", FJsonDoc{{"values", {{"name", "New"}, {"currency_id", Eur}, {"parent_id", Parent}}}, {"field", "parent_id"}}).Body.at("value"); };
			const FJsonDoc Under = Typed(World.Beta);
			const FJsonDoc Alone = Typed(nullptr);
			CHECK(Under.contains("currency_id") && Under["currency_id"] == Usd);
			CHECK(Alone.is_object() && !Alone.contains("currency_id"));
		});

		Run("branches: the screens speak of them only when the switch is on", [&]
		{
			FBranchWorld const World;
			const auto Form = [&]
			{ return AskAs(LogIn("admin", AdminPw), "POST", "/api/models/res.company/get_views", ParseJson(R"({"views": [[false, "form"], [false, "list"]]})")).Body.at("views").dump(); };
			CHECK(!Has(Form(), "Nobody's branch") && !Has(Form(), "child_ids"));
			AsSystem([&](FEnv& Env)
			{
				Env.SetSetting("group_company_branches", true);
				Env.Commit();
			});
			CHECK(Has(Form(), "Nobody's branch") && Has(Form(), "child_ids"));
		});
	}

	void AccessBranchTestsEach()
	{
		BranchTests();
	}
} // namespace

extern const FArea AccessBranchTests;
constinit const FArea AccessBranchTests("branches", {}, AccessBranchTestsEach);
