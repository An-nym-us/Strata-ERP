// Approvals of transfers and counts: who asks and who approves, every other way of finishing a transfer, and the switches.
#include "StockBatchWorld.h"
#include "Harness.h"
#include "StockCountWorld.h"
#include "StockReturnWorld.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <string>
#include <utility>

using namespace Strata;
using namespace StockBatchWorld;
using StockCountWorld::FCountWorld;
using StockReturnWorld::FReturnWorld;

namespace
{
	constexpr const char* Refused = "an Inventory administrator validates this";

	// Ten lamps on a shelf, and deliveries that need an approval.
	struct FApprovalWorld : FBatchWorld
	{
		FApprovalWorld() noexcept(false)
		{
			NeedApproval(true);
		}
		FApprovalWorld(const FApprovalWorld&) = delete;
		FApprovalWorld& operator=(const FApprovalWorld&) = delete;
		FApprovalWorld(FApprovalWorld&&) = delete;
		FApprovalWorld& operator=(FApprovalWorld&&) = delete;
		~FApprovalWorld() = default;
		void NeedApproval(bool bNeeded) const
		{
			SetType({{"needs_approval", bNeeded}});
		}
		void Switch(bool bOn) const
		{
			SwitchParts({{"stock_approvals", bOn}});
		}
		static std::string Press(const Server::FHeaders& Who, st_id Transfer, const char* Button)
		{
			return FCountWorld::Press(Who, "stock.picking", Transfer, Button);
		}
		static FJsonDoc Read(const Server::FHeaders& Who, st_id Transfer, const char* Field)
		{
			return FCountWorld::Read(Who, "stock.picking", Transfer, Field);
		}
		// What a transfer says of its approval: "to_approve", "approved" or nothing.
		[[nodiscard]] std::string Mark(st_id Transfer) const
		{
			const FJsonDoc Is = Read(AsAdmin, Transfer, "approval_state");
			return Is.is_string() ? Is.get<std::string>() : std::string();
		}
		// Whether the transfer is as it was before anybody finished it: open, with its two lamps held back and none gone.
		void CheckNothingMoved(st_id Transfer) const
		{
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Transfer})), "assigned");
				CHECK(FEngineWorld::OnShelf(Env, Near, Product) == std::make_pair(10.0, 2.0));
			});
		}
		// An open delivery of two lamps for which the clerk asked.
		[[nodiscard]] st_id Asked() const
		{
			const st_id Made = Ready({{Product, 2}});
			CHECK_EQ(Press(AsClerk, Made, "action_ask_approval"), std::string());
			CHECK_EQ(Mark(Made), "to_approve");
			return Made;
		}
	};

	void AskingTests()
	{
		Run("stock approvals: a clerk asks and nothing moves; validating it, an administrator approves it", []
		{
			const FApprovalWorld World;
			const st_id Transfer = World.Ready({{World.Product, 2}});
			CHECK_EQ(World.Mark(Transfer), "");
			CHECK_EQ(World.Read(World.AsClerk, Transfer, "must_ask_approval"), FJsonDoc(true));
			CHECK_EQ(World.Read(World.AsAdmin, Transfer, "must_ask_approval"), FJsonDoc(false));
			CHECK(Has(World.Press(World.AsClerk, Transfer, "action_validate"), Refused));
			CHECK_EQ(World.Press(World.AsClerk, Transfer, "action_ask_approval"), std::string());
			CHECK_EQ(World.Mark(Transfer), "to_approve");
			CHECK_EQ(World.Read(World.AsClerk, Transfer, "approval_asked_by_id")["id"], FJsonDoc(World.Sal));
			const FJsonDoc AskedOn = FApprovalWorld::Read(World.AsClerk, Transfer, "approval_asked_on");
			CHECK(AskedOn.is_string());
			CHECK_EQ(World.Press(World.AsClerk, Transfer, "action_ask_approval"), std::string()); // asked already: as it is
			CHECK_EQ(World.Read(World.AsClerk, Transfer, "approval_asked_on"), AskedOn);
			CHECK(Has(World.Press(World.AsClerk, Transfer, "action_validate"), Refused)); // the mark lets nothing go
			World.CheckNothingMoved(Transfer);
			const auto ToApprove = [&]
			{ return FCountWorld::Read(World.AsAdmin, "stock.picking.type", World.Deliveries, "count_picking_to_approve"); };
			CHECK_EQ(ToApprove(), FJsonDoc(1));
			CHECK_EQ(World.Press(World.AsAdmin, Transfer, "action_validate"), std::string());
			CHECK_EQ(World.Read(World.AsClerk, Transfer, "state"), FJsonDoc("done"));
			CHECK_EQ(World.Mark(Transfer), "approved");
			CHECK_EQ(World.Read(World.AsClerk, Transfer, "approved_by_id")["id"], FJsonDoc(Administrator()));
			CHECK(World.Read(World.AsClerk, Transfer, "approved_on").is_string());
			CHECK_EQ(World.Read(World.AsClerk, Transfer, "must_ask_approval"), FJsonDoc(false));
			CHECK_EQ(ToApprove(), FJsonDoc(0));
			AsSystem([&](FEnv& Env)
			{ CHECK(FEngineWorld::OnShelf(Env, World.Near, World.Product) == std::make_pair(8.0, 0.0)); });
		});

		Run("stock approvals: a draft asked for is confirmed first; what needs none, is done or has nothing ready is not asked for", []
		{
			const FApprovalWorld World;
			st_id Draft = 0;
			AsSystem([&](FEnv& Env)
			{
				Draft = World.MakeTransfer(Env, {{World.Product, 2}});
				Env.Commit();
			});
			CHECK_EQ(World.Press(World.AsClerk, Draft, "action_ask_approval"), std::string());
			CHECK_EQ(World.Mark(Draft), "to_approve");
			World.CheckNothingMoved(Draft);
			CHECK_EQ(World.Press(World.AsAdmin, Draft, "action_validate"), std::string());
			CHECK(Has(World.Press(World.AsClerk, Draft, "action_ask_approval"), "needs no approval"));
			const st_id Empty = World.Ready({{FApprovalWorld::Make("product.product", {{"name", "Shade"}}), 1}});
			CHECK(Has(World.Press(World.AsClerk, Empty, "action_ask_approval"), "nothing is ready yet"));
			World.NeedApproval(false);
			const st_id Free = World.Ready({{World.Product, 1}});
			CHECK_EQ(World.Read(World.AsClerk, Free, "must_ask_approval"), FJsonDoc(false));
			CHECK(Has(World.Press(World.AsClerk, Free, "action_ask_approval"), "needs no approval"));
			CHECK_EQ(World.Press(World.AsClerk, Free, "action_validate"), std::string());
			CHECK_EQ(World.Mark(Free), "");
		});

		Run("stock approvals: an administrator sends a transfer back, and nobody else does; their own needs no asking", []
		{
			const FApprovalWorld World;
			const st_id Transfer = World.Asked();
			CHECK(Has(World.Press(World.AsClerk, Transfer, "action_send_approval_back"), "Only an Inventory administrator"));
			CHECK_EQ(World.Mark(Transfer), "to_approve");
			CHECK_EQ(World.Press(World.AsAdmin, Transfer, "action_send_approval_back"), std::string());
			CHECK_EQ(World.Mark(Transfer), "");
			CHECK(World.Read(World.AsAdmin, Transfer, "approval_asked_by_id").is_null());
			CHECK(World.Read(World.AsAdmin, Transfer, "approval_asked_on").is_null());
			CHECK(Has(World.Press(World.AsAdmin, Transfer, "action_send_approval_back"), "does not wait for approval"));
			World.CheckNothingMoved(Transfer);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Notes = Env["stock.picking"].Browse({Transfer}).Related("message_ids").Filtered([](const FRecordset& Note)
				{ return Has(std::string(Note.Get("body").AsStr()), "Sent back without approval"); });
				CHECK_EQ(Notes.Num(), 1U);
			});
			CHECK_EQ(World.Press(World.AsAdmin, Transfer, "action_validate"), std::string());
			CHECK_EQ(World.Mark(Transfer), ""); // nobody asked, so nobody approved
		});
	}

	// Every step a clerk could finish or change the transfer with instead, as themselves and as the system on their behalf.
	void CheckEveryWayRefused(const FApprovalWorld& World, st_id Transfer)
	{
		for (const char* Button : {"button_validate", "action_validate"})
		{
			CHECK(Has(World.Press(World.AsClerk, Transfer, Button), Refused));
		}
		for (const bool bAsSystem : {false, true})
		{
			AsUser(World.Sal, [&](FEnv& Clerk)
			{
				const FEnv Env = bAsSystem ? Clerk.Sudo() : Clerk;
				const FRecordset One = Env["stock.picking"].Browse({Transfer});
				CHECK_ERROR(Refused, One.Call(Stock::ValidateTransfer));
				CHECK_ERROR(Refused, One.Related("move_ids").Call(Stock::FinishMoves, false));
				CHECK_ERROR(Refused, One.Related("move_ids").Call(Stock::FinishMoves, true));
			});
		}
		World.CheckNothingMoved(Transfer);
	}

	void OtherWaysTests()
	{
		Run("stock approvals: no way of finishing a transfer goes round it, asked for or not, nor under sudo", []
		{
			const FApprovalWorld World;
			const st_id Transfer = World.Ready({{World.Product, 2}});
			CheckEveryWayRefused(World, Transfer);
			CHECK_EQ(World.Press(World.AsClerk, Transfer, "action_ask_approval"), std::string());
			CheckEveryWayRefused(World, Transfer);
			AsUser(World.Sal, [&](FEnv& Env)
			{
				// A move of the type without a transfer yet is given one, and is refused in it.
				CHECK_ERROR(Refused, Env["stock.move"].Browse({World.MakeMove(Env, World.Near, World.Customers, World.Deliveries, 1)}).Call(Stock::FinishMoves, false));
			});
			AsSystem([&](FEnv& Env) { // the system user, whom nobody asked: what runs by itself goes on
				Env["stock.picking"].Browse({Transfer}).Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Transfer})), "done");
			});
		});

		Run("stock approvals: a confirmed transfer or move is not taken out of it by another type or transfer; a draft is", []
		{
			const FApprovalWorld World;
			const st_id Transfer = World.Ready({{World.Product, 2}});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				const FRecordset One = Env["stock.picking"].Browse({Transfer});
				const FRecordset Move = One.Related("move_ids");
				const FValue Receipts = FValue::Ref(World.Receipts);
				const st_id Draft = World.MakeTransfer(Env, {{World.Product, 1}});
				Base::Write(Env["stock.picking"].Browse({Draft}), Env.Vals({{"picking_type_id", Receipts}}));
				const st_id Other = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", Receipts}, {"location_id", FValue::Ref(World.Shelf)}, {"location_dest_id", FValue::Ref(World.Customers)}})).Id();
				const char* const Escaped = "out of the approval they need";
				CHECK_ERROR(Escaped, Base::Write(One, Env.Vals({{"picking_type_id", Receipts}})));
				CHECK_ERROR(Escaped, Base::Write(Move, Env.Vals({{"picking_type_id", Receipts}, {"picking_id", FValue::Ref(Other)}})));
			});
			World.CheckNothingMoved(Transfer);
		});

		Run("stock approvals: a return of goods waits as well where its operation type says so", []
		{
			const FApprovalWorld World;
			const st_id Transfer = World.Ready({{World.Product, 2}});
			CHECK_EQ(World.Press(World.AsAdmin, Transfer, "button_validate"), std::string());
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.picking.type"].Browse({World.Receipts}), Env.Vals({{"needs_approval", true}}));
				Base::Write(Env["stock.picking.type"].Browse({World.Deliveries}), Env.Vals({{"return_picking_type_id", FValue::Ref(World.Receipts)}}));
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				CHECK_ERROR(Refused, FReturnWorld::Returned(Env, Transfer, 1, true));
			});
		});

		Run("stock approvals: nobody types an approval in", []
		{
			const FApprovalWorld World;
			const st_id Transfer = World.Ready({{World.Product, 2}});
			for (const FJsonDoc& Values : {FJsonDoc{{"approval_state", "approved"}}, FJsonDoc{{"approval_state", nullptr}}, FJsonDoc{{"approval_asked_by_id", World.Sal}}, FJsonDoc{{"approval_asked_on", "2027-01-01 00:00:00"}}, FJsonDoc{{"approved_by_id", World.Sal}}, FJsonDoc{{"approved_on", "2027-01-01 00:00:00"}}})
			{
				CHECK(Has(FCountWorld::Write(World.AsClerk, "stock.picking", Transfer, Values), "is read-only"));
				FJsonDoc New = Values;
				New["picking_type_id"] = World.Deliveries;
				CHECK(On(World.AsClerk, "stock.picking", "create", FJsonDoc{{"values", New}}).Status != 200);
			}
			CHECK(!FCountWorld::Write(World.AsClerk, "stock.picking.type", World.Deliveries, {{"needs_approval", false}}).empty());
			AsUser(World.Sal, [&](FEnv& Env)
			{
				const FRecordset One = Env["stock.picking"].Browse({Transfer});
				CHECK_ERROR("An approval is not typed in", Base::Write(One, Env.Vals({{"approval_state", "approved"}})));
				CHECK_ERROR("An approval is not typed in", Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}, {"location_id", FValue::Ref(World.Shelf)}, {"location_dest_id", FValue::Ref(World.Customers)}, {"approved_by_id", FValue::Ref(World.Sal)}})));
			});
			CHECK_EQ(World.Mark(Transfer), "");
		});
	}

	// Gives the clerk the administrator's role, counting in South alone, and lets them work there too.
	void MakeClerkRunSouth(const FApprovalWorld& World)
	{
		AsSystem([&](FEnv& Env)
		{
			const st_id Role = Env.Ref("stock.group_stock_manager").Id();
			Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"company_ids", FValue::Ids(&World.South, 1, ST_IDS_ADD)}}));
			Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
			Base::Create(Env["res.groups.limit"], Env.Vals({{"user_id", FValue::Ref(World.Sal)}, {"group_id", FValue::Ref(Role)}, {"company_ids", FValue::Ids(&World.South, 1)}}));
			Env.Commit();
		});
		World.SwitchParts({{"group_multi_company", true}});
	}

	void CompanyTests()
	{
		Run("stock approvals: the administrator of another company asks; the transfer's own company decides whether it is needed", []
		{
			const FApprovalWorld World;
			const st_id Transfer = World.Ready({{World.Product, 2}});
			MakeClerkRunSouth(World);
			const Server::FHeaders AsSouthern = LogIn("sal", SalPw);
			const auto InSouth = [&](const Server::FHeaders& Who, const char* Model, const char* Method, FJsonDoc Body)
			{
				Body["context"] = {{"allowed_company_ids", {World.South, World.Company}}};
				return On(Who, Model, std::string("call/") + Method, Body);
			};
			CHECK(Has(InSouth(AsSouthern, "stock.picking", "button_validate", {{"ids", {Transfer}}}).Body.dump(), Refused));
			CHECK(Has(World.Press(AsSouthern, Transfer, "button_validate"), Refused));
			// South switches its own off: that is nothing to a transfer of the other company, wherever one works.
			CHECK_EQ(InSouth(World.AsAdmin, "res.config.settings", "set_values", {{"args", {{{"stock_approvals", false}}}}}).Status, 200);
			CHECK(Has(InSouth(AsSouthern, "stock.picking", "button_validate", {{"ids", {Transfer}}}).Body.dump(), Refused));
			World.CheckNothingMoved(Transfer);
		});

		Run("stock approvals: where its company switched them off, a transfer needs none, though its operation type says so", []
		{
			const FApprovalWorld World;
			World.SwitchParts({{"group_multi_company", true}}); // the administrator works in South too, and says so below
			const st_id Shelf = FApprovalWorld::MakeOtherWarehouse(World.South);
			World.ReceiveSouth(5, Shelf);
			AsSystem([&](FEnv& Env) { // Nia is a clerk of South
				const st_id Role = Env.Ref("stock.group_stock_user").Id();
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"company_ids", FValue::Ids(&World.South, 1)}, {"company_id", FValue::Ref(World.South)}, {"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				Base::Write(Base::Search(Env["stock.picking.type"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.South)}}), Env.Vals({{"needs_approval", true}}));
				Env.Commit();
			});
			const auto Send = [&](FEnv& Env)
			{
				const st_id Type = Base::Search(Env["stock.picking.type"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.South)}, {.Field = "code", .OperatorCode = ST_EQ, .Value = "outgoing"}}.Limit(1)).Id();
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, Shelf, World.Customers, Type, 1, 0, 0, World.South)});
				Move.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Move), "done");
			};
			AsUser(World.Nia, [&](FEnv& Env)
			{ CHECK_ERROR(Refused, Send(Env)); });
			CHECK_EQ(On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", {{{"stock_approvals", false}}}}, {"context", {{"allowed_company_ids", {World.South, World.Company}}}}}).Status, 200);
			AsUser(World.Nia, Send);
			const st_id Transfer = World.Ready({{World.Product, 2}});
			CHECK(Has(World.Press(World.AsClerk, Transfer, "button_validate"), Refused)); // the first company's is still on
		});
	}

	void MarkTests()
	{
		Run("stock approvals: a copy and a backorder start without a mark, and a cancelled transfer waits for nobody", []
		{
			const FApprovalWorld World;
			const st_id Transfer = World.Ready({{World.Product, 12}}); // two more than there are
			CHECK_EQ(World.Press(World.AsClerk, Transfer, "action_ask_approval"), std::string());
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Copied = Base::Copy(Env["stock.picking"].Browse({Transfer}), Env.Vals({}));
				for (const char* Field : {"approval_state", "approval_asked_by_id", "approval_asked_on"})
				{
					CHECK(Copied.Get(Field).IsNull());
				}
			});
			CHECK(Has(World.Press(World.AsClerk, Transfer, "action_validate"), Refused)); // who may not validate is not asked how
			const std::string Asked = FCountWorld::Said(World.AsAdmin, "stock.picking", Transfer, "action_validate");
			CHECK(Has(Asked, "Create a backorder?")); // its questions stay
			CHECK_EQ(World.Mark(Transfer), "to_approve");
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.backorder.confirmation", ParseJson(Asked.c_str()).at("result").at("res_id").get<st_id>(), "process"), std::string());
			CHECK_EQ(World.Mark(Transfer), "approved");
			st_id Later = 0;
			AsSystem([&](FEnv& Env)
			{ Later = Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer)}}).Id(); });
			CHECK_EQ(World.Mark(Later), "");
			World.Receive(5, 0, World.Near);
			CHECK_EQ(World.Press(World.AsClerk, Later, "action_assign"), std::string());
			CHECK(Has(World.Press(World.AsClerk, Later, "button_validate"), Refused));
			CHECK_EQ(World.Press(World.AsClerk, Later, "action_ask_approval"), std::string());
			CHECK_EQ(World.Press(World.AsClerk, Later, "action_cancel"), std::string());
			CHECK_EQ(World.Mark(Later), "");
			CHECK(World.Read(World.AsAdmin, Later, "approval_asked_by_id").is_null());
		});

		Run("stock approvals: turned off for the type or the company, those that waited are validated as any other", []
		{
			const FApprovalWorld World;
			const st_id First = World.Asked();
			World.Switch(true); // as it was: nothing is forgotten
			World.SetType({{"needs_approval", true}, {"sequence", 7}});
			CHECK_EQ(World.Mark(First), "to_approve");
			World.NeedApproval(false);
			CHECK_EQ(World.Mark(First), "");
			CHECK_EQ(World.Press(World.AsClerk, First, "action_validate"), std::string());
			CHECK_EQ(World.Mark(First), "");
			World.NeedApproval(true);
			const st_id Second = World.Ready({{World.Product, 2}});
			CHECK_EQ(World.Press(World.AsClerk, Second, "action_ask_approval"), std::string());
			const auto TypeSays = [&]
			{ return FCountWorld::Read(World.AsAdmin, "stock.picking.type", World.Deliveries, "uses_approvals"); };
			CHECK_EQ(TypeSays(), FJsonDoc(true));
			World.Switch(false);
			CHECK_EQ(TypeSays(), FJsonDoc(false));
			CHECK_EQ(World.Mark(Second), "");
			CHECK_EQ(World.Read(World.AsClerk, Second, "must_ask_approval"), FJsonDoc(false));
			CHECK_EQ(World.Press(World.AsClerk, Second, "action_validate"), std::string());
			World.Switch(true);
			CHECK(Has(World.Press(World.AsClerk, World.Ready({{World.Product, 1}}), "action_validate"), Refused));
		});
	}

	void RoundTests()
	{
		Run("stock approvals: a round finished by a clerk asks for its transfers and stays open; an administrator finishes it", []
		{
			const FApprovalWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Desk, 3}});
			const st_id Batch = FBatchWorld::Batch({First, Second}, false);
			const auto Said = [&](const Server::FHeaders& Who, const char* Button) { // what the window tells that opens; "" when none does
				const FJsonDoc Window = ParseJson(FCountWorld::Said(Who, "stock.picking.batch", Batch, Button).c_str()).value("result", FJsonDoc());
				return Window.is_object() && Window.contains("res_id") ? FCountWorld::Read(Who, "stock.backorder.confirmation", Window.at("res_id").get<st_id>(), "told").get<std::string>() : std::string();
			};
			const auto InBatch = [&](st_id Transfer)
			{
				st_id Found = 0;
				AsSystem([&](FEnv& Env)
				{ Found = BatchOf(Env, Transfer); });
				return Found;
			};
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.picking.batch", Batch, "action_start"), std::string());
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.picking.batch", Batch, "must_ask_approval"), FJsonDoc(true));
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.picking.batch", Batch, "must_ask_approval"), FJsonDoc(false));
			AsSystem([&](FEnv& Env)
			{
				Pick(Env, RowOf(Env, Batch, World.Product), 2);
				Env.Commit();
			});
			const std::string Words = Said(World.AsClerk, "action_done");
			CHECK(Has(Words, "approves") && Has(Words, "taken out of the batch"));
			CHECK_EQ(World.Mark(First), "to_approve");
			CHECK_EQ(World.Mark(Second), "");
			CHECK_EQ(InBatch(First), Batch);
			CHECK_EQ(InBatch(Second), 0);
			World.CheckNothingMoved(First);
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.picking.batch", Batch, "state"), FJsonDoc("in_progress"));
			CHECK(Has(Said(World.AsClerk, "action_done"), "approves")); // pressed again
			World.CheckNothingMoved(First);
			CHECK_EQ(Said(World.AsAdmin, "action_done"), std::string()); // all that is left went
			CHECK_EQ(World.Mark(First), "approved");
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.picking.batch", Batch, "state"), FJsonDoc("done"));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.picking.batch", Batch, "must_ask_approval"), FJsonDoc(false));
		});

		Run("stock approvals: a round whose transfers are approved one by one is done with the last", []
		{
			const FApprovalWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Desk, 3}});
			const st_id Batch = FBatchWorld::Batch({First, Second}, false);
			const auto State = [&]
			{ return FCountWorld::Read(World.AsAdmin, "stock.picking.batch", Batch, "state"); };
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.picking.batch", Batch, "action_start"), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.picking.batch", Batch, "action_done"), std::string()); // nothing picked: all of it
			CHECK_EQ(World.Press(World.AsAdmin, First, "action_validate"), std::string());
			CHECK_EQ(State(), FJsonDoc("in_progress"));
			CHECK_EQ(World.Mark(Second), "to_approve");
			CHECK_EQ(World.Press(World.AsAdmin, Second, "action_validate"), std::string());
			CHECK_EQ(State(), FJsonDoc("done"));
		});
	}

	void CountTests()
	{
		Run("stock approvals: switched off, a count is posted by its counter whatever it is worth, one that waited too", []
		{
			const FCountWorld World;
			World.Receive(100);
			const auto Finished = [&](double Missing)
			{
				const st_id Count = World.Count(World.AsClerk);
				CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Count), World.Stock() - Missing), std::string());
				CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
				return Count;
			};
			const st_id Waiting = Finished(1);
			CHECK_EQ(FCountWorld::State(Waiting), "to_approve"); // on, unless somebody says otherwise
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Waiting, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::State(Waiting), "to_approve");
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Waiting, "uses_approvals"), FJsonDoc(true));
			World.SwitchParts({{"stock_approvals", false}});
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Waiting, "uses_approvals"), FJsonDoc(false));
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Waiting, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::State(Waiting), "posted");
			CHECK_EQ(World.Stock(), 99.0);
			const st_id Large = Finished(50);
			CHECK_EQ(FCountWorld::State(Large), "posted");
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Large, "approved_by_id"), FJsonDoc(nullptr));
			World.SwitchParts({{"stock_approvals", true}});
			CHECK_EQ(FCountWorld::State(Finished(1)), "to_approve");
		});
	}

	void ScreenTests()
	{
		Run("stock approvals: the screens ask for what the buttons and the settings need", []
		{
			const FApprovalWorld World;
			const std::string Form = FApprovalWorld::Screen(World.AsClerk, "stock.picking", "form");
			const std::string Boss = FApprovalWorld::Screen(World.AsAdmin, "stock.picking", "form");
			CHECK(Has(Form, "action_ask_approval") && Has(Form, "must_ask_approval"));
			CHECK(!Has(Form, "action_send_approval_back") && !Has(Form, "Approve and Validate"));
			CHECK(Has(Boss, "action_send_approval_back") && Has(Boss, "Approve and Validate"));
			CHECK(Has(World.Screen(World.AsAdmin, "stock.picking.type", "form"), "needs_approval"));
			CHECK(Has(World.Screen(World.AsAdmin, "res.config.settings", "form"), "stock_approvals"));
			CHECK(Has(World.Screen(World.AsClerk, "stock.picking", "search"), "to_approve"));
			CHECK(Has(World.Screen(World.AsClerk, "stock.picking", "list"), "approval_state"));
		});
	}

	void AppsStockApprovalTestsEach()
	{
		AskingTests();
		OtherWaysTests();
		CompanyTests();
		MarkTests();
		RoundTests();
		CountTests();
		ScreenTests();
	}
} // namespace

extern const FArea AppsStockApprovalTests;
constinit const FArea AppsStockApprovalTests("stock approvals", {}, AppsStockApprovalTestsEach);
