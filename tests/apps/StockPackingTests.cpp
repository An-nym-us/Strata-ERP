// Packing a transfer in its window: package after package, part of a line, never more than is left, by whom, two at once;
// taken out again; in a batch; what the transfer's page says of it; and all of it while packages are off and a step asks
// for them.
#include "Harness.h"
#include "StockBatchWorld.h"
#include "StockChainWorld.h"
#include "StockPackageWorld.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockLots.h"
#include "stock/StockMoves.h"
#include "stock/StockPackages.h"
#include "stock/StockPutInPack.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockPackageWorld;

namespace
{
	// The packages' world with a product stored by lot (Milk) and one by serial number (Phone).
	struct FPackingWorld : FPackageWorld
	{
		st_id Milk = 0, Phone = 0;

		FPackingWorld() noexcept(false)
			: Milk(Make("product.product", {{"name", "Milk"}, {"store_by", "lot"}})), Phone(Make("product.product", {{"name", "Phone"}, {"store_by", "serial"}}))
		{
		}
		FPackingWorld(const FPackingWorld&) = delete;
		FPackingWorld& operator=(const FPackingWorld&) = delete;
		FPackingWorld(FPackingWorld&&) = delete;
		FPackingWorld& operator=(FPackingWorld&&) = delete;
		~FPackingWorld() = default;
		// A delivery of these goods, which are there, holding them.
		[[nodiscard]] FRecordset Ready(const FEnv& Env, std::initializer_list<std::pair<st_id, double>> Goods) const
		{
			for (const auto& [Item, Quantity] : Goods)
			{
				Fill(Env, 0, Quantity, Item);
			}
			const FRecordset Transfer = Env["stock.picking"].Browse({MakeTransfer(Env, Goods)});
			Transfer.Call(Stock::ReserveTransfer);
			return Transfer;
		}
		// Such a delivery made and kept by Sal.
		[[nodiscard]] st_id Kept(std::initializer_list<std::pair<st_id, double>> Goods) const
		{
			st_id Transfer = 0;
			AsSal([&](FEnv& Env)
			{ Transfer = Ready(Env, Goods).Id(); });
			return Transfer;
		}
	};

	// The window an answer opens.
	FRecordset WindowOf(const FEnv& Env, const FVals& Answer)
	{
		return Env["stock.put.in.pack"].Browse({Answer.Get("res_id").AsInt()});
	}
	FRecordset Open(const FRecordset& Transfer)
	{
		return WindowOf(Transfer.Env(), Transfer.Call(Stock::OpenPacking));
	}
	// Says in the window how much of a product goes in, and nothing of the others.
	void Choose(const FRecordset& Window, st_id Item, double Quantity)
	{
		for (const FRecordset&& Line : Window.Related("line_ids"))
		{
			Base::Write(Line, Window.Env().Vals({{"quantity", FValue(Line.Related("product_id").Id() == Item ? Quantity : 0.0)}}));
		}
	}
	// How much of a product each package gets on the transfer, by its name; "" is what goes into none.
	std::map<std::string, double> PackedOf(const FRecordset& Transfer, st_id Item)
	{
		std::map<std::string, double> Packed;
		for (const FRecordset&& Line : Transfer.Sudo().Related("move_line_ids"))
		{
			if (Line.Related("product_id").Id() == Item)
			{
				const FRecordset Into = Line.Related("result_package_id");
				Packed[Into.IsEmpty() ? std::string() : std::string(Into.Get("name").AsStr())] += Line.Get("quantity").AsFloat();
			}
		}
		return Packed;
	}
	std::string TextOf(const FRecordset& One, std::string_view Field)
	{
		return std::string(One.Get(Field).AsStr());
	}

	void WindowTests()
	{
		Run("packing: the window packs part of a line, goes on with what is left, and ends when nothing is", []
		{
			const FPackingWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Transfer = World.Ready(Env, {{World.Product, 10}, {World.Desk, 4}});
				Base::Write(Transfer.Related("move_line_ids"), Env.Vals({{"picked", true}}));
				const FRecordset Stale = Open(Transfer);
				const FRecordset First = Open(Transfer);
				CHECK_EQ(First.Related("line_ids").Num(), 2U);
				for (const FRecordset&& Line : First.Related("line_ids"))
				{ // all that is left, to begin with
					CHECK_EQ(Line.Get("quantity").AsFloat(), Line.Get("quantity_left").AsFloat());
				}
				Choose(First, World.Product, 6);
				const FRecordset Second = WindowOf(Env, First.Call(Stock::PackAndGoOn));
				const FRecordset Box = Second.Related("package_choice_ids");
				CHECK_EQ(Box.Num(), 1U);
				CHECK_EQ(TextOf(Second, "last_packed"), "Put in " + TextOf(Box, "name") + ".");
				CHECK_EQ(Second.Related("line_ids").Num(), 2U);
				CHECK_EQ(Second.Related("packed_line_ids").Get("quantity").AsFloat(), 6.0);
				const std::map<std::string, double> Parts = PackedOf(Transfer, World.Product);
				CHECK_EQ(Parts.size(), 2U);
				CHECK_EQ(Parts.at(""), 4.0);
				CHECK_EQ(Parts.at(TextOf(Box, "name")), 6.0);
				CHECK(Transfer.Related("move_line_ids").Filtered([](const FRecordset& Line)
				{ return !Line.Get("picked").AsBool(); })
				          .IsEmpty()); // both parts stay picked
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 10.0));
				CHECK_ERROR("This was packed already.", First.Call(Stock::Pack)); // the button pressed twice
				// The rest into the same package.
				Base::Write(Second, Env.Vals({{"result_package_id", FValue::Ref(Box.Id())}}));
				const FRecordset Last = WindowOf(Env, Second.Call(Stock::PackAndGoOn));
				CHECK(Last.Related("line_ids").IsEmpty());
				CHECK_EQ(Last.Related("packed_line_ids").Num(), 3U);
				CHECK_ERROR("Say how much of at least one item", Last.Call(Stock::Pack));
				Choose(Stale, World.Desk, 4);
				CHECK_ERROR("Desk: 0 Units can still be packed, not 4.", Stale.Call(Stock::Pack));
				CHECK(!RefusalOf([&]
				{ (Stale | Last).Call(Stock::Pack); })
				           .empty()); // one window at a time
				Transfer.Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(Transfer), "done");
				CHECK_EQ(TextOf(Box, "content_description"), "10 Lamp, 4 Desk");
				CHECK_ERROR("nothing is packed on it any more", Transfer.Call(Stock::OpenPacking));
				FPackageWorld::CheckPlaces(Env);
			});
		});

		Run("packing: what is picked is filled in, and all of it only when nothing is", []
		{
			const FPackingWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Transfer = World.Ready(Env, {{World.Product, 10}, {World.Desk, 4}});
				CHECK_EQ(TextOf(Open(Transfer), "hint"), "");
				const FRecordset Desk = Transfer.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				{ return Line.Related("product_id").Id() == World.Desk; });
				Base::Write(Desk, Env.Vals({{"picked", true}}));
				const FRecordset Window = Open(Transfer);
				CHECK_EQ(TextOf(Window, "hint"), "Only what is picked is filled in.");
				CHECK_EQ(Window.Related("line_ids").Num(), 2U); // the other is there for whoever says how much
				const FRecordset Next = WindowOf(Env, Window.Call(Stock::PackAndGoOn));
				CHECK((PackedOf(Transfer, World.Product) == std::map<std::string, double>{{"", 10.0}}));
				CHECK(!PackedOf(Transfer, World.Desk).contains(""));
				// All that is picked is packed: the rest still goes in only when somebody says so.
				CHECK_EQ(Next.Related("line_ids").Get("quantity").AsFloat(), 0.0);
				CHECK_ERROR("Say how much of at least one item goes in.", Next.Call(Stock::Pack));
				Choose(Next, World.Product, 10);
				Next.Call(Stock::Pack);
				CHECK(Transfer.Related("left_to_pack_ids").IsEmpty());
			});
		});

		Run("packing: a window packs no more items than it shows, and says how many more there are", []
		{
			const FPackingWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Transfer = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Receipts)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(World.Shelf)}}));
				Base::Write(Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 201, 0, World.Phone)}), Env.Vals({{"picking_id", FValue::Ref(Transfer.Id())}}));
				Transfer.Call(Stock::ReserveTransfer);
				const FRecordset Lines = Transfer.Related("move_line_ids");
				CHECK_EQ(Lines.Num(), 201U);
				const FRecordset Window = Open(Transfer);
				CHECK_EQ(Window.Related("line_ids").Num(), 200U);
				CHECK(Has(TextOf(Window, "hint"), "Items left that are not shown here, and not packed by this: 1."));
				// The one left out is reached by picking it.
				const FRecordset LeftOut = Lines - Window.Related("line_ids").Mapped("move_line_id");
				Base::Write(LeftOut, Env.Vals({{"picked", true}}));
				CHECK(Open(Transfer).Related("line_ids").Mapped("move_line_id").Contains(LeftOut.Id()));
				Base::Write(LeftOut, Env.Vals({{"picked", false}}));
				const FRecordset Next = WindowOf(Env, Window.Call(Stock::PackAndGoOn));
				CHECK_EQ(PackedOf(Transfer, World.Phone).at(""), 1.0);
				CHECK_EQ(Next.Related("line_ids").Related("move_line_id").Id(), LeftOut.Id());
				CHECK_EQ(TextOf(Next, "hint"), ""); // it shows all there is
			});
		});

		Run("packing: an item the window does not show is looked for in it, and goes in with those chosen", []
		{
			const FPackingWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Transfer = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Receipts)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(World.Shelf)}}));
				Base::Write(Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 203, 0, World.Phone)}), Env.Vals({{"picking_id", FValue::Ref(Transfer.Id())}}));
				Transfer.Call(Stock::ReserveTransfer);
				const FRecordset Lines = Transfer.Related("move_line_ids");
				const FRecordset Window = Open(Transfer);
				CHECK(Window.Get("more_left").AsBool());
				const std::vector<st_id> Hidden = (Lines - Window.Related("line_ids").Mapped("move_line_id")).Ids();
				CHECK_EQ(Hidden.size(), 3U);
				const std::vector<std::string> Numbers{"SN-25", "SN-250", "SN-251"};
				for (size_t Index = 0; Index < Hidden.size(); ++Index)
				{
					Base::Write(Lines.Browse({Hidden.at(Index)}), Env.Vals({{"lot_name", std::string_view(Numbers.at(Index))}}));
				}
				const auto LookFor = [&](const FRecordset& In, std::string_view Name)
				{
					Base::Write(In, Env.Vals({{"look_for", Name}}));
					return WindowOf(Env, In.Call(Stock::LookFor));
				};
				const auto GoIn = [](const FRecordset& In)
				{
					std::vector<st_id> Out;
					for (const FRecordset&& Item : In.Related("line_ids"))
					{
						if (Item.Get("quantity").AsFloat() > 0)
						{
							Out.push_back(Item.Related("move_line_id").Id());
						}
					}
					return Out;
				};
				CHECK_ERROR("Say what to look for", Window.Call(Stock::LookFor));
				CHECK_ERROR("Say what to look for", LookFor(Window, "  "));
				CHECK_ERROR("Nothing that is left to pack here has \"SN-9\" in its name", LookFor(Window, "SN-9"));
				CHECK_ERROR("That would be 203 items, and one window packs 200 at the most", LookFor(Window, "phon"));
				// A number that is just what was asked for, and nobody means the 200 the window was opened with.
				const FRecordset First = LookFor(Window, "SN-25");
				CHECK_EQ(First.Related("line_ids").Num(), 200U);
				CHECK_EQ(GoIn(First), std::vector<st_id>{Hidden.at(0)});
				CHECK(Has(TextOf(First, "hint"), "not packed by this: 3."));
				// Part of a number finds each that has it; what was found and said before stays.
				const FRecordset Both = LookFor(First, "sn-251");
				CHECK_EQ(GoIn(Both), (std::vector<st_id>{Hidden.at(2), Hidden.at(0)}));
				const FRecordset All = LookFor(Both, " N-25\n");
				CHECK_EQ(GoIn(All), Hidden);
				const FRecordset Next = WindowOf(Env, All.Call(Stock::PackAndGoOn));
				CHECK_EQ(Next.Related("packed_line_ids").Ids().size(), 3U);
				CHECK_EQ(Next.Related("line_ids").Num(), 200U);
				CHECK(!Next.Get("more_left").AsBool());
				CHECK_ERROR("Nothing that is left to pack here has \"SN-251\"", LookFor(Next, "SN-251")); // packed already
				// The package and its type are still chosen in the window that comes back.
				const FRecordset Box = Next.Related("package_choice_ids");
				Base::Write(Next, Env.Vals({{"result_package_id", FValue::Ref(Box.Id())}}));
				CHECK_ERROR("Nothing that is left", LookFor(Next, "Lamp"));
				CHECK_EQ(LookFor(Next, "Phone").Related("result_package_id").Id(), Box.Id());
			});
		});

		Run("packing: never more than is left, never less than nothing, and no parts a unit has not", []
		{
			const FPackingWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Transfer = World.Ready(Env, {{World.Product, 10}});
				const FRecordset Window = Open(Transfer);
				Choose(Window, World.Product, 10.0001);
				CHECK_ERROR("Lamp: 10 Units can still be packed, not 10.0001.", Window.Call(Stock::Pack));
				Choose(Window, World.Product, 0);
				CHECK_ERROR("Say how much of at least one item goes in.", Window.Call(Stock::Pack));
			});
			CHECK_ERROR("You cannot pack less than nothing.", World.AsSal([&](FEnv& Env)
			{ Choose(Open(World.Ready(Env, {{World.Product, 10}})), World.Product, -1); }));
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Transfer = World.Ready(Env, {{World.Product, 10}});
				const FRecordset Window = Open(Transfer);
				Choose(Window, World.Product, 2.505);
				CHECK_ERROR("Lamp is packed in steps of 0.01: 2.505 is not one.", Window.Call(Stock::Pack));
				CHECK((PackedOf(Transfer, World.Product) == std::map<std::string, double>{{"", 10.0}}));
				// All that is left goes in, whatever amount it is; and a unit without a step has every part.
				const FRecordset Odd = World.Ready(Env, {{World.Desk, 2.505}});
				Open(Odd).Call(Stock::Pack);
				CHECK(Odd.Related("left_to_pack_ids").IsEmpty());
				Base::Write(Env.Sudo()["uom.uom"].Browse({World.Units}), Env.Sudo().Vals({{"rounding", 0.0}}));
				Window.Call(Stock::Pack);
				CHECK_EQ(PackedOf(Transfer, World.Product).at(""), 7.495);
			});
		});

		Run("packing: one item goes into packages of one size, the last with what remains, and what was not chosen stays", []
		{
			const FPackingWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = World.Ready(Env, {{World.Product, 12}, {World.Desk, 1}});
				const auto InSizes = [&](double Quantity, double Size)
				{
					const FRecordset Window = Open(Transfer);
					Choose(Window, World.Product, Quantity);
					Base::Write(Window, Env.Vals({{"package_capacity", FValue(Size)}}));
					return Window;
				};
				CHECK(std::string(InSizes(10, 4).Call(Stock::Pack)).starts_with("Packed into 3 packages"));
				std::vector<double> Sizes;
				for (const auto& [Name, Quantity] : PackedOf(Transfer, World.Product))
				{
					Sizes.push_back(Quantity);
				}
				CHECK(Sizes == std::vector<double>({2, 4, 4, 2})); // two lie loose, then the packages by their numbers
				CHECK_EQ(Transfer.Related("move_ids").Filtered([&](const FRecordset& Move)
				{ return Move.Related("product_id").Id() == World.Product; })
				             .Get("quantity")
				             .AsFloat(),
				         12.0);
				CHECK_ERROR("steps of 0.01", InSizes(2, 0.005).Call(Stock::Pack));
				CHECK_ERROR("cannot be negative", Env.Atomic([&]
				{ InSizes(2, -1); }));

				const FRecordset Both = Open(Transfer);
				Base::Write(Both, Env.Vals({{"package_capacity", 1.0}}));
				CHECK_ERROR("one item at a time", Both.Call(Stock::Pack));

				CHECK(!std::string(InSizes(2, 5).Call(Stock::Pack)).starts_with("Packed into")); // more than there is: one package
				CHECK_EQ(PackedOf(Transfer, World.Product).size(), 4U);
			});
		});

		Run("packing: one press makes 500 packages at the most", []
		{
			const FPackingWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = World.Ready(Env, {{World.Product, 501}});
				const FRecordset Window = Open(Transfer);
				Base::Write(Window, Env.Vals({{"package_capacity", 1.0}}));
				CHECK_ERROR("more than 500 packages", Window.Call(Stock::Pack));
				Choose(Window, World.Product, 500);
				CHECK(std::string(Window.Call(Stock::Pack)).starts_with("Packed into 500 packages"));
			});
		});

		Run("packing: a transfer that holds nothing has nothing to pack", []
		{
			const FPackingWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 3}})});
				CHECK_ERROR("There is nothing to pack", Transfer.Call(Stock::OpenPacking));
				CHECK_EQ(TextOf(Transfer, "packing_summary"), "");
			});
		});

		Run("packing: taken out again, the goods are one line with the rest and are packed anew", []
		{
			const FPackingWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Transfer = World.Ready(Env, {{World.Product, 10}});
				FRecordset Window = Open(Transfer);
				Choose(Window, World.Product, 4);
				Window = WindowOf(Env, Window.Call(Stock::PackAndGoOn));
				Window = WindowOf(Env, Window.Related("packed_line_ids").Call(Stock::TakeOutAndPackOn));
				CHECK_EQ(TextOf(Window, "last_packed"), "These go into no package now.");
				CHECK_EQ(Transfer.Related("move_line_ids").Num(), 1U);
				CHECK_EQ(Window.Related("line_ids").Get("quantity_left").AsFloat(), 10.0);
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 10.0));
				// A line that says something else of its goods stays by itself.
				Choose(Window, World.Product, 4);
				Window.Call(Stock::Pack);
				const FRecordset Boxed = Transfer.Related("move_line_ids").Filtered([](const FRecordset& Line)
				{ return !Line.Related("result_package_id").IsEmpty(); });
				Base::Write(Boxed, Env.Vals({{"picked", true}}));
				Boxed.Call(Stock::TakeOutOfPack);
				CHECK_EQ(Transfer.Related("move_line_ids").Num(), 2U);
				CHECK((PackedOf(Transfer, World.Product) == std::map<std::string, double>{{"", 10.0}}));
			});
		});
	}

	void GoodsTests()
	{
		Run("packing: lots are packed each for itself, and serial numbers piece by piece", []
		{
			const FPackingWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Transfer = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Receipts)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(World.Shelf)}}));
				for (const auto& [Item, Quantity] : {std::pair{World.Milk, 8.0}, {World.Phone, 3.0}})
				{
					Base::Write(Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, Quantity, 0, Item)}), Env.Vals({{"picking_id", FValue::Ref(Transfer.Id())}}));
				}
				Transfer.Call(Stock::ReserveTransfer);
				// Nobody packs half a phone.
				const FRecordset Early = Open(Transfer);
				Choose(Early, World.Phone, 0.5);
				CHECK_ERROR("Phone is packed in steps of 1: 0.5 is not one.", Early.Call(Stock::Pack));
				Transfer.Call(Stock::NumberLines);
				const FRecordset Window = Open(Transfer);
				CHECK_EQ(Window.Related("line_ids").Num(), 4U);
				Choose(Window, World.Milk, 5);
				Window.Call(Stock::Pack);
				const FRecordset Milk = Transfer.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				{ return Line.Related("product_id").Id() == World.Milk; });
				CHECK_EQ(Milk.Num(), 2U);
				const std::vector<st_id> Both = Milk.Ids();
				CHECK(!TextOf(Milk.Browse({Both.front()}), "lot_name").empty());
				CHECK_EQ(TextOf(Milk.Browse({Both.front()}), "lot_name"), TextOf(Milk.Browse({Both.back()}), "lot_name"));
				CHECK_EQ(TextOf(Milk.Browse({Both.front()}), "packed_share"), "5 of 8 packed");
				// Two pieces taken out of a package stay two lines.
				const FRecordset Pieces = Open(Transfer);
				Choose(Pieces, World.Phone, 1);
				Pieces.Call(Stock::Pack);
				const auto Phones = [&]
				{ return Transfer.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				  { return Line.Related("product_id").Id() == World.Phone; }); };
				Phones().Call(Stock::TakeOutOfPack);
				CHECK_EQ(Phones().Num(), 3U);
				Transfer.Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(Transfer), "done");
			});
		});

		Run("packing: into a package of this transfer alone, to one place, and no heavier than its type carries", []
		{
			const FPackingWorld World;
			st_id Crate = 0;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"weight", 2.0}}));
				Crate = FPackageWorld::MakeType(Env, "disposable", 1, 9);
				Env.Commit();
			});
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Transfer = World.Ready(Env, {{World.Product, 10}});
				const FRecordset Window = Open(Transfer);
				Base::Write(Window, Env.Vals({{"package_type_id", FValue::Ref(Crate)}}));
				CHECK_ERROR("would weigh 21", Window.Call(Stock::Pack));
			});
			World.AsSal([&](FEnv& Env)
			{
				const st_id Elsewhere = World.MakeFull(Env, 1);
				const FRecordset Transfer = World.Ready(Env, {{World.Product, 10}});
				FRecordset Window = Open(Transfer);
				Base::Write(Window, Env.Vals({{"package_type_id", FValue::Ref(Crate)}}));
				Choose(Window, World.Product, 4);
				Window = WindowOf(Env, Window.Call(Stock::PackAndGoOn));
				const FRecordset Box = Window.Related("package_choice_ids");
				CHECK_EQ(Box.Related("package_type_id").Id(), Crate);
				Base::Write(Window, Env.Vals({{"result_package_id", FValue::Ref(Box.Id())}}));
				Choose(Window, World.Product, 1);
				CHECK_ERROR("would weigh 11", Window.Call(Stock::Pack));
				Base::Write(Window, Env.Vals({{"result_package_id", FValue::Ref(Elsewhere)}}));
				CHECK_ERROR("This package is not one of this transfer's", Window.Call(Stock::Pack));
			});
			World.AsSal([&](FEnv& Env)
			{
				const st_id Moved = World.MakeFull(Env, 2);
				const FRecordset Transfer = World.MoveWhole(Env, {Moved});
				World.Fill(Env, 0, 3, World.Desk);
				Base::Write(Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Bin, World.Internal, 3, 0, World.Desk)}), Env.Vals({{"picking_id", FValue::Ref(Transfer.Id())}}));
				Transfer.Call(Stock::ReserveTransfer);
				const FRecordset Window = Open(Transfer);
				CHECK_EQ(Window.Related("package_choice_ids").Ids(), std::vector<st_id>{Moved}); // one moved whole takes more in
				Base::Write(Window, Env.Vals({{"result_package_id", FValue::Ref(Moved)}}));
				const FRecordset Line = Window.Related("line_ids").Related("move_line_id");
				Base::Write(Line, Env.Vals({{"location_dest_id", FValue::Ref(World.Output)}}));
				CHECK(Window.Get("has_several_places").AsBool());
				CHECK_ERROR("Say in \"Goes To\" where the whole package goes", Window.Call(Stock::Pack));
				Base::Write(Window, Env.Vals({{"location_dest_id", FValue::Ref(World.Shelf)}}));
				CHECK_ERROR("one of the places its goods were meant for", Window.Call(Stock::Pack));
				Base::Write(Window, Env.Vals({{"location_dest_id", FValue::Ref(World.Output)}}));
				Window.Call(Stock::Pack);
				CHECK_EQ(Line.Related("result_package_id").Id(), Moved);
				CHECK_EQ(Transfer.Related("move_line_ids").Mapped("location_dest_id").Ids(), std::vector<st_id>{World.Output}); // what was in it goes along
				Transfer.Call(Stock::ValidateTransfer);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Moved), World.Output);
			});
		});

		Run("packing: what goes in goes to the place said, and the rest of a line where it was meant for", []
		{
			const FPackingWorld World;
			World.AsSal([&](FEnv& Env)
			{
				World.Fill(Env, 0, 6);
				World.Fill(Env, 0, 3, World.Desk);
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 6}, {World.Desk, 3}})});
				Transfer.Call(Stock::ReserveTransfer);
				const FRecordset Desk = Transfer.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				{ return Line.Related("product_id").Id() == World.Desk; });
				const st_id Meant = Desk.Related("location_dest_id").Id();
				Base::Write(Desk, Env.Vals({{"location_dest_id", FValue::Ref(World.Output)}}));
				const FRecordset Window = Open(Transfer);
				CHECK_EQ(Window.Related("place_choice_ids").Num(), 2);
				for (const FRecordset&& Item : Window.Related("line_ids"))
				{
					Base::Write(Item, Env.Vals({{"quantity", FValue(2.0)}}));
				}
				Base::Write(Window, Env.Vals({{"location_dest_id", FValue::Ref(World.Output)}}));
				Window.Call(Stock::Pack);
				double Packed = 0;
				double Rest = 0;
				for (const FRecordset&& Line : Transfer.Related("move_line_ids"))
				{
					const bool bIn = !Line.Related("result_package_id").IsEmpty();
					const bool bLamp = Line.Related("product_id").Id() == World.Product;
					(bIn ? Packed : Rest) += Line.Get("quantity").AsFloat();
					CHECK_EQ(Line.Related("location_dest_id").Id(), bIn || !bLamp ? World.Output : Meant);
				}
				CHECK_EQ(Packed, 4.0);
				CHECK_EQ(Rest, 5.0);
			});
		});
	}

	void PageTests()
	{
		Run("packing: the page says what is left, what is packed where, and which packages there are", []
		{
			const FPackingWorld World;
			const st_id Kept = World.Kept({{World.Product, 10}, {World.Desk, 4}});
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({Kept});
				CHECK(Transfer.Get("shows_packing").AsBool());
				CHECK_EQ(TextOf(Transfer, "packing_summary"), "0 of 2 items packed");
				const FRecordset Window = Open(Transfer);
				Choose(Window, World.Product, 6);
				Window.Call(Stock::Pack);
			});
			const auto Look = [&](const std::function<void(const FRecordset&)>& At)
			{ World.AsSal([&](FEnv& Env)
			  { At(Env["stock.picking"].Browse({Kept})); }); };
			Look([&](const FRecordset& Transfer)
			{
				CHECK_EQ(TextOf(Transfer, "packing_summary"), "1 of 3 items packed");
				CHECK_EQ(Transfer.Related("left_to_pack_ids").Num(), 2U);
				CHECK_EQ(Transfer.Related("packing_line_ids").Num(), 3U);
				const FRecordset Box = Transfer.Related("packing_package_ids");
				CHECK_EQ(Box.Num(), 1U);
				for (const FRecordset&& Line : Transfer.Related("packing_line_ids"))
				{
					const bool bLamp = Line.Related("product_id").Id() == World.Product;
					CHECK_EQ(TextOf(Line, "packed_share"), bLamp ? "6 of 10 packed" : "0 of 4 packed");
					CHECK_EQ(TextOf(Line, "packed_into"), Line.Related("result_package_id").IsEmpty() ? std::string() : TextOf(Box, "name"));
				}
				// What is still to be packed stands on top, whichever line was there first.
				Transfer.Related("left_to_pack_ids").Filtered([&](const FRecordset& Line)
				{ return Line.Related("product_id").Id() == World.Product; })
					.Call(Stock::PutInPack);
				const FRecordset Again = Transfer.Env()["stock.picking"].Browse({Kept});
				const std::vector<st_id> Order = Again.Related("packing_line_ids").Ids();
				CHECK_EQ(Order.front(), Again.Related("left_to_pack_ids").Id());
				CHECK(Order.front() > Order.at(1)); // the lamps' line is the older one
				Box.Call(Stock::PutInPack);         // onto a pallet: that goes along too
			});
			Look([&](const FRecordset& Transfer)
			{
				CHECK_EQ(Transfer.Related("packing_package_ids").Num(), 3U);
				const FRecordset Desk = Transfer.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				{ return Line.Related("product_id").Id() == World.Desk; });
				Base::Write(Desk, Transfer.Env().Vals({{"quantity", 0.0}}));
				CHECK_EQ(TextOf(Desk, "packed_share"), ""); // nothing of it goes
				Base::Write(Desk, Transfer.Env().Vals({{"quantity", 4.0}}));
				Transfer.Call(Stock::ValidateTransfer);
			});
			Look([&](const FRecordset& Transfer)
			{
				CHECK(Transfer.Related("left_to_pack_ids").IsEmpty()); // done, it is asked no more
				CHECK_EQ(Transfer.Related("packing_line_ids").Num(), 3U);
				CHECK_EQ(Transfer.Related("packing_package_ids").Num(), 3U);
			});
		});

		Run("packing: a line in another unit says in its own how much is packed", []
		{
			const FPackingWorld World;
			World.AsSal([&](FEnv& Env)
			{
				World.Fill(Env, 0, 24);
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {})});
				Base::Write(Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 2, Env.Ref("stock.uom_dozens").Id())}), Env.Vals({{"picking_id", FValue::Ref(Transfer.Id())}}));
				Transfer.Call(Stock::ReserveTransfer);
				Base::Write(Transfer.Related("move_line_ids"), Env.Vals({{"uom_id", FValue::Ref(Env.Ref("stock.uom_dozens").Id())}, {"quantity", 2.0}}));
				const FRecordset Window = Open(Transfer);
				Choose(Window, World.Product, 0.5);
				Window.Call(Stock::Pack);
				CHECK_EQ(TextOf(Transfer.Related("left_to_pack_ids"), "packed_share"), "0.5 of 2 packed");
				CHECK(World.OnShelf(Env) == std::make_pair(24.0, 24.0));
			});
		});
	}

	void PeopleTests()
	{
		Run("packing: two who pack the same item at once never pack more than there is", []
		{
			const FPackingWorld World;
			const st_id Transfer = World.Kept({{World.Product, 10}});
			std::vector<st_id> Windows;
			World.AsSal([&](FEnv& Env)
			{
				for (int Nth = 0; Nth < 2; ++Nth)
				{
					Windows.push_back(Open(Env["stock.picking"].Browse({Transfer})).Id());
					Choose(Env["stock.put.in.pack"].Browse({Windows.back()}), World.Product, 6);
				}
			});
			const auto Pack = [](st_id Window)
			{ return [Window](FEnv& Env)
			  { Env["stock.put.in.pack"].Browse({Window}).Call(Stock::Pack); }; };
			CHECK(Has(AtOnce(Pack(Windows.at(0)), Pack(Windows.at(1)), true, World.Sal, World.Sal), "Lamp: 4 Units can still be packed, not 6."));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(PackedOf(Env["stock.picking"].Browse({Transfer}), World.Product).at(""), 4.0);
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 10.0));
			});
		});

		Run("packing: nobody packs without Inventory, in another's window, what another transfer moves, or for another company", []
		{
			const FPackingWorld World;
			const st_id Transfer = World.Kept({{World.Product, 10}});
			const st_id Other = World.Kept({{World.Desk, 4}});
			const FJsonDoc It{{"ids", {Transfer}}};
			CHECK(On(World.AsNobody, "stock.picking", "call/action_open_packing", It).Status != 200);
			const FRemote Opened = On(World.AsClerk, "stock.picking", "call/action_open_packing", It);
			CHECK_EQ(Opened.Status, 200);
			CHECK_EQ(Opened.Body["result"].value("target", ""), "new");
			const st_id Window = Opened.Body["result"].value("res_id", st_id{0});
			CHECK(On(World.AsAdmin, "stock.put.in.pack", "call/action_pack", FJsonDoc{{"ids", {Window}}}).Status != 200); // who began it packs it
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Mine = Env["stock.put.in.pack"].Browse({Window});
				const FRecordset Foreign = Env["stock.picking"].Browse({Other}).Related("move_line_ids");
				const auto Again = [&](const FEnv& Whose)
				{ Base::Create(Whose["stock.put.in.pack.line"], Whose.Vals({{"wizard_id", FValue::Ref(Window)}, {"move_line_id", FValue::Ref(Mine.Related("line_ids").Related("move_line_id").Id())}})); };
				CHECK_ERROR("you may not create", Again(Env)); // what is left puts the items there, nobody by hand
				CHECK_ERROR("An item is there once", Env.Atomic([&]
				{ Again(Env.Sudo()); }));
				Base::Write(Mine.Related("line_ids"), Env.Vals({{"move_line_id", FValue::Ref(Foreign.Id())}, {"quantity", 1.0}}));
				CHECK_ERROR("Only what this transfer moves is packed here.", Mine.Call(Stock::Pack));
			});
			st_id Away = 0;
			st_id AwayBox = 0;
			AsSystem([&](FEnv& Env)
			{
				AwayBox = Base::Create(Env["stock.package"], Env.Vals({{"company_id", FValue::Ref(World.South)}})).Id();
				const FRecordset Operation = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Away"}, {"code", "AWAY"}, {"company_id", FValue::Ref(World.South)}})).Related("out_type_id");
				Away = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(Operation.Id())}, {"company_id", FValue::Ref(World.South)}})).Id();
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				CHECK_ERROR(OutOfReach, Env["stock.picking"].Browse({Away}).Call(Stock::OpenPacking));
				CHECK_ERROR(OutOfReach, Base::Create(Env["stock.put.in.pack"], Env.Vals({{"picking_id", FValue::Ref(Away)}})));
				const FRecordset Mine = Open(Env["stock.picking"].Browse({Transfer}));
				CHECK_ERROR(OutOfReach, Base::Write(Mine, Env.Vals({{"result_package_id", FValue::Ref(AwayBox)}})));
			});
		});

		Run("packing: what a window names is asked for again when it packs, whoever put it there", []
		{
			const FPackingWorld World;
			const st_id Transfer = World.Kept({{World.Product, 10}});
			const st_id Other = World.Kept({{World.Desk, 4}});
			st_id Window = 0;
			World.AsSal([&](FEnv& Env)
			{
				Window = Open(Env["stock.picking"].Browse({Transfer})).Id();
				CHECK(!RefusalOf([&]
				{ Env["stock.picking"].Browse({Transfer, Other}).Call(Stock::OpenPacking); })
				           .empty());
				CHECK(!RefusalOf([&]
				{ Env["stock.picking"].Browse({Transfer, Other}).Related("move_line_ids").Call(Stock::TakeOutAndPackOn); })
				           .empty());
			});
			const auto RefusedWith = [&](const std::function<void(const FRecordset&)>& Change)
			{
				AsSystem([&](FEnv& Env)
				{
					Change(Env["stock.put.in.pack"].Browse({Window}));
					Env.Commit();
				});
				AsUser(World.Sal, [&](FEnv& Env)
				{ CHECK_ERROR(OutOfReach, Env["stock.put.in.pack"].Browse({Window}).Call(Stock::Pack)); });
			};
			const auto Name = [](const FRecordset& One, std::string_view Field, st_id Id)
			{ Base::Write(One, One.Env().Vals({{Field, (Id != 0) ? FValue::Ref(Id) : FValue()}})); };
			RefusedWith([&](const FRecordset& One)
			{ Name(One, "result_package_id", Base::Create(One.Env()["stock.package"], One.Env().Vals({{"company_id", FValue::Ref(World.South)}})).Id()); });
			RefusedWith([&](const FRecordset& One)
			{
				Name(One, "result_package_id", 0);
				Name(One, "package_type_id", Base::Create(One.Env()["stock.package.type"], One.Env().Vals({{"name", "Theirs"}, {"company_id", FValue::Ref(World.South)}})).Id());
			});
			const st_id Item = [&]
			{
				st_id Found = 0;
				AsSystem([&](FEnv& Env)
				{ Found = Env["stock.put.in.pack"].Browse({Window}).Related("line_ids").Related("move_line_id").Id(); });
				return Found;
			}();
			RefusedWith([&](const FRecordset& One)
			{
				Name(One, "package_type_id", 0);
				const FEnv Env = One.Env();
				const FRecordset Move = Env["stock.move"].Browse({World.MakeSouthMove(Env, World.Vendors, World.Customers, 1)});
				Name(One.Related("line_ids"), "move_line_id", FEngineWorld::MakeLine(Env, Move, World.Vendors, 1).Id());
			});
			RefusedWith([&](const FRecordset& One) { // an item somebody else wrote into it
				Name(One.Related("line_ids"), "move_line_id", Item);
				Base::Create(One.Env()["stock.put.in.pack.line"], One.Env().Vals({{"wizard_id", FValue::Ref(One.Id())}, {"move_line_id", FValue::Ref(One.Env()["stock.picking"].Browse({Other}).Related("move_line_ids").Id())}}));
			});
		});

		Run("packing: a transfer done or a line gone while the window was open is not packed", []
		{
			const FPackingWorld World;
			const st_id Transfer = World.Kept({{World.Product, 10}, {World.Desk, 4}});
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset It = Env["stock.picking"].Browse({Transfer});
				const FRecordset Window = Open(It);
				Base::Unlink(It.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				{ return Line.Related("product_id").Id() == World.Desk; }));
				Window.Call(Stock::Pack); // what is still there is packed
				CHECK((PackedOf(It, World.Desk).empty()));
				const FRecordset Late = Open(It);
				It.Call(Stock::ValidateTransfer);
				CHECK_ERROR("nothing is packed on it any more", Late.Call(Stock::Pack));
			});
		});
	}

	// Packs so much of a product on the transfer, and takes it out again. `After` is asked after each.
	void PackAndTakeOut(const FRecordset& Transfer, st_id Item, double Quantity, const std::function<void()>& After)
	{
		const FRecordset Window = Open(Transfer);
		Choose(Window, Item, Quantity);
		Window.Call(Stock::Pack);
		CHECK_EQ(Transfer.Related("move_line_ids").Num(), 2U);
		After();
		(Transfer.Related("move_line_ids") - Transfer.Related("left_to_pack_ids")).Call(Stock::TakeOutOfPack);
		CHECK_EQ(Transfer.Related("move_line_ids").Num(), 1U);
		After();
	}

	void BatchTests()
	{
		using StockBatchWorld::FBatchWorld;

		Run("packing: part of a line packed and taken out again changes nothing for who picks the round", []
		{
			const FBatchWorld World;
			const st_id Only = World.Ready({{World.Product, 10}});
			const st_id Batch = FBatchWorld::Batch({Only});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({Only});
				const FRecordset Row = StockBatchWorld::RowOf(Env, Batch, World.Product);
				PackAndTakeOut(Transfer, World.Product, 4, [&]
				{
					CHECK_EQ(Row.Get("quantity").AsFloat(), 10.0);
					CHECK(!Row.Get("changed").AsBool());
				});
				Row.Call(StockBatchWorld::PickAll);
				CHECK_EQ(TextOf(Row, "pick_state"), "picked");
				CHECK(StockBatchWorld::HeldFor(Env, Only) == std::make_pair(10.0, 0.0));
			});
		});

		Run("packing: a transfer taken out of its batch stays out while part of a line is packed and taken out again", []
		{
			const FBatchWorld World;
			const st_id Only = World.Ready({{World.Product, 10}});
			World.SetType({{"auto_batch", true}, {"batch_max_pickings", 5}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({Only});
				Base::Write(Transfer, Env.Vals({{"move_type", "one"}})); // ready only when all of it is held back
				PackAndTakeOut(Transfer, World.Product, 4, [&]
				{
					CHECK_EQ(StateOf(Transfer), "assigned");
					CHECK_EQ(Transfer.Related("move_ids").Get("quantity").AsFloat(), 10.0);
					CHECK_EQ(StockBatchWorld::BatchOf(Env, Only), 0);
				});
				// It would join one if it became ready anew.
				Transfer.Related("move_ids").Call(Stock::UnreserveMoves);
				Transfer.Call(Stock::ReserveTransfer);
				CHECK(StockBatchWorld::BatchOf(Env, Only) != 0);
			});
		});
	}

	// The stock of a product on the shelf, as PostgreSQL's rows are named to who keeps them.
	std::pair<const char*, st_id> StockOf(const FEnv& Env, st_id Place, st_id Item)
	{
		const st_id Quant = Base::Search(Env.Sudo()["stock.quant"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Item)}, {.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Place)}, {.Field = "package_id", .OperatorCode = ST_EQ, .Value = FValue()}}).Id();
		return {"stock_quant", Quant};
	}

	// Two transfers of the same two products hold them on lines in opposite order. Whoever packs a part of both, or takes it
	// out again, keeps the stock of both in the one order everybody does, whatever the order of the lines.
	void TogetherTests()
	{
		Run("packing: parts of several lines packed, and taken out, at once with others of the same stock never wait in a circle", []
		{
			const FPackingWorld World;
			const st_id Transfer = World.Kept({{World.Product, 10}, {World.Desk, 10}});
			std::pair<const char*, st_id> Lamps;
			std::pair<const char*, st_id> Desks;
			World.AsSal([&](FEnv& Env)
			{
				Lamps = StockOf(Env, World.Shelf, World.Product);
				Desks = StockOf(Env, World.Shelf, World.Desk);
				// What is picked comes first in the window: the desks, whose stock is the later one.
				Base::Write(Env["stock.picking"].Browse({Transfer}).Related("move_line_ids").Filtered([&](const FRecordset& Line)
				{ return Line.Related("product_id").Id() == World.Desk; }),
				            Env.Vals({{"picked", true}}));
			});
			CHECK(Lamps.second < Desks.second);
			const auto PackParts = [Transfer](FEnv& Env)
			{
				const FRecordset Window = Open(Env["stock.picking"].Browse({Transfer}));
				Base::Write(Window.Related("line_ids"), Env.Vals({{"quantity", 4.0}}));
				Window.Call(Stock::Pack);
			};
			const std::pair<std::string, std::string> Nobody{"", ""};
			CHECK(StandBetween(Lamps, PackParts, Desks) == Nobody);
			const auto TakeOut = [Transfer, &World](FEnv& Env)
			{
				const FRecordset It = Env["stock.picking"].Browse({Transfer});
				const FRecordset Boxed = It.Related("move_line_ids") - It.Related("left_to_pack_ids");
				CHECK_EQ(Boxed.Num(), 2U);
				const FRecordset BoxedDesks = Boxed.Filtered([&](const FRecordset& Line)
				{ return Line.Related("product_id").Id() == World.Desk; });
				(BoxedDesks | (Boxed - BoxedDesks)).Call(Stock::TakeOutOfPack);
				CHECK_EQ(It.Related("move_line_ids").Num(), 2U);
			};
			CHECK(StandBetween(Lamps, TakeOut, Desks) == Nobody);
		});

		Run("packing: two who pack parts of the same two products at once, their items in opposite order, both do", []
		{
			const FPackingWorld World;
			const st_id First = World.Kept({{World.Product, 10}, {World.Desk, 10}});
			const st_id Second = World.Kept({{World.Desk, 10}, {World.Product, 10}});
			const auto PackParts = [](st_id Transfer)
			{ return [Transfer](FEnv& Env)
			  {
				  const FRecordset Window = Open(Env["stock.picking"].Browse({Transfer}));
				  Base::Write(Window.Related("line_ids"), Env.Vals({{"quantity", 4.0}}));
				  Window.Call(Stock::Pack);
			  }; };
			CHECK_EQ(AtOnce(PackParts(First), PackParts(Second)), "");
			World.AsSal([&](FEnv& Env)
			{
				for (const st_id Transfer : {First, Second})
				{
					CHECK_EQ(PackedOf(Env["stock.picking"].Browse({Transfer}), World.Product).at(""), 6.0);
					CHECK_EQ(PackedOf(Env["stock.picking"].Browse({Transfer}), World.Desk).at(""), 6.0);
				}
				CHECK(World.OnShelf(Env) == std::make_pair(20.0, 20.0));
			});
		});
	}

	void SwitchedOffTests()
	{
		Run("packing: while packages are off a step that asks for them is packed, and shows no packages", []
		{
			const StockChainWorld::FChainWorld World("one_step", "pick_pack_ship", StockChainWorld::EDeliverySteps::AllAtOnce);
			World.Receive(6);
			st_id Transfer = 0;
			st_id Plain = 0;
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 6));
				Env["stock.move"].Browse({Chain.at(0)}).Call(Stock::FinishMoves, false);
				Transfer = Env["stock.move"].Browse({Chain.at(1)}).Related("picking_id").Id();
				Base::Write(Env["stock.picking"].Browse({Transfer}).Related("picking_type_id"), Env.Vals({{"package_required", true}}));
				Plain = World.MakeTransfer(Env, {{World.Product, 1}});
				Env.Commit();
			});
			World.SwitchParts({{"group_tracking_lot", false}});
			const auto Read = [&](st_id Id, const char* Field)
			{ return On(World.AsClerk, "stock.picking", "read", FJsonDoc{{"ids", {Id}}, {"fields", {Field}}}).Body["records"][0].value(Field, FJsonDoc()); };
			CHECK_EQ(Read(Transfer, "shows_packing"), FJsonDoc(true));
			CHECK_EQ(Read(Plain, "shows_packing"), FJsonDoc(false));
			CHECK_EQ(Read(Transfer, "packing_summary"), FJsonDoc("0 of 1 items packed"));
			CHECK(Has(On(World.AsClerk, "stock.picking", "call/action_open_packing", FJsonDoc{{"ids", {Plain}}}).Body.dump(), "Nothing is packed on this transfer."));
			const auto Press = [&](const char* Model, const char* Method, st_id Id)
			{
				const FRemote Told = On(World.AsClerk, Model, std::string("call/") + Method, FJsonDoc{{"ids", {Id}}});
				CHECK_EQ(Told.Status, 200);
				return Told.Body["result"].is_object() ? Told.Body["result"].value("res_id", st_id{0}) : st_id{0};
			};
			const st_id Window = Press("stock.picking", "action_open_packing", Transfer);
			const FRemote Items = On(World.AsClerk, "stock.put.in.pack.line", "search", FJsonDoc{{"domain", {{"wizard_id", "=", Window}}}});
			CHECK_EQ(On(World.AsClerk, "stock.put.in.pack.line", "write", FJsonDoc{{"ids", Items.Body["ids"]}, {"values", {{"quantity", 4}}}}).Status, 200);
			const st_id Next = Press("stock.put.in.pack", "action_pack_and_go_on", Window);
			CHECK_EQ(Read(Transfer, "packing_summary"), FJsonDoc("1 of 2 items packed"));
			Press("stock.put.in.pack", "action_pack", Next);
			CHECK_EQ(On(World.AsClerk, "stock.picking", "call/button_validate", FJsonDoc{{"ids", {Transfer}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Boxes = Env["stock.picking"].Browse({Transfer}).Related("move_line_ids").Mapped("result_package_id");
				CHECK_EQ(Boxes.Num(), 2U); // each time a new one
				FPackageWorld::CheckPlaces(Env);
			});
			const std::string Form = FLocationWorld::Screen(World.AsClerk, "stock.picking", "form");
			CHECK(Has(Form, "name=\"packing\"") && !Has(Form, "packing_package_ids"));
			const std::string Asked = FLocationWorld::Screen(World.AsClerk, "stock.put.in.pack", "form");
			CHECK(Has(Asked, "action_pack_and_go_on") && !Has(Asked, "result_package_id") && !Has(Asked, "package_type_id"));
		});
	}

	void AppsStockPackingTestsEach()
	{
		WindowTests();
		GoodsTests();
		PageTests();
		PeopleTests();
		BatchTests();
		TogetherTests();
		SwitchedOffTests();
	}
} // namespace

extern const FArea AppsStockPackingTests;
constinit const FArea AppsStockPackingTests("stock packing", {}, AppsStockPackingTestsEach);
