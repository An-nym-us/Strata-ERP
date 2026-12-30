// Reading a transfer is not changing it (990): other apps let people read transfers who have no part in the warehouse, so every
// button of Inventory asks for the right to change what it changes. The methods are read from the models themselves: a new one is
// tried by being there.
#include "StockBatchWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "apps/StockEngineWorld.h"
#include "basics/Values.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "stock/StockMoves.h"
#include "worlds/EveryWorld.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace StockBatchWorld;

namespace
{
	// The windows and documents that act on a transfer. The reader of these tests may do anything with them, so that what
	// refuses is the transfer behind.
	constexpr auto ActingOnTransfers = FixedSet<std::string_view>({"stock.backorder.confirmation", "stock.backorder.confirmation.goods", "stock.backorder.confirmation.line", "stock.correction", "stock.correction.line", "stock.picking.batch", "stock.picking.batch.line", "stock.picking.batch.line.slot", "stock.put.in.pack", "stock.put.in.pack.line", "stock.return.picking", "stock.return.picking.line", "stock.scrap", "stock.change.product.qty", "stock.quant.relocate", "stock.add.to.wave", "stock.orderpoint.snooze", "stock.replenishment.info"});
	// These change no transfer and no stock of one: counts have rights and tests of their own, a question about the past or the days ahead only
	// reads, and asking for goods by hand is a right of its own, which whoever may open that window has.
	constexpr auto OnTheirOwn = FixedSet<std::string_view>({"stock.at.date", "stock.count", "stock.count.line", "stock.forecast", "product.replenish"});
	// What only who manages Inventory may do: put right, move by hand, say how much there should be.
	constexpr auto OfManagers = FixedSet<std::string_view>({"stock.correction", "stock.quant.relocate", "stock.warehouse.orderpoint", "stock.orderpoint.snooze", "stock.replenishment.info"});
	// These open a screen and change nothing: the order a delivery was made for, the transfers that take on what one brought,
	// the shelves' rules for a product, the lines of a stop of a round, the labels of what one moves, which are looked for with the rights of who asks.
	constexpr auto Opening = FixedSet<std::string_view>({"action_view_sale", "action_next_transfer", "action_view_related_putaway_rules", "action_stop_lines", "action_open_labels"});

	// What was tried on which record, as a failure names it.
	std::string Named(const std::string& Model, const std::string& Method, st_id Record)
	{
		std::string Out = Model;
		return Out.append(".").append(Method).append(" of ").append(std::to_string(Record));
	}

	// Every method Inventory brought to its own models that a request can name, by model. What the engine gives to every
	// model (read, write, a message in the chatter) asks for its rights there.
	std::map<std::string, std::vector<std::string>> MethodsToTry(const FEnv& Env)
	{
		std::map<std::string, std::vector<std::string>> Out;
		for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
		{
			if (Model->OriginApp != "stock" || OnTheirOwn.contains(Model->NameText))
			{
				continue;
			}
			for (uint32_t Id = 1; Id < Model->Chains.Num(); ++Id)
			{
				const std::string Name = Model->Chains.Has(Id) ? Core::NameToText(Core::MethodName(Id)) : "";
				bool bInherited = false;
				for (const Core::FNode& Node : Model->InheritanceOrder)
				{
					bInherited = bInherited || (Node.ModelClass != nullptr && Node.ModelClass != Model.get() && Node.ModelClass->Chains.Has(Id));
				}
				if (!Name.empty() && !Name.starts_with("_") && !bInherited && !Opening.contains(Name))
				{
					Out[Model->NameText].push_back(Name);
				}
			}
		}
		return Out;
	}

	// Transfers in every state a button meets, a round under way, a package with stock, and somebody who may only read them.
	struct FReaderWorld : FBatchWorld
	{
		st_id Draft = 0, Open = 0, Done = 0, Picked = 0, Numbered = 0, Round = 0, Crate = 0, Role = 0, Admin = 0;

		FReaderWorld() noexcept(false)
		{
			SetType({{"batch_max_pickings", 2}});
			Open = Ready({{Product, 2}});
			Done = Ready({{Product, 1}});
			Picked = Ready({{Desk, 2}});
			Round = Batch({Picked});
			AsSystem([&](FEnv& Env)
			{
				Admin = Env.Ref("base.user_admin").Id();
				Env["stock.picking"].Browse({Done}).Call(Stock::ValidateTransfer);
				Draft = MakeTransfer(Env, {{Product, 1}});
				const st_id Radio = Base::Create(Env["product.product"], Env.Vals({{"name", "Radio"}, {"store_by", "serial"}})).Id();
				Numbered = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(Receipts)}, {"location_id", FValue::Ref(Vendors)}, {"location_dest_id", FValue::Ref(Shelf)}})).Id();
				Base::Write(Env["stock.move"].Browse({MakeMove(Env, Vendors, Shelf, Receipts, 2, 0, Radio)}), Env.Vals({{"picking_id", FValue::Ref(Numbered)}}));
				Env["stock.picking"].Browse({Numbered}).Call(ConfirmTransfer);
				Crate = Base::Create(Env["stock.package"], Env.Vals({{"name", "Crate"}, {"company_id", FValue::Ref(Company)}})).Id();
				const FRecordset Brought = Env["stock.move"].Browse({MakeMove(Env, Vendors, Shelf, Receipts, 3)});
				Base::Write(MakeLine(Env, Brought, Vendors, 3), Env.Vals({{"result_package_id", FValue::Ref(Crate)}}));
				Brought.Call(Stock::FinishMoves, false);
				Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "Reads transfers"}, {"implied_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}})).Id();
				Base::Write(Env["res.users"].Browse({Nia}), Env.Vals({{"group_ids", FValue::Ids({Role})}}));
				Env.Commit();
			});
			for (const std::string& Model : InventoryModels())
			{
				Allow(Model, ActingOnTransfers.contains(Model));
			}
		}
		FReaderWorld(const FReaderWorld&) = delete;
		FReaderWorld& operator=(const FReaderWorld&) = delete;
		FReaderWorld(FReaderWorld&&) = delete;
		FReaderWorld& operator=(FReaderWorld&&) = delete;
		~FReaderWorld() = default;

		static std::vector<std::string> InventoryModels()
		{
			std::vector<std::string> Out;
			AsSystem([&](FEnv& Env)
			{
				for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
				{
					if (Model->OriginApp == "stock" && !Model->bAbstract)
					{
						Out.push_back(Model->NameText);
					}
				}
			});
			return Out;
		}
		// Lets the reader read a model, and change it too when asked.
		void Allow(const std::string& Model, bool bChange) const
		{
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Named = Base::Search(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = FValue(std::string_view(Model))}});
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "reader"}, {"model_id", FValue::Ref(Named.Id())}, {"group_id", FValue::Ref(Role)}, {"perm_read", true}, {"perm_write", FValue(bChange)}, {"perm_create", FValue(bChange)}, {"perm_unlink", FValue(bChange)}}));
				Env.Commit();
			});
		}
		// A reordering rule for the lamp, made the first time it is asked for.
		[[nodiscard]] FRecordset RuleOf(const FEnv& System) const
		{
			const FRecordset Rule = Base::Search(System["stock.warehouse.orderpoint"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product)}});
			return Rule.IsEmpty() ? Base::Create(System["stock.warehouse.orderpoint"], System.Vals({{"product_id", FValue::Ref(Product)}, {"warehouse_id", FValue::Ref(Warehouse)}, {"product_min_qty", 5.0}, {"product_max_qty", 8.0}, {"trigger", "manual"}})) : Rule;
		}
		// The records of one model to press the buttons of, for one user: a window is their own, opened anew.
		[[nodiscard]] std::vector<st_id> RecordsOf(const std::string& Model, st_id User) const
		{
			const Host::FEnvPtr Handle = Host::NewEnvAs(User);
			const FEnv Env(Handle.get());
			const FEnv System = Env.Sudo();
			const auto Transfer = [&](st_id Id)
			{ return System["stock.picking"].Browse({Id}); };
			std::vector<st_id> Out;
			if (Model == "stock.picking")
			{
				Out = {Draft, Open, Done, Picked, Numbered};
			}
			else if (Model == "stock.move" || Model == "stock.move.line")
			{
				const FRecordset Moves = Transfer(Numbered).Related("move_ids") | Transfer(Open).Related("move_ids");
				Out = Model == "stock.move" ? Moves.Ids() : Moves.Mapped("move_line_ids").Ids();
			}
			else if (Model == "stock.quant")
			{
				Out = Base::Search(System[Model], FDomain{{.Field = "package_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Crate)}}).Ids();
			}
			else if (Model == "stock.package")
			{
				Out = {Crate};
			}
			else if (Model == "product.product")
			{
				Out = {Product};
			}
			else if (Model == "stock.picking.type")
			{
				Out = {Deliveries};
			}
			else if (Model == "stock.picking.batch")
			{
				Out = {Round};
			}
			else if (Model == "stock.picking.batch.line")
			{
				Out = RowsOf(System, Round).Ids();
			}
			else if (Model == "stock.backorder.confirmation") // which only the server makes, for whoever validated
			{
				Out = {Base::Create(System[Model], Env.Vals({{"pick_ids", FValue::Ids({Open})}})).Id()};
			}
			else if (Model == "stock.put.in.pack") // its items are put there by the server, as when it is opened
			{
				Out = {Base::Create(Env[Model], Env.Vals({{"picking_id", FValue::Ref(Open)}})).Id()};
				Base::Create(System["stock.put.in.pack.line"], Env.Vals({{"wizard_id", FValue::Ref(Out.front())}, {"move_line_id", FValue::Ref(Transfer(Open).Related("move_line_ids").Ids().front())}, {"quantity", 1.0}}));
			}
			else if (Model == "stock.add.to.wave")
			{
				Out = {Base::Create(Env[Model], Env.Vals({{"line_ids", FValue::Ids(Transfer(Open).Related("move_line_ids"))}})).Id()};
			}
			else if (Model == "stock.quant.relocate")
			{
				Out = {Base::Create(Env[Model], Env.Vals({{"quant_ids", FValue::Ids(RecordsOf("stock.quant", User))}, {"company_id", FValue::Ref(Company)}, {"dest_location_id", FValue::Ref(Near)}})).Id()};
			}
			else if (Model == "stock.change.product.qty")
			{
				Out = {Base::Create(Env[Model], Env.Vals({{"product_id", FValue::Ref(Desk)}, {"location_id", FValue::Ref(Shelf)}, {"new_quantity", 1.0}})).Id()};
			}
			else if (Model == "stock.return.picking")
			{
				Out = {Base::Create(Env[Model], Env.Vals({{"picking_id", FValue::Ref(Done)}})).Id()};
			}
			else if (Model == "stock.correction")
			{
				Out = {Base::Create(Env[Model], Env.Vals({{"picking_id", FValue::Ref(Done)}, {"reason", "Counted wrong"}})).Id()};
			}
			else if (Model == "stock.warehouse.orderpoint")
			{
				Out = RuleOf(System).Ids();
			}
			else if (Model == "stock.orderpoint.snooze")
			{
				Out = {Base::Create(Env[Model], Env.Vals({{"orderpoint_ids", FValue::Ids(RuleOf(System))}, {"snoozed_until", FValue(FDateValue::Today() + 1)}})).Id()};
			}
			else if (Model == "stock.replenishment.info")
			{
				Out = {Base::Create(Env[Model], Env.Vals({{"orderpoint_id", FValue::Ref(RuleOf(System).Id())}, {"product_id", FValue::Ref(Product)}})).Id()};
			}
			else if (Model == "stock.scrap")
			{
				Out = {Base::Create(Env[Model], Env.Vals({{"picking_id", FValue::Ref(Open)}, {"product_id", FValue::Ref(Product)}, {"scrap_qty", FValue(1.0)}, {"location_id", FValue::Ref(Near)}})).Id()};
			}
			Env.Commit();
			Everything::Hold(!Out.empty(), Model, "has buttons, and no record here to press them on: give it one, or say why it changes no transfer");
			return Out;
		}
		// What must stay as it is, by model: the fields to look at.
		using FKept = std::map<std::string, std::vector<std::string>>;
		static FKept MovesAndStock()
		{
			return {{"stock.move", {"state", "product_uom_qty", "quantity", "picked", "location_id", "location_dest_id", "write_date"}}, {"stock.move.line", {"state", "quantity", "picked", "lot_id", "lot_name", "result_package_id", "inspection_result", "write_date"}}, {"stock.quant", {"quantity", "reserved_quantity", "package_id"}}, {"stock.package", {"name", "parent_package_id", "write_date"}}};
		}
		static FKept AllOfIt()
		{
			FKept Out = MovesAndStock();
			Out["stock.picking"] = {"name", "state", "batch_id", "write_date"};
			Out["stock.picking.batch"] = {"name", "state", "write_date"};
			Out["stock.count"] = {"name", "state"};
			Out["stock.warehouse.orderpoint"] = {"product_min_qty", "product_max_qty", "trigger", "snoozed_until", "write_date"};
			return Out;
		}
		[[nodiscard]] std::string Told(const FKept& Kept) const
		{
			std::string Out;
			for (const auto& [Model, Fields] : Kept)
			{
				const FRemote Got = On(AsAdmin, Model, "search_read", FJsonDoc{{"fields", Fields}});
				CHECK_EQ(Got.Status, 200);
				Out += Model + Got.Body.dump() + "\n";
			}
			return Out;
		}
		// Presses every button as the reader: each leaves what is to be kept as it was, and is refused where they may change no
		// part of it (`bRefused`).
		void PressAll(const FKept& Kept, bool bRefused = false) const
		{
			std::map<std::string, std::vector<std::string>> Methods;
			AsSystem([&](FEnv& Env)
			{ Methods = MethodsToTry(Env); });
			CHECK(Methods.size() > 10 && Methods["stock.picking"].size() > 9);
			std::map<std::string, std::vector<st_id>> RecordsBy; // all of them before the first button: one that is allowed may end a round
			for (const auto& [Model, Names] : Methods)
			{
				RecordsBy[Model] = RecordsOf(Model, Nia);
				const FRemote Seen = On(AsNobody, Model, "read", FJsonDoc{{"ids", RecordsBy[Model]}, {"fields", {"create_date"}}});
				Everything::Hold(Seen.Status == 200, Model, "is not read by the reader, so sight alone would refuse: " + Seen.Body.dump());
			}
			for (const auto& [Model, Names] : Methods)
			{
				const std::vector<st_id>& Records = RecordsBy[Model];
				for (const std::string& Name : Names)
				{
					for (const st_id Record : Records)
					{
						const std::string Before = Told(Kept);
						const FRemote Got = On(AsNobody, Model, "call/" + Name, FJsonDoc{{"ids", {Record}}});
						const std::string Which = Named(Model, Name, Record);
						Everything::Hold(!bRefused || Got.Status == 403, Which, "somebody who only reads transfers was answered " + std::to_string(Got.Status) + " " + Got.Body.dump());
						Everything::Hold(Told(Kept) == Before, Which, "changed something for somebody who may not change it");
					}
				}
			}
		}
	};

	void ReaderTests()
	{
		Run("stock read only: whoever may only read transfers is refused by every button of Inventory, its windows' too, and nothing changes", []
		{
			const FReaderWorld World;
			World.PressAll(FReaderWorld::AllOfIt(), true);
		});

		Run("stock read only: whoever may change transfers and moves but not the lines that hold the goods changes no move and no stock with any button", []
		{
			const FReaderWorld World;
			World.Allow("stock.picking", true);
			World.Allow("stock.move", true);
			World.PressAll(FReaderWorld::MovesAndStock());
		});
	}

	void DeletionTests()
	{
		Run("stock read only: whoever may only read transfers deletes no batch that holds any, and one without transfers", []
		{
			const FReaderWorld World;
			const st_id Drafted = FReaderWorld::Batch({World.Open}, false);
			const auto Delete = [&](st_id Batch)
			{ return On(World.AsNobody, "stock.picking.batch", "unlink", FJsonDoc{{"ids", {Batch}}}).Status; };
			const std::string Before = World.Told(FReaderWorld::AllOfIt());
			CHECK_EQ(Delete(Drafted), 403);
			CHECK_EQ(World.Told(FReaderWorld::AllOfIt()), Before);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Env["stock.picking"].Browse({World.Open}).Related("batch_id").Id(), Drafted);
				Base::Write(Env["stock.picking"].Browse({World.Open}), Env.Vals({{"batch_id", FValue()}}));
				Env.Commit();
			});
			CHECK_EQ(Delete(Drafted), 200);
		});
	}

	void ClerkTests()
	{
		Run("stock read only: whoever works in Inventory is refused by none of its buttons for want of a right", []
		{
			const FReaderWorld World;
			std::map<std::string, std::vector<std::string>> Methods;
			AsSystem([&](FEnv& Env)
			{ Methods = MethodsToTry(Env); });
			for (const auto& [Model, Names] : Methods)
			{
				const st_id User = OfManagers.contains(Model) ? World.Admin : World.Sal;
				const std::vector<st_id> Records = World.RecordsOf(Model, User);
				for (const std::string& Name : Names)
				{
					for (const st_id Record : Records)
					{
						AsUser(User, [&](FEnv& Env)
						{
							const std::string Refusal = RefusalOf([&]
							{ Env[Model].Browse({Record}).CallDynamic(Name); });
							Everything::Hold(!Has(Refusal, "you may not"), Named(Model, Name, Record), Refusal);
						});
					}
				}
			}
		});

		Run("stock read only: a scrap of no transfer asks for no right to transfers", []
		{
			const FReaderWorld World;
			for (const char* Model : {"stock.move", "stock.move.line"})
			{
				World.Allow(Model, true);
			}
			const FRemote Made = On(World.AsNobody, "stock.scrap", "create", FJsonDoc{{"values", {{"product_id", World.Product}, {"scrap_qty", 1}, {"location_id", World.Near}}}});
			CHECK_EQ(Made.Status, 200);
			const FRemote Pressed = On(World.AsNobody, "stock.scrap", "call/action_validate", FJsonDoc{{"ids", {Made.Body.at("id").get<st_id>()}}});
			Everything::Hold(Pressed.Status == 200, "a scrap of no transfer", Pressed.Body.dump());
		});
	}

	void AppsStockReadOnlyTestsEach()
	{
		ReaderTests();
		DeletionTests();
		ClerkTests();
	}
} // namespace

extern const FArea AppsStockReadOnlyTests;
constinit const FArea AppsStockReadOnlyTests("stock read only", {}, AppsStockReadOnlyTestsEach);
