// The world the package tests start from (StockPackageTests.cpp, StockPackageRulesTests.cpp): the stock engine's, with bins,
// goods received into packages, and transfers that move packages whole.
#pragma once

#include "StockEngineWorld.h"

#include <stock/StockPackages.h>

#include <map>

namespace StockPackageWorld
{
	using namespace StockEngineWorld;

	struct FPackageWorld : FEngineWorld
	{
		st_id Bin = 0, Internal = 0;

		FPackageWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				Bin = MakePlace(Env, "Bin");
				Internal = Env["stock.warehouse"].Browse({Warehouse}).Related("int_type_id").Id();
				Env.Commit();
			});
		}
		FPackageWorld(const FPackageWorld&) = delete;
		FPackageWorld& operator=(const FPackageWorld&) = delete;
		FPackageWorld(FPackageWorld&&) = delete;
		FPackageWorld& operator=(FPackageWorld&&) = delete;
		~FPackageWorld() = default;
		// Work as Sal, a clerk of Inventory, saved at its end.
		void AsSal(const std::function<void(FEnv&)>& Body) const
		{
			const Host::FEnvPtr Handle = Host::NewEnvAs(Sal);
			FEnv Env(Handle.get());
			Body(Env);
			Env.Commit();
		}
		static FRecordset One(const FEnv& Env, st_id Package)
		{
			return Env["stock.package"].Browse({Package});
		}
		static st_id PlaceOf(const FEnv& Env, st_id Package)
		{
			return One(Env, Package).Related("location_id").Id();
		}
		static st_id ContainerOf(const FEnv& Env, st_id Package)
		{
			return One(Env, Package).Related("parent_package_id").Id();
		}
		// The package it stands in once its transfer is done.
		static st_id GoesInto(const FEnv& Env, st_id Package)
		{
			return One(Env, Package).Related("package_dest_id").Id();
		}
		static st_id MakeType(const FEnv& Env, std::string_view Use, double Weight = 0, double Greatest = 0)
		{
			return Base::Create(Env["stock.package.type"], Env.Vals({{"name", Use}, {"package_use", Use}, {"base_weight", FValue(Weight)}, {"max_weight", FValue(Greatest)}})).Id();
		}
		static st_id MakePackage(const FEnv& Env, st_id Around = 0, st_id Type = 0)
		{
			return Base::Create(Env["stock.package"], Env.Vals({{"parent_package_id", (Around != 0) ? FValue::Ref(Around) : FValue()}, {"package_type_id", (Type != 0) ? FValue::Ref(Type) : FValue()}})).Id();
		}
		// Receives goods into a package (none: 0) at a place.
		void Fill(const FEnv& Env, st_id Package, double Quantity, st_id Item = 0, st_id Place = 0) const
		{
			const FRecordset In = Env["stock.move"].Browse({MakeMove(Env, Vendors, (Place != 0) ? Place : Shelf, 0, Quantity, 0, Item)});
			In.Call(Stock::ConfirmMoves);
			Base::Write(In.Related("move_line_ids"), Env.Vals({{"result_package_id", (Package != 0) ? FValue::Ref(Package) : FValue()}}));
			In.Call(Stock::FinishMoves, false);
		}
		// A new package with goods in it.
		st_id MakeFull(const FEnv& Env, double Quantity, st_id Item = 0, st_id Around = 0, st_id Type = 0) const
		{
			const st_id Made = MakePackage(Env, Around, Type);
			Fill(Env, Made, Quantity, Item);
			return Made;
		}
		// An internal transfer from the stock place to the bin (else to `To`) that moves these packages whole.
		FRecordset MoveWhole(const FEnv& Env, const std::vector<st_id>& Packages, st_id To = 0, st_id Operation = 0) const
		{
			return Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref((Operation != 0) ? Operation : Internal)}, {"location_id", FValue::Ref(Shelf)}, {"location_dest_id", FValue::Ref((To != 0) ? To : Bin)}, {"package_ids", FValue::Ids(Packages)}}));
		}
		// How much of a product there is in a package at a place, seen as the system: with packages off no quant shows its own.
		static double Held(const FEnv& Env, st_id Package, st_id Place, st_id Item)
		{
			double Total = 0; // none where nothing ever was
			for (const FRecordset&& Quant : Base::Search(Env.Sudo()["stock.quant"], FDomain{{.Field = "package_id", .OperatorCode = ST_EQ, .Value = Package ? FValue::Ref(Package) : FValue()}, {.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Place)}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Item)}}))
			{
				Total += Quant.Get("quantity").AsFloat();
			}
			return Total;
		}
		// What holds of every package after every step: all it holds is at its place, those inside it with it, and an empty one
		// in no other is nowhere.
		static void CheckPlaces(const FEnv& Env)
		{
			const FEnv System = Env.Sudo();
			std::map<st_id, st_id> PlaceOfGoods;
			for (const FRecordset&& Quant : Base::Search(System["stock.quant"], FDomain{{.Field = "package_id", .OperatorCode = ST_NE, .Value = FValue()}, {.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}}))
			{
				CHECK_EQ(Quant.Related("package_id").Related("location_id").Id(), Quant.Related("location_id").Id());
				PlaceOfGoods[Quant.Related("package_id").Id()] = Quant.Related("location_id").Id();
			}
			for (const FRecordset&& Package : Base::Search(System["stock.package"], FDomain()))
			{
				const FRecordset Around = Package.Related("parent_package_id");
				const FRecordset Inside = Package.Related("child_package_ids");
				if (!Around.IsEmpty())
				{
					CHECK_EQ(Package.Related("location_id").Id(), Around.Related("location_id").Id());
				}
				else if (Inside.IsEmpty() && !PlaceOfGoods.contains(Package.Id()))
				{
					const FRecordset Place = Package.Related("location_id");
					CHECK(Place.IsEmpty() || Place.Get("usage").AsStr() == "customer");
				}
			}
		}
	};
	inline constexpr const char* TwoPlaces = "would be in two places. Take what moves out of the package, or move the whole package.";
} // namespace StockPackageWorld
