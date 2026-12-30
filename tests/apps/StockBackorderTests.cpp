// The question before a validation: asked in one window when less is ready than was asked for or goods are past their
// expiration date, not asked otherwise, and answered to a server that looks at everything anew.
#include "StockBackorderWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "apps/StockBatchWorld.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockBackorderWorld;

namespace
{
	// A clerk's right to a record and to what they may change of it.
	int WriteStatus(const Server::FHeaders& Who, const char* Model, st_id Id, const FJsonDoc& Values)
	{
		return On(Who, Model, "write", FJsonDoc{{"ids", {Id}}, {"values", Values}}).Status;
	}
	// More of the lamp comes in and goes to the transfer.
	void Bring(const FBatchWorld& World, st_id Transfer, double Quantity)
	{
		World.Receive(Quantity, World.Product, World.Near);
		Pressed(World.AsClerk, "stock.picking", {Transfer}, "action_assign");
	}

	void AskingTests()
	{
		Run("stock backorder question: what is not all ready is told in one window; nothing moves before the answer, and it is answered once", []
		{
			const FBatchWorld World;
			CHECK_EQ(Ask(World.AsClerk, {World.Ready({{World.Desk, 1}})}), 0); // all there: nothing to ask
			const st_id Transfer = World.Ready({{World.Product, 12}, {World.Desk, 2}});
			const FJsonDoc Window = Pressed(World.AsClerk, "stock.picking", {Transfer}, "action_validate");
			CHECK_EQ(Window.at("type"), "ir.actions.act_window");
			CHECK_EQ(Window.at("target"), "new");
			CHECK_EQ(Window.at("name"), "Create a backorder?");
			CHECK_EQ(Window.at("view_mode"), FJsonDoc({"form"}));
			const st_id Asked = AskedIn(Window);
			const FJsonDoc Told = Shown(World.AsClerk, Question, {Asked}, {"show_transfers", "is_asked_again", "short_ids", "expired_ids", "line_ids"}).at(0);
			CHECK(Told.at("show_transfers") == false && Told.at("is_asked_again") == false);
			CHECK(Told.at("expired_ids").empty() && Told.at("line_ids").empty()); // one transfer: the buttons say it all
			CHECK_EQ(Told.at("short_ids").size(), size_t(1));                     // the desks are all there
			const FJsonDoc Goods = Shown(World.AsClerk, "stock.backorder.confirmation.goods", Told.at("short_ids"), {"quantity_asked", "quantity_ready", "product_id", "picking_id", "uom_id"}).at(0);
			CHECK(Goods.at("quantity_asked") == 12.0 && Goods.at("quantity_ready") == 10.0);
			CHECK(Has(Goods.at("product_id").dump(), "Lamp") && Has(Goods.at("uom_id").dump(), "Units"));
			CHECK(Has(Goods.at("picking_id").dump(), std::to_string(Transfer)));
			CHECK_EQ(StateIs(Transfer), "assigned");
			AsSystem([&](FEnv& Env)
			{
				CHECK(FEngineWorld::OnShelf(Env, World.Near, World.Product) == std::make_pair(10.0, 10.0));
				CHECK(HeldFor(Env, Transfer) == std::make_pair(0.0, 12.0)); // not one line was marked
			});
			CHECK(Pressed(World.AsClerk, Question, {Asked}, WithBackorder).is_null());
			CHECK_EQ(StateIs(Transfer), "done");
			CHECK_EQ(BackordersOf(Transfer), size_t(1));
			CHECK(Has(RefusedAnswer(World.AsClerk, Asked), "somebody validated or cancelled this meanwhile"));
			CHECK_EQ(BackordersOf(Transfer), size_t(1));
		});

		Run("stock backorder question: amounts are told in the unit they were asked in", []
		{
			const FBatchWorld World;
			st_id Transfer = 0;
			AsSystem([&](FEnv& Env)
			{
				Transfer = World.MakeTransfer(Env, {{World.Product, 1}});
				const FRecordset One = Env["stock.picking"].Browse({Transfer});
				Base::Write(One.Related("move_ids"), Env.Vals({{"uom_id", FValue::Ref(Env.Ref("stock.uom_dozens").Id())}}));
				One.Call(ConfirmTransfer);
				Base::Write(One.Related("move_line_ids"), Env.Vals({{"quantity", FValue(6.0)}, {"uom_id", FValue::Ref(World.Units)}}));
				Env.Commit();
			});
			const FJsonDoc Goods = Shown(World.AsClerk, "stock.backorder.confirmation.goods", Shown(World.AsClerk, Question, {Ask(World.AsClerk, {Transfer})}, {"short_ids"}).at(0).at("short_ids"), {"quantity_asked", "quantity_ready", "uom_id"}).at(0);
			CHECK(Goods.at("quantity_asked") == 1.0 && Goods.at("quantity_ready") == 0.5);
			CHECK(Has(Goods.at("uom_id").dump(), "Dozen"));
		});

		Run("stock backorder question: without a backorder the rest is cancelled; a type that always or never keeps it is not asked about", []
		{
			const FBatchWorld World;
			const st_id Short = World.Ready({{World.Product, 11}});
			CHECK_EQ(RefusedAnswer(World.AsClerk, Ask(World.AsClerk, {Short}), WithoutBackorder), "");
			CHECK_EQ(StateIs(Short), "done");
			CHECK_EQ(BackordersOf(Short), size_t{0});
			for (const auto& [How, Kept] : {std::pair("always", size_t{1}), std::pair("never", size_t{0})})
			{
				World.SetType({{"create_backorder", How}});
				World.Receive(1, World.Product, World.Near);
				const st_id Transfer = World.Ready({{World.Product, 2}});
				if (Kept != 0)
				{ // nor does an answer to another question, in the context of the work, take it away
					AsUser(World.Sal, [&](FEnv& Env)
					{
						const auto Chosen = Env.WithContext({{"picking_ids_not_to_backorder", FValue::Ids({Transfer})}});
						Env["stock.picking"].Browse({Transfer}).Call(Stock::ValidateTransfer);
						CHECK_EQ(Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer)}}).Ids().size(), size_t(1));
					});
				}
				CHECK_EQ(Ask(World.AsClerk, {Transfer}), 0);
				CHECK_EQ(StateIs(Transfer), "done");
				CHECK_EQ(BackordersOf(Transfer), Kept);
				AsSystem([&](FEnv& Env) { // a rest that waits would take what comes in next
					Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer)}}).Related("move_ids").Call(Stock::CancelMoves);
					Env.Commit();
				});
			}
		});

		Run("stock backorder question: goods past their date and a rest are asked about in one window, never in two after each other", []
		{
			const FBatchWorld World;
			for (const double Wanted : {2.0, 3.0})
			{
				FMilk Milk;
				AsSystem([&](FEnv& Env)
				{
					Milk = MilkFor(Env, World, -2, 0, World.Customers, "lot", Wanted);
					Env.Commit();
				});
				const FJsonDoc Window = Pressed(World.AsClerk, "stock.picking", {Milk.Transfer}, "action_validate");
				CHECK_EQ(Window.at("name"), Wanted < 2.5 ? "Send expired goods?" : "Create a backorder?");
				const FJsonDoc Told = Shown(World.AsClerk, Question, {AskedIn(Window)}, {"short_ids", "expired_ids"}).at(0);
				CHECK_EQ(Told.at("short_ids").size(), size_t(Wanted < 2.5 ? 0 : 1));
				CHECK_EQ(Told.at("expired_ids").size(), size_t(1)); // the other lot is good
				const FJsonDoc Goods = Shown(World.AsClerk, "stock.backorder.confirmation.goods", Told.at("expired_ids"), {"lot_id", "expiration_date", "quantity_ready"}).at(0);
				CHECK(Has(Goods.at("lot_id").dump(), "Old"));
				CHECK_EQ(Goods.at("quantity_ready"), 1.0);
				CHECK_EQ(Goods.at("expiration_date").get<std::string>().substr(0, 10), Now().AddDays(-2).ToString().substr(0, 10));
				CHECK(Pressed(World.AsClerk, Question, {AskedIn(Window)}, WithBackorder).is_null());
				CHECK_EQ(StateIs(Milk.Transfer), "done");
				CHECK_EQ(BackordersOf(Milk.Transfer), size_t(Wanted < 2.5 ? 0 : 1));
			}
		});
	}

	void AnswerTests()
	{
		Run("stock backorder question: what changed between the question and the answer is asked again; what is no question any more is just done", []
		{
			const FBatchWorld World;
			const st_id Transfer = World.Ready({{World.Product, 14}});
			const st_id First = Ask(World.AsClerk, {Transfer});
			Bring(World, Transfer, 1);
			const st_id Second = AskedIn(Pressed(World.AsClerk, Question, {First}, WithoutBackorder));
			CHECK(Second != 0 && Second != First);
			CHECK_EQ(Shown(World.AsClerk, Question, {Second}, {"is_asked_again"}).at(0).at("is_asked_again"), true);
			CHECK_EQ(StateIs(Transfer), "assigned"); // nothing moved on the old answer
			Bring(World, Transfer, 3);
			CHECK(Pressed(World.AsClerk, Question, {Second}, WithoutBackorder).is_null());
			CHECK_EQ(StateIs(Transfer), "done");
			AsSystem([&](const FEnv& Env)
			{ CHECK_EQ(Env["stock.picking"].Browse({Transfer}).Related("move_ids").Ids().size(), size_t(1)); }); // all fourteen went: none cancelled
		});

		Run("stock backorder question: of several transfers those with nothing ready are named, and none moves", []
		{
			const FBatchWorld World;
			World.Receive(3, World.Desk, World.Far);
			const st_id Whole = World.Ready({{World.Product, 1}});
			const st_id Desks = World.Ready({{World.Desk, 1}});
			const st_id Lamps = World.Ready({{World.Product, 1}});
			for (const st_id Transfer : {Desks, Lamps})
			{
				CHECK_EQ(On(World.AsClerk, "stock.picking", "call/do_unreserve", FJsonDoc{{"ids", {Transfer}}}).Status, 200);
			}
			const FRemote Refused = On(World.AsClerk, "stock.picking", "call/action_validate", FJsonDoc{{"ids", {Whole, Desks, Lamps}}});
			CHECK(Refused.Status != 200);
			const auto Name = [&](st_id Transfer)
			{ return Shown(World.AsClerk, "stock.picking", {Transfer}, {"name"}).at(0).at("name").get<std::string>(); };
			CHECK(Has(Refused.Body.dump(), Name(Desks)) && Has(Refused.Body.dump(), Name(Lamps)));
			CHECK(!Has(Refused.Body.dump(), Name(Whole)));
			CHECK_EQ(StateIs(Whole), "assigned");
			const FRemote Alone = On(World.AsClerk, "stock.picking", "call/action_validate", FJsonDoc{{"ids", {Desks}}});
			CHECK(Alone.Status != 200 && Has(Alone.Body.dump(), "There is nothing to validate"));
			// Its button is there all the same, so that whoever presses it is told: only a transfer that awaits an approval hides it.
			const std::string Form = FLocationWorld::Screen(World.AsClerk, "stock.picking", "form");
			const std::string Button = Form.substr(Form.find("name=\"action_validate\""));
			CHECK(!Has(Button.substr(0, Button.find('>')), "availability"));
			CHECK_EQ(Ask(World.AsClerk, {Whole}), 0);
			CHECK_EQ(StateIs(Whole), "done");
		});

		Run("stock backorder question: of several transfers those that fall short are named, and each makes a backorder or not", []
		{
			const FBatchWorld World;
			World.Receive(3, World.Desk, World.Far);
			const st_id Whole = World.Ready({{World.Product, 1}});
			const st_id Lamps = World.Ready({{World.Product, 10}});
			const st_id Desks = World.Ready({{World.Desk, 20}});
			const st_id Asked = Ask(World.AsClerk, {Whole, Desks, Lamps});
			const FJsonDoc Told = Shown(World.AsClerk, Question, {Asked}, {"show_transfers", "line_ids", "short_ids"}).at(0);
			CHECK_EQ(Told.at("show_transfers"), true);
			CHECK_EQ(Told.at("line_ids").size(), size_t(2));
			CHECK_EQ(Told.at("short_ids").size(), size_t(2));
			for (const FJsonDoc& Line : Shown(World.AsClerk, "stock.backorder.confirmation.line", Told.at("line_ids"), {"picking_id", "to_backorder"}))
			{
				CHECK_EQ(Line.at("to_backorder"), true);
				if (Has(Line.at("picking_id").dump(), std::to_string(Desks)))
				{ // ticked off as the form saves it
					CHECK_EQ(WriteStatus(World.AsClerk, Question, Asked, {{"line_ids", {{1, Line.at("id"), {{"to_backorder", false}}}}}}), 200);
				}
			}
			CHECK_EQ(RefusedAnswer(World.AsClerk, Asked), "");
			for (const st_id Transfer : {Whole, Lamps, Desks})
			{
				CHECK_EQ(StateIs(Transfer), "done");
				CHECK_EQ(BackordersOf(Transfer), size_t(Transfer == Lamps ? 1 : 0));
			}
		});

		Run("stock backorder question: a question is its asker's own, and nothing of it is typed but the backorders", []
		{
			const FBatchWorld World;
			const st_id Lamps = World.Ready({{World.Product, 12}});
			const st_id Desks = World.Ready({{World.Desk, 12}});
			const st_id Asked = Ask(World.AsClerk, {Lamps, Desks});
			const FJsonDoc Told = Shown(World.AsClerk, Question, {Asked}, {"line_ids", "short_ids"}).at(0);
			const st_id Line = Told.at("line_ids").at(0).get<st_id>();
			const st_id Goods = Told.at("short_ids").at(0).get<st_id>();
			for (const FJsonDoc& Typed : {FJsonDoc{{"pick_ids", {{6, 0, {Lamps}}}}}, FJsonDoc{{"batch_id", nullptr}}, FJsonDoc{{"asked_about", "x"}}, FJsonDoc{{"is_asked_again", true}}, FJsonDoc{{"show_transfers", false}}, FJsonDoc{{"short_ids", {{1, Goods, {{"quantity_ready", 12}}}}}}, FJsonDoc{{"line_ids", {{2, Line, 0}}}}})
			{
				CHECK(WriteStatus(World.AsClerk, Question, Asked, Typed) != 200);
			}
			CHECK(WriteStatus(World.AsClerk, "stock.backorder.confirmation.line", Line, {{"picking_id", Desks}}) != 200);
			CHECK(WriteStatus(World.AsClerk, "stock.backorder.confirmation.line", Line, {{"wizard_id", Asked}}) != 200);
			CHECK(On(World.AsClerk, Question, "create", FJsonDoc{{"values", {{"asked_about", "x"}}}}).Status != 200);
			CHECK(On(World.AsClerk, "stock.backorder.confirmation.line", "create", FJsonDoc{{"values", {{"wizard_id", Asked}, {"picking_id", Lamps}}}}).Status != 200);
			for (const Server::FHeaders* const Other : {&World.AsAdmin, &World.AsNobody})
			{
				CHECK(!RefusedAnswer(*Other, Asked).empty());
				CHECK(!RefusedAnswer(*Other, Asked, WithoutBackorder).empty());
				CHECK(Shown(*Other, Question, {Asked}, {"asked_about"}).empty());
				CHECK(Shown(*Other, "stock.backorder.confirmation.line", {Line}, {"picking_id"}).empty());
				CHECK(Shown(*Other, "stock.backorder.confirmation.goods", {Goods}, {"product_id"}).empty());
			}
			CHECK(!On(World.AsNobody, "stock.picking", "call/action_validate", FJsonDoc{{"ids", {Lamps}}}).Body.contains("result"));
			CHECK_EQ(StateIs(Lamps) + StateIs(Desks), "assignedassigned");
		});

		Run("stock backorder question: an answer reaches no transfer its giver may not see by then", []
		{
			const FBatchWorld World;
			const st_id Transfer = World.Ready({{World.Product, 12}});
			const st_id Asked = Ask(World.AsClerk, {Transfer});
			AsSystem([&](FEnv& Env) { // Sal works in the southern company alone from now on
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"company_ids", FValue::Ids(std::vector<st_id>{World.South})}, {"company_id", FValue::Ref(World.South)}}));
				Env.Commit();
			});
			for (const char* Button : {WithBackorder, WithoutBackorder})
			{
				const std::string Refused = RefusedAnswer(World.AsClerk, Asked, Button);
				CHECK(!Refused.empty() && !Has(Refused, "HUB"));
			}
			CHECK_EQ(StateIs(Transfer), "assigned");
		});

		Run("stock backorder question: who answers while another validates the same transfer is told so, and stock moves once", []
		{
			const FBatchWorld World;
			const st_id Transfer = World.Ready({{World.Product, 12}});
			const st_id Asked = Ask(World.AsClerk, {Transfer});
			const std::string Refused = AtOnce([&](FEnv& Env)
			{ Env["stock.picking"].Browse({Transfer}).Call(Stock::ValidateTransfer); }, [&](FEnv& Env)
			{ Env[Question].Browse({Asked}).CallDynamic(WithoutBackorder); }, true, World.Sal);
			CHECK(Has(Refused, "somebody validated or cancelled this meanwhile"));
			CHECK_EQ(StateIs(Transfer), "done");
			CHECK_EQ(BackordersOf(Transfer), size_t(1)); // the first one's
			AsSystem([&](const FEnv& Env)
			{ CHECK(FEngineWorld::OnShelf(Env, World.Near, World.Product) == std::make_pair(0.0, 0.0)); });
		});
	}

	void RoundTests()
	{
		Run("stock backorder question: a round is asked about once, naming the one of its three transfers that falls short", []
		{
			for (const char* Button : {WithBackorder, WithoutBackorder})
			{
				const FBatchWorld World;
				const st_id First = World.Ready({{World.Product, 2}});
				const st_id Second = World.Ready({{World.Desk, 1}});
				const st_id Third = World.Ready({{World.Product, 9}});
				const st_id Batch = FBatchWorld::Batch({First, Second, Third});
				const st_id Asked = AskedIn(Pressed(World.AsClerk, "stock.picking.batch", {Batch}, "action_done"));
				const FJsonDoc Told = Shown(World.AsClerk, Question, {Asked}, {"show_transfers", "line_ids", "short_ids"}).at(0);
				CHECK(Told.at("show_transfers") == true && Told.at("line_ids").empty() && Told.at("short_ids").size() == 1);
				CHECK(Has(Shown(World.AsClerk, "stock.backorder.confirmation.goods", Told.at("short_ids"), {"picking_id"}).at(0).at("picking_id").dump(), std::to_string(Third)));
				CHECK_EQ(StateIs(First), "assigned");
				const FJsonDoc Done = Pressed(World.AsClerk, Question, {Asked}, Button);
				CHECK(Done.is_null()); // all went as asked: nothing is told
				CHECK_EQ(BackordersOf(Third), size_t{std::string_view(Button) == WithBackorder ? 1U : 0U});
				CHECK_EQ(BackordersOf(First) + BackordersOf(Second), size_t(0));
				CHECK(Has(RefusedAnswer(World.AsClerk, Asked), "This batch has moved on"));
			}
		});

		Run("stock backorder question: a round picked on, or called off, after it was asked about does not go by the old answer", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 4}});
			const st_id Second = World.Ready({{World.Desk, 4}});
			const st_id Batch = FBatchWorld::Batch({First, Second});
			const auto PickOf = [&](st_id Item, double Quantity)
			{
				AsSystem([&](FEnv& Env)
				{
					Pick(Env, RowOf(Env, Batch, Item), Quantity);
					Env.Commit();
				});
			};
			PickOf(World.Product, 3);
			const st_id Asked = AskedIn(Pressed(World.AsClerk, "stock.picking.batch", {Batch}, "action_done"));
			PickOf(World.Desk, 1);
			const st_id Again = AskedIn(Pressed(World.AsClerk, Question, {Asked}, WithBackorder));
			CHECK_EQ(Shown(World.AsClerk, Question, {Again}, {"line_ids"}).at(0).at("line_ids").size(), size_t(2)); // both fall short now
			CHECK_EQ(StateIs(First), "assigned");
			Pressed(World.AsClerk, "stock.picking.batch", {Batch}, "action_call_off");
			CHECK(Has(RefusedAnswer(World.AsClerk, Again), "This batch has moved on"));
			CHECK_EQ(StateIs(First) + StateIs(Second), "assignedassigned");
		});
	}

	void AppsStockBackorderTestsEach()
	{
		AskingTests();
		AnswerTests();
		RoundTests();
	}
} // namespace

extern const FArea AppsStockBackorderTests;
constinit const FArea AppsStockBackorderTests("stock backorder question", {}, AppsStockBackorderTestsEach);
