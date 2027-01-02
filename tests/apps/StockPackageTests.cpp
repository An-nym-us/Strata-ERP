// Packages that move: where a package is follows from what is in it, through receipts, whole moves, goods taken out, nesting,
// packing and unpacking.
#include "StockPackageWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "stock/StockPackages.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockPackageWorld;

namespace
{
	// A transfer's "Cancel" button.
	constexpr TMethod<bool()> CancelTransfer{"action_cancel"};

	void PlaceTests()
	{
		Run("packages: one is numbered, is nowhere while empty, and where its goods are once they are done", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Box = FPackageWorld::MakePackage(Env);
				const st_id Next = FPackageWorld::MakePackage(Env);
				CHECK_EQ(std::string(FPackageWorld::One(Env, Box).Get("name").AsStr()), "PACK0000001");
				CHECK_EQ(std::string(FPackageWorld::One(Env, Next).Get("name").AsStr()), "PACK0000002");
				CHECK_EQ(std::string(Base::Create(Env["stock.package"], Env.Vals({{"name", "Mine"}})).Get("name").AsStr()), "Mine");
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), 0);
				CHECK_EQ(FPackageWorld::One(Env, Box).Related("company_id").Id(), World.Company);
				World.Fill(Env, Box, 3);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), World.Shelf);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Next), 0);
				CHECK_ERROR(TwoPlaces, World.Fill(Env, Box, 1, 0, World.Bin));
			});
		});

		Run("packages: nobody types where a package is or whose it is", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Box = FPackageWorld::MakePackage(Env);
				const FRecordset One = FPackageWorld::One(Env, Box);
				CHECK_ERROR("move it with a transfer", Base::Write(One, Env.Vals({{"location_id", FValue::Ref(World.Bin)}})));
				CHECK_ERROR("move it with a transfer", Base::Write(One, Env.Vals({{"location_id", FValue()}})));
				CHECK_ERROR("move it with a transfer", Base::Write(One, Env.Vals({{"company_id", FValue()}})));
				CHECK_ERROR("move it with a transfer", Base::Create(Env["stock.package"], Env.Vals({{"location_id", FValue::Ref(World.Bin)}})));
				// One made for no company is of the company at work: it would be everybody's to see.
				CHECK_EQ(Base::Create(Env["stock.package"], Env.Vals({{"company_id", FValue()}})).Related("company_id").Id(), World.Company);
			});
		});

		Run("packages: goods taken out of one leave it where it is, all of them leave it empty and nowhere", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Box = World.MakeFull(Env, 5);
				Base::Write(FPackageWorld::One(Env, Box), Env.Vals({{"shipping_weight", FValue(7.5)}}));
				const auto TakeOut = [&](double Quantity)
				{
					const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Bin, 0, Quantity)});
					Out.Call(Stock::ConfirmMoves);
					Out.Call(Stock::ReserveMoves);
					CHECK_EQ(Out.Related("move_line_ids").Related("package_id").Id(), Box);
					Out.Call(Stock::FinishMoves, false);
				};
				TakeOut(2);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), World.Shelf);
				CHECK_EQ(FPackageWorld::Held(Env, Box, World.Shelf, World.Product), 3.0);
				CHECK_EQ(FPackageWorld::Held(Env, 0, World.Bin, World.Product), 2.0);
				CHECK_EQ(FPackageWorld::One(Env, Box).Get("shipping_weight").AsFloat(), 7.5);
				TakeOut(3);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), 0);
				CHECK_EQ(FPackageWorld::One(Env, Box).Get("shipping_weight").AsFloat(), 0.0);
				CHECK_EQ(FPackageWorld::One(Env, Box).Related("company_id").Id(), World.Company);
				FPackageWorld::CheckPlaces(Env);
			});
		});
	}

	void WholeTests()
	{
		Run("packages: added to a transfer, a package brings lines for all in it and in those inside it, and goes with them", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Pallet = World.MakeFull(Env, 1);
				const st_id Box = World.MakeFull(Env, 2, World.Desk, Pallet);
				const st_id Tin = World.MakeFull(Env, 3, 0, Box);
				const st_id Empty = FPackageWorld::MakePackage(Env, Box);
				const FRecordset Transfer = World.MoveWhole(Env, {Pallet});
				CHECK_EQ(Transfer.Related("move_line_ids").Ids().size(), 3U);
				CHECK_EQ(Transfer.Related("move_ids").Ids().size(), 2U); // one for each product
				for (const FRecordset&& Line : Transfer.Related("move_line_ids"))
				{
					CHECK_EQ(Line.Related("package_id").Id(), Line.Related("result_package_id").Id());
					CHECK_EQ(Line.Related("location_dest_id").Id(), World.Bin);
				}
				CHECK_EQ(FEngineWorld::OnShelf(Env, World.Shelf, World.Product).second, 4.0); // held back
				Transfer.Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(Transfer), "done");
				for (const st_id Package : {Pallet, Box, Tin, Empty})
				{
					CHECK_EQ(FPackageWorld::PlaceOf(Env, Package), World.Bin);
				}
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Tin), Box);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Box), Pallet);
				CHECK_EQ(FPackageWorld::Held(Env, Tin, World.Bin, World.Product), 3.0);
				CHECK_EQ(Transfer.Related("package_ids").Id(), Pallet);
				FPackageWorld::CheckPlaces(Env);
				CHECK_ERROR("not put on a done or cancelled transfer", Base::Write(Transfer, Env.Vals({{"package_ids", FValue::Ids(std::vector<st_id>{})}})));
			});
		});

		Run("packages: taken off a transfer, a package takes its lines with it; one with nothing in it or elsewhere is refused", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Box = World.MakeFull(Env, 2);
				const st_id Other = World.MakeFull(Env, 3);
				const FRecordset Transfer = World.MoveWhole(Env, {Box, Other});
				CHECK_EQ(Transfer.Related("move_line_ids").Ids().size(), 2U);
				Base::Write(Transfer, Env.Vals({{"package_ids", FValue::Ids(&Box, 1, ST_IDS_REMOVE)}}));
				CHECK_EQ(Transfer.Related("move_line_ids").Related("package_id").Id(), Other);
				CHECK_EQ(FEngineWorld::OnShelf(Env, World.Shelf, World.Product).second, 3.0);
				const st_id Nothing = FPackageWorld::MakePackage(Env);
				CHECK_ERROR("holds no stock", Base::Write(Transfer, Env.Vals({{"package_ids", FValue::Ids(&Nothing, 1, ST_IDS_ADD)}})));
				const st_id Away = FPackageWorld::MakePackage(Env);
				World.Fill(Env, Away, 1, 0, World.Output);
				CHECK_ERROR("is not at a place this transfer takes from", Base::Write(Transfer, Env.Vals({{"package_ids", FValue::Ids(&Away, 1, ST_IDS_ADD)}})));
			});
		});

		Run("packages: what another transfer holds back of a package keeps it from being added; what this one took from it is taken again whole", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Box = World.MakeFull(Env, 5);
				const FRecordset Order = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 2}})});
				Order.Call(Stock::ReserveTransfer);
				CHECK_EQ(Order.Related("move_line_ids").Related("package_id").Id(), Box);
				CHECK_ERROR("is held back for something else", World.MoveWhole(Env, {Box}));
				Base::Write(Order, Env.Vals({{"package_ids", FValue::Ids(&Box, 1, ST_IDS_ADD)}}));
				CHECK_EQ(Order.Related("move_line_ids").Get("quantity").AsFloat(), 5.0); // one line, of all of it
				Order.Call(Stock::ValidateTransfer);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), World.Customers);
				CHECK_EQ(FPackageWorld::One(Env, Box).Related("company_id").Id(), World.Company); // who sent it
			});
		});

		Run("packages: reserved whole, a disposable package goes along and a reusable one is emptied; a part of one never takes it along", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				st_id Reusable = 0;
				AsSystem([&](FEnv& System)
				{
					Reusable = FPackageWorld::MakeType(System, "reusable");
					System.Commit();
				});
				const auto Reserve = [&](st_id Item, double Quantity)
				{
					const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{Item, Quantity}})});
					Transfer.Call(Stock::ReserveTransfer);
					return Transfer;
				};
				const st_id Box = World.MakeFull(Env, 4);
				const st_id Crate = World.MakeFull(Env, 4, World.Desk, 0, Reusable);
				const FRecordset Part = Reserve(World.Product, 3);
				CHECK(Part.Related("move_line_ids").Related("result_package_id").IsEmpty());
				Part.Call(CancelTransfer);
				const FRecordset All = Reserve(World.Product, 4);
				CHECK_EQ(All.Related("move_line_ids").Related("result_package_id").Id(), Box);
				const FRecordset OutOfCrate = Reserve(World.Desk, 4);
				CHECK(OutOfCrate.Related("move_line_ids").Related("result_package_id").IsEmpty());
				All.Call(Stock::ValidateTransfer);
				OutOfCrate.Call(Stock::ValidateTransfer);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), World.Customers);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Crate), 0);
				FPackageWorld::CheckPlaces(Env);
			});
		});

		Run("packages: a box moved by itself leaves its pallet; a pallet moved without all in it is refused with the way out", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Pallet = World.MakeFull(Env, 1);
				const st_id Box = World.MakeFull(Env, 2, 0, Pallet);
				const st_id Left = World.MakeFull(Env, 3, 0, Pallet);
				World.MoveWhole(Env, {Box}).Call(Stock::ValidateTransfer);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), World.Bin);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Box), 0);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Pallet), World.Shelf);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Left), Pallet);
				const FRecordset Transfer = World.MoveWhole(Env, {Pallet});
				const FRecordset OfLeft = Transfer.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				{ return Line.Related("package_id").Id() == Left; });
				Base::Write(OfLeft, Env.Vals({{"quantity", FValue(1.0)}})); // two of its three stay
				CHECK_ERROR(TwoPlaces, Transfer.Call(Stock::ValidateTransfer));
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Pallet), World.Shelf); // nothing of it happened
				Base::Unlink(OfLeft);
				CHECK_ERROR(TwoPlaces, Transfer.Call(Stock::ValidateTransfer));
				FPackageWorld::CheckPlaces(Env);
			});
		});

		Run("packages: a container of packages alone follows them: a pallet used once does, a reusable one when it is added itself", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				st_id Reusable = 0;
				AsSystem([&](FEnv& System)
				{
					Reusable = FPackageWorld::MakeType(System, "reusable");
					System.Commit();
				});
				const st_id Once = FPackageWorld::MakePackage(Env);
				const st_id Rack = FPackageWorld::MakePackage(Env, 0, Reusable);
				const st_id Named = FPackageWorld::MakePackage(Env, 0, Reusable);
				const st_id InOnce = World.MakeFull(Env, 1, 0, Once);
				const st_id InRack = World.MakeFull(Env, 1, 0, Rack);
				const st_id InNamed = World.MakeFull(Env, 1, 0, Named);
				const st_id Second = World.MakeFull(Env, 1, 0, Named);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Rack), World.Shelf);
				World.MoveWhole(Env, {InOnce, InRack, Named}).Call(Stock::ValidateTransfer);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, InOnce), Once);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Once), World.Bin);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, InRack), 0);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Rack), 0);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, InNamed), Named);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Named), World.Bin);
				FPackageWorld::CheckPlaces(Env);
				// Named whole, nothing in it stays behind.
				World.MoveWhole(Env, {InOnce}, World.Shelf).Call(Stock::ValidateTransfer);
				const FRecordset Back = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Internal)}, {"location_id", FValue::Ref(World.Bin)}, {"location_dest_id", FValue::Ref(World.Output)}, {"package_ids", FValue::Ids(&Named, 1)}}));
				Base::Unlink(Back.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				{ return Line.Related("package_id").Id() == Second; }));
				CHECK_ERROR(TwoPlaces, Back.Call(Stock::ValidateTransfer));
			});
		});

		Run("packages: what a transfer did not move of the packages named on it is not named on it once it is done", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Gone = World.MakeFull(Env, 1);
				const st_id Stayed = World.MakeFull(Env, 2);
				const FRecordset Transfer = World.MoveWhole(Env, {Gone, Stayed});
				Base::Unlink(Transfer.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				{ return Line.Related("package_id").Id() == Stayed; }));
				Transfer.Call(Stock::ValidateTransfer);
				CHECK_EQ(Transfer.Related("package_ids").Ids(), std::vector<st_id>{Gone});
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Stayed), World.Shelf);
			});
		});

		Run("packages: sent to a customer a package is there with what is in it, and comes back whole", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Pallet = FPackageWorld::MakePackage(Env);
				const st_id Box = World.MakeFull(Env, 2, 0, Pallet);
				const st_id Tin = World.MakeFull(Env, 3, 0, Pallet);
				World.MoveWhole(Env, {Pallet}, World.Customers, World.Deliveries).Call(Stock::ValidateTransfer);
				for (const st_id Package : {Pallet, Box, Tin})
				{
					CHECK_EQ(FPackageWorld::PlaceOf(Env, Package), World.Customers);
				}
				CHECK_EQ(std::string(FPackageWorld::One(Env, Pallet).Get("content_description").AsStr()), "5 Lamp");
				// One of the two comes back: it leaves the pallet the customer keeps.
				const auto Return = [&](st_id Package, double Quantity)
				{
					const FRecordset Back = Env["stock.move"].Browse({World.MakeMove(Env, World.Customers, World.Shelf, 0, Quantity)});
					Back.Call(Stock::ConfirmMoves);
					Base::Write(Back.Related("move_line_ids"), Env.Vals({{"package_id", FValue::Ref(Package)}, {"result_package_id", FValue::Ref(Package)}}));
					Back.Call(Stock::FinishMoves, false);
				};
				Return(Box, 2);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), World.Shelf);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Box), 0);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Pallet), World.Customers);
				Return(Tin, 3);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Tin), Pallet); // all that was in it: the pallet came too
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Pallet), World.Shelf);
				CHECK_EQ(std::string(FPackageWorld::One(Env, Pallet).Get("content_description").AsStr()), "3 Lamp");
			});
		});
	}

	void NestingTests()
	{
		Run("packages: put into another, an empty container is where they are; from two places, too deep or in a circle is refused", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const auto PutInto = [&](st_id Package, st_id Around)
				{ Base::Write(FPackageWorld::One(Env, Package), Env.Vals({{"parent_package_id", Around ? FValue::Ref(Around) : FValue()}})); };
				const st_id Box = World.MakeFull(Env, 1);
				const st_id Pallet = FPackageWorld::MakePackage(Env);
				const st_id Away = FPackageWorld::MakePackage(Env);
				World.Fill(Env, Away, 1, 0, World.Bin);
				PutInto(Box, Pallet);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Pallet), World.Shelf);
				CHECK_ERROR(TwoPlaces, PutInto(Away, Pallet));
				CHECK_ERROR(TwoPlaces, PutInto(Away, Box));
				CHECK_ERROR("below itself", PutInto(Pallet, Box));
				CHECK_ERROR("below itself", PutInto(Pallet, Pallet));
				PutInto(Box, 0);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Pallet), 0);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), World.Shelf);
				st_id Outer = 0;
				std::vector<st_id> Nested;
				for (size_t Depth = 1; Depth <= Stock::DeepestNesting; ++Depth)
				{
					Outer = FPackageWorld::MakePackage(Env, Outer);
					Nested.push_back(Outer);
				}
				const st_id Middle = Nested.at(1);
				CHECK_ERROR("5 deep at most", FPackageWorld::MakePackage(Env, Outer));
				CHECK_ERROR("5 deep at most", PutInto(Nested.at(0), Box)); // five of them below one
				PutInto(Middle, Box);                                      // four
				CHECK(!RefusalOf([&]
				{ Env.Atomic([&]
				  { Base::Unlink(FPackageWorld::One(Env, Middle)); }); })
				           .empty()); // others are in it
				FPackageWorld::CheckPlaces(Env);
			});
		});

		Run("packages: Put in Pack packs what is picked, then the rest, then the packages themselves; taken out, goods go loose", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				World.Fill(Env, 0, 6);
				World.Fill(Env, 0, 4, World.Desk);
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 6}, {World.Desk, 4}})});
				CHECK_ERROR("nothing to pack", Transfer.Call(Stock::PutInPack));
				Transfer.Call(Stock::ReserveTransfer);
				const auto LineOf = [&](st_id Item)
				{ return Transfer.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				  { return Line.Related("product_id").Id() == Item; }); };
				Base::Write(LineOf(World.Product), Env.Vals({{"picked", true}}));
				const std::string Told(Transfer.Call(Stock::PutInPack));
				const FRecordset First = LineOf(World.Product).Related("result_package_id");
				CHECK(!First.IsEmpty() && Has(Told, std::string(First.Get("name").AsStr())));
				CHECK(LineOf(World.Desk).Related("result_package_id").IsEmpty());
				Base::Write(LineOf(World.Product), Env.Vals({{"picked", false}}));
				Transfer.Call(Stock::PutInPack);
				const FRecordset Second = LineOf(World.Desk).Related("result_package_id");
				CHECK(!Second.IsEmpty() && Second.Id() != First.Id());
				CHECK_EQ(LineOf(World.Product).Related("result_package_id").Id(), First.Id());
				CHECK_EQ(std::string(First.Get("content_description").AsStr()), "6 Lamp"); // not in it yet, on its way
				Transfer.Call(Stock::PutInPack);
				const st_id Around = First.Related("package_dest_id").Id();
				CHECK(Around != 0 && Second.Related("package_dest_id").Id() == Around);
				CHECK(First.Related("parent_package_id").IsEmpty()); // only once the transfer is done
				CHECK_EQ(std::string(FPackageWorld::One(Env, Around).Get("content_description").AsStr()), "6 Lamp, 4 Desk");
				LineOf(World.Desk).Call(Stock::TakeOutOfPack);
				CHECK(Second.Related("package_dest_id").IsEmpty()); // nothing brings it there any more
				CHECK_EQ(First.Related("package_dest_id").Id(), Around);
				Transfer.Call(Stock::ValidateTransfer);
				CHECK_EQ(First.Related("parent_package_id").Id(), Around);
				CHECK(First.Related("package_dest_id").IsEmpty());
				CHECK_EQ(First.Related("location_id").Id(), World.Customers);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Around), World.Customers);
				CHECK_EQ(std::string(FPackageWorld::One(Env, Around).Get("content_description").AsStr()), "6 Lamp");
				CHECK_ERROR("nothing to pack", Transfer.Call(Stock::PutInPack));
			});
		});

		Run("packages: whole boxes on a transfer are packed into a new one without the pallet the others stand on", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Pallet = FPackageWorld::MakePackage(Env);
				const st_id First = World.MakeFull(Env, 1, 0, Pallet);
				const st_id Second = World.MakeFull(Env, 1, 0, Pallet);
				const st_id Stays = World.MakeFull(Env, 1, 0, Pallet);
				const FRecordset Transfer = World.MoveWhole(Env, {First, Second});
				Transfer.Call(Stock::PutInPack);
				const st_id Around = FPackageWorld::GoesInto(Env, First);
				CHECK(Around != 0 && Around != Pallet && Around == FPackageWorld::GoesInto(Env, Second));
				CHECK_EQ(FPackageWorld::GoesInto(Env, Stays), 0);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, First), Pallet); // it stands there until it goes
				Transfer.Call(Stock::ValidateTransfer);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, First), Around);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Second), Around);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Stays), Pallet);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Around), World.Bin);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Pallet), World.Shelf);
				// A pallet all of whose boxes go is packed as one.
				const FRecordset Rest = World.MoveWhole(Env, {Stays});
				Rest.Call(Stock::PutInPack);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Stays), Pallet);
				const st_id Larger = FPackageWorld::GoesInto(Env, Pallet);
				CHECK(Larger != 0 && FPackageWorld::GoesInto(Env, Stays) == 0);
				Rest.Call(Stock::PutInPack); // once more: what is packed already is packed as one
				CHECK_EQ(FPackageWorld::GoesInto(Env, Pallet), Larger);
				CHECK(FPackageWorld::GoesInto(Env, Larger) != 0);
				Rest.Call(Stock::ValidateTransfer);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Pallet), Larger);
				CHECK(FPackageWorld::ContainerOf(Env, Larger) != 0);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, FPackageWorld::ContainerOf(Env, Larger)), World.Bin);
				FPackageWorld::CheckPlaces(Env);
			});
		});

		Run("packages: boxes packed on a transfer that is cancelled stand where they stood, in nothing", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Box = World.MakeFull(Env, 1);
				const st_id Other = World.MakeFull(Env, 1);
				const FRecordset Transfer = World.MoveWhole(Env, {Box, Other});
				Transfer.Call(Stock::PutInPack);
				const st_id Around = FPackageWorld::GoesInto(Env, Box);
				CHECK(Around != 0 && FPackageWorld::GoesInto(Env, Other) == Around);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Around), 0); // nothing is in it yet
				Transfer.Related("move_ids").Call(Stock::CancelMoves);
				for (const st_id One : {Box, Other})
				{
					CHECK_EQ(FPackageWorld::GoesInto(Env, One), 0);
					CHECK_EQ(FPackageWorld::ContainerOf(Env, One), 0);
					CHECK_EQ(FPackageWorld::PlaceOf(Env, One), World.Shelf);
				}
				CHECK_EQ(std::string(FPackageWorld::One(Env, Around).Get("content_description").AsStr()), "");
				World.MoveWhole(Env, {Box}).Call(Stock::ValidateTransfer); // another transfer leaves it in none
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Box), 0);
				FPackageWorld::CheckPlaces(Env);
			});
		});

		Run("packages: of two boxes packed as one the first goes ahead in it, and the second joins it with the backorder", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				World.Fill(Env, 0, 2);
				World.Fill(Env, 0, 3, World.Desk);
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 2}, {World.Desk, 3}})});
				Transfer.Call(Stock::ReserveTransfer);
				const auto LineOf = [&](const FRecordset& On, st_id Item)
				{ return On.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				  { return Line.Related("product_id").Id() == Item; }); };
				LineOf(Transfer, World.Product).Call(Stock::PutInPack);
				LineOf(Transfer, World.Desk).Call(Stock::PutInPack);
				Transfer.Call(Stock::PutInPack);
				const st_id First = LineOf(Transfer, World.Product).Related("result_package_id").Id();
				const st_id Second = LineOf(Transfer, World.Desk).Related("result_package_id").Id();
				const st_id Around = FPackageWorld::GoesInto(Env, First);
				CHECK(First != Second && Around != 0 && FPackageWorld::GoesInto(Env, Second) == Around);
				Base::Write(LineOf(Transfer, World.Product), Env.Vals({{"picked", true}}));
				Transfer.Call(Stock::ValidateTransfer);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, First), Around);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Second), 0);
				const FRecordset Rest = Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer.Id())}});
				CHECK_EQ(Rest.Num(), 1);
				Rest.Call(Stock::ValidateTransfer);
				CHECK_EQ(FPackageWorld::GoesInto(Env, Second), 0);
				FPackageWorld::CheckPlaces(Env);
			});
		});

		Run("packages: the lines of two transfers, or to two places, do not go into one package; packages chosen go into a new one", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Box = World.MakeFull(Env, 1);
				const st_id Other = World.MakeFull(Env, 1);
				const FRecordset First = World.MoveWhole(Env, {Box});
				const FRecordset Second = World.MoveWhole(Env, {Other});
				const FRecordset Both = First.Related("move_line_ids") | Second.Related("move_line_ids");
				CHECK_ERROR("goes to one place, on one transfer", Both.Call(Stock::PutInPack));
				Env["stock.package"].Browse({Box, Other}).Call(Stock::PutInPack);
				CHECK(FPackageWorld::ContainerOf(Env, Box) != 0);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Box), FPackageWorld::ContainerOf(Env, Other));
				CHECK_EQ(FPackageWorld::PlaceOf(Env, FPackageWorld::ContainerOf(Env, Box)), World.Shelf);
			});
		});

		Run("packages: unpacked, its goods and packages are loose where it was, and what an order held of them it still holds", []
		{
			const FPackageWorld World;
			World.AsSal([&](FEnv& Env)
			{
				const st_id Pallet = World.MakeFull(Env, 4);
				const st_id Box = World.MakeFull(Env, 2, World.Desk, Pallet);
				const FRecordset Order = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 3}})});
				Order.Call(Stock::ReserveTransfer);
				FPackageWorld::One(Env, Pallet).Call(Stock::Unpack);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Pallet), 0);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Box), 0);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), World.Shelf);
				CHECK_EQ(FPackageWorld::Held(Env, Pallet, World.Shelf, World.Product), 0.0);
				CHECK_EQ(FPackageWorld::Held(Env, 0, World.Shelf, World.Product), 4.0);
				CHECK(FEngineWorld::OnShelf(Env, World.Shelf, World.Product) == std::make_pair(4.0, 3.0));
				CHECK_EQ(StateOf(Order), "assigned");
				CHECK(Order.Related("move_line_ids").Related("package_id").IsEmpty());
				Order.Call(Stock::ValidateTransfer);
				const st_id Sent = World.MakeFull(Env, 1);
				World.MoveWhole(Env, {Sent}, World.Customers, World.Deliveries).Call(Stock::ValidateTransfer);
				CHECK_ERROR("receive it back first", FPackageWorld::One(Env, Sent).Call(Stock::Unpack));
				FPackageWorld::CheckPlaces(Env);
			});
		});
	}

	void AppsStockPackageTestsEach()
	{
		PlaceTests();
		WholeTests();
		NestingTests();
	}
} // namespace

extern const FArea AppsStockPackageTests;
constinit const FArea AppsStockPackageTests("stock packages", {}, AppsStockPackageTestsEach);
