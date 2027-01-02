// sudo, the roles a user holds, the rights they give, and the record rules apps declare.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Sdk.h"
#include "Strata/sdk/SdkSlot.h"
#include "base/models/ir_model.h"
#include "mounting/ServersAtStart.h"
#include "worlds/HeardLog.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

// Record rules declared next to the fields: one for everyone (global), one switched on for
// Internal User, one switched on as a forbid for Access Rights, and one switched on nowhere.
struct FTRuled : TModel<FTRuled>
{
	STRATA_MODEL_CLASS(FTRuled)
	static constexpr auto _name = "t.ruled";
	static constexpr auto _description = "Ruled";

	FChar Name = Char("name");
	FChar State = Char("state");
	FMany2one UserId = Many2one("user_id", "res.users");
	FMany2one CompanyId = Many2one("company_id", "res.company");
	FInteger Count = Integer("count");                                      // what is added to in one step, and only where the user may change the record
	FFloat Weight = Float("weight").Digits(2);                              // the same for a decimal
	FChar UserPassword = Char("user_password").Related("user_id.password"); // a secret read through a link

	FRecordRule CompanyRule = Rule("t_ruled_comp", NSLOCTEXT("TRuled", "RuleCompany", "Records of the user's companies, or of none"),
	                               FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}})
	                              .Global();
	FRecordRule Personal = Rule("t_ruled_personal", NSLOCTEXT("TRuled", "RulePersonal", "The user's own records"), FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Strata::UserId}})
	                           .OnFor({"base.group_user"});
	FRecordRule Quoted = Rule("t_ruled_quoted", NSLOCTEXT("TRuled", "RuleQuoted", "Not the finished ones of the user's contact"),
	                          !FDomain{{.Field = "name", .OperatorCode = ST_ILIKE, .Value = "it's \\ done"}} && FDomain{{.Field = "user_id.partner_id", .OperatorCode = ST_EQ, .Value = Strata::UserPartner}})
	                         .Perms(EPerm::Write | EPerm::Unlink)
	                         .ForbidFor({"base.group_erp_manager"});
	FRecordRule Nowhere = Rule("t_ruled_nowhere", NSLOCTEXT("TRuled", "RuleNowhere", "Done ones of the current company"),
	                           FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::UserCompany}});

	// Checks whether the user may write these records, from inside a method, so the refusal crosses the host twice.
	STRATA_METHOD("check_writable", CheckWritable)
	void CheckWritable_Implementation()
	{
		CheckAccess(EPerm::Write);
	}
};

static constexpr std::string_view TRuledFrench = R"po(msgid ""
msgstr ""
"Content-Type: text/plain; charset=UTF-8\n"

msgctxt "TRuled,RulePersonal"
msgid "The user's own records"
msgstr "Les enregistrements de l'utilisateur"
)po";
STRATA_STATIC_APP(AppTruled, "truled", "1.0", "")
{
	App.Register<FTRuled>();
	App.Texts("fr", TRuledFrench);
}
// Odoo's "own record" rules: the record's id compared with the user, or with the user's contact.
STRATA_STATIC_APP(AppTruleid, "truleid", "1.0", "")
{
	App.Model("t.truleid")
		.Field("name", Char())
		.Rule("own_user", NSLOCTEXT("TRuleId", "OwnUser", "The user's own record"), FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Strata::UserId}})
		.Rule("own_contact", NSLOCTEXT("TRuleId", "OwnContact", "The user's own contact"), FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Strata::UserPartner}});
}
// A data file that makes a record rule (as Odoo's security files do), and a role switching it on.
STRATA_STATIC_APP(AppTrulefile, "trulefile", "1.0", "")
{
	App.Model("t.trulefile").Field("name", Char());
	App.Data("security/rules.xml", R"(<odoo>
	<record id="rule_from_file" model="ir.rule">
		<field name="name">Nothing for anyone</field>
		<field name="model_id" ref="model_t_trulefile"/>
		<field name="global" eval="True"/>
		<field name="domain_force">[(0, '=', 1)]</field>
	</record>
	<record id="group_file" model="res.groups">
		<field name="name">Switches the file's rule on</field>
		<field name="rule_groups" eval="[(4, ref('rule_from_file'))]"/>
	</record>
</odoo>)");
}
// Apps that switch truled's rule on for base's roles from their own code; both give one of the switches.
// (The forbid sits on the role built on the other: a role built on a forbidding one could not allow it.)
STRATA_STATIC_APP(AppTrulesw1, "trulesw1", "1.0", "truled")
{
	App.Model("t.trulesw1")
		.Field("name", Char())
		.RuleOn("truled.t_ruled_nowhere", "base.group_system", ST_RULE_FORBID)
		.RuleOn("truled.t_ruled_nowhere", "base.group_user", ST_RULE_ALLOW);
}
STRATA_STATIC_APP(AppTrulesw2, "trulesw2", "1.0", "truled")
{
	App.Model("t.trulesw2").Field("name", Char()).RuleOn("truled.t_ruled_nowhere", "base.group_user", ST_RULE_ALLOW);
}
// Record rules that were another app's: "truleold" has none in its code any more, "trulenew" has taken two over, and names one that
// is truled's still, and one that is trulerole's. "truleuser" says one by its older id. "trulerole" is there to be switched off.
STRATA_STATIC_APP(AppTruleold, "truleold", "1.0", "truled")
{
	App.Model("t.truleold").Field("name", Char());
}
STRATA_STATIC_APP(AppTrulenew, "trulenew", "1.0", "truleold")
{
	App.Extend("t.ruled")
		.Rule("moved", NSLOCTEXT("TRuled", "Moved", "Drafts"), FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}})
		.RuleFormerly("moved", "truleold.moved")
		.Rule("wider", NSLOCTEXT("TRuled", "Wider", "All"), FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "none"}})
		.RuleFormerly("wider", "trulerole.narrow")
		.Rule("alike", NSLOCTEXT("TRuled", "Alike", "Done ones"), FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}})
		.RuleFormerly("alike", "truled.t_ruled_nowhere")
		.Rule("again", NSLOCTEXT("TRuled", "Again", "Ones with a state"), FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "lost"}})
		.RuleFormerly("again", "trulerole.still");
}
STRATA_STATIC_APP(AppTruleuser, "truleuser", "1.0", "truleold")
{
	App.Model("t.truleuser").Field("name", Char()).RuleOn("truleold.moved", "base.group_erp_manager", ST_RULE_ALLOW);
}
STRATA_STATIC_APP(AppTrulelost, "trulelost", "1.0", "truled")
{
	App.Extend("t.ruled").RuleFormerly("nothing", "truleold.moved");
}
STRATA_STATIC_APP(AppTrulerole, "trulerole", "1.0", "")
{
	App.Model("t.trulerole").Field("name", Char()).Rule("still", NSLOCTEXT("TRuled", "Still", "Named ones"), FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "none"}});
}
// Totals of children (SumOf, CountOf) over items each user sees only their own of.
namespace
{
	constexpr TMethod<void()> CountSeenItems{"_t_count_seen_items"};
	int GSeenRuns = 0; // how often CountSeen ran
	// How many of its items the reader sees, worked out by a method as the reader: not a total, the same question. It
	// sets a second field beside it, as a method that counts several things at once does.
	void CountSeen(const TCall<void()>& Self)
	{
		++GSeenRuns;
		for (uint32_t At = 0; At < Self.Num(); ++At)
		{
			Self[At].Set("seen", NumberAs<int64_t>(Self[At].Related("item_ids").Num()));
			Self[At].Set("seen_too", NumberAs<int64_t>(Self[At].Related("item_ids").Num()));
		}
	}
} // namespace
STRATA_STATIC_APP(AppTtotals, "ttotals", "1.0", "")
{
	App.Model("t.box")
		.Field("name", Char())
		.Field("item_ids", One2many("t.box.item", "box_id"))
		.Field("total", Float().SumOf("item_ids", "weight"))
		.Field("count", Integer().CountOf("item_ids"))
		.Field("currency_id", Many2one("res.currency"))
		.Field("worth", Monetary().SumOf("item_ids", "price"))
		.Field("pieces", Integer().SumOf("item_ids", "pieces"))
		.Field("seen", Integer().Compute(CountSeenItems).Depends({"item_ids"}))
		.Field("seen_too", Integer().Compute(CountSeenItems).Depends({"item_ids"}))
		.Method(CountSeenItems, [](TCall<void()>& Self)
	{ CountSeen(Self); });
	App.Model("t.box.item")
		.Field("box_id", Many2one("t.box"))
		.Field("weight", Float())
		.Field("currency_id", Many2one("res.currency"))
		.Field("price", Monetary().Groups("base.group_system")) // not shown to users: nor is its total
		.Field("pieces", Integer())
		.Field("user_id", Many2one("res.users"))
		.Rule("own", NSLOCTEXT("TTotals", "Own", "The user's own items"), FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Strata::UserId}}, EPerm::All, true);
}
// Rules an install must refuse, each naming what is wrong.
#define STRATA_BAD_RULE_APP(Ident, Name, ...)                                                                                                        \
	STRATA_STATIC_APP(Ident, Name, "1.0", "")                                                                                                        \
	{                                                                                                                                                \
		App.Model("t." Name).Field("name", Char()).Field("user_id", Many2one("res.users")).Field("company_id", Many2one("res.company")).__VA_ARGS__; \
	}
STRATA_BAD_RULE_APP(AppTrulebad1, "trulebad1", Rule("r", NSLOCTEXT("T", "R", "Bad"), FDomain{{"nope", ST_EQ, 1}}))
STRATA_BAD_RULE_APP(AppTrulebad2, "trulebad2", Rule("r", NSLOCTEXT("T", "R", "Bad"), FDomain{{"user_id.nope", ST_EQ, 1}}))
STRATA_BAD_RULE_APP(AppTrulebad3, "trulebad3", Rule("r", NSLOCTEXT("T", "R", "Bad"), FDomain{{"company_id", ST_EQ, Strata::UserCompanies}}))
STRATA_BAD_RULE_APP(AppTrulenotin, "trulenotin", Rule("r", NSLOCTEXT("T", "R", "Elsewhere"), FDomain{{"company_id", ST_NOT_IN, Strata::UserCompanies}})) // not a bad one: installs
STRATA_BAD_RULE_APP(AppTrulebad4, "trulebad4", Rule("r", NSLOCTEXT("T", "R", "Bad"), FDomain()).RuleOn("r", "base.no_such_role"))
STRATA_BAD_RULE_APP(AppTrulebad5, "trulebad5", Rule("r", NSLOCTEXT("T", "R", "Bad"), FDomain()).RuleOn("missing", "base.group_user"))
STRATA_BAD_RULE_APP(AppTrulebad6, "trulebad6", Rule("r", NSLOCTEXT("T", "R", "Bad"), FDomain().WithArchived()))
STRATA_BAD_RULE_APP(AppTrulebad7, "trulebad7", Rule("a.b", NSLOCTEXT("T", "R", "Bad"), FDomain()))
STRATA_BAD_RULE_APP(AppTrulebad8, "trulebad8", Rule("r", NSLOCTEXT("T", "R", "Bad"), FDomain{{"user_id", ST_EQ, Strata::UserId}}).RuleOn("r", "base.main_company"))
#undef STRATA_BAD_RULE_APP

namespace
{
	// Whether the user may; with bArchivedToo the context asks searches for archived records too.
	bool May(st_id Uid, const char* Model, EPerm Perm, bool bArchivedToo = false)
	{
		auto Handle = Host::NewEnvAs(Uid);
		const FEnv Env(Handle.get());
		try
		{
			const FContextScope Scope = Env.WithContext({{"active_test", !bArchivedToo}});
			Env[Model].CheckAccess(Perm);
			return true;
		}
		catch (const FAccessError&)
		{
			return false;
		}
	}

	void SudoTests()
	{
		// A user made by the system, with these roles (external ids); gives the new user's id.
		const auto MakeUser = [](const char* Login, std::initializer_list<const char*> Roles)
		{
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			std::vector<st_id> Held;
			for (const char* Role : Roles)
			{
				Held.push_back(Env.Ref(Role).Id());
			}
			const st_id Id = Base::Create(Env["res.users"], Env.Vals({{"name", Login}, {"login", Login}, {"group_ids", FValue::Ids(Held)}})).Id();
			Env.Commit();
			return Id;
		};

		Run("sudo is a twin of the environment: the same user and caches, checks skipped, carried by what is reached from it", [&]
		{
			CHECK(Start(Storage("sudo")));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK(Env.IsSudo() && Env.Uid() == 1); // the system
				CHECK(Env.Sudo(false).IsSudo());       // and it stays the system (Odoo: uid 1 is always su)
			}
			CHECK_ERROR("user 1 is the system", Host::NewEnvAs(1));
			CHECK_ERROR("0 is no one", Host::NewEnvAs(0));
			const st_id Bea = MakeUser("bea", {"base.group_erp_manager"}); // may change roles, so only the host's own checks refuse below
			auto Handle = Host::NewEnvAs(Bea);
			FEnv Env(Handle.get());
			CHECK(!Env.IsSudo());
			CHECK_EQ(Env.Uid(), Bea);
			CHECK_EQ(std::string(Env.User().Get("login").AsStr()), std::string("bea"));
			CHECK(Env.User().IsSudo()); // read as Odoo's env.user is
			const FRecordset Role = Env.Ref("base.group_user");
			const FRecordset SystemEnv = Role.Sudo();
			CHECK(!Role.IsSudo() && SystemEnv.IsSudo() && !SystemEnv.Sudo(false).IsSudo());
			CHECK_EQ(SystemEnv.Env().Uid(), Bea);             // the same user under sudo
			CHECK(SystemEnv.Raw().cache == Role.Raw().cache); // and the same records
			CHECK(SystemEnv.RawEnv()->main == Role.RawEnv());

			// The host's checks (an app's role takes changes to its users only) see which of the two a
			// call came through, down the method chain: refused plainly, done under sudo, refused again.
			const std::string Refused = "comes with the app 'base'";
			CHECK_ERROR(Refused, Base::Write(Role, Env.Vals({{"comment", "plain"}})));
			CHECK(Base::Write(SystemEnv, Env.Vals({{"comment", "under sudo"}})));
			CHECK_ERROR(Refused, Base::Write(Role, Env.Vals({{"comment", "plain again"}})));
			CHECK_ERROR(Refused, Base::Write(SystemEnv.Sudo(false), Env.Vals({{"comment", "sudo taken off"}})));
			CHECK_EQ(std::string(Role.Get("comment").AsStr()), std::string("under sudo"));
			// Records reached through a link carry it; reached without it, they do not.
			const FRecordset Held = Env["res.users"].Browse({2}).Sudo().Related("group_ids");
			CHECK(Held.IsSudo());
			CHECK(Base::Write(Held, Env.Vals({{"comment", "through a link"}})));
			CHECK_ERROR(Refused, Base::Write(Env["res.users"].Browse({2}).Related("group_ids"), Env.Vals({{"comment", "x"}})));
			// The batches of ForEachBatch work for the same user, checked the same way.
			int Batches = 0;
			Env["res.groups"].ForEachBatch(FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = NumberAs<int64_t>(Role.Id())}}, 10, [&](const FRecordset& Batch)
			{
				++Batches;
				CHECK(!Batch.IsSudo());
				CHECK_EQ(Batch.Env().Uid(), Bea);
				CHECK_ERROR(Refused, Base::Write(Batch, Env.Vals({{"comment", "in a batch"}})));
			});
			SystemEnv.ForEachBatch(FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = NumberAs<int64_t>(Role.Id())}}, 10, [&](const FRecordset& Batch)
			{
				++Batches;
				CHECK(Batch.IsSudo());
				CHECK(Base::Write(Batch, Batch.Env().Vals({{"comment", "in a batch under sudo"}})));
			});
			CHECK_EQ(Batches, 2);
			CHECK_EQ(std::string(Role.Get("comment").AsStr()), std::string("in a batch under sudo"));
			// What an app can write into its st_env (the uid, the flags) does not make it the system:
			// the host reads its own copy.
			Handle->uid = 1;
			Handle->flags = ST_ENV_SU;
			CHECK_ERROR(Refused, Base::Write(Role, Env.Vals({{"comment", "forged"}})));
			Env.Commit();
			// Nothing carries into the next environment of the same user.
			auto Next = Host::NewEnvAs(Bea);
			FEnv Later(Next.get());
			CHECK_ERROR(Refused, Base::Write(Later.Ref("base.group_user"), Later.Vals({{"comment", "next request"}})));
		});

		Run("create_uid and write_uid name the real user under sudo too, never what an st_env says", [&]
		{
			CHECK(Start(Storage("whosudo")));
			const st_id Bea = MakeUser("bea", {});
			st_id Ada = 0;
			st_id Cy = 0;
			st_id Dee = 0;
			st_id Eve = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}})).Id();
				Env.Commit();
			}
			{
				auto Handle = Host::NewEnvAs(Bea);
				const FEnv Env(Handle.get());
				CHECK(Base::Write(Env["res.partner"].Browse({Ada}).Sudo(), Env.Vals({{"email", "ada@example.com"}, {"write_uid", FValue::Ref(1)}})));
				Cy = Base::Create(Env["res.partner"].Sudo(), Env.Vals({{"name", "Cy"}, {"create_uid", FValue::Ref(1)}, {"write_uid", FValue::Ref(1)}})).Id();
				Handle->uid = 1; // an app writing its st_env's uid does not change who did the work
				Dee = Base::Create(Env["res.partner"].Sudo(), Env.Vals({{"name", "Dee"}})).Id();
				Env.Commit();
			}
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Handle->uid = Bea; // nor the system's
				Eve = Base::Create(Env["res.partner"], Env.Vals({{"name", "Eve"}})).Id();
				Env.Commit();
			}
			auto Handle = Host::NewEnv(); // read back from storage
			const FEnv Env(Handle.get());
			const FRecordset Partners = Env["res.partner"];
			CHECK_EQ(Partners.Browse({Ada}).Get("create_uid").AsInt(), int64_t{1});
			CHECK_EQ(Partners.Browse({Ada}).Get("write_uid").AsInt(), static_cast<int64_t>(Bea));
			for (const st_id Id : {Cy, Dee})
			{
				CHECK_EQ(Partners.Browse({Id}).Get("create_uid").AsInt(), static_cast<int64_t>(Bea));
				CHECK_EQ(Partners.Browse({Id}).Get("write_uid").AsInt(), static_cast<int64_t>(Bea));
			}
			CHECK_EQ(Partners.Browse({Eve}).Get("create_uid").AsInt(), int64_t{1});
		});

		Run("a total of children adds up only the children the reader may see, and none of a model they may not read", [&]
		{
			CHECK(Start(Storage("totals")));
			CHECK(Install({"ttotals"}));
			const st_id Cy = MakeUser("cy", {"base.group_user"});
			st_id Box = 0;
			st_id Empty = 0;
			const auto Allow = [](FEnv& Env, const char* Model)
			{
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", Model}, {"model_id", FValue::Ref(Env.Ref(Model).Id())}, {"group_id", FValue::Ref(Env.Ref("base.group_user").Id())}, {"perm_read", true}}));
			};
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				Allow(Env, "ttotals.model_t_box");
				Box = Base::Create(Env["t.box"], Env.Vals({{"name", "box"}})).Id();
				Empty = Base::Create(Env["t.box"], Env.Vals({{"name", "empty"}})).Id();
				Base::Create(Env["t.box.item"], Env.Vals({{"box_id", FValue::Ref(Box)}, {"weight", 2.0}, {"price", 2.5}, {"pieces", 3}, {"user_id", FValue::Ref(Cy)}}));
				Base::Create(Env["t.box.item"], Env.Vals({{"box_id", FValue::Ref(Box)}, {"weight", 5.0}, {"price", 5.5}, {"pieces", 4}, {"user_id", FValue::Ref(2)}}));
				CHECK_EQ(Env["t.box"].Browse({Box}).Get("total").AsFloat(), 7.0);
				Env.Commit();
			}
			const auto Read = [&](const char* Field)
			{
				auto Handle = Host::NewEnvAs(Cy);
				const FEnv Env(Handle.get());
				const FRecordset Boxes = Env["t.box"].Browse({Box, Empty});
				const FRecordset Full = Boxes.Browse({Box});
				// The request shares what it read with code under sudo, but not a total: each adds up what it may see, in either order.
				const FValue Own = Full.Get(Field);
				const FValue All = Full.Sudo().Get(Field);
				const FValue OwnAgain = Full.Get(Field);
				return std::vector<FValue>{Own, Boxes.Browse({Empty}).Get(Field), All, OwnAgain, Full.Sudo().Get(Field)};
			};
			CHECK_EQ(Read("total").at(0).AsFloat(), 0.0); // items cy may not read at all are not told of: no error, nothing added
			CHECK_EQ(Read("count").at(0).AsInt(), 0);
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				Allow(Env, "ttotals.model_t_box_item");
				Env.Commit();
			}
			CHECK_EQ(Read("total").at(0).AsFloat(), 2.0); // the rule shows cy only cy's own
			CHECK_EQ(Read("count").at(0).AsInt(), 1);
			CHECK_EQ(Read("total").at(1).AsFloat(), 0.0); // a box with no items
			CHECK_EQ(Read("count").at(1).AsInt(), 0);
			CHECK_EQ(Read("total").at(2).AsFloat(), 7.0); // code reading under sudo adds up all
			CHECK_EQ(Read("count").at(2).AsInt(), 2);
			CHECK_EQ(Read("total").at(3).AsFloat(), 2.0);
			CHECK_EQ(Read("count").at(3).AsInt(), 1);
			CHECK_EQ(Read("total").at(4).AsFloat(), 7.0);
			CHECK_EQ(Read("count").at(4).AsInt(), 2);
			// Money and whole numbers add up the same way; a number the user is not shown adds up to nothing for them.
			CHECK(Read("pieces").at(0).AsInt() == 3 && Read("pieces").at(2).AsInt() == 7);
			CHECK_EQ(Read("worth").at(0).AsFloat(), 0.0);
			CHECK_EQ(Read("worth").at(2).AsFloat(), 8.0);
			// The same for any value a method works out as its reader (395): the user's own, code's all, in either order.
			const std::vector<FValue> Seen = Read("seen");
			CHECK(Seen.at(0).AsInt() == 1 && Seen.at(1).AsInt() == 0 && Seen.at(2).AsInt() == 2 && Seen.at(3).AsInt() == 1 && Seen.at(4).AsInt() == 2);
			const auto AsCy = [&](const std::function<void(const FRecordset& Boxes, const FRecordset& Full)>& Then)
			{
				auto Handle = Host::NewEnvAs(Cy);
				const FEnv Env(Handle.get());
				const FRecordset Boxes = Env["t.box"].Browse({Box, Empty});
				Then(Boxes, Boxes.Browse({Box}));
			};
			AsCy([&](const FRecordset&, const FRecordset& Full) { // nor does an app's direct read find what another reader had (596)
				constexpr TField<double> Total{"total"};
				constexpr TField<int64_t> SeenItems{"seen"};
				for (int Twice = 0; Twice < 2; ++Twice)
				{
					CHECK_EQ(Full.Sudo().Get(Total), 7.0);
					CHECK_EQ(Full.Get(Total), 2.0);
					CHECK_EQ(Full.Sudo().Sum(Total), 7.0);
					CHECK_EQ(Full.Sum(Total), 2.0);
					CHECK_EQ(Full.Sudo().Get(SeenItems), int64_t{2});
					CHECK_EQ(Full.Get(SeenItems), int64_t{1});
				}
			});
			AsCy([&](const FRecordset&, const FRecordset& Full) { // a field the same method sets beside it comes from the same run
				GSeenRuns = 0;
				CHECK(Full.Get("seen").AsInt() == 1 && Full.Get("seen_too").AsInt() == 1 && GSeenRuns == 1);
			});
			AsCy([&](const FRecordset& Boxes, const FRecordset& Full) { // and only ever for the reader it was worked out for: the user's, code's under sudo for the other field, the user's
				for (int Twice = 0; Twice < 2; ++Twice)                 // what the user may do is settled at the first read, and marks the values anew
				{
					CHECK_EQ(Full.Get("seen").AsInt(), int64_t{1});
				}
				CHECK_EQ(Full.Sudo().Get("seen_too").AsInt(), int64_t{2});
				CHECK_EQ(Full.Get("seen").AsInt(), int64_t{1});
				CHECK(Boxes.Browse({Empty}).Get("seen_too").AsInt() == 0 && Full.Sudo().Get("seen").AsInt() == 2);
			});
		});

		Run("a number is added to, and records are taken, only where the user may change them", [&]
		{
			CHECK(Start(Storage("rights")));
			CHECK(Install({"truled"}));
			const st_id Cy = MakeUser("cy", {"base.group_user"});
			st_id Own = 0;
			st_id Others = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "users change ruled records"}, {"model_id", FValue::Ref(Env.Ref("truled.model_t_ruled").Id())}, {"group_id", FValue::Ref(Env.Ref("base.group_user").Id())}, {"perm_read", true}, {"perm_write", true}}));
				Own = Base::Create(Env["t.ruled"], Env.Vals({{"name", "cy's"}, {"user_id", FValue::Ref(Cy)}, {"count", 5}})).Id();
				Others = Base::Create(Env["t.ruled"], Env.Vals({{"name", "the administrator's"}, {"user_id", FValue::Ref(2)}, {"count", 5}})).Id();
				Env.Commit();
			}
			{
				auto Handle = Host::NewEnvAs(Cy);
				FEnv Env(Handle.get());
				const FRecordset Records = Env["t.ruled"];
				const FRecordset Mine = Records.Browse({Own});
				const FRecordset Theirs = Records.Browse({Others});
				CHECK_EQ(Mine.Increment("count", 1), int64_t{5});
				CHECK(Mine.IncrementDownTo("count", -1, 0) == std::optional<int64_t>(6));
				Mine.LockForChange();
				CHECK_ACCESS("", Theirs.Increment("count", 1)); // the rule gives cy only cy's own
				CHECK_ACCESS("", Theirs.IncrementDownTo("count", -1, 0));
				Mine.AddTo("weight", {1.5});
				CHECK_ACCESS("", Records.Browse({Own, Others}).AddTo("weight", {1, 1}));
				CHECK_ACCESS("", Records.Browse({Others, Own}).LockForChange());     // one of them is enough
				CHECK(Records.TakeFree(FDomain()).Ids() == std::vector<st_id>{Own}); // what the rule lets cy see, and that only
				CHECK_ACCESS("", Env["res.currency"].TakeFree(FDomain()));           // read, never changed: never taken
				Env.Rollback();
			}
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK_EQ(Env["t.ruled"].Browse({Others}).Get("count").AsInt(), int64_t{5});
		});

		Run("has_group: the roles a user holds and every role they are built on", [&]
		{
			CHECK(Start(Storage("hasgroup")));
			const st_id Bea = MakeUser("bea", {});
			const st_id Cy = MakeUser("cy", {"base.group_erp_manager"});
			const auto Holds = [](st_id Uid, const char* Role)
			{
				auto Handle = Host::NewEnvAs(Uid);
				return FEnv(Handle.get()).HasGroup(Role);
			};
			for (const char* Role : {"base.group_system", "base.group_erp_manager", "base.group_user"})
			{
				CHECK(Holds(2, Role)); // admin holds Settings, built on Access Rights, built on Internal User
				CHECK(!Holds(Bea, Role));
			}
			CHECK(Holds(Cy, "base.group_erp_manager") && Holds(Cy, "base.group_user") && !Holds(Cy, "base.group_system"));
			CHECK(!Holds(2, "base.no_such_role") && !Holds(2, "base.main_company")); // not a role: held by no one
			auto Handle = Host::NewEnvAs(Cy);
			CHECK(!FEnv(Handle.get()).Sudo().HasGroup("base.group_system")); // sudo does not give roles
			auto System = Host::NewEnv();
			CHECK(!FEnv(System.get()).HasGroup("base.group_user")); // the system user holds none, and needs none
		});

		Run("check_access: the rights a user's roles give; a forbid wins over every allow; a remove stays with its role", [&]
		{
			CHECK(Start(Storage("rights")));
			CHECK(Install({"truled"}));
			st_id NoUsers = 0;
			st_id Trimmed = 0;
			st_id Retired = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Access = Env["ir.model.access"];
				const FRecordset Groups = Env["res.groups"];
				const FValue UsersModel = FValue::Ref(Env.Ref("base.model_res_users").Id());
				NoUsers = Base::Create(Groups, Env.Vals({{"name", "NoUsers"}})).Id();
				Base::Create(Access, Env.Vals({{"name", "no reading users"}, {"model_id", UsersModel}, {"group_id", FValue::Ref(NoUsers)}, {"perm_read", true}, {"mode", "forbid"}}));
				Base::Create(Groups, Env.Vals({{"name", "Under"}, {"implied_ids", FValue::Ids({NoUsers})}}));
				Trimmed = Base::Create(Groups, Env.Vals({{"name", "Trimmed"}, {"implied_ids", FValue::Ids({Env.Ref("base.group_erp_manager").Id()})}})).Id();
				Base::Create(Access, Env.Vals({{"name", "no writing users"}, {"model_id", UsersModel}, {"group_id", FValue::Ref(Trimmed)}, {"perm_write", true}, {"mode", "remove"}}));
				const FValue RatesModel = FValue::Ref(Env.Ref("base.model_res_currency_rate").Id());
				Base::Create(Access, Env.Vals({{"name", "everyone reads rates"}, {"model_id", RatesModel}, {"perm_read", true}}));
				Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"group_ids", FValue::Link(Groups.Browse({NoUsers}))}}));
				// Rows an administrator switched off (Odoo: "uncheck active to disable the ACL"): one on a role, one
				// for every user, and the only row of ir.cron. None of them counts, whatever the context says.
				Retired = Base::Create(Groups, Env.Vals({{"name", "Formerly writers"}})).Id();
				Base::Write(Base::Create(Access, Env.Vals({{"name", "write users (retired)"}, {"model_id", UsersModel}, {"group_id", FValue::Ref(Retired)}, {"perm_read", true}, {"perm_write", true}})) |
				                Base::Create(Access, Env.Vals({{"name", "everyone writes rates (retired)"}, {"model_id", RatesModel}, {"perm_read", true}, {"perm_write", true}})) |
				                Base::Create(Access, Env.Vals({{"name", "users read jobs (retired)"}, {"model_id", FValue::Ref(Env.Ref("base.model_ir_cron").Id())}, {"group_id", FValue::Ref(Env.Ref("base.group_user").Id())}, {"perm_read", true}})),
				            Env.Vals({{"active", false}}));
				Env.Commit();
			}
			const st_id Bea = MakeUser("bea", {});
			const st_id Cy = MakeUser("cy", {"base.group_user"});
			const st_id Dee = MakeUser("dee", {"base.group_erp_manager"});
			const st_id Eve = MakeUser("eve", {});
			const st_id Fay = MakeUser("fay", {});
			const st_id Gus = MakeUser("gus", {});
			const st_id Hal = MakeUser("hal", {});
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Users = Env["res.users"];
				Base::Write(Users.Browse({Eve}), Env.Vals({{"group_ids", FValue::Ids({Trimmed})}}));
				Base::Write(Users.Browse({Fay}), Env.Vals({{"group_ids", FValue::Ids({Trimmed, Env.Ref("base.group_erp_manager").Id()})}}));
				const st_id Under = Base::Search(Env["res.groups"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Under"}}).Id();
				Base::Write(Users.Browse({Gus}), Env.Vals({{"group_ids", FValue::Ids({Under, Env.Ref("base.group_system").Id()})}}));
				Base::Write(Users.Browse({Hal}), Env.Vals({{"group_ids", FValue::Ids({Retired})}}));
				Env.Commit();
			}
			{
				auto Handle = Host::NewEnvAs(Bea);
				FEnv Env(Handle.get());
				CHECK_ERROR("you may not read User records (res.users)", Env["res.users"].CheckAccess(EPerm::Read));
				CHECK_ERROR("one operation", Env["res.users"].CheckAccess(EPerm::Read | EPerm::Write));
				Env["res.users"].Sudo().CheckAccess(EPerm::Unlink); // sudo: nothing is checked
				// The refusal is Odoo's AccessError, also when it comes back through an app's method; other errors are not.
				bool bAccess = false;
				bool bOther = false;
				try
				{
					Cast<FTRuled>(Env["t.ruled"]).CheckWritable();
				}
				catch (const FAccessError& Why)
				{
					bAccess = Strata::HasPart(std::string(Why.what()), "you may not write Ruled records (t.ruled)");
				}
				try
				{
					Env["res.users"].CheckAccess(EPerm::Read | EPerm::Write);
				}
				catch (const FError& Why)
				{
					bOther = dynamic_cast<const FAccessError*>(&Why) == nullptr;
				}
				CHECK(bAccess && bOther);
			}
			// Rows switched off give nothing, also when the context asks for archived records.
			for (const bool bArchivedToo : {false, true})
			{
				CHECK(!May(Hal, "res.users", EPerm::Write, bArchivedToo) && !May(Hal, "res.users", EPerm::Read, bArchivedToo));
				CHECK(!May(Bea, "res.currency.rate", EPerm::Write, bArchivedToo) && May(Bea, "res.currency.rate", EPerm::Read, bArchivedToo));
				CHECK(!May(Cy, "ir.cron", EPerm::Read, bArchivedToo) && May(Gus, "ir.cron", EPerm::Read, bArchivedToo)); // still nobody's: administrators only
			}
			CHECK(May(Cy, "res.users", EPerm::Read) && !May(Cy, "res.users", EPerm::Write));    // Internal User reads users
			CHECK(May(Dee, "res.users", EPerm::Write) && May(Dee, "res.users", EPerm::Unlink)); // Access Rights changes them
			// A forbid wins over every allow, an administrator's included, and reaches roles built on it.
			CHECK(!May(2, "res.users", EPerm::Read) && May(2, "res.users", EPerm::Write));
			CHECK(!May(Gus, "res.users", EPerm::Read) && May(Gus, "res.users", EPerm::Create));
			// A remove holds for its role and those built on it; another role held directly still gives it.
			CHECK(May(Eve, "res.users", EPerm::Read) && !May(Eve, "res.users", EPerm::Write) && May(Eve, "res.users", EPerm::Create));
			CHECK(May(Fay, "res.users", EPerm::Write));
			// A model nobody is given anything on: administrators only (base gives no row on scheduled jobs).
			CHECK(May(Gus, "ir.cron", EPerm::Write) && !May(Cy, "ir.cron", EPerm::Read) && !May(Dee, "ir.cron", EPerm::Read));
			// A row without a role is for every user.
			CHECK(May(Bea, "res.currency.rate", EPerm::Read) && !May(Bea, "res.currency.rate", EPerm::Write));
			auto System = Host::NewEnv();
			FEnv(System.get())["res.users"].CheckAccess(EPerm::Unlink); // the system: nothing is checked
		});

		Run("check_access: a row that only takes something from one role leaves a model nobody is given with the administrators (736)", [&]
		{
			CHECK(Start(Storage("onlyforbids")));
			st_id NoJobs = 0;
			st_id Fewer = 0;
			const auto GiveRow = [](FEnv& Env, const char* Name, st_id Role, const char* Mode, const char* What)
			{ Base::Create(Env["ir.model.access"], Env.Vals({{"name", Name}, {"model_id", FValue::Ref(Env.Ref("base.model_ir_cron").Id())}, {"group_id", FValue::Ref(Role)}, {What, true}, {"mode", Mode}})); };
			const auto Change = [](const std::function<void(FEnv&)>& Body)
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				Body(Env);
				Env.Commit();
			};
			Change([&](FEnv& Env)
			{
				NoJobs = Base::Create(Env["res.groups"], Env.Vals({{"name", "NoJobs"}})).Id();
				Fewer = Base::Create(Env["res.groups"], Env.Vals({{"name", "Fewer"}, {"implied_ids", FValue::Ids({Env.Ref("base.group_erp_manager").Id()})}})).Id();
				GiveRow(Env, "no changing jobs", NoJobs, "forbid", "perm_write");
				GiveRow(Env, "no reading jobs", Fewer, "remove", "perm_read");
			});
			const st_id Ann = MakeUser("ann", {"base.group_system"});
			const st_id Bob = MakeUser("bob", {"base.group_system"});
			const st_id Cy = MakeUser("cy", {"base.group_erp_manager"});
			const st_id Dee = MakeUser("dee", {"base.group_system"});
			Change([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({Bob, Cy}), Env.Vals({{"group_ids", FValue::Link(Env["res.groups"].Browse({NoJobs}))}}));
				Base::Write(Env["res.users"].Browse({Dee}), Env.Vals({{"group_ids", FValue::Link(Env["res.groups"].Browse({Fewer}))}}));
			});
			for (const EPerm Perm : {EPerm::Read, EPerm::Write, EPerm::Create, EPerm::Unlink})
			{
				CHECK(May(Ann, "ir.cron", Perm) && May(Dee, "ir.cron", Perm) && !May(Cy, "ir.cron", Perm)); // no role of an administrator's allows it, so none has it taken back
				CHECK_EQ(May(Bob, "ir.cron", Perm), Perm != EPerm::Write);                                  // a forbid holds for whoever has the role
			}
			// Given to somebody, it is theirs, and the administrators' no longer.
			Change([&](FEnv& Env)
			{ GiveRow(Env, "jobs are read", Env.Ref("base.group_erp_manager").Id(), "allow", "perm_read"); });
			CHECK(May(Cy, "ir.cron", EPerm::Read) && !May(Cy, "ir.cron", EPerm::Write) && May(Ann, "ir.cron", EPerm::Read) && !May(Ann, "ir.cron", EPerm::Write));
		});

		Run("record rules declared next to a model's fields become ir.rule rows with Odoo's columns, switched on as the app says", [&]
		{
			CHECK(Start(Storage("rules")));
			CHECK(Install({"truled"}));
			const auto Look = [](const std::function<void(FEnv&)>& Body)
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				Body(Env);
			};
			st_id CompId = 0;
			Look([&](FEnv& Env)
			{
				const FRecordset Comp = Env.Ref("truled.t_ruled_comp");
				const FRecordset Personal = Env.Ref("truled.t_ruled_personal");
				const FRecordset Quoted = Env.Ref("truled.t_ruled_quoted");
				const FRecordset Nowhere = Env.Ref("truled.t_ruled_nowhere");
				CompId = Comp.Id();
				CHECK_EQ(Comp.Model(), std::string("ir.rule"));
				CHECK_EQ(std::string(Comp.Get("name").AsStr()), std::string("Records of the user's companies, or of none"));
				CHECK_EQ(Comp.Get("model_id").AsInt(), Env.Ref("truled.model_t_ruled").Id());
				CHECK_EQ(std::string(Comp.Get("domain_force").AsStr()), std::string(R"(['|', ('company_id', '=', False), ('company_id', 'in', company_ids)])"));
				CHECK(Comp.Get("global").AsBool() && Comp.Get("active").AsBool());
				for (const char* Perm : {"perm_read", "perm_write", "perm_create", "perm_unlink"})
				{
					CHECK(Comp.Get(Perm).AsBool());
				}
				CHECK_EQ(std::string(Personal.Get("domain_force").AsStr()), std::string("[('user_id', '=', user.id)]"));
				CHECK(!Personal.Get("global").AsBool());
				CHECK_EQ(Personal.Related("groups").Ids(), (std::vector<st_id>{Env.Ref("base.group_user").Id()}));
				CHECK_EQ(std::string(Quoted.Get("domain_force").AsStr()), std::string(R"(['&', '!', ('name', 'ilike', 'it\'s \\ done'), ('user_id.partner_id', '=', user.partner_id.id)])"));
				CHECK(!Quoted.Get("perm_read").AsBool() && Quoted.Get("perm_write").AsBool() && !Quoted.Get("perm_create").AsBool() && Quoted.Get("perm_unlink").AsBool());
				CHECK(Quoted.Related("groups").IsEmpty());
				CHECK_EQ(Env.Ref("base.group_erp_manager").Related("forbid_rule_ids").Ids(), (std::vector<st_id>{Quoted.Id()}));
				CHECK_EQ(std::string(Nowhere.Get("domain_force").AsStr()), std::string("[('state', '=', 'done'), ('company_id', '=', company_id)]"));
				CHECK(Nowhere.Related("groups").IsEmpty());
				CHECK_EQ(Base::Search(Env["ir.rule"], FDomain{{"model_id.model", ST_EQ, "t.ruled"}}).Num(), 4U);
				Base::Write(Comp, Env.Vals({{"name", "Changed by hand"}}));
				Env.Commit();
			});
			// The secrets, and what reads one through a link.
			Look([&](FEnv& Env)
			{
				const auto IsSecret = [&](const char* Model, const char* Field)
				{ return (RequirePointed(st_find_slot(RequirePointed(Env[Model].Raw().cache).model, Detail::MakePermanentName(Field))).flags & static_cast<uint32_t>(ST_FF_SECRET)) != 0; };
				CHECK(IsSecret("res.users", "password"));
				CHECK(IsSecret("res.users.apikeys", "key"));
				CHECK(IsSecret("res.users.session", "token_hash"));
				CHECK(IsSecret("t.ruled", "user_password"));
				CHECK(!IsSecret("res.users", "login") && !IsSecret("t.ruled", "name"));
			});
			// An upgrade puts the rows back as the code says, without making them twice.
			std::string ErrorText;
			CHECK(Host::Upgrade({"truled"}, ErrorText));
			Look([&](FEnv& Env)
			{
				CHECK_EQ(Env.Ref("truled.t_ruled_comp").Id(), CompId);
				CHECK_EQ(std::string(Env.Ref("truled.t_ruled_comp").Get("name").AsStr()), std::string("Records of the user's companies, or of none"));
				CHECK_EQ(Base::Search(Env["ir.rule"], FDomain{{"model_id.model", ST_EQ, "t.ruled"}}).Num(), 4U);
				CHECK_EQ(Env.Ref("truled.t_ruled_personal").Related("groups").Num(), 1U);
			});
			// The app leaves: its rules go, and the switches on them.
			CHECK(Host::Uninstall("truled", ErrorText));
			Look([&](FEnv& Env)
			{
				CHECK(Base::Search(Env["ir.rule"], FDomain{{"model_id.model", ST_EQ, "t.ruled"}}).IsEmpty());
				CHECK(Base::Search(Env["ir.model.data"], FDomain{{"module", ST_EQ, "truled"}, {"model", ST_EQ, "ir.rule"}}).IsEmpty());
				CHECK_EQ(Env.Ref("base.group_user").Related("rule_groups").Ids(), Sorted({Env.Ref("base.res_company_rule_employee").Id(), Env.Ref("base.res_users_rule_employee").Id(), Env.Ref("base.ir_sequence_rule_company").Id(), Env.Ref("base.ir_job_own_rule").Id(), Env.Ref("base.ir_filters_own_rule").Id(), Env.Ref("base.ir_printer_used_rule").Id(), Env.Ref("base.ir_printer_job_own_rule").Id()})); // base's own stay
				CHECK(Env.Ref("base.group_erp_manager").Related("forbid_rule_ids").IsEmpty());
			});
		});

		Run("a record rule naming an unknown field, path or role, or taking a stand-in it cannot, fails the install, naming it", [&]
		{
			CHECK(Start(Storage("rulesbad")));
			constexpr auto Cases = std::to_array<std::pair<const char*, const char*>>({
				{"trulebad1", "record rule 'trulebad1.r' of model 't.trulebad1': model 't.trulebad1' has no field 'nope'"},
				{"trulebad2", "record rule 'trulebad2.r' of model 't.trulebad2': model 'res.users' has no field 'nope'"},
				{"trulebad3", "compares 'company_id' with a stand-in for the user it cannot take"},
				{"trulebad4", "the record rule 'trulebad4.r' is switched on for the role 'base.no_such_role', which is not a role of an installed app"},
				{"trulebad5", "the record rule 'trulebad5.missing' is switched on for the role 'base.group_user', but no installed app declares that rule"},
				{"trulebad6", "asks for archived records"},
				{"trulebad7", "is named 'a.b': a rule's key is its external id without the app, with no dot"},
				{"trulebad8", "for the role 'base.main_company', which is not a role of an installed app"},
			});
			for (const auto& [App, Expected] : Cases)
			{
				std::string Why;
				CHECK(!Install({App}, &Why));
				CHECK_EQ(Strata::HasPart(Why, Expected) ? std::string(Expected) : Why, std::string(Expected));
			}
			CHECK_EQ(Host::Installed(), (FStrings{"base"}));
			std::string Fine;
			CHECK(Install({"trulenotin"}, &Fine) && Fine.empty() && Host::Uninstall("trulenotin", Fine)); // "not in" takes the companies, as "in" does
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK(Base::SearchCount(Env["ir.rule"], FDomain()) == Base::SearchCount(Env["ir.model.data"], FDomain{{"model", ST_EQ, "ir.rule"}, {"module", ST_EQ, "base"}}) && Base::Search(Env["ir.model.data"], FDomain{{"model", ST_EQ, "ir.rule"}, {"module", ST_NE, "base"}}).IsEmpty()); // base's own; nothing of theirs was kept
		});

		Run("a record rule may compare a record's id with the user or the user's contact (Odoo's own-record rules)", [&]
		{
			CHECK(Start(Storage("ruleid")));
			std::string Why;
			CHECK(Install({"truleid"}, &Why));
			CHECK_EQ(Why, std::string());
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK_EQ(std::string(Env.Ref("truleid.own_user").Get("domain_force").AsStr()), std::string("[('id', '=', user.id)]"));
			CHECK_EQ(std::string(Env.Ref("truleid.own_contact").Get("domain_force").AsStr()), std::string("[('id', '=', user.partner_id.id)]"));
		});

		Run("record rules come from C++ only: a data file that makes one fails the install, and nothing of it is kept", [&]
		{
			CHECK(Start(Storage("rulefile")));
			std::string Why;
			CHECK(!Install({"trulefile"}, &Why));
			const std::string Expected = "<record id=\"rule_from_file\">: record rules are declared in C++ next to the model's fields";
			CHECK_EQ(Why.find(Expected) != std::string::npos ? Expected : Why, Expected);
			CHECK_EQ(Host::Installed(), (FStrings{"base"}));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK(Base::SearchCount(Env["ir.rule"], FDomain()) == Base::SearchCount(Env["ir.model.data"], FDomain{{"model", ST_EQ, "ir.rule"}, {"module", ST_EQ, "base"}}) && Base::Search(Env["ir.model.data"], FDomain{{"model", ST_EQ, "ir.rule"}, {"module", ST_NE, "base"}}).IsEmpty()); // base's own only
			CHECK(Env.Ref("trulefile.group_file", false).IsEmpty());
		});

		Run("a rule under an app's name that its code does not declare (an imported one) stays at an upgrade, and goes with the app", [&]
		{
			CHECK(Start(Storage("ruleforeign")));
			CHECK(Install({"truled"}));
			st_id Imported = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Imported = Base::Create(Env["ir.rule"], Env.Vals({{"name", "Imported from Odoo"}, {"model_id", FValue::Ref(Env.Ref("truled.model_t_ruled").Id())}, {"domain_force", "[('state', '=', 'x')]"}}))
				               .Id();
				Base::Create(Env["ir.model.data"], Env.Vals({{"module", "truled"}, {"name", "imported_rule"}, {"model", "ir.rule"}, {"res_id", static_cast<int64_t>(Imported)}, {"noupdate", true}}));
				Base::Write(Env.Ref("base.group_user"), Env.Vals({{"rule_groups", FValue::Link(Env["ir.rule"].Browse({Imported}))}}));
				Env.Commit();
			}
			std::string ErrorText;
			CHECK(Host::Upgrade({"truled"}, ErrorText));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Env.Ref("truled.imported_rule", false).Id(), Imported);
				CHECK_EQ(std::string(Env.Ref("truled.imported_rule").Get("domain_force").AsStr()), std::string("[('state', '=', 'x')]"));
				const std::vector<st_id> On = Env.Ref("base.group_user").Related("rule_groups").Ids();
				CHECK(std::ranges::find(On, Imported) != On.end());
				CHECK_EQ(Base::Search(Env["ir.rule"], FDomain{{"model_id.model", ST_EQ, "t.ruled"}}).Num(), 5U);
			}
			CHECK(Host::Uninstall("truled", ErrorText));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK(Base::Search(Env["ir.rule"], FDomain{{"model_id.model", ST_EQ, "t.ruled"}}).IsEmpty());
		});

		Run("a rule switch an app's code gives goes when the app leaves, unless another installed app gives it too", [&]
		{
			CHECK(Start(Storage("ruleswitches")));
			CHECK(Install({"truled", "trulesw1", "trulesw2"}));
			const auto Switched = [](const char* Role, const char* Field, const char* Rule)
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const std::vector<st_id> On = Env.Ref(Role).Related(Field).Ids();
				return std::ranges::find(On, Env.Ref(Rule).Id()) != On.end();
			};
			const char* const Nowhere = "truled.t_ruled_nowhere";
			CHECK(Switched("base.group_system", "forbid_rule_ids", Nowhere) && Switched("base.group_user", "rule_groups", Nowhere));
			std::string ErrorText;
			CHECK(Host::Uninstall("trulesw1", ErrorText));
			CHECK_EQ(ErrorText, std::string());
			CHECK(!Switched("base.group_system", "forbid_rule_ids", Nowhere));
			CHECK(Switched("base.group_user", "rule_groups", Nowhere)); // trulesw2 still gives it
			CHECK(Host::Uninstall("trulesw2", ErrorText));
			CHECK(!Switched("base.group_user", "rule_groups", Nowhere));
			// truled's own switches stay with truled.
			CHECK(Switched("base.group_user", "rule_groups", "truled.t_ruled_personal") && Switched("base.group_erp_manager", "forbid_rule_ids", "truled.t_ruled_quoted"));
		});

		Run("a record rule's sentence is read in the reader's language, under the key its app declared it with", [&]
		{
			CHECK(Start(Storage("rulesentence")));
			CHECK(Install({"truled"}));
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset Personal = Env.Ref("truled.t_ruled_personal");
			const FRecordset Company = Env.Ref("truled.t_ruled_comp");
			const auto Clash = [&](const FRecordset& Rule)
			{
				Env.Atomic([&]
				{ Base::Create(Env["res.groups"], Env.Vals({{"name", "Both"}, {"rule_groups", FValue::Link(Rule)}, {"remove_rule_ids", FValue::Link(Rule)}})); });
			};
			CHECK_ERROR("both allows and removes the rule 'The user's own records'", Clash(Personal));
			{
				const FContextScope French = Env.WithContext({{"lang", "fr"}});
				CHECK_ERROR("both allows and removes the rule 'Les enregistrements de l'utilisateur'", Clash(Personal));
				// A sentence with no French text is given as it was written.
				CHECK_ERROR("the rule 'Records of the user's companies, or of none'", Clash(Company));
			}
			CHECK_ERROR("the rule 'The user's own records'", Clash(Personal));
		});

		Run("the stand-ins for the user are refused anywhere but a record rule", [&]
		{
			CHECK(Start(Storage("standins")));
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset Partners = Env["res.partner"];
			const std::string Refused = "a stand-in for the user (UserId, UserPartner, UserCompany, UserCompanies), which only a record rule can hold";
			CHECK_ERROR(Refused, Base::Search(Partners, FDomain{{"parent_id", ST_EQ, Strata::UserCompany}}));
			CHECK_ERROR(Refused, Base::Search(Partners, FDomain{{"user_ids.partner_id", ST_EQ, Strata::UserPartner}}));
			CHECK_ERROR("takes a record id or a list of them", Base::Search(Partners, FDomain{{"parent_id", ST_IN, Strata::UserCompanies}}));
			CHECK_ERROR("takes a record id", Base::Search(Partners, FDomain{{"id", ST_EQ, Strata::UserId}}));
			CHECK_ERROR(Refused, Base::Create(Partners, Env.Vals({{"name", "Forged"}, {"parent_id", Strata::UserCompany}})));
			const FRecordset Ada = Base::Create(Partners, Env.Vals({{"name", "Ada"}}));
			CHECK_ERROR(Refused, Base::Write(Ada, Env.Vals({{"parent_id", Strata::UserCompany}})));
			CHECK(Ada.Get("parent_id").IsNull()); // not read as record 3
			CHECK(Base::Search(Partners, FDomain{{"name", ST_EQ, "Forged"}}).IsEmpty());
		});
	}

	bool Holds(const FEnv& Env, const char* Role, const char* Way, const char* Rule)
	{
		const std::vector<st_id> Rules = Env.Ref(Role).Related(Way).Ids();
		return std::ranges::find(Rules, Env.Ref(Rule).Id()) != Rules.end();
	}
	// Gives an external id back to the app that had it.
	st_id GiveBack(const FEnv& Env, const char* App, const char* Name, const char* FormerApp, const char* FormerName)
	{
		const FRecordset Row = Base::Search(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = App}, {.Field = "name", .OperatorCode = ST_EQ, .Value = Name}});
		Base::Write(Row, Env.Vals({{"module", FormerApp}, {"name", FormerName}}));
		return Row.Get("res_id").AsInt();
	}
	// A rule about a model under an app's name, as an older version of it gave one.
	st_id MakeOldRule(const FEnv& Env, const char* Id, const char* Model, bool bGlobal)
	{
		const FRecordset Out = Base::Create(Env["ir.rule"], Env.Vals({{"name", Id}, {"model_id", FValue::Ref(Env.Ref(Model).Id())}, {"domain_force", "[]"}, {"global", bGlobal}}));
		FIrModelData::Assign(Env, Id, Out);
		return Out.Id();
	}
	void ReopenWith(const std::string& Database, const char* App, const char* Choice)
	{
		std::string Why;
		FStrings Changed;
		CHECK(Host::Close(Why));
		CHECK(Host::ChooseForApp(Database, App, Choice, Changed, Why));
		CHECK_EQ(Reopen(Database), std::string());
	}

	void TakenOverTests()
	{
		Run("record rules: one that has moved to another app stays the same rule for every role, also where its app is switched off", []
		{
			const std::string Database = Reopenable("rulemoved");
			std::string Why;
			CHECK_EQ(Reopen(Database), std::string());
			CHECK(!Install({"truleuser"}, &Why)); // nobody is let see more, or less, without a word because the app that has it now is not there
			CHECK(Has(Why, "the record rule 'truleold.moved' is switched on for the role 'base.group_erp_manager', but no installed app declares that rule"));
			CHECK(Install({"trulenew", "trulerole"}, &Why));
			CHECK(Install({"truleuser"}, &Why));
			st_id Moved = 0;
			st_id Still = 0;
			st_id Wider = 0;
			AsSystem([&](FEnv& Env)
			{
				CHECK(Holds(Env, "base.group_erp_manager", "rule_groups", "trulenew.moved")); // named by its older id
				CHECK(!Env.Ref("truled.t_ruled_nowhere", false).IsEmpty());
				Still = Env.Ref("trulerole.still").Id();
				Moved = GiveBack(Env, "trulenew", "moved", "truleold", "moved");
				Wider = GiveBack(Env, "trulenew", "wider", "trulerole", "narrow");
				Base::Write(Env.Ref("base.group_user"), Env.Vals({{"rule_groups", FValue::Link(Env["ir.rule"].Browse({Moved, Wider}))}}));
				Base::Write(Env.Ref("base.group_system"), Env.Vals({{"forbid_rule_ids", FValue::Link(Env["ir.rule"].Browse({Moved}))}}));
				const FRecordset Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "Of an app that is off"}, {"remove_rule_ids", FValue::Link(Env["ir.rule"].Browse({Moved}))}}));
				FIrModelData::Assign(Env, "trulerole.group", Role);
				Env.Commit();
			});
			ReopenWith(Database, "trulerole", "off");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Env.Ref("trulenew.moved").Id(), Moved);
				CHECK_EQ(Env.Ref("trulenew.wider").Id(), Wider);
				CHECK(Env.Ref("truleold.moved", false).IsEmpty() && Env.Ref("trulerole.narrow", false).IsEmpty());
				CHECK_EQ(Base::SearchCount(Env["ir.rule"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = static_cast<int64_t>(Wider)}}), 1); // in sight, as it is trulenew's
				CHECK(Holds(Env, "base.group_user", "rule_groups", "trulenew.moved") && Holds(Env, "base.group_system", "forbid_rule_ids", "trulenew.moved"));
				CHECK(!Env.Ref("truled.t_ruled_nowhere", false).IsEmpty() && !Env.Ref("trulenew.alike", false).IsEmpty()); // truled declares it still
				CHECK_EQ(Base::SearchCount(Env["ir.rule"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = static_cast<int64_t>(Still)}}), 0); // as every one of an app that is off
			});
			ReopenWith(Database, "trulerole", "on");
			AsSystem([](FEnv& Env)
			{ CHECK(Holds(Env, "trulerole.group", "remove_rule_ids", "trulenew.moved") && !Env.Ref("trulerole.still").Exists().IsEmpty()); });
			CHECK(Host::Upgrade({"truleuser"}, Why)); // whose code still says the older id
			CHECK_EQ(Why, std::string());
			ReopenWith(Database, "trulenew", "off");
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref("base.group_erp_manager"), Env.Vals({{"rule_groups", FValue::Unlink(Env.Ref("trulenew.moved"))}}));
				Env.Commit();
			});
			const auto IsGiven = []
			{
				bool bGiven = false;
				AsSystem([&](FEnv& Env)
				{ bGiven = Holds(Env, "base.group_erp_manager", "rule_groups", "trulenew.moved"); });
				return bGiven;
			};
			CHECK(Host::Upgrade({"truleuser"}, Why)); // switched on all the same, for when trulenew is back
			CHECK_EQ(Why, std::string());
			ReopenWith(Database, "trulenew", "on");
			CHECK(IsGiven());
			ReopenWith(Database, "trulenew", "off");
			CHECK(Host::Uninstall("truleuser", Why)); // and off
			ReopenWith(Database, "trulenew", "on");
			CHECK(!IsGiven());
			CHECK(!Install({"trulelost"}, &Why));
			CHECK(Has(Why, "the record rule 'nothing', which was 'truleold.moved', is not one the app declares"));
		});

		Run("record rules: where the older one and the newer are both there the older goes if no role has it, and else stays shut and is named", []
		{
			const std::string Database = Reopenable("ruleboth");
			std::string Why;
			CHECK_EQ(Reopen(Database), std::string());
			CHECK(Install({"trulenew", "trulerole"}, &Why));
			AsSystem([](FEnv& Env)
			{
				MakeOldRule(Env, "truleold.moved", "truled.model_t_ruled", true);
				const st_id Held = MakeOldRule(Env, "trulerole.narrow", "truled.model_t_ruled", false);
				Base::Write(Env.Ref("base.group_user"), Env.Vals({{"forbid_rule_ids", FValue::Link(Env["ir.rule"].Browse({Held}))}}));
				Env.Commit();
			});
			CHECK(Host::Close(Why));
			const FHeardLog Log;
			CHECK_EQ(Reopen(Database), std::string());
			AsSystem([](FEnv& Env)
			{
				CHECK(Env.Ref("truleold.moved", false).IsEmpty() && !Env.Ref("trulenew.moved", false).IsEmpty());
				CHECK_EQ(Base::SearchCount(Env["ir.rule"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "truleold.moved"}}), 0);
				CHECK(Holds(Env, "base.group_user", "forbid_rule_ids", "trulerole.narrow"));
			});
			CHECK(Has(Log.Text(), "the record rule 'trulerole.narrow' is in no app's code"));
			CHECK(!Has(Log.Text(), "'trulenew.moved' is in no app's code"));
		});

		Run("record rules: one a switched-off app has no more stays shut for its roles while another app runs the model", []
		{
			const std::string Database = Reopenable("ruleshut");
			std::string Why;
			CHECK_EQ(Reopen(Database), std::string());
			CHECK(Install({"truled", "trulerole"}, &Why));
			AsSystem([](FEnv& Env)
			{
				MakeOldRule(Env, "trulerole.of_role", "truled.model_t_ruled", false);
				MakeOldRule(Env, "trulerole.of_all", "truled.model_t_ruled", true);
				MakeOldRule(Env, "trulerole.of_own", "trulerole.model_t_trulerole", false);
				Env.Commit();
			});
			const auto InSight = [](const char* Name)
			{
				int64_t Out = 0;
				AsSystem([&](FEnv& Env)
				{ Out = Base::SearchCount(Env["ir.rule"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Name}}); });
				return Out;
			};
			ReopenWith(Database, "trulerole", "off");
			CHECK_EQ(InSight("trulerole.of_role"), 1);
			CHECK_EQ(InSight("trulerole.of_all"), 0);
			CHECK_EQ(InSight("trulerole.of_own"), 0);
			ReopenWith(Database, "trulerole", "on");
			CHECK_EQ(InSight("trulerole.of_all"), 1);
		});
	}

	void AccessRuleTestsEach()
	{
		TakenOverTests();
		SudoTests();
	}
} // namespace

extern const FArea AccessRuleTests;
constinit const FArea AccessRuleTests("rules", {&AppTruled, &AppTruleid, &AppTtotals, &AppTrulefile, &AppTrulesw1, &AppTrulesw2, &AppTruleold, &AppTrulenew, &AppTruleuser, &AppTrulelost, &AppTrulerole, &AppTrulebad1, &AppTrulebad2, &AppTrulebad3, &AppTrulenotin, &AppTrulebad4, &AppTrulebad5, &AppTrulebad6, &AppTrulebad7, &AppTrulebad8}, AccessRuleTestsEach);
