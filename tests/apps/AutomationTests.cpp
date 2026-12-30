// Automations of Studio (apps/studio, Flow.h, FlowCheck.h, FlowSteps.h, Automation.h): what one may say, who may arrange which, whose
// rights a try has, and that nothing of a try is left. None runs by itself yet, so the editor does not list them: their methods are
// asked here as whoever knows their names could.
#include "StudioMenuWorld.h"
#include "StudioWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"

#include <base/models/ir_sequence.h>
#include <studio/FlowValues.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StudioTests;

namespace
{
	constinit TOfTest<std::string> GNumbers; // those an order was given while it was saved
} // namespace

// What only the sales manager may read (FAutoWorld).
struct FTAutoShelf : TModel<FTAutoShelf>
{
	STRATA_MODEL_CLASS(FTAutoShelf)
	static constexpr auto _name = "t.auto.shelf";
	static constexpr auto _description = "Shelf";

	FChar Name = Char("name").Required();
};

// An app whose orders refuse a note, take two numbers with another, and have fields that are kept from some or from all.
struct FTAutoOrder : TModel<FTAutoOrder>
{
	STRATA_MODEL_CLASS(FTAutoOrder)
	static constexpr auto _inherit = "sale.order";

	FBoolean Urgent = Boolean("t_urgent");
	FInteger Kept = Integer("t_kept").Groups("sale.group_sale_manager");
	FMany2one Helper = Many2one("t_helper_id", "res.users");
	FMany2one Shelf = Many2one("t_shelf_id", "t.auto.shelf");

	STRATA_CONSTRAINS("_t_check_note", CheckNote, "note")
	void CheckNote_Implementation()
	{
		for (const FTAutoOrder& Order : *this)
		{
			const std::string_view Note = Order.Get("note").AsStr();
			if (Note == "never")
			{
				throw FError(FLocText("Tauto", "Never", "This note is refused."));
			}
			if (Note == "numbered")
			{
				const FIrSequence Numbers = Cast<FIrSequence>(Env().Sudo()["ir.sequence"]);
				*GNumbers = Numbers.NextByCode("sale.order");
				*GNumbers += " " + std::string(Numbers.NextByCode("sale.order"));
			}
		}
	}
};
STRATA_STATIC_APP(AppTauto, "tauto", "1.0", "sale")
{
	App.Register<FTAutoShelf, FTAutoOrder>();
}

namespace
{
	constexpr const char* Versions = "studio.automation.version";
	constexpr const char* NotThere = "This automation is not there.";

	// ---- automations, as the editor writes them ----

	FJsonDoc Rule(const char* Field, const char* Operator, const FJsonDoc& Value)
	{
		return FJsonDoc::array({FJsonDoc::array({Field, Operator, Value})});
	}
	FJsonDoc Flow(const FJsonDoc& Steps, const FJsonDoc& Only = FJsonDoc::array())
	{
		return {{"version", 1}, {"start", {{"on", "made"}, {"model", "sale.order"}, {"only", Only}}}, {"steps", Steps}};
	}
	FJsonDoc StartingWith(const FJsonDoc& More)
	{
		FJsonDoc Out = Flow(FJsonDoc::array());
		Out["start"].update(More);
		return Out;
	}
	FJsonDoc Ask(const std::string& Id, const FJsonDoc& If, const FJsonDoc& Yes, const FJsonDoc& No)
	{
		return {{"id", Id}, {"do", "ask"}, {"name", ""}, {"if", If}, {"yes", Yes}, {"no", No}};
	}
	FJsonDoc List(std::initializer_list<FJsonDoc> Steps)
	{
		return FJsonDoc::array_t(Steps);
	}
	FJsonDoc Set(const std::string& Id, const char* Field, const FJsonDoc& Value)
	{
		return {{"id", Id}, {"do", "set"}, {"fields", List({FJsonDoc{{"name", Field}, {"value", Value}}})}};
	}
	FJsonDoc SetTo(const std::string& Id, const char* Field, const FJsonDoc& Fixed)
	{
		return Set(Id, Field, {{"is", Fixed}});
	}
	FJsonDoc Named(const char* Field)
	{
		return {{"field", Field}};
	}
	FJsonDoc User(st_id Id)
	{
		return {{"user", Id}};
	}
	FJsonDoc Tell(const std::string& Id, const FJsonDoc& Who, const std::string& Text)
	{
		return {{"id", Id}, {"do", "tell"}, {"who", Who}, {"text", Text}};
	}
	FJsonDoc Email(const std::string& Id, st_id Template)
	{
		return {{"id", Id}, {"do", "email"}, {"to", {{"field", "partner_id"}}}, {"template", Template}};
	}
	FJsonDoc Stop(const std::string& Id)
	{
		return {{"id", Id}, {"do", "stop"}};
	}
	FJsonDoc Stops(int Count)
	{
		FJsonDoc Out = FJsonDoc::array();
		for (int Nth = 0; Nth < Count; ++Nth)
		{
			Out.push_back(Stop("s" + std::to_string(Nth)));
		}
		return Out;
	}
	// So many questions within each other.
	FJsonDoc Deep(int Count)
	{
		return Count == 0 ? FJsonDoc::array() : List({Ask("q" + std::to_string(Count), Rule("amount", ">", 1), Deep(Count - 1), FJsonDoc::array())});
	}

	// ---- the world ----

	struct FAutoWorld : FStudioWorld
	{
		st_id Template = 0, AdminId = 0, Shelf = 0;
		int64_t Automation = 0; // the administrator's, about orders

		FAutoWorld() noexcept(false)
			: FStudioWorld({"sale", "studio", "tauto"}), AdminId(UserCalled("admin"))
		{
			AsSystem([&](FEnv& Env)
			{
				Template = Base::Create(Env["mail.template"], Env.Vals({{"name", "Thanks"}, {"model", "sale.order"}, {"subject", "Order {{name}}"}, {"body", "Dear {{partner_id.name}}"}})).Id();
				Shelf = Base::Create(Env["t.auto.shelf"], Env.Vals({{"name", "Upper"}})).Id();
				AddRow(Env, "tauto.model_t_auto_shelf", Env.Ref("sale.group_sale_manager").Id(), "allow");
				Env.Commit();
			});
			Automation = Made();
		}
		FAutoWorld(const FAutoWorld&) = delete;
		FAutoWorld& operator=(const FAutoWorld&) = delete;
		FAutoWorld(FAutoWorld&&) = delete;
		FAutoWorld& operator=(FAutoWorld&&) = delete;
		~FAutoWorld() = default;
		// A row of access about reading a model; `Role` 0: for everybody.
		static void AddRow(const FEnv& Env, const char* Model, st_id Role, const char* Mode)
		{
			Base::Create(Env["ir.model.access"], Env.Vals({{"name", "of a test"}, {"model_id", FValue::Ref(Env.Ref(Model).Id())}, {"group_id", (Role != 0) ? FValue::Ref(Role) : FValue()}, {"mode", Mode}, {"perm_read", true}}));
		}
		// Ada, who looks after the settings, sees all orders from now on, and none of what is kept to the sales manager.
		static void LetAdaSell()
		{
			AsSystem([&](FEnv& Env)
			{
				const st_id Settings = Env.Ref("base.group_system").Id();
				const st_id Sells = Env.Ref("sale.group_sale_salesman_all_leads").Id();
				Base::Write(Base::Search(Env["res.users"], FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = "ada"}}), Env.Vals({{"group_ids", FValue::Ids({Settings, Sells})}}));
				Env.Commit();
			});
		}
		static FRemote Of(const Server::FHeaders& Who, const std::string& Method, const std::vector<FJsonDoc>& Arguments = {})
		{
			return CallOf(Who, "studio.automation", Method, Arguments);
		}
		[[nodiscard]] int64_t Made(const char* Name = "Large orders", const char* Model = "sale.order") const
		{
			const FRemote Got = Of(Admin, "make_automation", {Name, Model});
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? Got.Body["result"].get<int64_t>() : 0;
		}
		// What is refused of a draft, and of publishing it; empty where nothing is.
		[[nodiscard]] std::string Drafted(const FJsonDoc& Content) const
		{
			return KeepContent(Admin, Versions, Automation, Content).Error();
		}
		[[nodiscard]] std::string Published(const FJsonDoc& Content) const
		{
			return PublishContent(Admin, Versions, Automation, Content);
		}
		// Why these steps cannot be tried on the order by this person; empty where they can.
		[[nodiscard]] std::string Refused(const Server::FHeaders& Who, const FJsonDoc& Steps) const
		{
			return Of(Who, "try_automation", {Automation, Flow(Steps).dump(), Own}).Error();
		}
		[[nodiscard]] FRemote Try(const FJsonDoc& Steps, st_id Record = 0, const FJsonDoc& Only = FJsonDoc::array()) const
		{
			return Of(Admin, "try_automation", {Automation, Flow(Steps, Only).dump(), (Record != 0) ? Record : Own});
		}
		[[nodiscard]] FJsonDoc Tried(const FJsonDoc& Steps, st_id Record = 0, const FJsonDoc& Only = FJsonDoc::array()) const
		{
			return SaidIn(Try(Steps, Record, Only));
		}
		// What is said of one automation in the list; null where it is not in it.
		static FJsonDoc Listed(const Server::FHeaders& Who, int64_t Automation)
		{
			for (const FJsonDoc& One : SaidIn(Of(Who, "own_automations")))
			{
				if (One["id"] == Automation)
				{
					return One;
				}
			}
			return {};
		}
		static void Write(const char* Model, st_id Id, const char* Field, const FValue& Value)
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env[Model].Browse({Id}), Env.Vals({{Field, Value}}));
				Env.Commit();
			});
		}
		// Another company, of which this user is and of which alone.
		static st_id MoveAway(const char* Login)
		{
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{
				Out = Base::Create(Env["res.company"], Env.Vals({{"name", "Elsewhere"}, {"currency_id", Env.Ref("base.main_company").Get("currency_id")}})).Id();
				Base::Write(Base::Search(Env["res.users"], FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = Login}}), Env.Vals({{"company_ids", FValue::Ids({Out})}, {"company_id", FValue::Ref(Out)}}));
				Env.Commit();
			});
			return Out;
		}
	};
	// The fields that a try would change, as "note=Hello".
	std::string Fields(const FJsonDoc& Said)
	{
		std::string Out;
		for (const FJsonDoc& One : Said["fields"])
		{
			Out += (Out.empty() ? "" : ", ") + One["name"].get<std::string>() + "=" + One["value"].get<std::string>();
		}
		return Out;
	}

	void ShapeTests()
	{
		Run("studio automations: a draft may be unfinished, but says nothing that is unknown", []
		{
			const FAutoWorld World;
			CHECK_EQ(World.Drafted(Flow(FJsonDoc::array())), std::string());
			CHECK_EQ(World.Drafted(Flow(List({Ask("a", FJsonDoc::array(), FJsonDoc::array(), FJsonDoc::array()), {{"id", "b"}, {"do", "set"}, {"fields", FJsonDoc::array()}}, Set("c", "", {{"field", ""}}), Tell("d", FJsonDoc::array(), ""), {{"id", "e"}, {"do", "email"}, {"to", {{"field", ""}}}, {"template", 0}}, Stop("f")}))), std::string());
			CHECK_EQ(World.Drafted(StartingWith({{"on", "changed"}, {"field", ""}, {"from", nullptr}, {"to", nullptr}})), std::string());

			FJsonDoc Unknown = Stop("a");
			const FJsonDoc NoName = Stop("");
			Unknown["more"] = 1;
			FJsonDoc Lacking = Ask("a", FJsonDoc::array(), FJsonDoc::array(), FJsonDoc::array());
			Lacking.erase("no");
			for (const FJsonDoc& Step : {Unknown, NoName, Lacking, FJsonDoc{{"id", "a"}, {"do", "create"}}, FJsonDoc{{"id", "a"}}, FJsonDoc("stop"), Set("a", "note; drop", {{"is", 1}}), Set("a", "note", {{"formula", "1 + 1"}}), Set("a", "note", {{"is", 1}, {"today", 1}}), Set("a", "note", {{"owner", false}}), Set("a", "note", {{"is", FJsonDoc::array()}}), Set("a", "date_order", {{"today", 36501}}), Set("a", "note", {{"field", "a.b.c"}}), Tell("a", List({FJsonDoc{{"role", 1}}}), "x"), Tell("a", List({User(0)}), "x"), Email("a", -1)})
			{
				CHECK(!World.Drafted(Flow(List({Step}))).empty());
			}
			for (const FJsonDoc& Start : {FJsonDoc{{"on", "called"}}, FJsonDoc{{"field", "note"}}, FJsonDoc{{"on", "changed"}}, FJsonDoc{{"model", "res.partner"}}, FJsonDoc{{"only", "all"}}})
			{
				CHECK(!World.Drafted(StartingWith(Start)).empty());
			}
			CHECK(!World.Drafted("no flow").empty());
			FJsonDoc Later = Flow(FJsonDoc::array());
			Later["version"] = 2;
			CHECK(!World.Drafted(Later).empty());
		});

		Run("studio automations: forty steps fit, four questions stand within each other, and no two steps are the same", []
		{
			const FAutoWorld World;
			CHECK_EQ(World.Drafted(Flow(Stops(40))), std::string());
			CHECK(!World.Drafted(Flow(Stops(41))).empty());
			FJsonDoc Within = Stops(20);
			Within.push_back(Ask("q", FJsonDoc::array(), FJsonDoc::array(), FJsonDoc::array()));
			for (int Nth = 0; Nth < 19; ++Nth)
			{
				Within.back()["yes"].push_back(Stop("y" + std::to_string(Nth)));
			}
			CHECK_EQ(World.Drafted(Flow(Within)), std::string());
			Within.back()["no"].push_back(Stop("n"));
			CHECK(Has(World.Drafted(Flow(Within)), "at most 40 steps")); // those within a question are counted
			CHECK_EQ(World.Drafted(Flow(Deep(4))), std::string());
			CHECK(Has(World.Drafted(Flow(Deep(5))), "at most 4 questions"));
			CHECK(!World.Drafted(Flow(List({Ask("a", FJsonDoc::array(), List({Stop("a")}), FJsonDoc::array())}))).empty());
		});
	}

	void RightTests()
	{
		Run("studio automations: every method asks for the Settings role", []
		{
			const FAutoWorld World;
			const std::string Content = Flow(List({SetTo("a", "note", "x")})).dump();
			for (const auto& [Method, Arguments] : std::vector<std::pair<std::string, std::vector<FJsonDoc>>>{{"own_automations", {}}, {"models_for_automations", {}}, {"steps_for_automation", {World.Automation}}, {"make_automation", {"Mine", "sale.order"}}, {"rename_automation", {World.Automation, "Mine"}}, {"switch_automation", {World.Automation, false}}, {"remove_automation", {World.Automation, "Large orders"}}, {"try_automation", {World.Automation, Content, World.Own}}})
			{
				CHECK_EQ(Method + " " + std::to_string(FAutoWorld::Of(World.Seller, Method, Arguments).Status), Method + " 404");
			}
			for (const auto& [Method, Arguments] : std::vector<std::pair<std::string, std::vector<FJsonDoc>>>{{"work_on", {World.Automation}}, {"keep_draft", {World.Automation, Content, 0, ""}}, {"publish", {World.Automation, "", 0}}, {"drop_draft", {World.Automation, ""}}, {"content_of", {World.Automation, 1}}})
			{
				CHECK_EQ(Method + " " + std::to_string(CallOf(World.Seller, Versions, Method, Arguments).Status), Method + " 404");
			}
			CHECK_EQ(FAutoWorld::Listed(World.Admin, World.Automation)["name"], "Large orders"); // and nothing of it was done
			for (const char* const Model : {"studio.automation", Versions})
			{
				CHECK(On(World.Admin, Model, "create", {{"values", FJsonDoc::object()}}).Status != 200); // by their methods alone
				CHECK(On(World.Admin, Model, "write", {{"ids", {1}}, {"values", FJsonDoc::object()}}).Status != 200);
			}
		});

		Run("studio automations: an administrator of another company finds nothing of them", []
		{
			const FAutoWorld World;
			CHECK_EQ(World.Published(Flow(List({SetTo("a", "note", "x")}))), std::string());
			FAutoWorld::MoveAway("ada");
			CHECK(FAutoWorld::Listed(World.Ada, World.Automation).is_null());
			for (const auto& [Method, Arguments] : std::vector<std::pair<std::string, std::vector<FJsonDoc>>>{{"steps_for_automation", {World.Automation}}, {"rename_automation", {World.Automation, "Mine"}}, {"switch_automation", {World.Automation, false}}, {"remove_automation", {World.Automation, "Large orders"}}, {"try_automation", {World.Automation, "{}", World.Own}}})
			{
				CHECK_EQ(FAutoWorld::Of(World.Ada, Method, Arguments).Error(), std::string(NotThere));
			}
			CHECK_EQ(CallOf(World.Ada, Versions, "work_on", {World.Automation}).Error(), std::string(NotThere));
			CHECK_EQ(CallOf(World.Ada, Versions, "content_of", {World.Automation, 1}).Error(), std::string(NotThere));
			for (const char* const Model : {"studio.automation", Versions})
			{
				const FRemote Seen = On(World.Ada, Model, "search_read");
				CHECK_EQ(Seen.Body["records"], FJsonDoc::array());
			}
			CHECK(FAutoWorld::Listed(World.Admin, World.Automation)["on"] == true);
		});

		Run("studio automations: nobody reads the draft of a colleague", []
		{
			const FAutoWorld World;
			CHECK_EQ(World.Drafted(Flow(List({Stop("mine")}))), std::string());
			CHECK(SaidIn(CallOf(World.Ada, Versions, "work_on", {World.Automation}))["draft"].is_null());
			const FRemote Seen = On(World.Ada, Versions, "search_read");
			CHECK_EQ(Seen.Body["records"], FJsonDoc::array());
		});

		Run("studio automations: they are about what one sees and people change, never about logins, roles, settings or letters", []
		{
			const FAutoWorld World;
			const FJsonDoc Startable = SaidIn(FAutoWorld::Of(World.Admin, "models_for_automations"));
			const auto Offers = [&](const char* Model)
			{ return std::ranges::find(Startable, FJsonDoc(Model)) != Startable.end(); };
			CHECK(Offers("sale.order") && Offers("res.partner"));
			AsSystem([&](FEnv& Env)
			{
				for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
				{
					const bool bClosed = Model->bAbstract || Model->bTransient || Model->bByCode || !Studio::IsOpenToFlows(Model->NameText);
					CHECK(!(bClosed && Offers(Model->NameText.c_str())));
				}
			});
			for (const char* const Model : {"res.users", "res.groups", "res.company", "ir.cron", "mail.mail", "studio.automation", "website", "website.page.version", "gone", ""})
			{
				CHECK(!Studio::IsOpenToFlows(Model) || !Offers(Model));
				CHECK_EQ(FAutoWorld::Of(World.Admin, "make_automation", {"Mine", Model}).Status, 422);
			}
			CHECK(Studio::IsOpenToFlows("website.visitor") && Studio::IsOpenToFlows("res.partner"));    // a name that only begins alike
			CHECK_EQ(FAutoWorld::Of(World.Ada, "make_automation", {"Mine", "sale.order"}).Status, 422); // she looks after the settings, and sells nothing
			// What she may read stays, also where its only window has a condition that is kept from her.
			KeepPartnersToSellers();
			const FJsonDoc Hers = SaidIn(FAutoWorld::Of(World.Ada, "models_for_automations"));
			CHECK(std::ranges::find(Hers, FJsonDoc("res.partner")) != Hers.end());
		});
	}

	void KeepingTests()
	{
		Run("studio automations: one is named in a line, renamed, and deleted with its name and all its versions", []
		{
			const FAutoWorld World;
			for (const char* const Name : {"", "   ", "two\nlines"})
			{
				CHECK_EQ(FAutoWorld::Of(World.Admin, "make_automation", {Name, "sale.order"}).Status, 422);
				CHECK_EQ(FAutoWorld::Of(World.Admin, "rename_automation", {World.Automation, Name}).Status, 422);
			}
			CHECK_EQ(FAutoWorld::Of(World.Admin, "make_automation", {std::string(61, 'x'), "sale.order"}).Status, 422);
			CHECK_EQ(FAutoWorld::Of(World.Admin, "rename_automation", {World.Automation, std::string(60, 'x')}).Error(), std::string());
			CHECK_EQ(FAutoWorld::Listed(World.Ada, World.Automation)["name"], std::string(60, 'x'));
			CHECK_EQ(World.Published(Flow(List({SetTo("a", "note", "x")}))), std::string());
			CHECK_EQ(FAutoWorld::Of(World.Admin, "remove_automation", {World.Automation, "Large orders"}).Status, 422);
			CHECK_EQ(CountOf(Versions), 1);
			CHECK_EQ(FAutoWorld::Of(World.Ada, "remove_automation", {World.Automation, std::string(60, 'x')}).Error(), std::string());
			CHECK_EQ(CountOf(Versions) + CountOf("studio.automation"), 0);
			CHECK_EQ(FAutoWorld::Of(World.Admin, "rename_automation", {World.Automation, "Back"}).Error(), std::string(NotThere));
		});

		Run("studio automations: publishing switches one on, with the rights of whoever published it, and they alone switch it on again", []
		{
			const FAutoWorld World;
			CHECK_EQ(FAutoWorld::Of(World.Admin, "switch_automation", {World.Automation, true}).Error(), std::string("Publish it first."));
			const FJsonDoc Before = FAutoWorld::Listed(World.Admin, World.Automation);
			CHECK(Before["on"] == false && Before["published"] == 0 && Before["mine"] == false && Before["owner"] == "" && Before["there"] == true);
			CHECK_EQ(World.Published(Flow(List({SetTo("a", "note", "x")}))), std::string());
			const FJsonDoc Now = FAutoWorld::Listed(World.Ada, World.Automation);
			CHECK(Now["on"] == true && Now["published"] == 1 && Now["mine"] == false && Now["owner"] == World.AdminName);
			CHECK_EQ(FAutoWorld::Of(World.Ada, "switch_automation", {World.Automation, false}).Error(), std::string());
			CHECK_EQ(FAutoWorld::Of(World.Ada, "switch_automation", {World.Automation, true}).Status, 422);
			CHECK_EQ(World.Published(Flow(List({SetTo("a", "note", "y")}))), std::string());
			const FJsonDoc Off = FAutoWorld::Listed(World.Admin, World.Automation);
			CHECK(Off["on"] == false && Off["published"] == 2 && Off["mine"] == true); // who switched it off is not overruled
			CHECK_EQ(FAutoWorld::Of(World.Admin, "switch_automation", {World.Automation, true}).Error(), std::string());
			CHECK(FAutoWorld::Listed(World.Admin, World.Automation)["on"] == true);
		});

		Run("studio automations: two hundred can be switched on, and not one more", []
		{
			const FAutoWorld World;
			AsSystem([&](FEnv& Env)
			{
				for (int Nth = 0; Nth < 199; ++Nth)
				{
					Base::Create(Env["studio.automation"], Env.Vals({{"name", "another"}, {"model", "sale.order"}, {"company_id", FValue::Ref(World.Company)}, {"is_on", true}}));
				}
				Env.Commit();
			});
			const FJsonDoc Content = Flow(List({SetTo("a", "note", "x")}));
			CHECK_EQ(World.Published(Content), std::string());
			CHECK_EQ(World.Published(Flow(List({SetTo("a", "note", "y")}))), std::string()); // it counts once
			CHECK(Has(PublishContent(World.Admin, Versions, World.Made("One more"), Content), "At most 200"));
		});
	}

	void CheckingTests()
	{
		Run("studio automations: what is published says all it needs", []
		{
			const FAutoWorld World;
			const FJsonDoc Seller = List({Named("user_id")});
			const auto Refuses = [&](const FJsonDoc& Steps, const char* Why)
			{
				CHECK_EQ(World.Drafted(Flow(Steps)), std::string());
				CHECK(Has(World.Published(Flow(Steps)), Why));
			};
			Refuses(FJsonDoc::array(), "Nothing happens yet");
			Refuses(List({Ask("a", FJsonDoc::array(), FJsonDoc::array(), FJsonDoc::array())}), "Step 1: Say what is asked.");
			Refuses(List({Stop("a"), SetTo("b", "note", "x")}), "Stop here");
			Refuses(List({Ask("a", Rule("amount", ">", 1), List({Stop("b"), Stop("c")}), FJsonDoc::array())}), "Stop here");
			Refuses(List({FJsonDoc{{"id", "a"}, {"do", "set"}, {"fields", FJsonDoc::array()}}}), "Say which field changes.");
			Refuses(List({Tell("a", FJsonDoc::array(), "x")}), "Say who is told.");
			Refuses(List({Tell("a", Seller, "  ")}), "Write what they are told.");
			Refuses(List({Tell("a", Seller, "{{gone}}")}), "names a field");
			Refuses(List({Tell("a", List({User(999999)}), "x")}), "is not there");
			Refuses(List({Tell("a", List({Named("partner_id")}), "x")}), "is not there");
			Refuses(List({Email("a", 0)}), "Choose the text");
			Refuses(List({FJsonDoc{{"id", "a"}, {"do", "email"}, {"to", {{"field", "user_id"}}}, {"template", World.Template}}}), "which contact");
			Refuses(List({SetTo("a", "note", "x"), Ask("b", Rule("gone", "=", 1), FJsonDoc::array(), FJsonDoc::array())}), "Step 2: This cannot be asked");
			CHECK_EQ(World.Published(Flow(List({Ask("a", Rule("total_amount", ">", 5), List({Tell("b", Seller, "Call {{partner_id.name}}")}), List({Email("c", World.Template), Stop("d")})), SetTo("e", "note", "x")}), Rule("state", "=", "draft"))), std::string());
		});

		Run("studio automations: a field becomes what it can hold, and the fields that are not a person's to change are not offered", []
		{
			const FAutoWorld World;
			const auto Becomes = [&](const char* Field, const FJsonDoc& Value)
			{ return World.Try(List({Set("a", Field, Value)})).Status == 200; };
			CHECK(Becomes("note", {{"is", nullptr}}) && Becomes("state", {{"is", "sale"}}) && Becomes("t_urgent", {{"is", false}}) && Becomes("user_id", {{"is", World.Sal}}) && Becomes("user_id", {{"owner", true}}));
			CHECK(Becomes("validity_date", {{"today", 36500}}) && Becomes("date_order", {{"today", -1}}) && Becomes("note", {{"field", "partner_id.name"}}) && Becomes("t_helper_id", {{"field", "user_id"}}) && Becomes("amount", {{"field", "total_amount"}}));
			CHECK(!Becomes("state", {{"is", "gone"}}) && !Becomes("date_order", {{"is", nullptr}}) && !Becomes("amount", {{"is", "much"}}) && !Becomes("validity_date", {{"is", "soon"}}) && !Becomes("user_id", {{"is", 999999}}) && !Becomes("t_urgent", {{"is", "yes"}}));
			CHECK(!Becomes("note", {{"today", 1}}) && !Becomes("partner_id", {{"owner", true}}) && !Becomes("partner_id", {{"field", "user_id"}}) && !Becomes("amount", {{"field", "name"}}) && !Becomes("note", {{"field", "line_ids"}}) && !Becomes("note", {{"field", ""}}));

			const FJsonDoc Offered = SaidIn(FAutoWorld::Of(World.Admin, "steps_for_automation", {World.Automation}));
			const FJsonDoc& Settable = Offered["settable"];
			const auto Offers = [&](const char* Field)
			{ return std::ranges::find(Settable, FJsonDoc(Field)) != Settable.end(); };
			CHECK(Offers("note") && Offers("state") && Offers("partner_id") && Offers("user_id"));
			for (const char* const Field : {"id", "company_id", "create_uid", "write_date", "total_amount", "amount_total", "partner_email", "line_ids", "gone"})
			{
				CHECK(!Offers(Field) && !Becomes(Field, {{"is", nullptr}}));
			}
			CHECK_EQ(Offered["steps"].size(), size_t{5});
			CHECK_EQ(Offered["templates"].size(), 3U); // two of Sales' own before it
			CHECK_EQ(Offered["templates"].back(), (FJsonDoc{{"id", World.Template}, {"name", "Thanks"}}));
			FJsonDoc Twice = SetTo("a", "note", "x");
			Twice["fields"].push_back(Twice["fields"][0]);
			CHECK(Has(World.Try(List({Twice})).Error(), "changed twice"));
		});

		Run("studio automations: the change of a field can start one, from and to what it can be", []
		{
			const FAutoWorld World;
			const auto Watches = [&](const FJsonDoc& Field, const FJsonDoc& From, const FJsonDoc& To)
			{
				FJsonDoc Content = StartingWith({{"on", "changed"}, {"field", Field}, {"from", From}, {"to", To}});
				Content["steps"] = Stops(1);
				return World.Published(Content).empty();
			};
			CHECK(Watches("", nullptr, nullptr));
			CHECK(Watches("state", nullptr, nullptr));
			CHECK(Watches("state", "draft", "sale"));
			CHECK(!Watches("", nullptr, "sale"));
			CHECK(!Watches("state", "gone", nullptr));
			CHECK(!Watches("state", nullptr, "gone"));
			CHECK(!Watches("gone", nullptr, nullptr));
			CHECK(!Watches("line_ids", nullptr, nullptr));
		});
	}

	void ReachTests()
	{
		Run("studio automations: a colleague is told only where their roles let them read such records at all", []
		{
			const FAutoWorld World;
			const auto Telling = [&](st_id Person)
			{ return List({Tell("a", List({User(Person)}), "x")}); };
			const auto IsRefused = [&]
			{ return World.Refused(World.Admin, Telling(World.Nia)) == "Step 1: nia may not see such records, so nothing would ever be said to them. Choose somebody else."; };
			// Nia holds a new role built on this one and nothing else; `Mode`: what a row of its own says of reading orders.
			const auto Holds = [&](st_id Below, const char* Mode)
			{
				st_id Role = 0;
				AsSystem([&](FEnv& Env)
				{
					Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "Of a test"}, {"implied_ids", FValue::Ids({Below})}})).Id();
					if (Mode != nullptr)
					{
						FAutoWorld::AddRow(Env, "sale.model_sale_order", Role, Mode);
					}
					Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids({Role})}}));
					Env.Commit();
				});
				return Role;
			};
			const st_id Salesman = Called("sale.group_sale_salesman");
			CHECK(IsRefused());
			CHECK(Has(World.Published(Flow(Telling(World.Nia))), "nia may not see such records"));
			CHECK_EQ(World.Refused(World.Admin, Telling(World.Sam)), std::string()); // some, though not this one
			Holds(Salesman, nullptr);
			CHECK_EQ(World.Refused(World.Admin, Telling(World.Nia)), std::string());
			const st_id TakesBack = Holds(Salesman, "remove");
			CHECK(IsRefused());
			Holds(TakesBack, nullptr);
			CHECK(IsRefused());
			const st_id Forbids = Holds(Salesman, "forbid");
			CHECK(IsRefused());
			Holds(Forbids, nullptr);
			CHECK(IsRefused());
			AsSystem([&](FEnv& Env)
			{
				FAutoWorld::AddRow(Env, "sale.model_sale_order", 0, "allow");
				Env.Commit();
			});
			CHECK(IsRefused()); // what is forbidden stays so
			FAutoWorld::Write("res.users", World.Nia, "group_ids", FValue::Ids(std::vector<st_id>()));
			CHECK_EQ(World.Refused(World.Admin, Telling(World.Nia)), std::string());
		});

		Run("studio automations: an email that would have a gap is refused, in whichever of its languages it is", []
		{
			const FAutoWorld World;
			FAutoWorld::LetAdaSell();
			const FJsonDoc Steps = List({Email("a", World.Template)});
			const auto IsRefused = [&](const Server::FHeaders& Who)
			{ return Has(World.Refused(Who, Steps), "Step 1: The email \"Thanks\" names a field that is not there"); };
			const auto Says = [&](const char* Body)
			{ FAutoWorld::Write("mail.template", World.Template, "body", Body); };
			// Further than a path of an automation goes, one that is worked out as it is read, a list, and two brackets that are none.
			Says("{{ partner_id.country_id.name }} {{amount_total}} {{line_ids}} {{partner_id}} {{");
			CHECK_EQ(World.Refused(World.Admin, Steps) + World.Refused(World.Ada, Steps), std::string());
			for (const char* const Kept : {"{{t_kept}}", "{{t_shelf_id}}", "{{t_shelf_id.name}}"})
			{
				Says(Kept);
				CHECK_EQ(World.Refused(World.Admin, Steps), std::string());
				CHECK(IsRefused(World.Ada));
			}
			Says("Hello");
			CHECK_EQ(World.Refused(World.Ada, Steps), std::string());
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["mail.template.other"], Env.Vals({{"template_id", FValue::Ref(World.Template)}, {"lang", "fr"}, {"body", "Bonjour {{t_kept}}"}}));
				Env.Commit();
			});
			CHECK_EQ(World.Refused(World.Admin, Steps), std::string());
			CHECK(IsRefused(World.Ada));
			PutRaw("mail_template", World.Template, "subject", "{{gone}}"); // as where its app has gone since
			CHECK(IsRefused(World.Admin));
			CHECK(Has(World.Published(Flow(Steps)), "names a field that is not there"));
		});

		Run("studio automations: an email whose text goes through more than eight records to a field is refused", []
		{
			const FAutoWorld World;
			const auto IsRefused = [&](int Links)
			{
				std::string Way = "{{partner_id.";
				for (int Nth = 1; Nth < Links; ++Nth)
				{
					Way += "parent_id.";
				}
				FAutoWorld::Write("mail.template", World.Template, "body", std::string_view(Way + "name}}"));
				return Has(World.Refused(World.Admin, List({Email("a", World.Template)})), "names a field that is not there");
			};
			CHECK(!IsRefused(8));
			CHECK(IsRefused(9));
		});

		Run("studio automations: a field becomes no record of a kind its maker may not read, and which step it is, is said", []
		{
			const FAutoWorld World;
			FAutoWorld::LetAdaSell();
			const auto Becomes = [&](st_id Shelf)
			{ return List({SetTo("a", "note", "x"), SetTo("b", "t_shelf_id", Shelf)}); };
			CHECK_EQ(World.Refused(World.Admin, Becomes(World.Shelf)), std::string());
			for (const st_id Shelf : {World.Shelf, st_id{999999}})
			{
				CHECK_EQ(World.Refused(World.Ada, Becomes(Shelf)), std::string("Step 2: One of the fields cannot become what is written here."));
			}
		});
	}

	void TryingTests()
	{
		Run("studio automations: a try goes the way the record goes, and says what each step would do", []
		{
			const FAutoWorld World;
			const FJsonDoc Steps = List({SetTo("first", "amount", 50), Ask("large", Rule("amount", ">", 10), List({SetTo("yes", "note", "large")}), List({SetTo("no", "note", "small")})), Set("then", "client", {{"is", 1}})});
			CHECK_EQ(World.Try(Steps).Status, 422); // the last names no field
			const FJsonDoc Told = World.Tried(List({Steps[0], Steps[1], SetTo("then", "state", "sale")}));
			CHECK(Told["starts"] == true && Told["trouble"].is_null());
			CHECK_EQ(Told["path"], FJsonDoc::parse(R"({"first": {"done": 1}, "large": {"yes": 1, "no": 0}, "yes": {"done": 1}, "then": {"done": 1}})"));
			CHECK_EQ(Fields(Told["said"][1]) + "; " + Fields(Told["said"][2]), std::string("note=large; state=Sales Order"));

			const FJsonDoc Small = World.Tried(List({Ask("large", Rule("amount", ">", 10), Stops(1), List({Stop("no")})), SetTo("never", "note", "x")}), 0, Rule("state", "=", "sale"));
			CHECK_EQ(Small["starts"], false); // it is tried all the same
			CHECK_EQ(Small["path"], FJsonDoc::parse(R"({"large": {"yes": 0, "no": 1}, "no": {"done": 1}})"));
		});

		Run("studio automations: a refusal ends a try at its step, and says why", []
		{
			const FAutoWorld World;
			const FJsonDoc Told = World.Tried(List({SetTo("a", "amount", 5), SetTo("b", "note", "never"), SetTo("c", "note", "x")}));
			CHECK_EQ(Told["path"], FJsonDoc::parse(R"({"a": {"done": 1}})"));
			CHECK_EQ(Told["trouble"], FJsonDoc::parse(R"({"step": "b", "why": "This note is refused."})"));
			CHECK_EQ(Told["said"].size(), size_t{1});
		});

		Run("studio automations: a colleague who may not see the record is not told, and each is told once", []
		{
			const FAutoWorld World;
			const FJsonDoc Told = World.Tried(List({Tell("a", List({User(World.Sam), Named("user_id"), User(World.Sal), Named("t_helper_id")}), "Call {{partner_id.name}} {{ not")}));
			CHECK_EQ(Told["said"][0]["people"], List({FJsonDoc{{"name", "sam"}, {"told", false}}, FJsonDoc{{"name", "sal"}, {"told", true}}, FJsonDoc{{"name", ""}, {"told", false}}}));
			CHECK_EQ(Told["said"][0]["text"], "Call Customer {{ not");
			CHECK_EQ(Told["path"]["a"], FJsonDoc::parse(R"({"done": 1})"));
			const FJsonDoc ToSam = World.Tried(List({Tell("a", List({User(World.Sam)}), "x")}));
			CHECK_EQ(ToSam["path"]["a"], FJsonDoc::parse(R"({"left": 1})"));
		});

		Run("studio automations: an email reads as it would be sent, and one to nobody is told to be left out", []
		{
			const FAutoWorld World;
			const FJsonDoc ToNobody = World.Tried(List({Email("a", World.Template)}));
			CHECK_EQ(ToNobody["path"]["a"], FJsonDoc::parse(R"({"left": 1})")); // the customer has no address
			FAutoWorld::Write("res.partner", World.Partner, "email", "customer@example.com");
			const FJsonDoc Told = World.Tried(List({Email("a", World.Template)}));
			CHECK_EQ(Told["path"]["a"], FJsonDoc::parse(R"({"done": 1})"));
			const FJsonDoc& Letter = Told["said"][0];
			CHECK(Letter["to"] == "Customer" && Letter["address"] == "customer@example.com" && Letter["subject"] == "Order O-own" && Letter["text"] == "Dear Customer");
		});

		Run("studio automations: nothing of a try is left, not even a number that would be missing", []
		{
			const FAutoWorld World;
			FAutoWorld::Write("res.partner", World.Partner, "email", "customer@example.com");
			const auto Left = [&]
			{
				std::string Out;
				for (const char* const Model : {"sale.order.message", "mail.notification", "mail.mail", "ir.job", "ir.sequence", "ir.attachment", "sale.order", "sale.order.activity"})
				{
					Out += std::to_string(CountOf(Model)) + " ";
				}
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Order = Env["sale.order"].Browse({World.Own});
					Out += std::string(Order.Get("note").AsStr()) + "|" + std::string(Order.Get("state").AsStr()) + "|" + std::to_string(Order.Get("write_date").AsDatetime().Micros);
				});
				return Out;
			};
			const std::string Before = Left();
			GNumbers->clear();
			const FJsonDoc Steps = List({SetTo("a", "note", "numbered"), SetTo("b", "state", "sale"), Tell("c", List({Named("user_id")}), "x"), Email("d", World.Template)});
			const FJsonDoc Told = World.Tried(Steps);
			CHECK(Told["trouble"].is_null());
			const std::string Tried = *GNumbers;
			CHECK_EQ(Left(), Before);
			// The numbers it was given are the next two, and they are the next two afterwards as well.
			FAutoWorld::Write("sale.order", World.Own, "note", "numbered");
			CHECK(!Tried.empty() && Tried.substr(0, Tried.find(' ')) != Tried.substr(Tried.find(' ') + 1));
			CHECK_EQ(*GNumbers, Tried);
		});
	}

	void TryingAsTests()
	{
		Run("studio automations: a try shows and changes only what the person could themselves", []
		{
			const FAutoWorld World;
			const FJsonDoc Harmless = List({SetTo("a", "note", "x")});
			// Ada sees no orders: she is told the same of this one as of one that is not there.
			CHECK_EQ(FAutoWorld::Of(World.Ada, "try_automation", {World.Automation, Flow(Harmless).dump(), World.Own}).Status, 422);
			CHECK_EQ(SaidOf(World.Try(Harmless, 999999), 999999), SaidOf(World.Try(Harmless, 888888), 888888));
			CHECK_EQ(World.Try(Harmless, 999999).Status, 404);

			// A field that is kept to a role is told of as one there is not.
			FAutoWorld::LetAdaSell();
			for (const FJsonDoc& Reading : {Rule("t_kept", ">", 1), Rule("gone", ">", 1)})
			{
				CHECK(Has(World.Refused(World.Ada, List({Ask("a", Reading, FJsonDoc::array(), FJsonDoc::array())})), "This cannot be asked"));
			}
		});

		Run("studio automations: the record is one of the company the automation is of", []
		{
			const FAutoWorld World;
			st_id Elsewhere = 0;
			st_id Order = 0;
			AsSystem([&](FEnv& Env)
			{
				Elsewhere = Base::Create(Env["res.company"], Env.Vals({{"name", "Elsewhere"}, {"currency_id", Env.Ref("base.main_company").Get("currency_id")}})).Id();
				Base::Write(Env["res.users"].Browse({World.AdminId}), Env.Vals({{"company_ids", FValue::Ids({World.Company, Elsewhere})}}));
				Order = Base::Create(Env["sale.order"], Env.Vals({{"name", "O-far"}, {"partner_id", FValue::Ref(World.Partner)}, {"company_id", FValue::Ref(Elsewhere)}})).Id();
				Env.Commit();
			});
			CHECK_EQ(World.Try(List({SetTo("a", "note", "x")}), Order).Status, 404);
			CHECK_EQ(World.Try(List({SetTo("a", "note", "x")})).Status, 200);
		});

		Run("studio automations: a record that a step takes out of sight ends the try there", []
		{
			const FAutoWorld World;
			AsSystem([&](FEnv& Env) { // the administrator sells, and sees their own orders alone
				const st_id Settings = Env.Ref("base.group_system").Id();
				const st_id Sells = Env.Ref("sale.group_sale_salesman").Id();
				Base::Write(Env["res.users"].Browse({World.AdminId}), Env.Vals({{"group_ids", FValue::Ids({Settings, Sells})}}));
				Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"user_id", FValue::Ref(World.AdminId)}}));
				Env.Commit();
			});
			const FJsonDoc Told = World.Tried(List({SetTo("a", "user_id", World.Sal), SetTo("b", "note", "x")}));
			CHECK_EQ(Told["trouble"]["step"], "a");
			CHECK_EQ(Told["path"], FJsonDoc::object());
		});
	}

	void AppsAutomationTestsEach()
	{
		ShapeTests();
		RightTests();
		KeepingTests();
		CheckingTests();
		ReachTests();
		TryingTests();
		TryingAsTests();
	}
} // namespace

extern const FArea AppsAutomationTests;
constinit const FArea AppsAutomationTests("studio automations", {&AppTauto}, AppsAutomationTestsEach);
