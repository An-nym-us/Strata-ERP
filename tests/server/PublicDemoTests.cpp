// The public demo (public_demo, 473): from the lists themselves, every request and every model there is, asked by a stranger, by
// somebody without rights and by the administrator. What is new is refused until it is named as open here and in the server.
#include "access/AgentLimits.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "access/PublicDemo.h"
#include "basics/Values.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "server/HttpEdge.h"
#include "server/PersonsShare.h"
#include "server/PublicDemo.h"
#include "server/ServerActions.h"
#include "server/ServerRoutes.h"
#include "server/ServerSettings.h"
#include "server/SessionHeaders.h"
#include "worlds/EveryWorld.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"
#include "worlds/SharePatience.h"

#include <base/models/ir_config_parameter.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	// This process is a public demo for as long as this lives.
	struct FAsDemo
	{
		FAsDemo() noexcept(false)
		{
			Core::GPublicDemo = true;
			Server::LimitDemoDisk(1024 * 1024);
		}
		~FAsDemo()
		{
			Core::GPublicDemo = false;
			TakeDown("putting the room of a demo back", []
			{ Server::LimitDemoDisk(2048); });
		}
		FAsDemo(const FAsDemo&) = delete;
		FAsDemo& operator=(const FAsDemo&) = delete;
		FAsDemo(FAsDemo&&) = delete;
		FAsDemo& operator=(FAsDemo&&) = delete;
	};

	constexpr FFixedText Refusal = R"({"error":{"message":"this is a public demo: that is switched off here, for everybody","name":"PublicDemo"}})";

	bool IsRefused(const FRemote& Answer)
	{
		return Answer.Status == 403 && Answer.Body == FJsonDoc::parse(Refusal);
	}

	const Core::FModelClass& ClassNamed(const std::string& Name)
	{
		const Host::FEnvPtr Handle = Host::NewEnv();
		return *std::ranges::find(Core::Owner(Handle.get())->ModelRegistry->AllModels(), Name, [](const auto& One)
		{ return One->NameText; })
		            ->get();
	}

	// A method as its model and its name: the model that brought it, whichever of those built on that one it is asked of.
	std::string WhoseMethod(const Core::FModelClass& Model, const std::string& Method)
	{
		const uint32_t Id = Core::MethodFind(Core::MakePermanentName(Method));
		const Core::FModelClass* Bringer = &Model;
		for (const Core::FNode& Node : Model.InheritanceOrder)
		{ // the ones built on come later, "base" last
			if ((Node.ModelClass != nullptr) && Node.ModelClass->Chains.Has(Id))
			{
				Bringer = Node.ModelClass;
			}
		}
		return Bringer->NameText + "." + Method;
	}

	st_id AdministratorId()
	{
		st_id Id = 0;
		AsSystem([&](FEnv& Env)
		{ Id = Env.Ref("base.user_admin").Id(); });
		return Id;
	}

	constexpr std::array<std::string_view, 12> Reading{{"count", "default_get", "exists", "export", "fields_get", "get_views", "linked_counts", "name_search", "read", "read_group", "search", "search_read"}};

	void RequestTests()
	{
		Run("public demo: only the requests named here are answered, the others alike for a stranger, a user and the administrator", []
		{
			const FOwnDatabase Own;
			const FLoginWorld World;
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const std::set<std::string> Open{"/api", "/api/actions/<id>", "/api/live", "/api/menus", "/api/models", "/api/models/<model>", "/api/models/<model>/call/<method>",
			                                 "/api/rpc", "/api/rpc/atomic", "/api/session", "/api/session/", "/api/session/login", "/api/session/logout", "/api/session/companies"}; // the third is the second, with nothing after it
			const std::set<std::string> OpenToRead{"/api/files/<id>", "/api/files/<id>/<what>", "/api/files"};
			FStrings All = Server::Paths();
			for (const char* Deletes : {"/api/apps/<app>/uninstall", "/api/apps/<app>/kept", "/api/apps/<app>/delete_kept"})
			{
				CHECK_EQ(std::ranges::count(All, Deletes), 1);
			}
			All.insert(All.end(), {"/api/added-later", "/api/session/", "/api/session/added-later", "/api/session/login/added-later", "/api/studio", "//api//apps/sale/uninstall"});
			const FAsDemo Demo;
			int Refused = 0;
			for (const std::string& Named : All)
			{
				std::string Path = Named;
				for (const auto& [What, With] : std::map<std::string, std::string>{{"<model>", "res.partner"}, {"<id>", "1"}, {"<app>", "sale"}, {"<what>", "small"}, {"<method>", "display_name"}})
				{
					if (const size_t At = Path.find(What); At != std::string::npos)
					{
						Path.replace(At, What.size(), With);
					}
				}
				for (const std::string Method : {"GET", "POST", "DELETE"})
				{
					if (Named == "/api/session/logout")
					{
						continue; // it would end the sessions asked with; below
					}
					const bool bOpen = Open.contains(Named) || Named.starts_with("/api/models/<model>/") || (Method == "GET" && OpenToRead.contains(Named));
					for (const auto& [Who, Headers] : std::map<std::string, Server::FHeaders>{{"a stranger", {}}, {"nia", Nia}, {"admin", Admin}})
					{
						const FRemote Got = AskAs(Headers, Method.c_str(), Path, Method == "GET" ? FJsonDoc() : FJsonDoc::object());
						const bool bImport = Named == "/api/models/<model>/import" && Method == "POST" && Who == "admin";
						Everything::Hold(IsRefused(Got) == (!bOpen || bImport), std::string(Method).append(" ").append(Path), std::string(Who).append(" was answered ").append(std::to_string(Got.Status)).append(" ").append(Got.Body.dump()));
						Refused += IsRefused(Got) ? 1 : 0;
					}
				}
			}
			CHECK(Refused > 300);
			CHECK_EQ(AskAs(Admin, "POST", "/api/session/logout", FJsonDoc::object()).Status, 200);
		});

		Run("public demo: beside /api, what apps answer is looked at and never written to", []
		{
			const auto Refused = [](const char* Method, const char* Path)
			{ return Server::RefusedInPublicDemo(Method, Server::SplitPath(Path)).has_value(); };
			CHECK(!Refused("POST", "/api/apps/sale/install")); // it is none
			const FAsDemo Demo;
			CHECK(Refused("POST", "/api/apps/sale/install") && Refused("POST", "/") && Refused("POST", "/site/page"));
			CHECK(!Refused("GET", "/") && !Refused("GET", "/site/page") && !Refused("POST", "/open/rating/abc"));
		});

		Run("public demo: a request brings one megabyte at the most, and none counts as from the server's own computer", []
		{
			const FOwnDatabase Own;
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const Server::FHeaders AtServer{{"remote-address", "127.0.0.1"}, {"host-name", "localhost"}};
			const Server::Session::FSentHeaders Here(AtServer);
			CHECK(Here.IsFromHere());
			const FAsDemo Demo;
			CHECK(!Here.IsFromHere());
			Server::FServer Http;
			std::string ErrorText;
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			const auto Sized = [&](size_t Bytes)
			{ return Server::Request("127.0.0.1", Http.Port(), "POST", "/api/models/res.partner/search", BlankQuestion(Bytes), Admin).Status; };
			CHECK_EQ(Sized(size_t{1024} * 1024), 200);
			CHECK_EQ(Sized((size_t{1024} * 1024) + 1), 413);
		});
	}

	// Every visitor has the same login: whoever counts by user counts all of them as one.
	void VisitorTests()
	{
		Run("public demo: one visitor who has all that one person may have keeps no other out, though both have the same login", []
		{
			const FOwnDatabase Own;
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const st_id Id = AdministratorId();
			const auto From = [&](const std::string& Address)
			{
				Server::FHeaders Out = Admin;
				Out.emplace_back(Server::RemoteAddress, Address);
				return Out;
			};
			const Server::FHeaders One = From("203.0.113.7");
			const Server::FHeaders Other = From("203.0.113.8");
			CHECK(Server::PersonsHolder(Id, One) == Core::FTurnHolder(Id) && Server::HolderKnownAs(Id, One) == Core::FTurnHolder(Id)); // elsewhere a person is one wherever they are
			const FAsDemo Demo;
			const Core::FTurnHolder Theirs = Server::PersonsHolder(Id, One);
			CHECK(!(Theirs == Server::PersonsHolder(Id, Other)) && !(Theirs == Server::PersonsHolder(Id + 1, One)) && Server::PersonsHolder(0, One).Number == 0);
			CHECK(Server::PersonsHolder(Id, From("2001:db8::1")) == Server::PersonsHolder(Id, From("2001:db8::ffff:2")) && Theirs.Group == Server::StrangerOf(One).Group);
			const auto Look = [](const Server::FHeaders& Who, const char* Method, const char* Path)
			{ return Server::Handle(Method, Path, "{}", Who).Status; };
			const FSharePatience Short(20);
			for (const auto& [Turns, Most] : {std::pair(&Server::PersonsTurns(), Server::PersonsShare()), std::pair(&Server::SendingTurns(), Server::MostSentToOne + Server::PersonsShare())})
			{
				const FTurnsTaken Taken(*Turns, Theirs, Most);
				CHECK_EQ(Look(One, "POST", "/api/models/res.partner/search"), 503);
				CHECK_EQ(Look(Other, "POST", "/api/models/res.partner/search"), 200);
			}
			{
				const FTurnsTaken Taken(Server::SessionTurns(), Theirs, Server::MostSessionOfOne);
				CHECK_EQ(Look(One, "GET", "/api/session"), 503);
				CHECK_EQ(Look(Other, "GET", "/api/session"), 200);
			}
			const std::shared_ptr<Server::IAnswers> Answers = Server::AnswersOfThisServer(); // what a front door is told, too
			CHECK(Answers->WhoSends("/api", One) == Theirs.Number && Answers->WhoSends("/api", Other) == Server::PersonsHolder(Id, Other).Number && Answers->WhoSends("/api", {}) == 0);
			std::vector<Server::FHeldTurn> Held;
			for (int Network = 1; Network < 10'000; ++Network)
			{ // one with any number of networks is not any number of visitors
				Server::FHeldTurn Turn = Server::TakeTurn(Server::PersonsTurns(), Server::PersonsHolder(Id, From(std::format("2001:db8:5:{:x}::1", Network))), Server::EWhenFull::GoWithout);
				if (!Turn)
				{
					break;
				}
				Held.push_back(std::move(Turn));
			}
			CHECK_EQ(static_cast<int>(Held.size()), 2 * Server::PersonsShare());
			CHECK_EQ(Look(From("2001:db8:6::1"), "POST", "/api/models/res.partner/search"), 200);
		});

		Run("public demo: large bodies are read of each visitor apart, and of one with many networks no more than of two", []
		{
			const FOwnDatabase Own;
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const st_id Id = AdministratorId();
			const FAsDemo Demo;
			const FSharePatience Short(20);
			Server::FServer Http;
			std::string ErrorText;
			Http.TrustProxies({"127.0.0.1"});
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			const auto Send = [&](const std::string& Address)
			{
				Server::FHeaders Who = Admin;
				Who.emplace_back("X-Forwarded-For", Address);
				return Server::Request("127.0.0.1", Http.Port(), "POST", "/api/models/res.partner/search", "{}" + std::string(70'000, ' '), Who).Status;
			};
			const auto Taken = [&](const std::string& Address)
			{ return std::make_unique<FTurnsTaken>(Server::ReadingTurns(), Server::PersonsHolder(Id, {{Server::RemoteAddress, Address}}), Server::MostReadOfOne); };
			const auto One = Taken("203.0.113.7");
			const auto First = Taken("2001:db8:5:1::1");
			const auto Second = Taken("2001:db8:5:2::1");
			CHECK(Send("203.0.113.7") == 503 && Send("203.0.113.8") == 200);
			CHECK(Send("2001:db8:5:3::1") == 503 && Send("2001:db8:6::1") == 200);
			Http.Stop();
		});
	}

	void RecordTests()
	{
		Run("public demo: what base and secrets are made of is only read, whichever way the administrator asks", []
		{
			const FOwnDatabase Own;
			const FLoginWorld World(true, {"sale", "mail", "helpdesk"});
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const std::set<std::string> OpenOfBase{"res.partner", "ir.filters", "res.users.settings"};
			std::set<std::string> Closed;
			const std::vector<Everything::FModelFacts> Models = Everything::EveryModel();
			const FAsDemo Demo;
			for (const Everything::FModelFacts& Model : Models)
			{
				const Core::FModelClass& Class = ClassNamed(Model.Name);
				const bool bClosed = Core::IsClosedInPublicDemo(Class);
				const bool bThere = On(Admin, Model.Name, "fields_get").Status == 200;
				if (Core::AppOf(&Class) == "base")
				{
					Everything::Hold(bClosed != OpenOfBase.contains(Model.Name), Model.Name, "is a model of base that this test does not name");
				}
				if (bClosed)
				{
					Closed.insert(Model.Name);
				}
				if (!bThere)
				{
					continue;
				}
				FStrings Actions = Server::BuiltIn();
				Actions.insert(Actions.end(), {"call/write", "call/no_such_method"});
				for (const std::string& Action : Actions)
				{
					const bool bReads = std::ranges::find(Reading, Action) != Reading.end();
					const FRemote Got = On(Admin, Model.Name, Action, {{"ids", FJsonDoc::array()}});
					Everything::Hold(IsRefused(Got) == ((bClosed && !bReads) || Action == "import"), Model.Name + "/" + Action, "was answered " + std::to_string(Got.Status) + " " + Got.Body.dump());
				}
				if (bClosed)
				{ // the screens offer nothing of it, and code that works for the administrator may not either
					const FJsonDoc May = On(Admin, Model.Name, "get_views").Body.value("may", FJsonDoc::object());
					Everything::Hold(May == FJsonDoc{{"create", false}, {"write", false}, {"unlink", false}}, Model.Name, "is offered to be changed: " + May.dump());
				}
			}
			for (const char* Name : {"ir.config_parameter", "ir.cron", "ir.mail_server", "fetchmail.server", "mail.provider", "mail.mailbox", "ir.printer", "ir.certificate", "ir.model.access", "ir.rule", "ir.ui.view", "ir.actions.server", "res.groups", "res.users", "ir.attachment"})
			{
				Everything::Hold(Closed.contains(Name), Name, "is open");
			}
			for (const char* Name : {"sale.order", "helpdesk.ticket", "mail.message", "helpdesk.team"})
			{
				Everything::Hold(!Closed.contains(Name), Name, "is closed");
			}
			for (const std::string& Action : Server::BuiltIn())
			{ // the settings hold no records, so they are not among the models above
				const bool bReads = std::ranges::find(Reading, Action) != Reading.end();
				Everything::Hold(IsRefused(On(Admin, "res.config.settings", Action, {{"values", {{"unsaved_files_mb", 1}}}})) != bReads, Action, "of the settings is answered otherwise");
			}
		});

		Run("public demo: the other ways to ask are refused as well, and the work of an app goes on", []
		{
			const FOwnDatabase Own;
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FJsonDoc Values{{"key", "web.base.url"}, {"value", "https://elsewhere.example"}};
			const auto Rpc = [&](const std::string& Method, const FJsonDoc& Params)
			{ return AskAs(Admin, "POST", "/api/rpc", {{"jsonrpc", "2.0"}, {"id", 1}, {"method", Method}, {"params", Params}}).Body; };
			CHECK(Rpc("ir.config_parameter.create", {{"values", Values}}).contains("result"));
			const FAsDemo Demo;
			CHECK(Has(Rpc("ir.config_parameter.create", {{"values", Values}}).dump(), "public demo"));
			CHECK(Has(Rpc("res.partner.print", {{"ids", {World.Partner}}, {"document", 1}, {"printer", 1}}).dump(), "public demo"));
			CHECK(!Has(Rpc("res.partner.print", {{"ids", {World.Partner}}, {"document", 1}}).dump(), "public demo"));
			{ // an app's own code, as the administrator, on a model that is only read
				auto Handle = Host::NewEnvAs(AdministratorId());
				const FEnv Env(Handle.get());
				CHECK_ERROR("you may not create", Base::Create(Env["ir.config_parameter"], Env.Vals({{"key", "a"}, {"value", "b"}})));
				CHECK_ERROR("you may not write", Env.SetSetting("unsaved_files_mb", 100000));
			}
			const FRemote Made = On(Admin, "res.partner", "create", {{"values", {{"name", "A visitor's"}}}});
			CHECK_EQ(Made.Status, 200);
		});

		Run("public demo: the methods open to everybody are those that were looked at, and none that fills the disk by itself", []
		{
			const FOwnDatabase Own;
			const FLoginWorld World(true, {"contacts", "helpdesk", "loyalty", "mail", "project", "project_demo", "purchase", "resource", "sale", "stock", "studio", "website"});
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			// A demo has every part of the warehouse switched on: what is off is described to nobody, and its methods would not be looked at.
			const FJsonDoc AllOn{{"group_stock_multi_locations", true}, {"group_stock_picking_batch", true}, {"group_stock_production_lot", true}, {"group_tracking_lot", true}, {"group_uom", true}};
			CHECK_EQ(On(Admin, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({AllOn})}}).Status, 200);
			std::set<std::string> Models;
			std::set<std::string> Open;
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				for (const auto& Model : Core::Owner(Handle.get())->ModelRegistry->AllModels())
				{
					if (!Core::IsClosedInPublicDemo(*Model))
					{
						Models.insert(Model->NameText); // the abstract ones too: a method runs without a record as well
					}
				}
			}
			for (const std::string& Model : Models)
			{
				const FJsonDoc Described = AskAs(Admin, "GET", "/api/models/" + Model).Body;
				for (const FJsonDoc& Method : Described.value("methods", FJsonDoc::array()))
				{
					if (Method["remote"] == true)
					{
						Open.insert(WhoseMethod(ClassNamed(Model), Method["name"]));
					}
				}
			}
			// review: none of these connects to anything, writes a file or changes a setting of the server's: letters are kept and not
			// sent (it is silent), set_values is of a person's own look, the two that fill are refused below, and what the warehouse's make is
			// bounded by what a request may write. A new one is read
			// before it is named here, also one whose name another model has already. What an app writes anew of a method that is named
			// (its own create, or message_post of its model) is not seen here.
			const FStrings LookedAt{"base.copy", "base.create", "base.default_get", "base.display_name", "base.get_view", "base.name_search", "base.onchange", "base.search", "base.search_count", "base.unlink", "base.write", "helpdesk.ticket.assign_to_me", "ir.filters.get_filters", "loyalty.card.loyalty_compute_label", "mail.activity.action_feedback", "mail.notification.inbox", "mail.notification.mark_all_read", "mail.notification.mark_read", "mail.notification.systray", "mail.thread.mention_suggestions", "mail.thread.message_delete", "mail.thread.message_post", "mail.thread.message_recipients", "mail.thread.message_retry", "mail.thread.message_send", "mail.thread.message_subscribe", "mail.thread.message_text", "mail.thread.message_undo", "mail.thread.message_unsubscribe", "mail.thread.message_update", "product.product.action_open_labels", "product.product.action_product_forecast_report", "product.product.action_update_quantity_on_hand", "product.product.action_view_related_putaway_rules", "product.replenish.launch_replenishment", "project.project.action_plan_anew", "project.project.fill_tasks", "project.project.fill_ten_thousand", "purchase.order.action_acknowledge", "purchase.order.action_mark_sent", "purchase.order.action_merge_requests", "purchase.order.action_view_picking", "purchase.order.button_approve", "purchase.order.button_cancel", "purchase.order.button_confirm", "purchase.order.button_draft", "purchase.order.button_lock", "purchase.order.button_unlock", "purchase.order.catalog_cards", "purchase.order.catalog_put", "res.partner.action_new_order", "res.partner.greeting", "res.users.settings.set_values", "sale.order.action_cancel", "sale.order.action_draft", "sale.order.action_lock", "sale.order.action_quotation_sent", "sale.order.action_unlock", "sale.order.catalog_cards", "sale.order.catalog_put", "sale.order.confirm", "sale.order.discount.action_apply_discount", "sale.order.sale_compute_to_pay", "sale.order.sale_compute_total", "sale.order.sale_default_date", "sale.order.sale_default_user", "sale.order.total", "stock.add.to.wave.action_add", "stock.at.date.action_count", "stock.backorder.confirmation.process", "stock.backorder.confirmation.process_cancel_backorder", "stock.change.product.qty.change_product_qty", "stock.correction.action_validate", "stock.correction.action_validate_as_counted", "stock.correction.action_validate_with_stock", "stock.count.action_approve", "stock.count.action_cancel", "stock.count.action_finish", "stock.count.action_send_back", "stock.count.action_start", "stock.count.action_zero_rest", "stock.count.line.action_as_expected", "stock.count.line.action_count_again", "stock.count.line.action_none_here", "stock.count.line.action_one_more", "stock.forecast.action_forecast", "stock.move.action_number_lines", "stock.move.line.action_open_wave", "stock.move.line.action_put_in_pack", "stock.move.line.action_take_out_and_pack_on", "stock.move.line.action_take_out_of_pack", "stock.orderpoint.snooze.action_snooze", "stock.package.action_put_in_pack", "stock.package.unpack", "stock.picking.action_ask_approval", "stock.picking.action_assign", "stock.picking.action_cancel", "stock.picking.action_confirm", "stock.picking.action_next_transfer", "stock.picking.action_number_lines", "stock.picking.action_open_labels", "stock.picking.action_open_packing", "stock.picking.action_put_in_batch", "stock.picking.action_put_in_pack", "stock.picking.action_send_approval_back", "stock.picking.action_split_transfer", "stock.picking.action_validate", "stock.picking.action_view_purchase", "stock.picking.action_view_sale", "stock.picking.batch.action_assign", "stock.picking.batch.action_call_off", "stock.picking.batch.action_done", "stock.picking.batch.action_merge", "stock.picking.batch.action_start", "stock.picking.batch.line.action_pick_all", "stock.picking.batch.line.action_pick_none", "stock.picking.batch.line.action_stop_lines", "stock.picking.button_validate", "stock.picking.do_unreserve", "stock.picking.type.action_make_batches", "stock.put.in.pack.action_look_for", "stock.put.in.pack.action_pack", "stock.put.in.pack.action_pack_and_go_on", "stock.quant.action_request_count", "stock.quant.action_set_quantity", "stock.quant.action_stock_quant_relocate", "stock.quant.relocate.action_relocate_quants", "stock.replenishment.info.action_save", "stock.return.picking.action_create_exchanges", "stock.return.picking.action_create_returns", "stock.return.picking.action_return_all", "stock.scrap.action_validate", "stock.warehouse.orderpoint.action_open_orderpoints", "stock.warehouse.orderpoint.action_replenish", "stock.warehouse.orderpoint.action_replenish_auto", "stock.warehouse.orderpoint.action_replenishment_info", "stock.warehouse.orderpoint.open_snooze", "studio.screen.button_choices", "studio.screen.fitting", "studio.screen.look", "studio.screen.roles", "studio.version.content_of", "studio.version.drop_draft", "studio.version.keep_draft", "studio.version.publish", "studio.version.work_on", "website.message.make_contact"};
			CHECK_EQ(FStrings(Open.begin(), Open.end()), LookedAt);
			CHECK(!Models.contains("website.page"));                                      // what strangers are shown
			CHECK(Models.contains("stock.location") && Models.contains("stock.package")); // trees: their paths, which nobody is shown, are no secrets of theirs
			const st_id Project = On(Admin, "project.project", "create", {{"values", {{"name", "One"}}}}).Body.at("id");
			st_id Projects = 0;
			AsSystem([&](FEnv& Env)
			{ Projects = Base::Search(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "project.project"}}).Id(); });
			const st_id Bound = On(Admin, "ir.actions.server", "create", {{"values", {{"name", "Fill"}, {"model_id", Projects}, {"state", "method"}, {"method", "fill_ten_thousand"}}}}).Body.at("id");
			const auto Tasks = [&]
			{ return On(Admin, "project.task", "count").Body.at("count").get<int64_t>(); };
			const int64_t Before = Tasks();
			const FAsDemo Demo;
			const auto RefusedFilling = [&](const FRemote& Got)
			{ return IsRefused(Got) && Tasks() == Before; };
			CHECK(RefusedFilling(On(Admin, "project.project", "call/fill_tasks", {{"ids", {Project}}, {"args", {1}}})));
			CHECK(RefusedFilling(On(Admin, "project.project", "call/fill_ten_thousand", {{"ids", {Project}}})));
			CHECK(RefusedFilling(On(Admin, "project.project", "run_action", {{"ids", {Project}}, {"action", Bound}})));
			CHECK(Has(AskAs(Admin, "POST", "/api/rpc", {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "project.project.fill_tasks"}, {"params", {{"ids", {Project}}, {"args", {1}}}}}).Body.dump(), "public demo"));
			CHECK_EQ(Tasks(), Before);
			CHECK(IsRefused(On(Admin, "website.page.version", "call/publish", {{"args", {1, "", 0}}})) && IsRefused(On(Admin, "website.version", "call/publish", {{"args", {1, "", 0}}})));
			CHECK(IsRefused(On(Admin, "website.page", "call/make_front_page", {{"ids", {1}}})) && IsRefused(On(Admin, "website.page", "write", {{"ids", {1}}, {"values", {{"is_published", true}}}})));
			st_id Screen = 0;
			AsSystem([&](FEnv& Env)
			{ Screen = Env.Ref("contacts.view_partner_form").Id(); });
			for (const auto& [Method, Args] : std::vector<std::pair<const char*, FJsonDoc>>{{"look", {Screen, "[]"}}, {"fitting", {Screen, "[]"}}, {"keep_draft", {Screen, "[]", 0, ""}}, {"work_on", {Screen}}, {"publish", {Screen, "", 0}}})
			{ // screens are the demo's: nothing an arranger sends is even read
				CHECK_EQ(Method + std::string(" ") + std::to_string(On(Admin, "studio.screen", std::string("call/") + Method, {{"args", Args}}).Status), Method + std::string(" 403"));
			}
			CHECK_EQ(On(Admin, "studio.screen", "call/button_choices", {{"args", {Screen}}}).Status, 403);
			CHECK_EQ(On(Admin, "project.project", "call/message_post", {{"ids", {Project}}, {"args", {"Hello", "comment", FJsonDoc::array()}}}).Status, 200); // the others go on
			CHECK_EQ(On(Admin, "product.category", "create", {{"values", {{"name", "A visitor's"}}}}).Error(), "");                                           // and a tree, whose parent_path nobody is sent, is no secret
		});

		Run("public demo: the administrator's login changes no setting, lists no apps by another way, and shows nobody else's visits", []
		{
			const FOwnDatabase Own;
			const FLoginWorld World;
			const auto Address = []
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{ Out = Cast<FIrConfigParameter>(Env["ir.config_parameter"]).GetParam("web.base.url", ""); });
				return Out;
			};
			const auto LogInAt = [](const char* Page)
			{
				const FJsonDoc Said{{"login", "admin"}, {"password", AdminPw}};
				return Server::Handle("POST", "/api/session/login", Said.dump(), {{Server::PageAddress, Page}}).Status;
			};
			CHECK(LogInAt("https://erp.example") == 200 && Address() == "https://erp.example");
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const FAsDemo Demo;
			CHECK(LogInAt("https://evil.example") == 200 && Address() == "https://erp.example");
			const auto Rpc = [](const Server::FHeaders& Who, const char* Method)
			{ return AskAs(Who, "POST", "/api/rpc", {{"jsonrpc", "2.0"}, {"id", 1}, {"method", Method}}).Body; };
			CHECK(Rpc(Admin, "apps") == Rpc(Nia, "apps") && Has(Rpc(Nia, "apps").dump(), "public demo"));
			CHECK(Rpc(Admin, "models").contains("result"));
			// Every visitor has the same login: where the others came from is theirs.
			for (const char* Action : {"search", "read", "search_read", "export", "count"})
			{
				const FRemote Got = On(Admin, "res.users.session", Action, {{"ids", {1}}, {"fields", {"address"}}});
				Everything::Hold(Got.Status >= 400 && Got.Status < 500, Action, Got.Body.dump());
			}
		});

		Run("public demo: what the server wrote for whoever runs it is nobody's to read, the administrator's least of all", []
		{
			const FOwnDatabase Own;
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			Host::NoteForOperator("server", "a folder", "C:/secret/folder could not be opened");
			st_id Job = 0;
			AsSystem([&](FEnv& Env)
			{
				Job = Base::Create(Env["ir.job"], Env.Vals({{"name", "Failed"}, {"model_name", "res.partner"}, {"method_name", "none"}, {"state", "failed"}, {"user_id", FValue::Ref(Administrator())}, {"problem", "C:/secret/folder"}})).Id();
				Base::Write(Base::Search(Env["ir.cron"], FDomain().Limit(1)), Env.Vals({{"last_error", "C:/secret/folder"}}));
				Env.Commit();
			});
			// Every way to a value: read, searched for, grouped by, exported, and asked for with all others.
			const auto Tells = [&]
			{
				int Told = 0;
				for (const auto& [Model, Field] : std::map<std::string, std::string>{{"ir.notice", "name"}, {"ir.job", "problem"}, {"ir.cron", "last_error"}})
				{
					const FJsonDoc Like = FJsonDoc::array({FJsonDoc::array({Field, "like", "secret"})});
					for (const FRemote& Got : {On(Admin, Model, "search_read", {{"fields", {Field}}}), On(Admin, Model, "search_read"), On(Admin, Model, "search", {{"domain", Like}, {"fields", {"id"}}}),
					                           On(Admin, Model, "read_group", {{"groupby", {Field}}}), On(Admin, Model, "count", {{"domain", Like}}), On(Admin, Model, "fields_get")})
					{
						const bool bTold = Got.Status == 200 && (Has(Got.Body.dump(), "secret") || Got.Body.value("count", 0) > 0 || Got.Body.contains(Field) || Got.Body.value("fields", FJsonDoc::object()).contains(Field));
						Told += bTold ? 1 : 0;
					}
				}
				return Told;
			};
			CHECK(Tells() > 9);
			const FAsDemo Demo;
			CHECK_EQ(Tells(), 0);
			CHECK_EQ(On(Admin, "ir.job", "read", {{"ids", {Job}}, {"fields", {"name"}}}).Status, 200); // the job itself is theirs to see
			CHECK(!Has(AskAs(Admin, "GET", "/api/menus").Body.dump(), "Notices"));
		});

		Run("public demo: a closed record is not made or changed through one that is open", []
		{
			const FOwnDatabase Own;
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const auto WithUser = [&](const char* Login)
			{ return On(Admin, "res.partner", "create", {{"values", {{"name", Login}, {"user_ids", FJsonDoc::array({FJsonDoc::array({0, 0, {{"name", Login}, {"login", Login}}})})}}}}); };
			const auto IsThere = [](const char* Login)
			{
				bool bThere = false;
				AsSystem([&](FEnv& Env)
				{ bThere = !Base::Search(Env["res.users"], FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = Login}}).IsEmpty(); });
				return bThere;
			};
			CHECK_EQ(WithUser("before").Error(), "");
			CHECK(IsThere("before"));
			const FAsDemo Demo;
			CHECK(WithUser("during").Status >= 400 && !IsThere("during"));
		});

		Run("public demo: it is silent, whatever the settings say", []
		{
			const FOwnDatabase Own;
			const FLoginWorld World;
			const auto IsSilent = []
			{
				bool bSilent = false;
				AsSystem([&](FEnv& Env)
				{ bSilent = Env.Setting("database_silent").AsBool(); });
				return bSilent;
			};
			const auto LargestUnsaved = []
			{
				int64_t Megabytes = 0;
				AsSystem([&](FEnv& Env)
				{ Megabytes = Env.Setting("unsaved_files_mb").AsInt(); });
				return Megabytes;
			};
			const int64_t Before = LargestUnsaved();
			CHECK(!IsSilent() && Before > 1);
			const FAsDemo Demo;
			CHECK(IsSilent() && LargestUnsaved() == Before); // the other settings are what they were
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			CHECK_EQ(AskAs(Admin, "GET", "/api/session").Body.at("silent"), true);
			CHECK_EQ(On(Admin, "res.config.settings", "default_get").Body.at("values").at("database_silent"), FJsonDoc(true)); // a yes, as the screen draws one
		});
	}

	void StartTests()
	{
		Run("public demo: a server says each point of its settings that is still open", []
		{
			Server::FServerSettings Good;
			Good.MemoryMb = 512;
			Good.TrustedProxies = {"127.0.0.1"};
			CHECK(Server::LeftOpenBySettings(Good).empty());
			const auto Says = [&](const char* Named, const std::function<void(Server::FServerSettings&)>& Change)
			{
				Server::FServerSettings Bad = Good;
				Change(Bad);
				const FStrings Left = Server::LeftOpenBySettings(Bad);
				Everything::Hold(Left.size() == 1 && Has(Left.at(0), Named), Named, std::to_string(Left.size()) + " points");
			};
			Says("list_db = False is missing", [](auto& Bad)
			{ Bad.DatabaseFilter = "%d"; });
			Says("apps_trust_folder is on", [](auto& Bad) noexcept
			{ Bad.bTrustAppsFolder = true; });
			Says("allow_unsafe_start is on", [](auto& Bad) noexcept
			{ Bad.bAllowUnsafeStart = true; });
			Says("allow_unsafe_start is on", [](auto& Bad) noexcept
			{ Bad.bFileAllowsUnsafeStart = true; });
			Says("db_sslmode", [](auto& Bad) noexcept
			{ Bad.bUncheckedDatabase = true; });
			Says("proxy_from is missing", [](auto& Bad) noexcept
			{ Bad.TrustedProxies.clear(); });
			Says("limit_memory_mb = 0", [](auto& Bad) noexcept
			{ Bad.MemoryMb = 0; });
			Says("limit_memory_all_mb = 0", [](auto& Bad) noexcept
			{ Bad.AllMemoryMb = 0; });
			Says("limit_time_request = 0", [](auto& Bad) noexcept
			{ Bad.WholeRequestSeconds = 0; });
			Says("limit_time_real = 0", [](auto& Bad) noexcept
			{ Bad.RequestSeconds = 0; });
			Says("limit_time_cpu_cron = 0", [](auto& Bad) noexcept
			{ Bad.JobSeconds = 0; });
			// Many databases without the manager, a server others reach by themselves, one behind the front door, and one that answers nobody.
			Good.DatabaseFilter = "%d";
			Good.bDatabaseManager = false;
			CHECK(Server::LeftOpenBySettings(Good).empty());
			Good.TrustedProxies.clear();
			for (const auto& Change : std::vector<std::function<void(Server::FServerSettings&)>>{[](auto& One)
			{ One.Address = "0.0.0.0"; }, [](auto& One) noexcept
			{ One.bBehind = true; }, [](auto& One) noexcept
			{ One.bAnswers = false; }})
			{
				Server::FServerSettings Other = Good;
				Change(Other);
				CHECK(Server::LeftOpenBySettings(Other).empty());
			}
		});
	}

	void ServerPublicDemoTestsEach()
	{
		RequestTests();
		VisitorTests();
		RecordTests();
		StartTests();
	}
} // namespace

extern const FArea ServerPublicDemoTests;
constinit const FArea ServerPublicDemoTests("public demo", {}, ServerPublicDemoTestsEach);
