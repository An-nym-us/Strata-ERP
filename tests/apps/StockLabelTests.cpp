// Labels (StockLabels.h), after Odoo's own scenarios: how many of each a window prints, for products and for what a transfer
// moves, what stands on each size, and who may print them.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Json.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "documents/Document.h"
#include "documents/Print.h"
#include "stock/StockLabels.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace StockEngineWorld;

namespace
{
	inline constexpr TMethod<bool()> ConfirmTransfer{"action_confirm"};

	// Every label the window would print now: "<product or lot> x<copies>", in its order.
	std::vector<std::string> Labels(const FRecordset& Window)
	{
		std::vector<std::string> Out;
		int64_t Counted = 0;
		for (const FRecordset&& Line : Window.Related("chosen_line_ids"))
		{
			const std::string Lot(Line.Sudo().Get("lot_name").AsStr());
			Out.push_back((Lot.empty() ? std::string(Line.Related("product_id").Get("name").AsStr()) : Lot) + " x" + std::to_string(Line.Get("copies").AsInt()));
			Counted += Line.Get("copies").AsInt();
		}
		CHECK_EQ(Window.Get("label_count").AsInt(), Counted);
		return Out;
	}
	using FLabels = std::vector<std::string>;

	FRecordset Open(const FRecordset& Records)
	{
		return Records.Env()["product.label.layout"].Browse({Records.Call(Stock::OpenLabels).Get("res_id").AsInt()});
	}
	void Choose(const FRecordset& Window, std::string_view Field, const FValue& Value)
	{
		Base::Write(Window, Window.Env().Vals({{Field, Value}}));
	}
	// The words on the first label of the window, in the size its layout is written for.
	std::string SaidOn(const FRecordset& Window, const char* Layout)
	{
		const FEnv Env = Window.Env();
		const FRecordset Line = Window.Related("chosen_line_ids")[0];
		const std::string Arch(Env.Sudo().Ref(Layout).Get("arch").AsStr());
		const Documents::FDocument Document = Documents::Fill(Line, Arch);
		std::string Out = Document.Title;
		for (const Documents::FPart& Part : Document.Parts)
		{
			Out += (Part.Kind == Documents::FPart::EKind::Barcode ? "|bars " : "|") + Part.Text;
		}
		return Out;
	}
	// Work as Sal, a clerk of Inventory.
	template <typename TBody>
	void AsSal(const FEngineWorld& World, const TBody& Body)
	{
		const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
		const FEnv Env(Handle.get());
		Body(Env);
		Env.Commit();
	}

	void ProductTests()
	{
		Run("stock labels: of chosen products as many of each as is asked, at least one", []
		{
			const FEngineWorld World;
			AsSal(World, [&](const FEnv& Env)
			{
				const FRecordset Window = Open(Env["product.product"].Browse({World.Product, World.Desk}));
				CHECK((Labels(Window) == FLabels{"Lamp x1", "Desk x1"}));
				Choose(Window, "custom_quantity", 3);
				CHECK((Labels(Window) == FLabels{"Lamp x3", "Desk x3"}));
				CHECK(!Window.Get("has_transfer").AsBool());
				CHECK_ERROR("Print at least one label of each.", Env.Atomic([&]
				{
					Choose(Window, "custom_quantity", 0);
					Env.Commit();
				}));
			});
		});

		Run("stock labels: each size says the product, its code, its reference and what it costs, and the price only when it is wanted", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"barcode", "5901234123457"}, {"default_code", "L-1"}, {"list_price", 12.5}}));
				Env.Commit();
			});
			AsSal(World, [&](const FEnv& Env)
			{
				const FRecordset Window = Open(Env["product.product"].Browse({World.Product}));
				Choose(Window, "extra_text", "Handle with care");
				const std::string Priced = SaidOn(Window, "stock.document_product_label_dymo");
				CHECK(Has(Priced, "|bars 5901234123457|L-1|Handle with care|"));
				CHECK(Has(Priced, "Lamp") && Has(Priced, "12.50"));
				CHECK_EQ(SaidOn(Window, "stock.document_product_label_2x7"), Priced);
				CHECK_EQ(SaidOn(Window, "stock.document_product_label_4x7"), Priced);
				CHECK(!Has(SaidOn(Window, "stock.document_product_label_4x12"), "Handle")); // the smallest has no room for it
				Choose(Window, "price_included", false);
				CHECK(!Has(SaidOn(Window, "stock.document_product_label_dymo"), "12.50"));
				CHECK(!Has(SaidOn(Window, "stock.document_product_label_4x12"), "12.50"));
			});
		});

		Run("stock labels: a product without a code has a label without bars", []
		{
			const FEngineWorld World;
			AsSal(World, [&](const FEnv& Env)
			{ CHECK(!Has(SaidOn(Open(Env["product.product"].Browse({World.Product})), "stock.document_product_label_4x7"), "bars")); });
		});
	}

	void TransferTests()
	{
		// Odoo's test_print_label_from_picking and the like
		Run("stock labels: of a transfer as many as it moves: what is held, else what is asked for; parts of a piece are none", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 4}, {World.Desk, 2.5}, {World.Product, 3}})});
				const FRecordset Window = Open(Transfer);
				CHECK((Labels(Window) == FLabels{"Lamp x7", "Desk x2"})); // the lamp once, however many lines ask for it
				Transfer.Call(ConfirmTransfer);
				Base::Write(Transfer.Related("move_ids")[1], Env.Vals({{"quantity", 1.0}}));
				CHECK((Labels(Open(Transfer)) == FLabels{"Lamp x7", "Desk x1"}));
				Choose(Window, "how_many", "custom");
				Choose(Window, "custom_quantity", 2);
				CHECK((Labels(Window) == FLabels{"Lamp x2", "Desk x2"}));
			});
		});

		Run("stock labels: goods in dozens are counted in pieces, and what is weighed gets one label", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Kilo = Env.Ref("stock.uom_kg");
				const st_id Flour = Base::Create(Env["product.product"], Env.Vals({{"name", "Flour"}, {"uom_id", FValue::Ref(Kilo.Id())}})).Id();
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}, {Flour, 12.5}})});
				Base::Write(Transfer.Related("move_ids")[0], Env.Vals({{"uom_id", FValue::Ref(Env.Ref("stock.uom_dozens").Id())}}));
				CHECK((Labels(Open(Transfer)) == FLabels{"Lamp x12", "Flour x1"}));
			});
		});

		Run("stock labels: lots of a transfer, those only typed on a receipt too, one after the other as many as came", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Milk = Base::Create(Env["product.product"], Env.Vals({{"name", "Milk"}, {"store_by", "lot"}})).Id();
				const st_id Old = Base::Create(Env["stock.lot"], Env.Vals({{"name", "B-OLD"}, {"product_id", FValue::Ref(Milk)}})).Id();
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 5, 0, Milk)});
				const FRecordset Transfer = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Receipts)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(World.Shelf)}}));
				Base::Write(Move, Env.Vals({{"picking_id", FValue::Ref(Transfer.Id())}}));
				Transfer.Call(ConfirmTransfer);
				Base::Unlink(Move.Related("move_line_ids"));
				const auto AddLine = [&](double Quantity, std::string_view Field, const FValue& Lot)
				{ Base::Create(Env["stock.move.line"], Env.Vals({{"move_id", FValue::Ref(Move.Id())}, {"picking_id", FValue::Ref(Transfer.Id())}, {"product_id", FValue::Ref(Milk)}, {"uom_id", Move.Get("uom_id")}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(World.Shelf)}, {"quantity", FValue(Quantity)}, {Field, Lot}})); };
				AddLine(2, "lot_name", "A-NEW");
				AddLine(1, "lot_name", "A-NEW");
				AddLine(2, "lot_id", FValue::Ref(Old));
				const FRecordset Window = Open(Transfer);
				CHECK(Window.Get("has_lots").AsBool());
				CHECK((Labels(Window) == FLabels{"Milk x5"}));
				Choose(Window, "kind", "lot");
				CHECK((Labels(Window) == FLabels{"A-NEW x3", "B-OLD x2"}));
				Choose(Window, "how_many", "custom");
				CHECK((Labels(Window) == FLabels{"A-NEW x1", "B-OLD x1"}));
				CHECK(Has(SaidOn(Window, "stock.document_lot_label"), "Milk|bars A-NEW"));
			});
		});

		Run("stock labels: while lots are switched off a transfer has labels for its products alone", []
		{
			const FEngineWorld World;
			World.SwitchParts({{"group_stock_production_lot", false}});
			AsSystem([&](FEnv& Env)
			{ CHECK(!Open(Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}})})).Get("has_lots").AsBool()); });
		});
	}

	void ButtonTests()
	{
		Run("stock labels: a button that prints names its document by number, and the records only by a field that lists some", []
		{
			const FEngineWorld World;
			AsSystem([](FEnv& Env)
			{
				const auto Save = [&](const std::string& Button)
				{ return Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "tried"}, {"model", "product.label.layout"}, {"type", "form"}, {"priority", 90}, {"arch", Env.Hold("<form><button type=\"print\" " + Button + "/></form>")}})); };
				const auto Refused = [&](const std::string& Button, const char* Why)
				{ CHECK_ERROR(Why, Env.Atomic([&]
				  { Save(Button); })); };
				CHECK(!Save("name=\"7\"").IsEmpty() && !Save("name=\"7\" records=\"chosen_line_ids\"").IsEmpty());
				const char* const Number = R"(view 'tried': a button of type "print" names a document by its number: write name="%(app.document)d")";
				Refused("name=\"labels\"", Number);
				Refused("name=\"0\"", Number);
				Refused(R"(name="7" records="kind")", "'kind' is no field of 'product.label.layout' that lists records to print");
				Refused(R"(name="7" records="nothing_ids")", "'nothing_ids' is no field of 'product.label.layout' that lists records to print");
			});
		});
	}

	void AccessTests()
	{
		Run("stock labels: a clerk prints them; another person's window, another company's transfer and too many products are refused", []
		{
			const FEngineWorld World;
			st_id Transfer = 0;
			st_id Away = 0;
			st_id Layout = 0;
			const st_id SouthShelf = FEngineWorld::MakeOtherWarehouse(World.South);
			AsSystem([&](FEnv& Env)
			{
				Transfer = World.MakeTransfer(Env, {{World.Product, 13}});
				Away = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", Env["stock.location"].Browse({SouthShelf}).Related("warehouse_id").Get("out_type_id")}})).Id();
				Layout = Env.Ref("stock.document_product_label_4x12").Id();
				Env.Commit();
			});
			const auto Press = [](const Server::FHeaders& Who, const char* Model, st_id Id)
			{ return On(Who, Model, "call/action_open_labels", FJsonDoc{{"ids", {Id}}}); };
			const FRemote Opened = Press(World.AsClerk, "stock.picking", Transfer);
			CHECK_EQ(Opened.Status, 200);
			const st_id Window = Opened.Body.at("result").at("res_id");
			const FRemote Read = On(World.AsClerk, "product.label.layout", "read", FJsonDoc{{"ids", {Window}}, {"fields", {"chosen_line_ids", "label_count"}}});
			CHECK_EQ(Read.Body.at("records").at(0).at("label_count"), FJsonDoc(13));
			const FJsonDoc Lines = Read.Body.at("records").at(0).at("chosen_line_ids");
			const FJsonDoc Asked{{"ids", Lines}, {"document", Layout}};
			CHECK_EQ(On(World.AsClerk, "product.label.layout.line", "print", Asked).Status, 200);
			CHECK_EQ(On(World.AsNobody, "product.label.layout.line", "print", Asked).Status, 404);
			CHECK(On(World.AsAdmin, "product.label.layout.line", "print", Asked).Status != 200); // whose window it is, prints
			CHECK(On(World.AsClerk, "product.label.layout.line", "write", FJsonDoc{{"ids", Lines}, {"values", {{"moved_pieces", 5000}}}}).Status != 200);
			CHECK(On(World.AsClerk, "product.label.layout", "create", FJsonDoc{{"values", FJsonDoc::object()}}).Status != 200);
			CHECK_EQ(Press(World.AsNobody, "stock.picking", Transfer).Status, 404);
			CHECK(Press(World.AsClerk, "stock.picking", Away).Status != 200);
			PutRaw("product_product", World.Product, "company_id", FValue::Ref(World.South)); // the transfer is still theirs to see, what it moves is not
			const FRemote Hidden = Press(World.AsClerk, "stock.picking", Transfer);
			CHECK(Hidden.Status != 200 && !Has(Hidden.Body.dump(), "Lamp"));
			AsSystem([&](FEnv& Env)
			{
				CHECK_ERROR("Labels are printed for 1 to 1000 items at once, and these are 0.", Env["product.product"].Browse(std::vector<st_id>{}).Call(Stock::OpenLabels));
				std::vector<FVals> const Many(1001, Env.Vals({{"name", "Nut"}}));
				const FRecordset Nuts = Env["product.product"].CreateMany(Many);
				CHECK_ERROR("and these are 1001.", Nuts.Call(Stock::OpenLabels));
				CHECK_EQ(Open(Nuts - Nuts[0]).Get("label_count").AsInt(), 1000);
			});
		});

		Run("stock labels: places, kinds of work, lots and packages have labels of their own", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Said = [&](const FRecordset& Record, const char* Layout)
				{
					const std::string Arch(Env.Ref(Layout).Get("arch").AsStr());
					const Documents::FDocument Document = Documents::Fill(Record, Arch);
					CHECK_EQ(Documents::Print(Record, Env.Ref(Layout).Id()).Bytes.substr(0, 5), std::string("%PDF-"));
					return Document.Title + "|" + (Document.Parts.empty() ? Document.Barcode : Document.Parts.back().Text);
				};
				const FRecordset Place = Env["stock.location"].Browse({World.MakePlace(Env, "Rack")});
				const std::string Whole(Place.Get("complete_name").AsStr());
				CHECK_EQ(Said(Place, "stock.document_location_label"), Whole + "|" + Whole); // while it has no code: every warehouse may have a rack
				Base::Write(Place, Env.Vals({{"barcode", "LOC-7"}}));
				CHECK_EQ(Said(Place, "stock.document_location_label"), Whole + "|LOC-7");
				const FRecordset Work = Env["stock.picking.type"].Browse({World.Receipts});
				Base::Write(Work, Env.Vals({{"barcode", "WH-IN"}}));
				CHECK_EQ(Said(Work, "stock.document_operation_type_label"), std::string(Work.Get("name").AsStr()) + "|WH-IN");
				const FRecordset Box = Base::Create(Env["stock.package"], Env.Vals({{"name", "BOX-1"}}));
				CHECK_EQ(Documents::Fill(Box, std::string(Env.Ref("stock.document_package_label").Get("arch").AsStr())).Barcode, std::string("BOX-1"));
				CHECK_EQ(Documents::Fill(Box, std::string(Env.Ref("stock.document_package_contents").Get("arch").AsStr())).Barcode, std::string("BOX-1"));
			});
		});
	}

	void AppsStockLabelTestsEach()
	{
		ProductTests();
		TransferTests();
		ButtonTests();
		AccessTests();
	}
} // namespace

extern const FArea AppsStockLabelTests;
constinit const FArea AppsStockLabelTests("stock labels", {}, AppsStockLabelTestsEach);
