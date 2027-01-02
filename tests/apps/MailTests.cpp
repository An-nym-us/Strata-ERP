// The mail app: comments, notes and tracked changes on a record, who may read and write them, who
// is told, the activities planned on it, and what the top bar shows of both.
#include "worlds/MailWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "base/models/ir_sequence.h"
#include "worlds/LoginWorld.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

// Something only sales managers may read, the model itself included.
struct FMailSecret : TModel<FMailSecret>
{
	STRATA_MODEL_CLASS(FMailSecret)
	static constexpr auto _name = "tmail.secret";
	static constexpr auto _description = "Secret";

	FChar Name = Char("name");
};

namespace
{
	std::atomic<int> GLooks = 0; // how many times an order's "looks" were worked out
} // namespace

// A margin on orders that only sales managers see, tracked by the chatter; and links to one and to many.
struct FMailOrder : TModel<FMailOrder>
{
	STRATA_MODEL_CLASS(FMailOrder)
	static constexpr auto _inherit = "sale.order";

	FFloat Margin = Float("t_margin").Groups("sale.group_sale_manager").Tracking().RenamedFrom({"t_profit", "t_result"});
	FChar Hint = Char("t_hint").Tracking().RenamedFrom({"t_told", "t_result"});
	FChar First = Char("t_first").Compute("_t_compute_first").Depends({"line_ids.name"}).Store().Tracking(); // the line of an order that has one, when it is called "my ..."
	STRATA_METHOD("_t_compute_first", ComputeFirst)
	void ComputeFirst_Implementation()
	{
		for (const FMailOrder& Order : *this)
		{
			const std::string Name(Order.Related("line_ids").Num() == 1 ? Order.Related("line_ids").Get("name").AsStr() : "");
			Order.First = Name.starts_with("my ") ? Name : std::string();
		}
	}
	FInteger Looks = Integer("t_looks").Compute("_t_compute_looks").Tracking(); // worked out whenever somebody looks
	STRATA_METHOD("_t_compute_looks", ComputeLooks)
	void ComputeLooks_Implementation()
	{
		for (const FMailOrder& Order : *this)
		{
			++GLooks;
			Order.Looks = 0;
		}
	}
	FMany2one SecretId = Many2one("t_secret_id", "tmail.secret").Tracking();
	FMany2one HelperId = Many2one("t_helper_id", "res.partner").Tracking();
	FMany2many HelperIds = Many2many("t_helper_ids", "res.partner").Tracking();
	FBoolean Sealed = Boolean("t_sealed").Default(false); // a sealed order is read, and changed by nobody

	// Makes a record of another model for the caller, as the system does on the way of other work.
	STRATA_METHOD("t_sport", MakeSport)
	int64_t MakeSport_Implementation()
	{
		return Base::Create(Env().Sudo()["tmail.sport"], Env().Vals({})).Id();
	}
	FRecordRule SealedRule = Rule("t_sealed_rule", NSLOCTEXT("Tests", "RuleSealed", "Orders that are not sealed"), FDomain{{.Field = "t_sealed", .OperatorCode = ST_NE, .Value = true}}).Global().Perms(EPerm::Write);
};

// Something a letter can make a record of, in the company of whoever makes it.
struct FMailTicket : TModel<FMailTicket>
{
	STRATA_MODEL_CLASS(FMailTicket)
	static constexpr auto _name = "tmail.ticket";
	static constexpr auto _inherit = "mail.thread, mail.alias.mixin";
	static constexpr auto _description = "Ticket";

	FChar Name = Char("name").Required();
	FMany2one PartnerId = Many2one("partner_id", "res.partner");
	FMany2one CompanyId = Many2one("company_id", "res.company").DefaultFrom("_default_company");
	FInteger Urgent = Integer("urgent");

	STRATA_METHOD("_default_company", DefaultCompany)
	FValue DefaultCompany_Implementation()
	{
		return FValue::Ref(Env().Company().Id());
	}
};

// A subject this app does not have kept: what becomes of a letter of which nothing can be kept. Another it refuses once, as
// what somebody else does in that moment may.
struct FMailNotKept : TModel<FMailNotKept>
{
	STRATA_MODEL_CLASS(FMailNotKept)
	static constexpr auto _inherit = "mail.received";

	STRATA_CONSTRAINS("_t_check_subject", CheckSubject, "subject")
	void CheckSubject_Implementation()
	{
		for (const FMailNotKept& One : *this)
		{
			if (One.Get("subject").AsStr() == "Keep me not")
			{
				throw FError("such a subject is not kept");
			}
			if (One.Get("subject").AsStr() == "Not on the order" && One.Get("state").AsStr() == "placed")
			{ // in the words of a record that has something against it
				throw FError("O-own takes no such letter");
			}
			static bool bRefused = false;
			if (One.Get("subject").AsStr() == "Keep me at the second try" && !std::exchange(bRefused, true))
			{
				throw FError("not now");
			}
		}
	}
};

STRATA_STATIC_APP(AppTmail, "tmail", "1.0", "sale")
{
	App.Register<FMailSecret>();
	App.Register<FMailNotKept>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\nsecret_manager,Secrets,model_tmail_secret,sale.group_sale_manager,1,1,1,1\nsport,Sports,model_tmail_sport,base.group_user,1,1,1,1\nticket,Tickets,model_tmail_ticket,base.group_user,1,1,1,1\nsport_activity,Sport activities,model_tmail_sport_activity,base.group_user,1,1,1,1\nduo,Duos,model_tmail_duo,base.group_user,1,1,1,1\n");
	App.Register<FMailOrder>();
	App.Register<FMailTicket>();
	App.Model("tmail.sport").Field("name", Char());
	App.Model("tmail.sport.activity").Field("name", Char()); // called so, and no planned work
	App.Model("tmail.duo").Inherit("mail.thread").Inherit("mail.alias.mixin").Field("name", Char()).Field("first_ids", Many2many("res.users").Relation("tmail_duo_first").Assigns().Tracking()).Field("t_private", Char().Groups("sale.group_sale_manager").Tracking()).Field("second_id", Many2one("res.users").Assigns());
}

static constexpr TMethod<bool()> Subscribe{"message_subscribe"};

namespace
{
	void RefusedTests()
	{
		Run("chatter: of a record somebody may not change nothing is read before they are refused, so that the time it takes tells nothing", []
		{
			const FMailWorld World;
			const auto Renamed = [&](const std::vector<st_id>& Ids)
			{ return On(World.AsSal, "sale.order", "write", {{"ids", Ids}, {"values", {{"t_hint", "x"}}}}); };
			GLooks = 0;
			const FRemote Hidden = Renamed({World.Other});
			const FRemote Missing = Renamed({987654});
			CHECK(Hidden.Status != 200 && Hidden.Status == Missing.Status);
			CHECK(Renamed({World.Own, World.Other}).Status != 200);
			CHECK_EQ(GLooks.load(), 0);
			CHECK_EQ(Renamed({World.Own}).Status, 200);
			CHECK(GLooks.load() > 0); // what is written by one who may is looked at, for the record's history
		});

		Run("chatter: a change that waits and clashes with somebody else's is not lost when a record with a history is written after it", []
		{
			const FMailWorld World;
			st_id Sport = 0;
			AsSystem([&](FEnv& Env)
			{
				Sport = Base::Create(Env["tmail.sport"], Env.Vals({{"name", "chess"}})).Id();
				Env.Commit();
			});
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			const FEnv Mine(Handle.get());
			CHECK_EQ(std::string(Mine["tmail.sport"].Browse({Sport}).Get("name").AsStr()), "chess");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["tmail.sport"].Browse({Sport}), Env.Vals({{"name", "go"}}));
				Env.Commit();
			});
			Base::Write(Mine["tmail.sport"].Browse({Sport}), Mine.Vals({{"name", "mine"}})); // it waits to be stored
			// Whether sal may write the order is asked of storage, for which what waits is stored first: that it clashed is no
			// "no", and whoever asked is told, so that all of it is done again.
			CHECK_ERROR("Somebody else changed the same records at the same time", Base::Write(Mine["sale.order"].Browse({World.Own}), Mine.Vals({{"t_hint", "x"}})));
		});
	}

	void MessageTests()
	{
		Run("chatter: who follows a new record is who made it and who it is given to, and the system is nobody", [&]
		{
			const FMailWorld World;
			const auto Followers = [](const FRecordset& Record)
			{
				const FRecordset All = Record.Sudo();
				const auto Archived = All.Env().WithContext({{"active_test", false}}); // the system user is archived
				return Sorted(All.Related("message_follower_ids").Ids());
			};
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Followers(Base::Create(Env["tmail.duo"], Env.Vals({{"name", "nobody's"}}))), std::vector<st_id>{});
				CHECK_EQ(Followers(Base::Create(Env["tmail.duo"], Env.Vals({{"name", "sal's"}, {"second_id", FValue::Ref(World.Sal)}}))), std::vector<st_id>{World.Sal});
				CHECK_EQ(Followers(Base::Create(Env["tmail.duo"], Env.Vals({{"name", "nia's"}, {"second_id", FValue::Ref(World.Nia)}}))), std::vector<st_id>{}); // who cannot open it follows nothing
				// The first is said as a command, which only the record itself can tell; the second plainly.
				CHECK_EQ(Followers(Base::Create(Env["tmail.duo"], Env.Vals({{"first_ids", FCommand::List({FCommand::Link(World.Sam)})}, {"second_id", FValue::Ref(World.Sal)}}))), Sorted({World.Sal, World.Sam}));
				const FRecordset Later = Base::Create(Env["tmail.duo"], Env.Vals({{"name", "given later"}}));
				Base::Write(Later, Env.Vals({{"second_id", FValue::Ref(1)}})); // given to the system: it follows nothing
				CHECK_EQ(Followers(Later), std::vector<st_id>{});
				Base::Write(Later, Env.Vals({{"second_id", FValue::Ref(World.Eva)}}));
				CHECK_EQ(Followers(Later), std::vector<st_id>{World.Eva});
			});
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			const FEnv Env = FEnv(Handle.get()).Sudo();
			CHECK_EQ(Followers(Base::Create(Env["tmail.duo"], Env.Vals({{"name", "mine"}}))), std::vector<st_id>{World.Sal});
			CHECK_EQ(Followers(Base::Create(Env["tmail.duo"], Env.Vals({{"name", "as said"}, {"message_follower_ids", FValue::Ids({World.Eva})}}))), std::vector<st_id>{World.Eva});
		});

		Run("chatter: at most a hundred unread are counted, those out of reach left out, and a name that is gone tells nobody", [&]
		{
			const FMailWorld World;
			const FRemote Odd = FMailWorld::Say(World.AsAdmin, World.Own, "@ nobody", {987654});
			CHECK_EQ(Odd.Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Second = Base::Create(Env["sale.order"], Env.Vals({{"name", "O-second"}, {"partner_id", FValue::Ref(World.Partner)}, {"user_id", FValue::Ref(World.Sal)}}));
				const auto Post = [](const FRecordset& Order, int Times)
				{
					for (int At = 0; At < Times; ++At)
					{
						Order.CallDynamic("message_post", {FValue("word"), FValue("comment"), FValue::Ids(std::vector<st_id>{})});
					}
				};
				Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"message_follower_ids", FValue::Ids({World.Sal})}}));
				Post(Env["sale.order"].Browse({World.Own}), 103);
				Post(Second, 2);
				Base::Write(Second, Env.Vals({{"user_id", FValue::Ref(World.Sam)}}));
				Env.Commit();
			});
			CHECK_EQ(World.Tray(World.AsSal, "2026-12-12")["unread"], 100);
			CHECK_EQ(World.Inbox(World.AsSal).size(), 50U);
		});

		Run("chatter: somebody without a name is not named by a bare @", [&]
		{
			const FMailWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sal}).Related("partner_id"), Env.Vals({{"type", "other"}, {"name", FValue()}}));
				Env.Commit();
			});
			CHECK_EQ(World.Say(World.AsAdmin, World.Own, "meet me @ home", {World.Sal}, "note").Status, 200);
			const FJsonDoc Said = FMailWorld::Messages(World.AsAdmin, World.Own);
			CHECK(Said.size() == 1 && Said[0]["body"] == "meet me @ home" && Said[0]["mentions"].empty());
		});

		Run("chatter: a message is read and written by whoever may open its record, and nobody else", [&]
		{
			const FMailWorld World;
			const FRemote Said = FMailWorld::Say(World.AsSal, World.Own, "  Ready to go  \n");
			CHECK(Said.Status == 200 && Said.Body["result"].is_number_integer());
			const FJsonDoc Mine = FMailWorld::Messages(World.AsSal, World.Own);
			CHECK_EQ(Mine.size(), 1U);
			CHECK(Mine[0]["body"] == "Ready to go" && Mine[0]["kind"] == "comment" && Mine[0]["author_id"]["name"] == "sal" && Mine[0]["edited_on"].is_null());
			CHECK_EQ(World.Messages(World.AsAdmin, World.Own).size(), 1U); // the manager sees every order
			CHECK_EQ(World.Messages(World.AsSam, World.Own).size(), 0U);   // not sam's order: nothing is there
			CHECK_EQ(World.Say(World.AsSam, World.Own, "hello").Status, 403);
			CHECK_EQ(On(World.AsNia, "sale.order.message", "search", {{"domain", FJsonDoc::array()}}).Status, 404); // may read no order: there is no such model
			CHECK_EQ(World.Say(World.AsNia, World.Own, "hello").Status, 404);
			CHECK_EQ(World.Say(World.AsSal, World.Own, " \n ").Status, 422);
			CHECK_EQ(World.Say(World.AsSal, World.Own, "x", {}, "change").Status, 422);
			// Not by the ordinary way, the administrator included: nobody writes in another's name.
			for (const Server::FHeaders& Who : {World.AsSal, World.AsAdmin})
			{
				CHECK_EQ(On(Who, "sale.order.message", "create", {{"values", {{"res_id", World.Own}, {"body", "forged"}, {"author_id", World.Sam}}}}).Status, 403);
				CHECK_EQ(On(Who, "sale.order.message", "write", {{"ids", {Mine[0]["id"]}}, {"values", {{"body", "forged"}}}}).Status, 403);
				CHECK_EQ(On(Who, "sale.order.message", "unlink", {{"ids", {Mine[0]["id"]}}}).Status, 403);
			}
			CHECK_EQ(World.Messages(World.AsSal, World.Own)[0]["body"], "Ready to go");
		});

		Run("chatter: one changes and takes back one's own words only", [&]
		{
			const FMailWorld World;
			const int64_t Mine = FMailWorld::Say(World.AsSal, World.Own, "Frist").Body.at("result");
			const int64_t Theirs = FMailWorld::Say(World.AsAdmin, World.Own, "@sal A word", {World.Sal}, "note").Body.at("result");
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_update", {Mine, "First", FJsonDoc::array()}).Status, 200);
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_update", {Theirs, "Mine now", FJsonDoc::array()}).Status, 403);
			// A megabyte is the most a message may say, whichever way it is written.
			const std::string Most(size_t{1} << 20U, 'x');
			const std::string Over = Most + "x";
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_update", {Mine, " " + Most + " ", FJsonDoc::array()}).Status, 200);
			for (const FRemote& Refused : {FMailWorld::Call(World.AsSal, "sale.order", {World.Own}, "message_update", {Mine, Over, FJsonDoc::array()}), FMailWorld::Call(World.AsSal, "sale.order", {World.Own}, "message_post", {Over, "note", FJsonDoc::array()}), FMailWorld::Call(World.AsSal, "sale.order", {World.Own}, "message_send", {FJsonDoc{{"body", Over}}.dump()})})
			{
				CHECK(Refused.Status != 200 && Has(Refused.Error(), "This message is too long"));
			}
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_update", {Mine, "First", FJsonDoc::array()}).Status, 200);
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_delete", {Theirs}).Status, 403);
			CHECK_EQ(World.Call(World.AsAdmin, "sale.order", {World.Other}, "message_delete", {Theirs}).Status, 403); // it is not on that order
			FJsonDoc Now = FMailWorld::Messages(World.AsSal, World.Own);
			CHECK(Now[1]["body"] == "First" && !Now[1]["edited_on"].is_null() && Now[0]["body"] == "@sal A word");
			CHECK_EQ(World.Inbox(World.AsSal).size(), 2U);
			CHECK_EQ(World.Call(World.AsAdmin, "sale.order", {World.Own}, "message_delete", {Theirs}).Status, 200);
			CHECK_EQ(World.Messages(World.AsSal, World.Own).size(), 1U);
			CHECK_EQ(World.Inbox(World.AsSal, false).size(), 1U); // nothing points at what is gone: only the order given to them is left
		});

		Run("chatter: a write tells each tracked field's old and new value, once, in a message of its own", [&]
		{
			const FMailWorld World;
			CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"state", "sale"}, {"user_id", World.Sam}, {"amount", 5.0}}}}).Status, 200);
			const FJsonDoc Told = FMailWorld::Messages(World.AsAdmin, World.Own);
			CHECK_EQ(Told.size(), 2U); // the amount is not tracked
			std::map<std::string, FJsonDoc> Changes;
			for (const FJsonDoc& Message : Told)
			{
				CHECK(Message["kind"] == "change" && Message["author_id"]["id"] != World.Sal && Message["tracking"].size() == 1);
				Changes[Message["tracking"][0]["field"]] = Message["tracking"][0];
			}
			CHECK_EQ(Changes.size(), 2U);
			CHECK(Changes["state"]["old"] == "draft" && Changes["state"]["new"] == "sale");
			CHECK(Changes["user_id"]["old"] == FJsonDoc({{"id", World.Sal}, {"name", "sal"}}) && Changes["user_id"]["new"]["name"] == "sam");
			CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"state", "sale"}}}}).Status, 200);
			CHECK_EQ(World.Messages(World.AsAdmin, World.Own).size(), 2U); // nothing is different: nothing is said
			// A link emptied, and given again: either side of a change may be nothing.
			CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"user_id", nullptr}}}}).Status, 200);
			CHECK_EQ(World.Messages(World.AsAdmin, World.Own)[0]["tracking"], FJsonDoc::array({{{"field", "user_id"}, {"old", {{"id", World.Sam}, {"name", "sam"}}}, {"new", nullptr}}}));
			CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"user_id", World.Sal}}}}).Status, 200);
			CHECK_EQ(World.Messages(World.AsAdmin, World.Own)[0]["tracking"], FJsonDoc::array({{{"field", "user_id"}, {"old", nullptr}, {"new", {{"id", World.Sal}, {"name", "sal"}}}}}));
			AsSystem([&](FEnv& Env)
			{
				const auto Quiet = Env.WithContext({{"tracking_disable", true}});
				for (const char* State : {"cancel", "draft"})
				{
					Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"state", State}}));
				}
				CHECK_EQ(Env["sale.order"].Browse({World.Own}).Related("message_ids").Num(), 4U);
			});
		});

		Run("chatter: a worked-out total is told of when a line changes it, whoever does, and not while the order is being made", [&]
		{
			const FMailWorld World;
			const FRemote Made = On(World.AsSal, "sale.order", "create", {{"values", {{"name", "O-lines"}, {"partner_id", World.Partner}, {"line_ids", {{0, 0, {{"name", "pen"}, {"price", 5.0}}}}}}}});
			const st_id Order = Made.Body["id"].get<int64_t>();
			const st_id Line = On(World.AsSal, "sale.order.line", "search", {{"domain", {{"order_id", "=", Order}}}}).Body.at("ids").at(0).get<int64_t>();
			const auto Told = [&]
			{ return FMailWorld::Messages(World.AsSal, Order); };
			const auto Total = [](const FJsonDoc& Old, const FJsonDoc& New)
			{ return FJsonDoc::array({{{"field", "total_amount"}, {"old", Old}, {"new", New}}}); };
			CHECK(Told().empty());
			CHECK_EQ(On(World.AsSal, "sale.order.line", "write", {{"ids", {Line}}, {"values", {{"price", 50.0}}}}).Status, 200);
			CHECK(Told().size() == 1 && Told()[0]["kind"] == "change" && Told()[0]["author_id"]["id"] == World.Sal && Told()[0]["tracking"] == Total(5.0, 50.0));
			CHECK_EQ(On(World.AsSal, "sale.order.line", "write", {{"ids", {Line}}, {"values", {{"price", 50.0}}}}).Status, 200);
			CHECK_EQ(Told().size(), 1U); // the total is what it was
			// Changed through the order itself, beside another field: one message each, not two about the total.
			CHECK_EQ(On(World.AsSal, "sale.order", "write", {{"ids", {Order}}, {"values", {{"state", "sale"}, {"line_ids", {{1, Line, {{"price", 60.0}}}}}}}}).Status, 200);
			const FJsonDoc Three = Told();
			CHECK_EQ(Three.size(), 3U);
			CHECK_EQ(int(Three[0]["tracking"] == Total(50.0, 60.0)) + int(Three[1]["tracking"] == Total(50.0, 60.0)), 1);
			AsSystem([&](FEnv& Env)
			{
				const auto Messages = [&](st_id Of)
				{ return Base::SearchCount(Env["sale.order.message"], FDomain{{.Field = "res_id", .OperatorCode = ST_EQ, .Value = Of}}); };
				{
					const auto Quiet = Env.WithContext({{"tracking_disable", true}});
					Base::Write(Env["sale.order.line"].Browse({Line}), Env.Vals({{"price", 70.0}}));
					CHECK_EQ(Messages(Order), 3);
				}
				// Made, and given its line afterwards, in one go: it only now comes to its first total. Then in another.
				const st_id New = Base::Create(Env["sale.order"], Env.Vals({{"name", "O-two"}, {"partner_id", FValue::Ref(World.Partner)}})).Id();
				CHECK_EQ(Messages(New), 0); // and all that waited is worked out
				const FRecordset Pen = Base::Create(Env["sale.order.line"], Env.Vals({{"name", "pen"}, {"price", 1.0}, {"order_id", FValue::Ref(New)}}));
				CHECK_EQ(Messages(New), 0);
				Env.Commit();
				Base::Unlink(Pen);
				CHECK_EQ(Messages(New), 1);
			});
			for (const char* Name : {"my pen", "no pen"})
			{
				CHECK_EQ(On(World.AsSal, "sale.order.line", "write", {{"ids", {Line}}, {"values", {{"name", Name}}}}).Status, 200);
			}
			CHECK_EQ(Told()[0]["tracking"], FJsonDoc::array({{{"field", "t_first"}, {"old", "my pen"}, {"new", nullptr}}})); // a text that came out empty is none
		});

		Run("chatter: many records changed at once each have their own message", [&]
		{
			const FMailWorld World;
			CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {World.Own, World.Other}}, {"values", {{"state", "sale"}}}}).Status, 200);
			CHECK(World.Messages(World.AsAdmin, World.Own).size() == 1 && World.Messages(World.AsAdmin, World.Other).size() == 1);
		});

		Run("chatter: a change of a field kept for some roles is told to those roles only", [&]
		{
			const FMailWorld World;
			CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"state", "sale"}, {"t_margin", 12.5}}}}).Status, 200);
			// One message for each field: the one about the margin is in no answer to who may not see the margin.
			const FJsonDoc Alls = FMailWorld::Messages(World.AsAdmin, World.Own);
			const FJsonDoc Sals = FMailWorld::Messages(World.AsSal, World.Own);
			CHECK(Alls.size() == 2 && Sals.size() == 1 && Sals[0]["tracking"][0]["field"] == "state");
			const FJsonDoc& Kept = Alls[Alls[0]["tracking"][0]["field"] == "t_margin" ? 0 : 1];
			CHECK_EQ(Kept["tracking"][0]["new"], 12.5);
			const auto Counted = [&](const Server::FHeaders& Who)
			{ return On(Who, "sale.order.message", "count", {{"domain", FJsonDoc::array({FJsonDoc::array({"res_id", "=", World.Own})})}}).Body.at("count"); };
			const auto ById = [&](const Server::FHeaders& Who, st_id Id)
			{ return On(Who, "sale.order.message", "read", {{"ids", {Id}}, {"fields", {"kind"}}}); };
			// The margin by its name, by what it was called before, by a name that a field for all had too, and as a build that
			// nothing here knows calls it: no hint of it to who may not see it.
			for (const char* Name : {"t_margin", "t_profit", "t_result", "t_unheard"})
			{
				PutRaw("sale_order_message", Kept["id"], "changed_field", Name);
				CHECK(Counted(World.AsAdmin) == 2 && Counted(World.AsSal) == 1);
				const FRemote Hidden = ById(World.AsSal, Kept["id"].get<st_id>());
				const FRemote Missing = ById(World.AsSal, 999999);
				CHECK(ById(World.AsAdmin, Kept["id"].get<st_id>()).Status == 200 && Hidden.Status != 200 && Hidden.Status == Missing.Status);
				const FRemote Read = On(World.AsSal, "sale.order.message", "search_read", {{"domain", FJsonDoc::array()}}); // every field
				CHECK(!Has(Read.Body.dump(), Name) && !Has(Read.Body.dump(), "12.5") && Has(Read.Body.dump(), "draft"));
			}
			// What a field for all was called before is told to all, and by the name it has now once an upgrade has gone through.
			PutRaw("sale_order_message", Kept["id"], "changed_field", "t_told");
			CHECK(Counted(World.AsAdmin) == 2 && Counted(World.AsSal) == 2);
			PutRaw("sale_order_message", Kept["id"], "changed_field", "state");
			const FJsonDoc Now = FMailWorld::Messages(World.AsAdmin, World.Own);
			CHECK(Now[0]["tracking"][0]["field"] == "state" && Now[1]["tracking"][0]["field"] == "state");
			CHECK_EQ(On(World.AsSal, "sale.order.message", "search", {{"domain", FJsonDoc::array()}, {"fields", {"changes"}}}).Status, 400);
		});

		Run("chatter: on a model with no rules of its own, too, a change of a field kept for some roles is in no answer to the others", [&]
		{
			const FMailWorld World;
			const FRemote Made = On(World.AsAdmin, "tmail.duo", "create", {{"values", {{"name", "plain"}}}});
			const st_id Duo = Made.Body["id"].get<st_id>();
			CHECK_EQ(On(World.AsAdmin, "tmail.duo", "write", {{"ids", {Duo}}, {"values", {{"t_private", "for managers"}}}}).Status, 200);
			const auto Told = [&](const Server::FHeaders& Who)
			{ return On(Who, "tmail.duo.message", "search", {{"domain", FJsonDoc::array({FJsonDoc::array({"res_id", "=", Duo})})}, {"fields", {"tracking"}}}).Body.at("records"); };
			CHECK(Told(World.AsAdmin).size() == 1 && Told(World.AsAdmin)[0]["tracking"][0]["new"] == "for managers");
			CHECK_EQ(On(World.AsSal, "tmail.duo", "read", {{"ids", {Duo}}, {"fields", {"name"}}}).Status, 200);
			CHECK(Told(World.AsSal).empty());
		});

		Run("chatter: the messages go with the record, and its inbox entries with it", [&]
		{
			const FMailWorld World;
			CHECK_EQ(World.Say(World.AsAdmin, World.Own, "@sal look", {World.Sal}).Status, 200);
			CHECK_EQ(World.Inbox(World.AsSal).size(), 2U); // given to them when it was made, and named in it
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["sale.order"].Browse({World.Own}));
				Env.Commit();
				CHECK_EQ(Base::SearchCount(Env["sale.order.message"], FDomain()), 0);
				CHECK_EQ(Base::SearchCount(Env["mail.notification"], FDomain()), 1); // sam's own order's
			});
		});

		Run("chatter: whoever may delete a record takes its messages along, though nobody may delete a message", [&]
		{
			const FMailWorld World;
			CHECK_EQ(World.Say(World.AsAdmin, World.Own, "a word").Status, 200);
			CHECK_EQ(On(World.AsAdmin, "sale.order", "unlink", {{"ids", {World.Own}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["sale.order.message"], FDomain()), 0); });
		});
	}

	void TellingTests()
	{
		Run("chatter: the people named and the followers are told, each once, if they may open the record", [&]
		{
			const FMailWorld World;
			CHECK(World.Follows(World.Own, World.Sal)); // it was given to sal when it was made
			CHECK_EQ(World.Inbox(World.AsSal).size(), 1U);
			CHECK_EQ(World.Inbox(World.AsSal)[0]["reason"], "assigned");
			CHECK_EQ(World.Call(World.AsSal, "mail.notification", {}, "mark_all_read").Status, 200);
			CHECK(World.Inbox(World.AsSal).empty() && World.Inbox(World.AsSal, false).size() == 1);

			CHECK_EQ(World.Say(World.AsAdmin, World.Own, "@sal and @sam, see here", {World.Sal, World.Sam}).Status, 200);
			const FJsonDoc Sals = FMailWorld::Inbox(World.AsSal);
			CHECK_EQ(Sals.size(), 1U); // named and a follower: told once, as named
			CHECK(Sals[0]["reason"] == "mention" && Sals[0]["body"] == "@sal and @sam, see here" && Sals[0]["record"] == "O-own" && Sals[0]["model"] == "sale.order" && Sals[0]["res_id"] == World.Own);
			CHECK(Sals[0]["mentions"] == FJsonDoc::array({{{"id", World.Sal}, {"name", "sal"}}})); // sam may not open it, so was not named at all
			CHECK_EQ(World.Inbox(World.AsSam, false).size(), 1U);                                  // only their own order

			CHECK_EQ(World.Say(World.AsSal, World.Own, "done").Status, 200);
			CHECK_EQ(World.Inbox(World.AsSal).size(), 1U);                // not told of what one wrote oneself
			CHECK_EQ(World.Inbox(World.AsAdmin)[0]["reason"], "comment"); // who comments follows from then on
			CHECK_EQ(World.Say(World.AsSal, World.Own, "for us", {}, "note").Status, 200);
			CHECK_EQ(World.Inbox(World.AsAdmin).size(), 1U); // a note tells only who is named in it

			CHECK_EQ(World.Say(World.AsSal, World.Own, "nobody is named", {World.Sal, 2}, "note").Status, 200);
			CHECK(World.Messages(World.AsSal, World.Own)[0]["mentions"].empty()); // a person the text does not name
			CHECK_EQ(World.Inbox(World.AsAdmin).size(), 1U);
		});

		Run("chatter: following is one's own choice, and a record given to somebody is followed by them", [&]
		{
			const FMailWorld World;
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_unsubscribe").Status, 200);
			CHECK(!World.Follows(World.Own, World.Sal));
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_subscribe").Status, 200);
			CHECK(World.Follows(World.Own, World.Sal));
			CHECK_EQ(World.Call(World.AsSam, "sale.order", {World.Own}, "message_subscribe").Status, 403);
			CHECK_EQ(World.Call(World.AsSam, "sale.order", {World.Own}, "message_unsubscribe").Status, 403);
			CHECK(!World.Follows(World.Own, World.Sam));
			CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"user_id", World.Sam}}}}).Status, 200);
			CHECK(World.Follows(World.Own, World.Sam) && World.Follows(World.Own, World.Sal));
			const FJsonDoc Sams = FMailWorld::Inbox(World.AsSam);
			CHECK(Sams.size() == 2 && Sams[0]["reason"] == "assigned" && Sams[0]["res_id"] == World.Own && Sams[0]["body"] == FJsonDoc(""));
			// The order left sal's sight: what their inbox held of it is not there any more, nor counted.
			CHECK(World.Inbox(World.AsSal).empty() && World.Tray(World.AsSal, "2026-12-12")["unread"] == 0);
		});

		Run("chatter: only people who may open the record are offered to be named", [&]
		{
			const FMailWorld World;
			const auto Offered = [&](const Server::FHeaders& Who, const char* Text)
			{ return FMailWorld::Call(Who, "sale.order", {World.Own}, "mention_suggestions", {Text}); };
			CHECK_EQ(Offered(World.AsSal, "sa").Body.dump(), FJsonDoc({{"result", FJsonDoc::array({{{"id", World.Sal}, {"name", "sal"}}}).dump()}}).dump());
			CHECK_EQ(FJsonDoc::parse(Offered(World.AsSal, "").Body.at("result").get<std::string>()).size(), 2U); // sal and the administrator, not the system
			CHECK_EQ(Offered(World.AsSam, "").Status, 403);
			// Whoever may read orders through a role built on the salesperson's counts too; and when everybody may, everybody does.
			AsSystem([&](FEnv& Env)
			{
				const st_id Manager = Env.Ref("sale.group_sale_manager").Id();
				const st_id Chief = Base::Create(Env["res.groups"], Env.Vals({{"name", "Chief"}, {"implied_ids", FValue::Ids({Manager})}})).Id();
				const st_id Head = Base::Create(Env["res.groups"], Env.Vals({{"name", "Head"}, {"implied_ids", FValue::Ids({Chief})}})).Id();
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids(&Head, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			const auto Names = [&](const char* Text)
			{ return Offered(World.AsSal, Text).Body.at("result").get<std::string>(); };
			CHECK(Has(Names("nia"), "nia") && !Has(Names("eva"), "eva"));
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "orders, for all"}, {"model_id", FValue::Ref(Env.Ref("sale.model_sale_order").Id())}, {"perm_read", true}}));
				Env.Commit();
			});
			CHECK(Has(Names("eva"), "eva"));
		});

		Run("chatter: what a person may not see is not told by asking in another way", [&]
		{
			const FMailWorld World;
			// A record that is not there and one out of reach are refused in the same words.
			constexpr st_id Nowhere = 999999;
			const auto Same = [&](const FRemote& Hidden, const FRemote& Absent) { // but for the number, which the asker gave
				std::string Said = Absent.Body.dump();
				if (const size_t At = Said.find(std::to_string(Nowhere)); At != std::string::npos)
				{
					Said.replace(At, 6, std::to_string(World.Own));
				}
				return Hidden.Status == 403 && Absent.Status == 403 && Hidden.Body.dump() == Said;
			};
			CHECK(Same(On(World.AsSam, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"state", "sale"}}}}), On(World.AsSam, "sale.order", "write", {{"ids", {Nowhere}}, {"values", {{"state", "sale"}}}})));
			const FJsonDoc Planned = On(World.AsSal, "sale.order.activity", "create", {{"values", {{"res_id", World.Own}, {"summary", "Call"}}}}).Body;
			CHECK(Same(World.Call(World.AsSam, "sale.order.activity", {Planned["id"]}, "action_feedback", {""}), World.Call(World.AsSam, "sale.order.activity", {Nowhere}, "action_feedback", {""})));
			for (const auto& [Method, Args] : std::vector<std::pair<const char*, FJsonDoc>>{{"message_subscribe", FJsonDoc(FJsonDoc::value_t::array)}, {"message_unsubscribe", FJsonDoc(FJsonDoc::value_t::array)}, {"mention_suggestions", {""}}, {"message_post", {"hello", "comment", FJsonDoc(FJsonDoc::value_t::array)}}, {"message_recipients", FJsonDoc(FJsonDoc::value_t::array)}, {"message_text", {1, FJsonDoc(FJsonDoc::value_t::array)}}})
			{
				CHECK(Same(World.Call(World.AsSam, "sale.order", {World.Own}, Method, Args), World.Call(World.AsSam, "sale.order", {Nowhere}, Method, Args)));
			}
			CHECK(!World.Follows(World.Own, World.Sam));
			AsSystem([&](FEnv& Env) { // nor does code that runs as the system find a record that is not there
				CHECK_ACCESS("does not exist", Env["sale.order"].Browse({Nowhere}).CallDynamic("message_post", {FValue("word"), FValue("comment"), FValue::Ids(std::vector<st_id>{})}));
				CHECK_EQ(Base::SearchCount(Env["sale.order.message"], FDomain{{"res_id", ST_EQ, Nowhere}}), 0);
			});
			// An activity is not moved to a record one may read but not change, as it is not made there.
			st_id Sealed = 0;
			AsSystem([&](FEnv& Env)
			{
				Sealed = Base::Copy(Env["sale.order"].Browse({World.Own}), Env.Vals({{"user_id", FValue::Ref(World.Sal)}, {"t_sealed", true}})).Id();
				Env.Commit();
			});
			CHECK_EQ(On(World.AsSal, "sale.order.activity", "create", {{"values", {{"res_id", Sealed}, {"summary", "Call"}}}}).Status, 403);
			CHECK_EQ(On(World.AsSal, "sale.order.activity", "write", {{"ids", {Planned["id"]}}, {"values", {{"res_id", Sealed}}}}).Status, 403);
			CHECK_EQ(On(World.AsSal, "sale.order.activity", "write", {{"ids", {Planned["id"]}}, {"values", {{"res_id", World.Own}, {"summary", "Write"}}}}).Status, 200);
			CHECK_EQ(On(World.AsSal, "sale.order.activity", "write", {{"ids", {Planned["id"]}}, {"values", {{"user_id", World.Sal}}}}).Status, 200); // another link's number is no order
			// Nobody signs another up, or off, by writing the list of followers.
			for (const char* How : {R"([[4, #]])", R"([[6, 0, [#]]])", R"([#])"})
			{
				CHECK_EQ(On(World.AsSal, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"message_follower_ids", ParseJsonWithIds(How, {World.Sam})}}}}).Status, 422);
			}
			CHECK(!World.Follows(World.Own, World.Sam));
			{ // nor does code that runs as a person, where the server's own refusal of read-only fields is not asked
				const auto Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				CHECK_ACCESS("Followers are not written", Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"message_follower_ids", FValue::Ids(&World.Sam, 1, ST_IDS_ADD)}})));
				CHECK_ACCESS("Followers are not written", Base::Create(Env["sale.order"], Env.Vals({{"name", "O-for"}, {"partner_id", FValue::Ref(World.Partner)}, {"message_follower_ids", FValue::Ids({World.Sam})}})));
			}
		});

		Run("chatter: following leaves the record as it was", [&]
		{
			const FMailWorld World;
			const auto Last = [&]
			{
				std::pair<int64_t, int64_t> Out;
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Order = Env["sale.order"].Browse({World.Own});
					Out = {Order.Get("write_uid").AsInt(), Order.Get("write_date").AsDatetime().Micros};
				});
				return Out;
			};
			const auto Before = Last();
			CHECK_EQ(World.Call(World.AsAdmin, "sale.order", {World.Own}, "message_subscribe").Status, 200);
			CHECK(World.Follows(World.Own, 2));
			CHECK(Last() == Before);
		});

		Run("chatter: a change of a link is told in full to whoever may see the field, though they may not open what it names", [&]
		{
			const FMailWorld World;
			st_id Hidden = 0;
			st_id Plain = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Other = Base::Create(Env["res.company"], Env.Vals({{"name", "Elsewhere"}, {"currency_id", Env.Ref("base.main_company").Get("currency_id")}})).Id();
				Hidden = Base::Create(Env["res.partner"], Env.Vals({{"name", "Secret customer"}})).Id();
				Plain = Base::Create(Env["res.partner"], Env.Vals({{"name", "Plain customer"}})).Id();
				const FRecordset Order = Env["sale.order"].Browse({World.Own});
				Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(Hidden)}}));
				Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(Plain)}}));
				Base::Write(Env["res.partner"].Browse({Hidden}), Env.Vals({{"company_ids", FValue::Ids({Other})}}));
				Env.Commit();
			});
			const auto Told = [&](const Server::FHeaders& Who)
			{ return FMailWorld::Messages(Who, World.Own)[0]["tracking"]; };
			const FJsonDoc Sals = Told(World.AsSal);
			CHECK_EQ(On(World.AsSal, "res.partner", "read", {{"ids", {Hidden}}, {"fields", {"name"}}}).Status, 403);
			CHECK(Sals.size() == 1 && Sals[0]["old"]["name"] == "Secret customer" && Sals[0]["new"]["name"] == "Plain customer");
		});

		Run("chatter: a change is told the same to every reader of its field, a list as well as a single link", [&]
		{
			const FMailWorld World;
			st_id Hidden = 0;
			st_id Plain = 0;
			st_id Open = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Other = Base::Create(Env["res.company"], Env.Vals({{"name", "Elsewhere"}, {"currency_id", Env.Ref("base.main_company").Get("currency_id")}})).Id();
				Hidden = Base::Create(Env["res.partner"], Env.Vals({{"name", "Secret customer"}})).Id();
				Plain = Base::Create(Env["res.partner"], Env.Vals({{"name", "Plain customer"}})).Id();
				Open = Base::Create(Env["res.partner"], Env.Vals({{"name", "Open customer"}})).Id();
				const FRecordset Order = Env["sale.order"].Browse({World.Own});
				const st_id Secret = Base::Create(Env["tmail.secret"], Env.Vals({{"name", "The plan"}})).Id();
				for (const FValue& Customer : {FValue::Ref(Hidden), FValue::Ref(0), FValue::Ref(Plain)})
				{
					Base::Write(Order, Env.Vals({{"t_helper_id", Customer}}));
				}
				// Given out of order: a list is compared and shown in one order.
				Base::Write(Order, Env.Vals({{"t_helper_ids", FValue::Ids({Open, Hidden, Plain})}}));
				Base::Write(Order, Env.Vals({{"t_helper_ids", FValue::Ids({Plain, Open, Hidden})}}));
				Base::Write(Order, Env.Vals({{"t_helper_ids", FValue::Ids({Open})}}));
				Base::Write(Order, Env.Vals({{"t_secret_id", FValue::Ref(Secret)}}));
				Base::Write(Order, Env.Vals({{"t_secret_id", FValue::Ref(0)}}));
				Base::Write(Order, Env.Vals({{"t_hint", ""}})); // nothing, said in another way
				Base::Write(Env["res.partner"].Browse({Hidden}), Env.Vals({{"company_ids", FValue::Ids({Other})}}));
				Env.Commit();
			});
			const auto Link = [](st_id Id, const char* Name)
			{ return FJsonDoc{{"id", Id}, {"name", Name}}; };
			const auto One = [](const char* Field, const FJsonDoc& Old, const FJsonDoc& New)
			{ return FJsonDoc::array({{{"field", Field}, {"old", Old}, {"new", New}}}); };
			const FJsonDoc None = FJsonDoc::array();
			const FJsonDoc Null = nullptr;
			const FJsonDoc HiddenOne = Link(Hidden, "Secret customer");
			const FJsonDoc PlainOne = Link(Plain, "Plain customer");
			const FJsonDoc OpenOne = Link(Open, "Open customer");
			const auto Told = [&](const Server::FHeaders& Who)
			{
				FJsonDoc Out = FJsonDoc::array();
				for (const FJsonDoc& Message : FMailWorld::Messages(Who, World.Own))
				{
					Out.push_back(Message["tracking"]);
				}
				return Out;
			};
			// The newest first. Sal may open neither the secret customer nor any plan, and reads what the administrator reads.
			const FJsonDoc Sals = Told(World.AsSal);
			const FJsonDoc Alls = Told(World.AsAdmin);
			CHECK_EQ(Sals.size(), 7U);
			CHECK_EQ(Sals, Alls);
			CHECK_EQ(Sals[0][0]["old"]["name"], "The plan");
			CHECK_EQ(Sals[2], One("t_helper_ids", {HiddenOne, PlainOne, OpenOne}, FJsonDoc::array({OpenOne})));
			CHECK_EQ(Sals[3], One("t_helper_ids", None, {HiddenOne, PlainOne, OpenOne}));
			CHECK_EQ(Sals[5], One("t_helper_id", HiddenOne, Null));
			CHECK_EQ(Sals[6], One("t_helper_id", Null, HiddenOne));
		});

		Run("chatter: its methods are for one record, say that they did it, and tell who is named afterwards", [&]
		{
			const FMailWorld World;
			const auto Did = [&](const Server::FHeaders& Who, const char* Method, const FJsonDoc& Args = FJsonDoc::array())
			{ return FMailWorld::Call(Who, "sale.order", {World.Own}, Method, Args).Body.at("result") == true; };
			CHECK_EQ(World.Call(World.AsAdmin, "sale.order", {World.Own, World.Other}, "message_post", {"both", "comment", FJsonDoc::array()}).Status, 422);
			for (const auto& [Method, Args] : std::vector<std::pair<const char*, FJsonDoc>>{{"mention_suggestions", {""}}, {"message_recipients", FJsonDoc(FJsonDoc::value_t::array)}, {"message_text", {0, FJsonDoc(FJsonDoc::value_t::array)}}})
			{
				const FRemote Both = FMailWorld::Call(World.AsAdmin, "sale.order", {World.Own, World.Other}, Method, Args);
				CHECK(Both.Status == 422 && Has(Both.Body.dump(), "expected one record"));
			}
			const int64_t Note = FMailWorld::Say(World.AsAdmin, World.Own, "Look at this", {}, "note").Body.at("result");
			const size_t Before = FMailWorld::Inbox(World.AsSal).size();
			CHECK(Did(World.AsAdmin, "message_update", {Note, "Look at this, @sal", {World.Sal}}));
			CHECK_EQ(World.Inbox(World.AsSal).size(), Before + 1);
			CHECK_EQ(World.Inbox(World.AsSal)[0]["reason"], "mention");
			CHECK(Did(World.AsAdmin, "message_update", {Note, "Look at that, @sal", {World.Sal}}));
			CHECK_EQ(World.Inbox(World.AsSal).size(), Before + 1); // named before: not told again
			CHECK(Did(World.AsAdmin, "message_delete", {Note}));
			CHECK(Did(World.AsSal, "message_subscribe") && Did(World.AsSal, "message_unsubscribe"));
			// Who makes a record follows it, though it is for somebody else.
			const FRemote Made = On(World.AsAdmin, "sale.order", "create", {{"values", {{"name", "O-made"}, {"partner_id", 1}, {"user_id", World.Sal}}}});
			CHECK(World.Follows(Made.Body["id"], 2) && World.Follows(Made.Body["id"], World.Sal));
			// Nobody signs others up while making one; and code that says so in the context makes one that nobody follows.
			CHECK_EQ(On(World.AsAdmin, "sale.order", "create", {{"values", {{"name", "O-for"}, {"partner_id", 1}, {"message_follower_ids", {World.Sam}}}}}).Status, 422);
			AsSystem([&](FEnv& Env)
			{
				const auto Order = [&](const char* Name)
				{ return Base::Create(Env["sale.order"], Env.Vals({{"name", Name}, {"partner_id", FValue::Ref(1)}, {"user_id", FValue::Ref(World.Sal)}})).Related("message_follower_ids").Ids(); };
				CHECK(Order("O-system") == std::vector<st_id>{World.Sal}); // whom it was given to, and not the system
				const auto Quiet = Env.WithContext({{"mail_create_nosubscribe", true}});
				CHECK(Order("O-quiet").empty());
			});
			// Somebody who cannot open the record is not told that it is theirs now: no line is kept for them either.
			CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"user_id", World.Nia}}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["mail.notification"], FDomain{{"user_id", ST_EQ, FValue::Ref(World.Nia)}}), 0); });
			// Who may read no order at all is refused as for an order that is not there.
			const auto Handle = Host::NewEnvAs(World.Nia);
			const FEnv Nias(Handle.get());
			CHECK_ERROR("does not exist, or you may not read it", Nias["sale.order"].Browse({World.Own}).Call(Subscribe));
		});

		Run("chatter: an inbox is read past entries that cannot be shown", [&]
		{
			const FMailWorld World;
			AsSystem([&](FEnv& Env)
			{
				std::vector<FVals> Rows;
				Rows.reserve(230);
				for (int Count = 0; Count < 230; ++Count)
				{
					Rows.push_back(Env.Vals({{"user_id", FValue::Ref(World.Sal)}, {"res_model", (Count % 2) ? "sale.order" : "no.such.model"}, {"res_id", int64_t{999999}}, {"reason", "mention"}}));
				}
				Env["mail.notification"].CreateMany(Rows);
				Env.Commit();
			});
			CHECK_EQ(World.Inbox(World.AsSal).size(), 1U);
			CHECK_EQ(World.Tray(World.AsSal, "2026-12-12")["unread"], 1);
			for (int Count = 0; Count < 60; ++Count)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Create(Env["mail.notification"], Env.Vals({{"user_id", FValue::Ref(World.Sal)}, {"res_model", "sale.order"}, {"res_id", World.Own}, {"reason", "mention"}}));
					Env.Commit();
				});
			}
			const auto Page = [&](const FJsonDoc& Before)
			{ return FJsonDoc::parse(FMailWorld::Call(World.AsSal, "mail.notification", {}, "inbox", {true, Before}).Body.at("result").get<std::string>()); };
			const FJsonDoc First = Page(0);
			CHECK(First["entries"].size() == 50 && First["more"] == true);
			const FJsonDoc Rest = Page(First["entries"][49]["id"]);
			CHECK(Rest["entries"].size() == 11 && Rest["more"] == false);
		});

		Run("chatter: an inbox is its owner's alone, and only looked at", [&]
		{
			const FMailWorld World;
			const st_id Entry = FMailWorld::Inbox(World.AsSal)[0]["id"];
			CHECK_EQ(On(World.AsSam, "mail.notification", "read", {{"ids", {Entry}}}).Status, 403);
			CHECK(On(World.AsSal, "mail.notification", "search", FJsonDoc::object()).Body.at("ids").empty()); // nor one's own: they would tell of records one has lost
			CHECK_EQ(World.Call(World.AsSam, "mail.notification", {}, "mark_read", FJsonDoc::array({Entry})).Status, 403);
			CHECK_EQ(On(World.AsSal, "mail.notification", "write", {{"ids", {Entry}}, {"values", {{"is_read", true}}}}).Status, 403);
			CHECK_EQ(On(World.AsSal, "mail.notification", "create", {{"values", {{"user_id", World.Sam}, {"res_model", "sale.order"}, {"res_id", World.Own}, {"reason", "mention"}}}}).Status, 403);
			CHECK_EQ(World.Call(World.AsSal, "mail.notification", {}, "mark_read", FJsonDoc::array({Entry})).Status, 200);
			CHECK_EQ(World.Tray(World.AsSal, "2026-12-12")["unread"], 0);
			CHECK_EQ(World.Tray(World.AsSam, "2026-12-12")["unread"], 1);
		});
	}

	void QuietTests()
	{
		Run("chatter: one's own words are out of reach with the record they stand on, and are changed one record at a time", [&]
		{
			const FMailWorld World;
			const int64_t Again = FMailWorld::Say(World.AsSal, World.Own, "Before").Body.at("result");
			CHECK_EQ(World.Call(World.AsAdmin, "sale.order", {World.Own, World.Other}, "message_delete", {Again}).Status, 422);
			CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"user_id", World.Sam}}}}).Status, 200);
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_update", {Again, "After", FJsonDoc::array()}).Status, 403);
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_delete", {Again}).Status, 403);
			const FJsonDoc Left = FMailWorld::Messages(World.AsAdmin, World.Own);
			CHECK(Left.size() == 2 && Left[1]["body"] == "Before"); // and the change of hands
		});

		Run("chatter: who follows a new record, and who is told of it, however it is made", [&]
		{
			const FMailWorld World;
			const auto Make = [&](const FJsonDoc& More, const FJsonDoc& Context = FJsonDoc::object())
			{
				FJsonDoc Values{{"partner_id", nullptr}};
				AsSystem([&](FEnv& Env)
				{ Values["partner_id"] = Env["sale.order"].Browse({World.Own}).Get("partner_id").AsInt(); });
				Values.update(More);
				return On(World.AsAdmin, "sale.order", "create", {{"values", Values}, {"context", Context}});
			};
			constexpr st_id Admin = 2;
			CHECK_EQ(Make({{"user_id", World.Sal}, {"message_follower_ids", FJsonDoc::array({World.Sam})}}).Status, 422); // nobody is signed up by another
			const size_t Told = FMailWorld::Inbox(World.AsSal).size();
			const st_id Plain = Make({{"user_id", World.Sal}}).Body.at("id");
			CHECK(World.Follows(Plain, World.Sal) && World.Follows(Plain, Admin) && !World.Follows(Plain, World.Sam) && !World.Follows(Plain, 1));
			CHECK_EQ(World.Inbox(World.AsSal).size(), Told + 1);
			const st_id ByDefault = Make(FJsonDoc::object(), {{"default_user_id", World.Sal}}).Body.at("id"); // said by the context
			CHECK(World.Follows(ByDefault, World.Sal) && World.Follows(ByDefault, Admin));
			CHECK_EQ(World.Inbox(World.AsSal).size(), Told + 2);
			const size_t Own = FMailWorld::Inbox(World.AsAdmin, false).size();
			CHECK(World.Follows(Make({{"user_id", Admin}}).Body.at("id"), Admin));
			CHECK_EQ(World.Inbox(World.AsAdmin, false).size(), Own); // not told of what one gave oneself
			const st_id Silent = Make({{"user_id", World.Sal}}, {{"mail_create_nosubscribe", true}}).Body.at("id");
			CHECK(!World.Follows(Silent, World.Sal) && !World.Follows(Silent, Admin));
			CHECK_EQ(World.Inbox(World.AsSal).size(), Told + 2);
			// Keeping a change out of the history is not a client's to ask for in a context. An import
			// may leave it out, as in Odoo, and notes it when the person asks for that.
			CHECK_EQ(Make({{"user_id", World.Sal}}, {{"tracking_disable", true}}).Status, 403);
			CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {Silent}}, {"values", {{"user_id", World.Sam}}}, {"context", {{"tracking_disable", false}}}}).Status, 403);
			const auto Import = [&](const FJsonDoc& Row, bool bTell)
			{
				return On(World.AsAdmin, "sale.order", "import", {{"fields", {".id", "partner_id/.id", "user_id/.id"}}, {"rows", FJsonDoc::array({Row})}, {"mode", "save"}, {"tracking", bTell}});
			};
			const std::string Partner = std::to_string(On(World.AsAdmin, "sale.order", "read", {{"ids", {Silent}}, {"fields", {"partner_id"}}}).Body.at("records").at(0).at("partner_id").at("id").get<st_id>());
			const size_t Before = FMailWorld::Messages(World.AsAdmin, Silent).size();
			CHECK_EQ(Import({std::to_string(Silent), Partner, std::to_string(World.Sam)}, false).Body.at("updated"), 1);
			CHECK_EQ(World.Messages(World.AsAdmin, Silent).size(), Before);
			CHECK_EQ(Import({std::to_string(Silent), Partner, std::to_string(World.Sal)}, true).Body.at("updated"), 1);
			const FJsonDoc Noted = FMailWorld::Messages(World.AsAdmin, Silent);
			CHECK_EQ(Noted.size() == Before + 1 ? "one more" : Noted.dump(), "one more");
			CHECK_EQ(Noted.at(0).at("tracking").size(), 1U); // the salesperson alone: the customer was given again, as it was
			CHECK_EQ(Noted.at(0).at("tracking").at(0).at("field"), "user_id");
			CHECK_EQ(Noted.at(0).at("tracking").at(0).at("new").at("id"), World.Sal);
			const size_t Told2 = FMailWorld::Inbox(World.AsSal).size();
			const size_t Orders = On(World.AsAdmin, "sale.order", "search", FJsonDoc::object()).Body.at("ids").size();
			CHECK_EQ(Import({"", Partner, std::to_string(World.Sal)}, false).Body.at("created"), 1); // made by an import: nobody follows, nobody is told
			CHECK_EQ(World.Inbox(World.AsSal).size(), Told2);
			CHECK_EQ(Import({"", Partner, std::to_string(World.Sal)}, true).Body.at("created"), 1); // unless the person asked for it
			CHECK_EQ(World.Inbox(World.AsSal).size(), Told2 + 1);
			CHECK_EQ(On(World.AsAdmin, "sale.order", "search", FJsonDoc(FJsonDoc::value_t::object)).Body.at("ids").size(), Orders + 2);
			// Made by the system, for nobody: nobody follows it.
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Made = Base::Create(Env["sale.order"], Env.Vals({{"partner_id", Env["sale.order"].Browse({World.Own}).Get("partner_id")}, {"user_id", FValue()}}));
				CHECK(Made.Related("message_follower_ids").IsEmpty());
				Base::Write(Made, Env.Vals({{"user_id", FValue::Ref(1)}}));
				CHECK(Made.Related("message_follower_ids").IsEmpty()); // given to the system, which follows nothing
			});
		});

		Run("chatter: the tray and the inbox of one who may read none of it are empty, and in the order of their days for the others", [&]
		{
			const FMailWorld World;
			AsSystem([&](FEnv& Env) { // as they are left when a role was taken away
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}}));
				Base::Create(Env["mail.notification"], Env.Vals({{"user_id", FValue::Ref(World.Nia)}, {"res_model", "sale.order"}, {"res_id", World.Own}, {"reason", "mention"}}));
				const st_id Partner = Env["sale.order"].Browse({World.Own}).Get("partner_id").AsInt();
				for (const auto& [Model, Id, Day] : std::vector<std::tuple<const char*, st_id, const char*>>{{"res.partner.activity", Partner, "2026-12-11"}, {"sale.order.activity", World.Own, "2026-12-10"}, {"res.partner.activity", Partner, "2026-12-09"}, {"sale.order.activity", World.Own, "2026-12-12"}})
				{
					Base::Create(Env[Model], Env.Vals({{"res_id", FValue::Ref(Id)}, {"user_id", FValue::Ref(World.Sal)}, {"date_deadline", Day}, {"summary", Day}}));
				}
				Env.Commit();
			});
			// Who may do nothing but export is no user of the chatter: no bell, no clock, and no word of the model behind them.
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["res.users"], Env.Vals({{"name", "Exporter"}, {"login", "exporter"}, {"password", "exporter's own"}, {"must_change_password", false}, {"group_ids", FValue::Ids({Env.Ref("base.group_allow_export").Id()})}}));
				Env.Commit();
			});
			const Server::FHeaders Exporter = LogIn("exporter", "exporter's own");
			CHECK_EQ(AskAs(Exporter, "GET", "/api").Body.at("inbox"), false);
			CHECK_EQ(AskAs(World.AsNia, "GET", "/api").Body.at("inbox"), true);
			CHECK_EQ(World.Call(Exporter, "mail.notification", {}, "systray", {"2026-12-12"}).Status, 404);
			CHECK(World.Inbox(World.AsNia).empty() && World.Tray(World.AsNia, "2026-12-12")["unread"] == 0 && World.Tray(World.AsNia, "2026-12-12")["activities"].empty());
			std::string Days;
			const FJsonDoc Tray = FMailWorld::Tray(World.AsSal, "2026-12-12");
			for (const FJsonDoc& One : Tray["activities"])
			{
				Days += One["date"].get<std::string>().substr(8) + " ";
			}
			CHECK_EQ(Days, "09 10 11 12 ");
		});

		Run("chatter: the inbox and the tray show the beginning of a long text, in whole letters, and the record all of it", [&]
		{
			const FMailWorld World;
			const std::string Whole(1000, 'a');
			const std::string Long = std::string(999, 'a') + "\xC3\xA9 and @sal";
			const std::string Cut = std::string(999, 'a') + "\xE2\x80\xA6";
			CHECK_EQ(World.Say(World.AsAdmin, World.Own, Whole, {World.Sal}).Status, 200);
			CHECK_EQ(World.Say(World.AsAdmin, World.Own, Long, {World.Sal}).Status, 200);
			const FJsonDoc Inbox = FMailWorld::Inbox(World.AsSal);
			CHECK(Inbox.size() >= 2 && Inbox[0]["body"] == Cut && Inbox[1]["body"] == Whole);
			const FJsonDoc Said = FMailWorld::Messages(World.AsSal, World.Own)[0];
			CHECK_EQ(Said["body"], Long);
			CHECK(Said["mentions"].size() == 1 && Inbox[0]["mentions"].empty()); // named behind what the inbox shows
			AsSystem([&](FEnv& Env)
			{
				for (const FRecordset& Named : {Env.Ref("base.user_admin"), Base::Search(Env["mail.activity.type"], FDomain())})
				{
					Base::Write(Named, Env.Vals({{"name", Env.Hold(Long)}}));
				}
				Base::Create(Env["sale.order.activity"], Env.Vals({{"res_id", FValue::Ref(World.Own)}, {"user_id", FValue::Ref(World.Sal)}, {"date_deadline", "2026-12-10"}, {"summary", Env.Hold(Long)}}));
				Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"name", Env.Hold(Long)}}));
				Env.Commit();
			});
			const FJsonDoc Tray = FMailWorld::Tray(World.AsSal, "2026-12-12")["activities"];
			CHECK(Tray.size() == 1 && Tray[0]["summary"] == Cut && Tray[0]["record"] == Cut && Tray[0]["type"] == Cut);
			const FJsonDoc Newest = FMailWorld::Inbox(World.AsSal)[0];
			CHECK(Newest["record"] == Cut && Newest["author"] == Cut);
		});

		Run("chatter: an inbox of exactly one page has no more", [&]
		{
			const FMailWorld World;
			AsSystem([&](FEnv& Env)
			{
				Env["mail.notification"].CreateMany(std::vector<FVals>(49, Env.Vals({{"user_id", FValue::Ref(World.Sal)}, {"res_model", "sale.order"}, {"res_id", World.Own}, {"reason", "mention"}})));
				Env.Commit();
			});
			const auto Page = [&]
			{ return FJsonDoc::parse(FMailWorld::Call(World.AsSal, "mail.notification", {}, "inbox", {true, 0}).Body.at("result").get<std::string>()); };
			CHECK(Page()["entries"].size() == 50 && Page()["more"] == false);
			AsSystem([&](FEnv& Env)
			{
				Env["mail.notification"].CreateMany(std::vector<FVals>(70, Env.Vals({{"user_id", FValue::Ref(World.Sal)}, {"res_model", "sale.order"}, {"res_id", World.Own}, {"reason", "mention"}})));
				Env.Commit();
			});
			CHECK_EQ(World.Tray(World.AsSal, "2026-12-12")["unread"], 100); // counted no further
			CHECK(Page()["entries"].size() == 50 && Page()["more"] == true);
		});
	}

	// A second company beside the mail world's: bob works in South alone, duo in both, and one record
	// is given to sal and bob.
	struct FSouth
	{
		st_id South = 0, Bob = 0, Duo = 0, Shared = 0;
		Server::FHeaders AsBob{}, AsDuo{};
		explicit FSouth(const FMailWorld& World)
		{
			AsSystem([&](FEnv& Env)
			{
				South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				const auto User = [&](const char* Login, const std::vector<st_id>& Companies)
				{
					return Base::Create(Env["res.users"], Env.Vals({{"name", Login}, {"login", Login}, {"password", SalPw}, {"group_ids", FValue::Ids({Env.Ref("sale.group_sale_salesman").Id()})}, {"company_id", FValue::Ref(South)}, {"company_ids", FValue::Ids(Companies)}})).Id();
				};
				Bob = User("bob", {South});
				Duo = User("duo", {World.Company, South});
				Shared = Base::Create(Env["tmail.duo"], Env.Vals({{"name", "shared"}, {"first_ids", FValue::Ids({World.Sal, Bob})}})).Id();
				Env.Commit();
			});
			AsBob = LogIn("bob", SalPw);
			AsDuo = LogIn("duo", SalPw);
		}
	};

	// With several companies a person learns of the users who work where they are working, and of no others.
	void CompanyUsersTests()
	{
		Run("companies: the list of users, and a list of users on a record, hold those of the companies one is working in; the others stay where they are", [&]
		{
			const FMailWorld World;
			MultiCompany(true);
			const FSouth S(World);
			const st_id South = S.South;
			const st_id Bob = S.Bob;
			const st_id Duo = S.Duo;
			const st_id Shared = S.Shared;
			const Server::FHeaders AsBob = S.AsBob;
			const Server::FHeaders AsDuo = S.AsDuo;
			const Server::FHeaders AsEva = LogIn("eva", EvaPw);
			const auto Users = [&](const Server::FHeaders& Who, const FJsonDoc& Context = FJsonDoc::object())
			{
				const std::vector<st_id> Found = On(Who, "res.users", "search", {{"context", Context}}).Body.at("ids");
				return std::set<st_id>(Found.begin(), Found.end());
			};
			const std::set<st_id> Sals = Users(World.AsSal);
			const std::set<st_id> Duos = Users(AsDuo, {{"allowed_company_ids", {World.Company, South}}});
			const std::set<st_id> Evas = Users(AsEva);
			CHECK(Sals.contains(World.Sal) && Sals.contains(World.Sam) && Sals.contains(Duo) && !Sals.contains(Bob));
			CHECK(Users(AsBob) == (std::set<st_id>{Bob, Duo}));
			CHECK(Duos.contains(World.Sal) && Duos.contains(Bob));
			CHECK(Users(AsDuo, {{"allowed_company_ids", {South}}}) == (std::set<st_id>{Bob, Duo})); // where they are working now, not wherever they could
			CHECK(Evas.contains(Bob) && Evas.contains(World.Sal));                                  // who manages users finds them all, though working in one company
			// By its id, by its name or in a count, a user out of reach is one that is not there.
			CHECK_EQ(On(World.AsSal, "res.users", "read", {{"ids", {Bob}}, {"fields", {"login"}}}).Status, 403);
			CHECK(On(World.AsSal, "res.users", "name_search", {{"name", "bob"}}).Body.at("result").empty());
			CHECK_EQ(On(World.AsSal, "res.users", "count", {{"domain", FJsonDoc::array({FJsonDoc::array({"login", "=", "bob"})})}}).Body.at("count"), 0);
			// A list on a record: bob is not in it for sal, and is still on the record after sal saved it.
			const auto First = [&](const Server::FHeaders& Who, const FJsonDoc& Context = FJsonDoc::object())
			{
				const std::vector<st_id> Listed = On(Who, "tmail.duo", "read", {{"ids", {Shared}}, {"fields", {"first_ids"}}, {"context", Context}}).Body.at("records").at(0).at("first_ids");
				return std::set<st_id>(Listed.begin(), Listed.end());
			};
			const auto Kept = [&]
			{
				std::vector<st_id> Out;
				AsSystem([&](FEnv& Env)
				{ Out = Sorted(Env["tmail.duo"].Browse({Shared}).Related("first_ids").Ids()); });
				return Out;
			};
			CHECK(First(World.AsSal) == (std::set<st_id>{World.Sal}));
			CHECK(First(AsBob) == (std::set<st_id>{Bob}));
			CHECK(First(AsDuo, {{"allowed_company_ids", {World.Company, South}}}) == (std::set<st_id>{World.Sal, Bob}));
			CHECK_EQ(On(World.AsSal, "tmail.duo", "write", {{"ids", {Shared}}, {"values", {{"first_ids", FJsonDoc::array({FJsonDoc::array({6, 0, FJsonDoc::array({World.Sal, World.Sam})})})}}}}).Status, 200);
			CHECK_EQ(Kept(), Sorted({World.Sal, World.Sam, Bob}));
			CHECK_EQ(On(World.AsSal, "tmail.duo", "write", {{"ids", {Shared}}, {"values", {{"first_ids", FJsonDoc::array({FJsonDoc::array({5})})}}}}).Status, 200);
			CHECK_EQ(Kept(), std::vector<st_id>{Bob});
			CHECK_EQ(On(World.AsSal, "tmail.duo", "write", {{"ids", {Shared}}, {"values", {{"first_ids", FJsonDoc::array({FJsonDoc::array({4, Bob})})}}}}).Status, 403); // and is not sal's to put there
		});
	}

	// The owner's answers of 2026-12-12 on companies: nobody is locked out of one by a list kept by hand.
	void CompanyKeepingTests()
	{
		const auto CompaniesOf = [](st_id User)
		{
			std::set<st_id> Out;
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Theirs = Env["res.users"].Browse({User}).Related("company_ids").Ids();
				Out.insert(Theirs.begin(), Theirs.end());
			});
			return Out;
		};
		const auto Write = [](const Server::FHeaders& Who, const char* Model, st_id Id, const FJsonDoc& Values)
		{ return On(Who, Model, "write", {{"ids", {Id}}, {"values", Values}}); };

		Run("companies: a number sequence of another company is in no answer to who does not work there; the Settings role reads them all", [&]
		{
			const FMailWorld World;
			MultiCompany(true);
			const FSouth S(World);
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.sequence"], Env.Vals({{"name", "South orders"}, {"code", "t.south"}, {"company_id", FValue::Ref(S.South)}}));
				Base::Create(Env["ir.sequence"], Env.Vals({{"name", "Shared numbers"}, {"code", "t.any"}}));
				Env.Commit();
			});
			const auto Names = [&](const Server::FHeaders& Who)
			{ return On(Who, "ir.sequence", "search", {{"domain", FJsonDoc::array({FJsonDoc::array({"code", "in", {"t.south", "t.any"}})})}, {"fields", {"name"}}}).Body.at("records").dump(); };
			CHECK(Has(Names(World.AsSal), "Shared numbers") && !Has(Names(World.AsSal), "South"));
			CHECK(Has(Names(S.AsBob), "Shared numbers") && Has(Names(S.AsBob), "South orders"));
			CHECK(Has(Names(World.AsAdmin), "South orders")); // working in the first company alone
			const auto Next = [](st_id Uid)                   // for the work each of them does
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Uid);
				return FIrSequence::Next(FEnv(Handle.get()), "t.south");
			};
			CHECK(Next(World.Sal).empty() && Next(S.Bob) == "1");
		});

		Run("companies: who is ticked for all of them works in each, also one made later, whatever is saved; only the Settings role ticks", [&]
		{
			const FMailWorld World;
			MultiCompany(true);
			const FSouth S(World);
			const Server::FHeaders AsEva = LogIn("eva", EvaPw);
			const FRemote ByEva = Write(AsEva, "res.users", World.Sal, {{"all_companies", true}});
			CHECK(ByEva.Status == 403 && Has(ByEva.Body.dump(), "Only the Settings role") && CompaniesOf(World.Sal) == (std::set<st_id>{World.Company}));
			CHECK_EQ(Write(AsEva, "res.users", World.Sal, {{"all_companies", false}, {"name", "Sal"}}).Status, 200); // nothing of it changes
			CHECK_EQ(On(AsEva, "res.users", "create", {{"values", {{"name", "Zed"}, {"login", "zed"}, {"all_companies", false}}}}).Status, 200);
			// Who may change no user is told the same of one of another company and of nobody, ticked or not (489).
			std::set<std::string> Answers;
			for (const st_id Whom : {S.Bob, st_id{987'654'321}})
			{
				for (const bool bTicked : {true, false})
				{
					const FRemote Told = Write(LogIn("sal", SalPw), "res.users", Whom, {{"all_companies", bTicked}});
					Answers.insert(std::to_string(Told.Status) + " " + Told.Body.dump());
				}
			}
			CHECK(Answers.size() == 1 && Answers.begin()->starts_with("403 "));
			st_id Old = 0; // a company that is archived for now
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Made = Base::Create(Env["res.company"], Env.Vals({{"name", "Old"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}}));
				Base::Write(Made, Env.Vals({{"active", false}}));
				Old = Made.Id();
				Env.Commit();
			});
			CHECK_EQ(Write(World.AsAdmin, "res.users", World.Sal, {{"all_companies", true}}).Status, 200);
			CHECK(CompaniesOf(World.Sal) == (std::set<st_id>{World.Company, S.South}));
			// Ticked, the rest of them is still for who manages users to change; the tick is not, for any of several.
			CHECK_EQ(Write(AsEva, "res.users", World.Sal, {{"name", "Sal again"}, {"all_companies", true}}).Status, 200);
			CHECK_EQ(Write(AsEva, "res.users", World.Sal, {{"name", "Sal"}}).Status, 200);
			CHECK_EQ(On(AsEva, "res.users", "write", {{"ids", {World.Sal, World.Sam}}, {"values", {{"all_companies", false}}}}).Status, 403);
			const st_id North = On(World.AsAdmin, "res.company", "create", {{"values", {{"name", "North"}, {"currency_id", 1}}}}).Body.at("id").get<st_id>();
			st_id East = 0;
			AsSystem([&](FEnv& Env)
			{
				East = Base::Create(Env["res.company"], Env.Vals({{"name", "East"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Env.Commit();
			});
			CHECK(CompaniesOf(World.Sal) == (std::set<st_id>{World.Company, S.South, North, East}));
			CHECK_EQ(Write(World.AsAdmin, "res.company", Old, {{"active", true}}).Status, 200); // and one that comes back
			const std::set<st_id> All{World.Company, S.South, North, East, Old};
			CHECK(CompaniesOf(World.Sal) == All && CompaniesOf(S.Bob) == (std::set<st_id>{S.South}));
			// A list that leaves some out, from either side, changes nothing for them.
			CHECK_EQ(Write(World.AsAdmin, "res.users", World.Sal, {{"company_ids", {World.Company}}}).Status, 200);
			CHECK_EQ(Write(World.AsAdmin, "res.company", East, {{"user_ids", FJsonDoc::array()}}).Status, 200);
			CHECK(CompaniesOf(World.Sal) == All);
			// One made ticked has them all from the start, and one made so by somebody else is refused.
			const FJsonDoc Ann{{"name", "Ann"}, {"login", "ann"}, {"all_companies", true}};
			CHECK_EQ(On(AsEva, "res.users", "create", {{"values", Ann}}).Status, 403);
			const FRemote Made = On(World.AsAdmin, "res.users", "create", {{"values", Ann}});
			CHECK(Made.Status == 200 && CompaniesOf(Made.Body["id"].get<st_id>()) == All);
			// Unticked, they keep what they have and the list is theirs to change again.
			CHECK_EQ(Write(World.AsAdmin, "res.users", World.Sal, {{"all_companies", false}}).Status, 200);
			CHECK(CompaniesOf(World.Sal) == All);
			CHECK_EQ(Write(World.AsAdmin, "res.users", World.Sal, {{"company_ids", {World.Company}}}).Status, 200);
			CHECK(CompaniesOf(World.Sal) == (std::set<st_id>{World.Company}));
		});

		Run("companies: nothing takes the last active user out of a company that had one", [&]
		{
			const FMailWorld World;
			MultiCompany(true);
			const FSouth S(World);
			const auto Refused = [](const FRemote& Answer)
			{ return Answer.Status != 200 && Has(Answer.Body.dump(), "This would leave South with nobody"); };
			// Two work in South: one of them may go.
			CHECK_EQ(Write(World.AsAdmin, "res.users", S.Bob, {{"company_id", World.Company}, {"company_ids", {World.Company}}}).Status, 200);
			CHECK_EQ(Write(World.AsAdmin, "res.users", S.Duo, {{"company_id", World.Company}}).Status, 200); // still in both
			// Now duo is the last: taken off from either side, archived or deleted, South would be nobody's.
			CHECK(Refused(Write(World.AsAdmin, "res.users", S.Duo, {{"company_ids", {World.Company}}})));
			CHECK(Refused(Write(World.AsAdmin, "res.company", S.South, {{"user_ids", FJsonDoc::array()}})));
			CHECK(Refused(Write(World.AsAdmin, "res.users", S.Duo, {{"active", false}})));
			CHECK(Refused(On(World.AsAdmin, "res.users", "unlink", {{"ids", {S.Duo}}})));
			CHECK(CompaniesOf(S.Duo) == (std::set<st_id>{World.Company, S.South}));
			AsSystem([&](FEnv& Env)
			{ CHECK(Env["res.users"].Browse({S.Duo}).Get("active").AsBool()); });
			// Somebody archived in South is nobody, also when the request asks to see archived records (S43).
			st_id Gone = 0;
			AsSystem([&](FEnv& Env)
			{
				Gone = Base::Create(Env["res.users"], Env.Vals({{"name", "Gone"}, {"login", "gone"}, {"company_id", FValue::Ref(S.South)}, {"company_ids", FValue::Ids({S.South})}, {"active", false}})).Id();
				Env.Commit();
			});
			CHECK(Refused(On(World.AsAdmin, "res.users", "write", {{"ids", {S.Duo}}, {"values", {{"active", false}}}, {"context", {{"active_test", false}}}})));
			CHECK(Refused(On(World.AsAdmin, "res.users", "write", {{"ids", {S.Duo}}, {"values", {{"company_ids", {World.Company}}}}, {"context", {{"active_test", false}}}})));
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["res.users"].Browse({Gone}));
				Env.Commit();
			});
			// With somebody else there, duo goes.
			CHECK_EQ(Write(World.AsAdmin, "res.company", S.South, {{"user_ids", {S.Bob, S.Duo}}}).Status, 200);
			CHECK_EQ(Write(World.AsAdmin, "res.users", S.Duo, {{"company_ids", {World.Company}}}).Status, 200);
			CHECK(Refused(Write(World.AsAdmin, "res.users", S.Bob, {{"active", false}})));
			// The system is not held to it: an importer or an upgrade puts things right in its own order.
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({S.Bob}), Env.Vals({{"active", false}}));
				Env.Commit();
				CHECK(!Env["res.users"].Browse({S.Bob}).Get("active").AsBool());
			});
		});
	}

	// What the chatter says of people, and what a request's context may put into a new record.
	void CompanyChatterTests()
	{
		Run("companies: the change log tells a change in full; the names in a message hold nobody of another company", [&]
		{
			const FMailWorld World;
			MultiCompany(true);
			const FSouth S(World);
			const FJsonDoc Both = {{"allowed_company_ids", {World.Company, S.South}}};
			const auto Notes = [&](const Server::FHeaders& Who, const FJsonDoc& Context = FJsonDoc::object())
			{
				return On(Who, "tmail.duo.message", "search", {{"domain", FJsonDoc::array({FJsonDoc::array({"res_id", "=", S.Shared})})}, {"fields", {"body", "mentions", "tracking"}}, {"context", Context}}).Body.at("records");
			};
			const auto IdsIn = [](const FJsonDoc& List)
			{
				std::set<st_id> Out;
				for (const FJsonDoc& One : List)
				{
					Out.insert(One["id"].get<st_id>());
				}
				return Out;
			};
			// A list of users that changed: bob is on it, and the change is told as it was to all who read the record.
			CHECK_EQ(On(S.AsDuo, "tmail.duo", "write", {{"ids", {S.Shared}}, {"values", {{"first_ids", {{"add", {S.Duo}}}}}}, {"context", Both}}).Status, 200);
			CHECK(IdsIn(Notes(S.AsDuo, Both).at(0).at("tracking").at(0).at("new")) == (std::set<st_id>{World.Sal, S.Bob, S.Duo}));
			CHECK(IdsIn(Notes(World.AsSal).at(0).at("tracking").at(0).at("new")) == (std::set<st_id>{World.Sal, S.Bob, S.Duo}));
			CHECK(IdsIn(Notes(World.AsSal).at(0).at("tracking").at(0).at("old")) == (std::set<st_id>{World.Sal, S.Bob}));
			CHECK(IdsIn(Notes(S.AsBob).at(0).at("tracking").at(0).at("new")) == (std::set<st_id>{World.Sal, S.Bob, S.Duo}));
			// A message that names both: each reader gets those they may see, in the record and in the inbox.
			CHECK_EQ(On(S.AsDuo, "tmail.duo", "call/message_post", {{"ids", {S.Shared}}, {"args", {"@bob and @sal, look", "comment", {S.Bob, World.Sal}}}, {"context", Both}}).Status, 200);
			CHECK(IdsIn(Notes(S.AsDuo, Both).at(0).at("mentions")) == (std::set<st_id>{World.Sal, S.Bob}));
			CHECK(IdsIn(Notes(World.AsSal).at(0).at("mentions")) == (std::set<st_id>{World.Sal}));
			CHECK(IdsIn(World.Inbox(World.AsSal)[0]["mentions"]) == (std::set<st_id>{World.Sal}));
			CHECK(IdsIn(World.Inbox(S.AsBob)[0]["mentions"]) == (std::set<st_id>{S.Bob}));
		});

		Run("context: a default a request gives is held to what a value is, and says nothing in what the system writes for it", [&]
		{
			const FMailWorld World;
			MultiCompany(true);
			const FSouth S(World);
			const auto Make = [&](const FJsonDoc& Values, const FJsonDoc& Context)
			{ return On(World.AsSal, "tmail.duo", "create", {{"values", Values}, {"context", Context}}); };
			// A link to a user of another company: refused as the same link given as a value is.
			const FRemote Given = Make({{"name", "x"}, {"second_id", S.Bob}}, FJsonDoc::object());
			const FRemote Slipped = Make({{"name", "x"}}, {{"default_second_id", S.Bob}});
			CHECK(Given.Status != 200 && Slipped.Status == Given.Status && Slipped.Body == Given.Body);
			const FRemote Fine = Make({{"name", "x"}}, {{"default_second_id", World.Sam}});
			CHECK(Fine.Status == 200 && On(World.AsSal, "tmail.duo", "read", {{"ids", {Fine.Body["id"]}}, {"fields", {"second_id"}}}).Body.at("records").at(0).at("second_id").at("id") == World.Sam);
			// A field kept for another role takes no default from somebody it is not shown to.
			const FJsonDoc Partner = On(World.AsSal, "sale.order", "read", {{"ids", {World.Own}}, {"fields", {"partner_id"}}}).Body.at("records").at(0).at("partner_id").at("id");
			const FRemote Order = On(World.AsSal, "sale.order", "create", {{"values", {{"partner_id", Partner}}}, {"context", {{"default_t_margin", 5.0}, {"default_t_hint", "said"}}}});
			const FJsonDoc Read = On(World.AsAdmin, "sale.order", "read", {{"ids", {Order.Body["id"]}}, {"fields", {"t_margin", "t_hint"}}}).Body.at("records").at(0);
			CHECK(Order.Status == 200 && Read["t_margin"].is_null() && Read["t_hint"] == "said");
			// A link to a model they may read nothing of is refused as the value is.
			st_id Secret = 0;
			AsSystem([&](FEnv& Env)
			{
				Secret = Base::Create(Env["tmail.secret"], Env.Vals({{"name", "The plan"}})).Id();
				Env.Commit();
			});
			const FRemote Plain = On(World.AsSal, "sale.order", "create", {{"values", {{"partner_id", Partner}, {"t_secret_id", Secret}}}});
			const FRemote Sly = On(World.AsSal, "sale.order", "create", {{"values", {{"partner_id", Partner}}}, {"context", {{"default_t_secret_id", Secret}}}});
			CHECK(Plain.Status != 200 && Sly.Status == Plain.Status && Sly.Body == Plain.Body);
			// A record the system makes for them on the way, whatever its model, takes nothing from it.
			const FRemote Sport = On(World.AsSal, "sale.order", "call/t_sport", {{"ids", {World.Own}}, {"context", {{"default_name", "forged"}}}});
			AsSystem([&](FEnv& Env)
			{ CHECK(Sport.Status == 200 && Env["tmail.sport"].Browse({Sport.Body["result"].get<st_id>()}).Get("name").IsNull()); });
			// What the system writes on the way (the message, the inbox entries) takes nothing from it.
			const size_t BobHad = FMailWorld::Inbox(S.AsBob).size();
			const FJsonDoc Forged = {{"default_changes", R"([{"field":"name","old":"a","new":"b"}])"}, {"default_is_read", true}, {"default_edited_on", "2020-01-01 00:00:00"}};
			CHECK_EQ(On(World.AsSal, "tmail.duo", "call/message_post", {{"ids", {S.Shared}}, {"args", {"plain words", "comment", FJsonDoc::array()}}, {"context", Forged}}).Status, 200);
			const FJsonDoc Said = On(World.AsSal, "tmail.duo.message", "search", {{"domain", FJsonDoc::array({FJsonDoc::array({"res_id", "=", S.Shared})})}, {"fields", {"body", "tracking", "edited_on"}}}).Body.at("records").at(0);
			CHECK(Said["body"] == "plain words" && Said["tracking"].empty() && !Said["edited_on"].is_string());
			CHECK_EQ(World.Inbox(S.AsBob).size(), BobHad + 1); // unread, as any other
		});

		Run("chatter: an inbox entry about a record one can no longer open is not one's to mark, like one that is not there", [&]
		{
			const FMailWorld World;
			st_id Lost = 0;
			AsSystem([&](FEnv& Env)
			{
				Lost = Base::Create(Env["mail.notification"], Env.Vals({{"user_id", FValue::Ref(World.Sal)}, {"res_model", "sale.order"}, {"res_id", World.Other}, {"reason", "mention"}})).Id();
				Env.Commit();
			});
			const FRemote OnLost = FMailWorld::Call(World.AsSal, "mail.notification", {}, "mark_read", FJsonDoc::array({Lost}));
			const FRemote OnNone = FMailWorld::Call(World.AsSal, "mail.notification", {}, "mark_read", {Lost + 1000});
			CHECK(OnLost.Status == 403 && OnNone.Status == OnLost.Status && OnNone.Body == OnLost.Body);
			AsSystem([&](FEnv& Env)
			{ CHECK(!Env["mail.notification"].Browse({Lost}).Get("is_read").AsBool()); });
		});
	}

	void ActivityTests()
	{
		Run("activities: planned by whoever may change the record, on what they may open, for who may open it", [&]
		{
			const FMailWorld World;
			const auto Plan = [&](const Server::FHeaders& Who, st_id Order, st_id For, const char* Day)
			{ return On(Who, "sale.order.activity", "create", {{"values", {{"res_id", Order}, {"user_id", For}, {"date_deadline", Day}, {"summary", "Ring them"}}}}); };
			CHECK_EQ(Plan(World.AsSal, World.Own, World.Sal, "2026-12-10").Status, 200);
			CHECK_EQ(Plan(World.AsSal, World.Other, World.Sal, "2026-12-10").Status, 403);
			CHECK_EQ(Plan(World.AsNia, World.Own, World.Nia, "2026-12-10").Status, 404);
			const FRemote Refused = Plan(World.AsAdmin, World.Own, World.Sam, "2026-12-10");
			CHECK(Refused.Status == 422 && Has(Refused.Body.dump(), "sam cannot open this record"));
			CHECK_EQ(Plan(World.AsAdmin, World.Own, World.Sal, "2026-12-12").Status, 200);
			CHECK_EQ(Plan(World.AsAdmin, World.Own, World.Sal, "2026-12-13").Status, 200);
			const FJsonDoc Order = On(World.AsSal, "sale.order", "read", {{"ids", {World.Own}}, {"fields", {"activity_ids", "activity_date_deadline"}}}).Body.at("records").at(0);
			CHECK(Order["activity_ids"].size() == 3 && Order["activity_date_deadline"] == "2026-12-10");

			const FJsonDoc Tray = FMailWorld::Tray(World.AsSal, "2026-12-12");
			CHECK(Tray["late"] == 1 && Tray["today"] == 1 && Tray["planned"] == 1 && Tray["activities"].size() == 3);
			const FJsonDoc& First = Tray["activities"][0];
			CHECK(First["date"] == "2026-12-10" && First["type"] == "Call" && First["icon"] == "call" && First["record"] == "O-own" && First["res_id"] == World.Own && First["model"] == "sale.order" && First["summary"] == "Ring them");
			CHECK(World.Tray(World.AsSam, "2026-12-12")["activities"].empty());
			CHECK_EQ(World.Call(World.AsSal, "mail.notification", {}, "systray", {"today"}).Status, 422);
		});

		Run("activities: ticked off with a word about it, which the chatter keeps", [&]
		{
			const FMailWorld World;
			const st_id Id = On(World.AsAdmin, "sale.order.activity", "create", {{"values", {{"res_id", World.Own}, {"user_id", World.Sal}, {"summary", "Ring them"}}}}).Body.at("id");
			CHECK_EQ(World.Call(World.AsSam, "sale.order.activity", {Id}, "action_feedback", {"hm"}).Status, 403);
			CHECK_EQ(World.Call(World.AsSal, "sale.order.activity", {Id}, "action_feedback", {" They said yes "}).Status, 200);
			CHECK_EQ(On(World.AsSal, "sale.order.activity", "count").Body.at("count"), 0);
			const FJsonDoc Said = FMailWorld::Messages(World.AsSal, World.Own);
			CHECK(Said.size() == 1 && Said[0]["kind"] == "done" && Said[0]["body"] == "Call: Ring them\nThey said yes" && Said[0]["author_id"]["name"] == "sal");
			CHECK(Said[0]["activity"] == FJsonDoc({{"type", "Call"}, {"icon", "call"}, {"summary", "Ring them"}, {"feedback", "They said yes"}}));
		});
	}

	void ViewTests()
	{
		Run("chatter: a form or an activity view of a model without one is refused, and one nobody wrote has it by itself", [&]
		{
			Begin({"project"});
			AsSystem([&](FEnv& Env)
			{
				const auto View = [&](const char* Model, const char* Arch)
				{ Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "trial"}, {"model", Model}, {"arch_db", Arch}})); };
				View("project.task", "<form><sheet/><chatter/></form>");
				View("project.task", "<activity><field name=\"name\"/></activity>");
				CHECK_ERROR("has no chatter", View("project.tags", "<form><sheet/><chatter/></form>"));
				CHECK_ERROR("has no activities", View("project.tags", "<activity/>"));
				CHECK_ERROR("has no field 'nope'", View("project.task", "<activity><field name=\"nope\"/></activity>"));
			});
			const auto Made = [&](const char* Model, const char* Kind)
			{ return Post(std::string("/api/models/") + Model + "/get_views", {{"views", {{false, Kind}}}}); };
			const std::string Form = Made("res.partner.category", "form").Body.dump();
			const std::string Activity = Made("res.partner", "activity").Body.dump();
			CHECK(!Has(Form, "chatter") && Has(Activity, "<activity"));
			CHECK_EQ(Made("project.tags", "activity").Status, 422);
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["ir.ui.view"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "project.project"}, {.Field = "type", .OperatorCode = ST_EQ, .Value = "form"}}));
				Env.Commit();
			});
			const std::string Own = Made("project.project", "form").Body.at("views").dump();
			CHECK(Has(Own, "<chatter") && !Has(Own, "message_ids") && !Has(Own, "activity_ids"));
			CHECK_EQ(Get("/api").Body.at("inbox"), true);
			Begin({});
			CHECK_EQ(Get("/api").Body.at("inbox"), false);
		});
	}

	// The six email screens the Email section of Settings links to (apps/mail/views/mail_settings_views.xml).
	struct FMailScreen
	{
		const char* Reference;
		const char* Label;
		const char* Model;
	};
} // namespace
const std::array<FMailScreen, 6> GMailScreens{{
	{.Reference = "action_mail_server", .Label = "Mail Servers", .Model = "ir.mail_server"},
	{.Reference = "action_mail_mail", .Label = "Emails", .Model = "mail.mail"},
	{.Reference = "action_fetchmail_server", .Label = "Incoming Mailboxes", .Model = "fetchmail.server"},
	{.Reference = "action_mail_template", .Label = "Email Texts", .Model = "mail.template"},
	{.Reference = "action_mail_alias", .Label = "Email Addresses", .Model = "mail.alias"},
	{.Reference = "action_mail_provider", .Label = "Mail Providers", .Model = "mail.provider"},
}};
// The menu entries and the parent an older mail app declared at the top of Settings.
constexpr std::array<const char*, 7> GMailMenus{{"menu_mail_root", "menu_mail_server", "menu_mail_provider", "menu_mail_mail", "menu_mail_template", "menu_fetchmail_server", "menu_mail_alias"}};

namespace
{
	// Settings and its top bar: the six email screens are opened from the Settings list, by the
	// Settings role alone, and an upgrade removes the Email menus an older version left there.
	void SettingsLinkTests()
	{
		Run("email screens: the top bar has no Email menu, and the Settings links open each screen for Settings alone", [&]
		{
			const FLoginWorld World(true, {"sale"});
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			std::vector<st_id> ActionIds;
			AsSystem([&](FEnv& Env)
			{
				for (const FMailScreen& Screen : GMailScreens)
				{
					ActionIds.push_back(Env.Ref(std::string("mail.") + Screen.Reference).Id());
				}
				for (const char* Menu : GMailMenus)
				{
					CHECK(Env.Ref(std::string("mail.") + Menu, false).IsEmpty());
				}
			});
			const FRemote Menus = AskAs(Admin, "GET", "/api/menus");
			CHECK_EQ(Menus.Status, 200);
			const std::string MenuNames = Menus.Body.dump();
			for (const FMailScreen& Screen : GMailScreens)
			{
				CHECK(!Has(MenuNames, std::string("\"name\":\"") + Screen.Label + "\""));
			}
			CHECK(!Has(MenuNames, "\"name\":\"Email\"") && Has(MenuNames, "\"name\":\"Emails to Sort\"")); // what stays is the tray sorters use
			const FRemote Settings = AskAs(Admin, "POST", "/api/models/res.config.settings/get_views", ParseJson(R"({"views": [[false, "form"]]})"));
			const std::string Form = Settings.Status == 200 ? Settings.Body["views"]["form"]["arch"].get<std::string>() : std::string();
			for (size_t At = 0; At < GMailScreens.size(); ++At)
			{
				const FMailScreen& Screen = GMailScreens.at(At);
				CHECK(Has(Form, "name=\"" + std::to_string(ActionIds.at(At)) + "\"") && Has(Form, "string=\"" + std::string(Screen.Label) + "\""));
				const std::string Path = "/api/actions/" + std::to_string(ActionIds.at(At));
				const FRemote Opened = AskAs(Admin, "GET", Path);
				CHECK(Opened.Status == 200 && Opened.Body["res_model"] == Screen.Model && Opened.Body["name"] == Screen.Label);
				CHECK_EQ(AskAs(Sal, "GET", Path).Status, 404);
				CHECK_EQ(AskAs(Eva, "GET", Path).Status, 404);
			}
		});
		Run("email screens: an upgrade removes the Email menus an older version left in the top bar", [&]
		{
			const FLoginWorld World(true, {"sale"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Root = Base::Create(Env["ir.ui.menu"], Env.Vals({{"name", "Email"}, {"parent_id", FValue::Ref(Env.Ref("base.menu_administration").Id())}, {"sequence", 40}}));
				Base::Create(Env["ir.model.data"], Env.Vals({{"module", "mail"}, {"name", "menu_mail_root"}, {"model", "ir.ui.menu"}, {"res_id", Root.Id()}}));
				constexpr auto Children = std::to_array<std::tuple<const char*, const char*, const char*>>({
					{"menu_mail_server", "action_mail_server", "Mail Servers"},
					{"menu_mail_provider", "action_mail_provider", "Mail Providers"},
					{"menu_mail_mail", "action_mail_mail", "Emails"},
					{"menu_mail_template", "action_mail_template", "Email Texts"},
					{"menu_fetchmail_server", "action_fetchmail_server", "Incoming Mailboxes"},
					{"menu_mail_alias", "action_mail_alias", "Email Addresses"},
				});
				for (const auto& [Menu, Action, Label] : Children)
				{
					const FRecordset Row = Base::Create(Env["ir.ui.menu"], Env.Vals({{"name", Label}, {"parent_id", FValue::Ref(Root.Id())}, {"action", "ir.actions.act_window," + std::to_string(Env.Ref(std::string("mail.") + Action).Id())}}));
					Base::Create(Env["ir.model.data"], Env.Vals({{"module", "mail"}, {"name", Menu}, {"model", "ir.ui.menu"}, {"res_id", Row.Id()}}));
				}
				Env.Commit();
			});
			std::string ErrorText;
			CHECK(Host::Upgrade({"mail"}, ErrorText));
			AsSystem([&](FEnv& Env)
			{
				for (const char* Menu : GMailMenus)
				{
					CHECK(Env.Ref(std::string("mail.") + Menu, false).IsEmpty());
				}
				CHECK(Base::Search(Env["ir.ui.menu"], FDomain{{"name", ST_EQ, "Email"}}).IsEmpty());
				CHECK(!Env.Ref("mail.action_mail_server").IsEmpty()); // the screens it linked to stay
			});
		});
	}

	void AppsMailTestsEach()
	{
		MessageTests();
		RefusedTests();
		TellingTests();
		QuietTests();
		CompanyUsersTests();
		CompanyKeepingTests();
		CompanyChatterTests();
		ActivityTests();
		ViewTests();
		SettingsLinkTests();
	}
} // namespace

extern const FArea AppsMailTests;
constinit const FArea AppsMailTests("mail", {&AppTmail}, AppsMailTestsEach);
