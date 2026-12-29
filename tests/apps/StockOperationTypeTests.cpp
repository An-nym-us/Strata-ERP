// Operation types made by hand (apps/stock/StockOperationType.cpp): the numbers of their transfers, the warehouse and
// places they start with, what a company, a copy and a new prefix do to them, and when internal transfers are shown.
#include "worlds/StockWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

namespace
{
	// The company's own first warehouse, and an operation type as the administrator makes and reads it.
	struct FTypeWorld : FLocationWorld
	{
		st_id House = 0;
		st_id HouseStock = 0;
		st_id Vendors = 0;
		st_id Customers = 0;

		FTypeWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				const FRecordset First = FirstOf(Env, Company);
				House = First.Id();
				HouseStock = First.Related("lot_stock_id").Id();
				Vendors = Env.Ref("stock.stock_location_suppliers").Id();
				Customers = Env.Ref("stock.stock_location_customers").Id();
			});
		}
		~FTypeWorld() = default;
		FTypeWorld(const FTypeWorld&) = delete;
		FTypeWorld& operator=(const FTypeWorld&) = delete;
		FTypeWorld(FTypeWorld&&) = delete;
		FTypeWorld& operator=(FTypeWorld&&) = delete;
		static FRecordset FirstOf(const FEnv& Env, st_id Whose)
		{
			return Base::Search(Env["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Whose)}}.Limit(1));
		}
		[[nodiscard]] FRemote Create(const FJsonDoc& Values) const
		{
			return On(AsAdmin, "stock.picking.type", "create", FJsonDoc{{"values", Values}});
		}
		[[nodiscard]] st_id Made(const FJsonDoc& Values) const
		{
			const FRemote Answer = Create(Values);
			CHECK_EQ(Answer.Status, 200);
			return Answer.Status == 200 ? Answer.Body.at("id").get<st_id>() : 0;
		}
		// The name a clerk's new transfer of the type gets.
		[[nodiscard]] std::string NumberOf(st_id Type) const
		{
			const FRemote Transfer = On(AsClerk, "stock.picking", "create", FJsonDoc{{"values", {{"picking_type_id", Type}}}});
			CHECK_EQ(Transfer.Status, 200);
			return On(AsClerk, "stock.picking", "read", FJsonDoc{{"ids", {Transfer.Body.at("id")}}, {"fields", {"name"}}}).Body.at("records").at(0).at("name").get<std::string>();
		}
		[[nodiscard]] FRemote Write(st_id Type, const FJsonDoc& Values) const
		{
			return On(AsAdmin, "stock.picking.type", "write", FJsonDoc{{"ids", {Type}}, {"values", Values}});
		}
	};
	st_id LinkOf(const FEnv& Env, st_id Type, const char* Field)
	{
		return Env["stock.picking.type"].Browse({Type}).Related(Field).Id();
	}

	// A transfer of the type as a clerk makes it, with these values too: the answer, and its id when it was made.
	FRemote Transfer(const FTypeWorld& World, st_id Type, FJsonDoc Values = FJsonDoc::object())
	{
		Values["picking_type_id"] = Type;
		return On(World.AsClerk, "stock.picking", "create", FJsonDoc{{"values", Values}});
	}
	FRemote Rename(const Server::FHeaders& Who, st_id Id, const FJsonDoc& Values)
	{
		return On(Who, "stock.picking", "write", FJsonDoc{{"ids", {Id}}, {"values", Values}});
	}

	void OnceTests()
	{
		Run("stock operation types: two types of one prefix never give two transfers the same number, and a number typed in is one that is free", []
		{
			const FTypeWorld World;
			const st_id First = World.Made({{"name", "First"}, {"sequence_code", "SAME"}});
			const st_id Second = World.Made({{"name", "Second"}, {"sequence_code", "SAME"}});
			CHECK_EQ(World.NumberOf(First), "WH001/SAME/00001");
			CHECK_EQ(World.NumberOf(First), "WH001/SAME/00002");
			CHECK_EQ(World.NumberOf(Second), "WH001/SAME/00003");
			CHECK_EQ(World.NumberOf(First), "WH001/SAME/00004");

			const st_id Own = Transfer(World, First, {{"name", "Mine"}}).Body.at("id").get<st_id>();
			const FRemote Again = Transfer(World, Second, {{"name", "Mine"}});
			CHECK(Again.Status != 200 && Has(Again.Body.dump(), "has this number already"));
			const st_id Other = Transfer(World, First).Body.at("id").get<st_id>();
			const FRemote Renamed = Rename(World.AsClerk, Other, {{"name", "Mine"}});
			CHECK(Renamed.Status != 200 && Has(Renamed.Body.dump(), "has this number already"));
			CHECK_EQ(Rename(World.AsClerk, Own, {{"name", "Mine"}, {"origin", "S1"}}).Status, 200); // its own
			CHECK_EQ(Rename(World.AsClerk, Own, {{"name", "Yours"}}).Status, 200);
			CHECK_EQ(Rename(World.AsClerk, Other, {{"name", "Mine"}}).Status, 200); // free again
			CHECK(Transfer(World, First, {{"unique_number", "Else"}}).Status != 200);
			CHECK(Rename(World.AsClerk, Other, {{"unique_number", "Else"}}).Status != 200);
			AsSystem([&](FEnv& Env)
			{
				// Another company gives the same number; transfers without one have none to share.
				const FRecordset South = FTypeWorld::FirstOf(Env, World.South).Related("in_type_id");
				const FRecordset Places = Env["stock.location"].Browse({World.Vendors}) | South.Related("default_location_dest_id");
				const auto Make = [&](const char* Name)
				{ return Base::Create(Env["stock.picking"], Env.Vals({{"name", Name}, {"picking_type_id", FValue::Ref(South.Id())}, {"company_id", FValue::Ref(World.South)}, {"location_id", FValue::Ref(Places[0].Id())}, {"location_dest_id", FValue::Ref(Places[1].Id())}})); };
				CHECK_EQ(std::string(Make("Mine").Get("name").AsStr()), "Mine");
				CHECK_ERROR("has this number already", Make("Mine"));
				Base::Write(Make("One") | Make("Two"), Env.Vals({{"name", "/"}}));
				CHECK_EQ(Base::Search(Env["stock.picking"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "/"}}).Num(), 2U);
				Env.Rollback();
			});
		});

		Run("stock operation types: transfers of before that share a number keep it, and no new one gets it", []
		{
			const FTypeWorld World;
			const st_id Loans = World.Made({{"name", "Loans"}, {"sequence_code", "LOAN"}});
			std::vector<st_id> Old;
			Old.reserve(2);
			for (int Nth = 0; Nth < 2; ++Nth)
			{
				Old.push_back(Transfer(World, Loans).Body.at("id").get<st_id>());
			}
			AsSystem([&](FEnv& Env)
			{
				// As a version without the rule left them: its rows have the new column empty.
				Core::Owner(Env.Raw())->Store().Update("stock_picking", Old, {{"name", Core::FVal::OfStr("WH001/LOAN/00003")}, {"unique_number", Core::FVal()}});
				Env.Commit();
			});
			CHECK_EQ(World.NumberOf(Loans), "WH001/LOAN/00004");
			CHECK_EQ(Rename(World.AsClerk, Old.at(0), {{"name", "WH001/LOAN/00003"}, {"origin", "S1"}}).Status, 200); // saved as it is
			CHECK(Transfer(World, Loans, {{"name", "WH001/LOAN/00003"}}).Status != 200);
			CHECK_EQ(On(World.AsClerk, "stock.picking", "search_read", FJsonDoc{{"domain", {{"name", "=", "WH001/LOAN/00003"}}}, {"fields", {"origin"}}}).Body.at("records").size(), 2U);
			CHECK_EQ(Rename(World.AsClerk, Old.at(1), {{"name", "LOAN/3b"}}).Status, 200);
		});
	}

	// A transfer of the type with this name, or with the next number when it has none; and the next number.
	FRecordset Named(const FEnv& Env, const FTypeWorld& World, st_id Type, const std::string& Name)
	{
		FVals Values = Env.Vals({{"picking_type_id", FValue::Ref(Type)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(World.HouseStock)}});
		if (!Name.empty())
		{
			Values.Set("name", FValue(std::string_view(Name)));
		}
		return Base::Create(Env["stock.picking"], Values);
	}
	std::string Next(const FEnv& Env, const FTypeWorld& World, st_id Type)
	{
		return std::string(Named(Env, World, Type, "").Get("name").AsStr());
	}
	FRecordset NumberingOf(const FEnv& Env, st_id Type)
	{
		return Env["stock.picking.type"].Browse({Type}).Related("sequence_id");
	}
	int64_t NextOf(const FEnv& Env, st_id Type)
	{
		return NumberingOf(Env, Type).Get("number_next").AsInt();
	}

	void GivenOutTests()
	{
		Run("stock operation types: a numbering whose next numbers are given out goes on after the highest one", []
		{
			const FTypeWorld World;
			const st_id Loans = World.Made({{"name", "Loans"}, {"sequence_code", "LOAN"}});
			AsSystem([&](FEnv& Env)
			{
				const auto Give = [&](int From, int To)
				{
					for (int Nth = From; Nth <= To; ++Nth)
					{
						Named(Env, World, Loans, std::format("WH001/LOAN/{:05}", Nth));
					}
				};
				Give(1, 4);
				Give(5000, 5000);
				CHECK_EQ(Next(Env, World, Loans), "WH001/LOAN/00005"); // a few are passed over one by one
				Give(6, 10);
				CHECK_EQ(Next(Env, World, Loans), "WH001/LOAN/05001");
				CHECK_EQ(Next(Env, World, Loans), "WH001/LOAN/05002");
				// One that counts down has no highest one to go on after.
				Give(5100, 5199);
				Base::Write(NumberingOf(Env, Loans), Env.Vals({{"number_increment", -1}, {"number_next", 5199}}));
				CHECK_ERROR("are all given out already", Next(Env, World, Loans));
				Base::Write(NumberingOf(Env, Loans), Env.Vals({{"number_next", 5198}}));
				CHECK_EQ(Next(Env, World, Loans), "WH001/LOAN/05099"); // the hundredth is free
				Env.Rollback();
			});
		});

		Run("stock operation types: a new numbering and a new prefix go on after the numbers given out under it, whatever else people typed", []
		{
			const FTypeWorld World;
			const st_id Loans = World.Made({{"name", "Loans"}, {"sequence_code", "LOAN"}});
			AsSystem([&](FEnv& Env)
			{
				const auto Starts = [&]
				{
					const FRecordset Type = Base::Create(Env["stock.picking.type"], Env.Vals({{"name", "Again"}, {"sequence_code", "LOAN"}}));
					return NextOf(Env, Type.Id());
				};
				CHECK_EQ(Starts(), 1);
				for (const char* Typed : {"WH001/LOAN/", "WH001/LOAN/0012345", "WH001/LOAN/-0700", "WH001/LOAN/ 0700", "WH001/LOAN/0x700", "WH001/LOAN/0070\xC3\xA9", "WH001/LOAN/00700/b", "LOAN/00700", "WH001/LOAN", "WH001/LOANS/00700", "WH001/LOAN/1000000000000", "WH001/LOAN/9223372036854775807", "WH001/LOAN/99999999999999999999"})
				{
					Named(Env, World, Loans, Typed);
				}
				for (char Letter = 'a'; Letter <= 'z'; ++Letter)
				{
					Named(Env, World, Loans, std::string("WH001/LOAN/0999") + Letter); // more than are read at once
				}
				CHECK_EQ(Starts(), 1);
				Named(Env, World, Loans, "WH001/LOAN/00041");
				CHECK_EQ(Starts(), 42);
				// Another company's are its own.
				const FRecordset South = FTypeWorld::FirstOf(Env, World.South);
				Base::Create(Env["stock.picking"], Env.Vals({{"name", "WH001/LOAN/00060"}, {"picking_type_id", FValue::Ref(South.Related("in_type_id").Id())}, {"company_id", FValue::Ref(World.South)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(South.Related("lot_stock_id").Id())}}));
				CHECK_EQ(Starts(), 42);
				Named(Env, World, Loans, "WH001/LOAN/123456");
				Named(Env, World, Loans, "WH001/LOAN/99999");
				CHECK_EQ(Starts(), 123457);
				Named(Env, World, Loans, "WH001/LOAN/999999999999");
				CHECK_EQ(Starts(), 1000000000000);

				// A new prefix: on after what it has given out, and never back.
				const FRecordset Type = Env["stock.picking.type"].Browse({Loans});
				Named(Env, World, Loans, "WH001/LN/00080");
				Base::Write(Type, Env.Vals({{"sequence_code", "LN"}}));
				CHECK_EQ(Next(Env, World, Loans), "WH001/LN/00081");
				Named(Env, World, Loans, "WH001/LEND/00007");
				Base::Write(Type, Env.Vals({{"sequence_code", "LEND"}}));
				CHECK_EQ(Next(Env, World, Loans), "WH001/LEND/00082");
				Env.Rollback();
			});
		});

		Run("stock operation types: a numbering changed by hand is counted on in its own form", []
		{
			const FTypeWorld World;
			const st_id Loans = World.Made({{"name", "Loans"}, {"sequence_code", "LOAN"}});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(NumberingOf(Env, Loans), Env.Vals({{"prefix", "\xC3\x89t_%(year)s-"}, {"suffix", "/%\xC3\xA9"}, {"padding", 0}}));
				const std::string Year = std::to_string(FDateValue{Now().Micros / 86400000000}.Year());
				const auto Its = [&](const std::string& Number)
				{ return "\xC3\x89t_" + Year + "-" + Number + "/%\xC3\xA9"; };
				for (const char* Number : {"1", "2", "3", "4", "5", "6", "31"})
				{
					Named(Env, World, Loans, Its(Number));
				}
				Named(Env, World, Loans, "\xC3\x89t_" + Year + "-44/xx"); // as long, and another end
				CHECK_EQ(Next(Env, World, Loans), Its("32"));
				// Filled to more digits than any number has.
				Base::Write(NumberingOf(Env, Loans), Env.Vals({{"padding", 20}, {"number_next", 1}}));
				for (int Nth = 1; Nth <= 7; ++Nth)
				{
					Named(Env, World, Loans, Its(std::format("{:020}", Nth)));
				}
				Named(Env, World, Loans, Its("99999999999999999999"));
				CHECK_EQ(Next(Env, World, Loans), Its("00000000000000000008"));
				Env.Rollback();
			});
		});

		Run("stock operation types: a warehouse with the short name another one had numbers on after the other's transfers", []
		{
			const FTypeWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset House = Env["stock.warehouse"].Browse({World.House});
				const st_id Receipts = House.Related("in_type_id").Id();
				for (int Nth = 1; Nth <= 7; ++Nth)
				{
					Next(Env, World, Receipts);
				}
				Base::Write(House, Env.Vals({{"code", "MAIN"}}));
				CHECK_EQ(Next(Env, World, Receipts), "MAIN/IN/00008");
				const FRecordset Second = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Second"}, {"code", "WH001"}}));
				CHECK_EQ(Next(Env, World, Second.Related("in_type_id").Id()), "WH001/IN/00008");
				CHECK_EQ(Next(Env, World, Second.Related("out_type_id").Id()), "WH001/OUT/00001");
				CHECK_EQ(std::string(NumberingOf(Env, Second.Related("in_type_id").Id()).Get("name").AsStr()), "Second Receipts");
				Env.Rollback();
			});
		});
	}

	void NumberingTests()
	{
		Run("stock operation types: one made by hand numbers its transfers from the first on, and works in the company's warehouse", []
		{
			const FTypeWorld World;
			const st_id Loans = World.Made({{"name", "Goods on loan"}, {"code", "outgoing"}, {"sequence_code", "LOAN"}});
			const st_id Arrivals = World.Made({{"name", "Arrivals"}, {"sequence_code", "ARR"}}); // a receipt, unless it says otherwise
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(LinkOf(Env, Loans, "warehouse_id"), World.House);
				CHECK_EQ(LinkOf(Env, Loans, "company_id"), World.Company);
				CHECK_EQ(LinkOf(Env, Loans, "default_location_src_id"), World.HouseStock);
				CHECK_EQ(LinkOf(Env, Loans, "default_location_dest_id"), World.Customers);
				CHECK_EQ(LinkOf(Env, Arrivals, "default_location_src_id"), World.Vendors);
				CHECK_EQ(LinkOf(Env, Arrivals, "default_location_dest_id"), World.HouseStock);
				const FRecordset Numbering = Env["stock.picking.type"].Browse({Loans}).Related("sequence_id");
				CHECK_EQ(Numbering.Related("company_id").Id(), World.Company);
			});
			CHECK_EQ(World.NumberOf(Loans), "WH001/LOAN/00001");
			CHECK_EQ(World.NumberOf(Loans), "WH001/LOAN/00002");
			CHECK_EQ(World.NumberOf(Arrivals), "WH001/ARR/00001");
		});

		Run("stock operation types: a new prefix and a new short name of the warehouse change the numbers that follow, not a numbering chosen by hand", []
		{
			const FTypeWorld World;
			const st_id Loans = World.Made({{"name", "Goods on loan"}, {"code", "outgoing"}, {"sequence_code", "LOAN"}});
			CHECK_EQ(World.NumberOf(Loans), "WH001/LOAN/00001");
			CHECK_EQ(World.Write(Loans, {{"sequence_code", "LN"}}).Status, 200);
			CHECK_EQ(World.NumberOf(Loans), "WH001/LN/00002");
			CHECK_EQ(On(World.AsAdmin, "stock.warehouse", "write", FJsonDoc{{"ids", {World.House}}, {"values", {{"code", "MAIN"}}}}).Status, 200);
			CHECK_EQ(World.NumberOf(Loans), "MAIN/LN/00003");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.picking.type"].Browse({Loans}).Related("sequence_id"), Env.Vals({{"prefix", "Loan "}}));
				Env.Commit();
			});
			CHECK_EQ(World.Write(Loans, {{"sequence_code", "LOAN"}}).Status, 200);
			CHECK_EQ(On(World.AsAdmin, "stock.warehouse", "write", FJsonDoc{{"ids", {World.House}}, {"values", {{"code", "WH1"}}}}).Status, 200);
			CHECK_EQ(World.NumberOf(Loans), "Loan 00004");
			// The warehouse's own types too: one with another prefix, and one whose numbering was changed by hand.
			const auto Own = [&](const char* Field)
			{
				st_id Type = 0;
				AsSystem([&](FEnv& Env)
				{ Type = Env["stock.warehouse"].Browse({World.House}).Related(Field).Id(); });
				return Type;
			};
			const st_id Receipts = Own("in_type_id");
			const st_id Deliveries = Own("out_type_id");
			CHECK_EQ(World.Write(Receipts, {{"sequence_code", "REC"}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.picking.type"].Browse({Deliveries}).Related("sequence_id"), Env.Vals({{"prefix", "Out "}}));
				Env.Commit();
			});
			CHECK_EQ(On(World.AsAdmin, "stock.warehouse", "write", FJsonDoc{{"ids", {World.House}}, {"values", {{"code", "WH2"}}}}).Status, 200);
			CHECK_EQ(World.NumberOf(Receipts), "WH2/REC/00001");
			CHECK_EQ(World.NumberOf(Deliveries), "Out 00001");
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(std::string(Env["stock.picking.type"].Browse({Own("qc_type_id")}).Related("sequence_id").Get("prefix").AsStr()), "WH2/QC/"); }); // archived, renamed all the same
			// Of no warehouse, the prefix stands alone; its places are then said.
			const st_id Homeless = World.Made({{"name", "Without a warehouse"}, {"code", "internal"}, {"sequence_code", "LOOSE"}, {"warehouse_id", nullptr}, {"default_location_src_id", World.HouseStock}, {"default_location_dest_id", World.HouseStock}});
			CHECK_EQ(World.NumberOf(Homeless), "LOOSE/00001");
		});

		Run("stock operation types: a copy counts by itself and says so in its prefix", []
		{
			const FTypeWorld World;
			const st_id Loans = World.Made({{"name", "Goods on loan"}, {"code", "outgoing"}, {"sequence_code", "LOAN"}, {"barcode", "LOAN-1"}});
			const st_id Arrivals = World.Made({{"name", "Arrivals"}, {"sequence_code", "ARR"}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Copies = Base::Copy(Env["stock.picking.type"].Browse({Loans, Arrivals}), Env.Vals({}));
				CHECK_EQ(Copies.Num(), 2U);
				CHECK_EQ(std::string(Copies[0].Get("sequence_code").AsStr()), "LOAN (copy)");
				CHECK_EQ(std::string(Copies[1].Get("sequence_code").AsStr()), "ARR (copy)");
				CHECK_EQ(std::string(Copies[0].Related("sequence_id").Get("prefix").AsStr()), "WH001/LOAN (copy)/");
				CHECK(Copies[0].Related("sequence_id").Id() != LinkOf(Env, Loans, "sequence_id"));
				CHECK(Copies[0].Get("barcode").IsNull());
				// Copied again, also while the first copy is archived, it gets a code that is free.
				Base::Write(Copies[0], Env.Vals({{"active", false}}));
				const FRecordset Second = Base::Copy(Env["stock.picking.type"].Browse({Loans}), Env.Vals({}));
				const FRecordset Third = Base::Copy(Env["stock.picking.type"].Browse({Loans}), Env.Vals({}));
				CHECK_EQ(std::string(Second.Get("sequence_code").AsStr()), "LOAN (copy 2)");
				CHECK_EQ(std::string(Third.Get("sequence_code").AsStr()), "LOAN (copy 3)");
				CHECK_EQ(std::string(Base::Copy(Env["stock.picking.type"].Browse({Loans}), Env.Vals({{"sequence_code", "AGAIN"}})).Get("sequence_code").AsStr()), "AGAIN");
			});
		});

		Run("stock operation types: those made before they had a numbering get one with the next version, and their places", []
		{
			const FTypeWorld World;
			const st_id Loans = World.Made({{"name", "Goods on loan"}, {"code", "outgoing"}, {"sequence_code", "LOAN"}});
			const st_id Kept = World.Made({{"name", "Kept"}, {"code", "outgoing"}, {"sequence_code", "KEPT"}});
			AsSystem([&](FEnv& Env)
			{
				const st_id Before = LinkOf(Env, Kept, "sequence_id");
				Base::Write(Env["stock.picking.type"].Browse({Loans}), Env.Vals({{"sequence_id", FValue()}, {"active", false}}));
				Env["stock.picking.type"].CallDynamic("_bring_up_to_date");
				CHECK_EQ(std::string(Env["stock.picking.type"].Browse({Loans}).Related("sequence_id").Get("prefix").AsStr()), "WH001/LOAN/");
				CHECK_EQ(LinkOf(Env, Kept, "sequence_id"), Before);
				Env.Commit();
			});
		});
	}

	// Leaves these columns of types empty or as given, as a version without this one's rules did.
	void LeaveAsBefore(const std::vector<st_id>& Types, const Core::FRow& Columns)
	{
		AsSystem([&](FEnv& Env)
		{
			Core::Owner(Env.Raw())->Store().Update("stock_picking_type", Types, Columns);
			Env.Commit();
		});
	}
	void Upgrade()
	{
		AsSystem([](FEnv& Env)
		{
			Env["stock.picking.type"].CallDynamic("_bring_up_to_date");
			Env.Commit();
		});
	}

	void UpgradeTests()
	{
		Run("stock operation types: an upgrade completes what the version before let be saved, in every company, and stops at none", []
		{
			const FTypeWorld World;
			st_id Abroad = 0;
			st_id AbroadStock = 0;
			const auto Make = [&](const char* Code, const char* Kind, st_id Company = 0)
			{
				st_id Made = 0;
				AsSystem([&](FEnv& Env)
				{
					const FRecordset South = FTypeWorld::FirstOf(Env, World.South);
					Abroad = South.Id();
					AbroadStock = South.Related("lot_stock_id").Id();
					Made = Base::Create(Env["stock.picking.type"], Env.Vals({{"name", Code}, {"code", Kind}, {"sequence_code", Code}, {"company_id", FValue::Ref(Company != 0 ? Company : World.Company)}})).Id();
					Env.Commit();
				});
				return Made;
			};
			const Core::FVal None;
			const st_id Returns = Make("RET", "incoming");
			const st_id Away = Make("AWAY", "outgoing");
			const st_id Inside = Make("INS", "internal");
			const st_id Southern = Make("SOU", "incoming", World.South);
			const st_id Mixed = Make("MIX", "outgoing");
			const st_id Odd = Make("ODD", "outgoing");
			const st_id Half = Make("HALF", "outgoing");
			LeaveAsBefore({Returns, Mixed, Odd}, {{"default_location_src_id", None}, {"default_location_dest_id", None}, {"sequence_id", None}});
			LeaveAsBefore({Away, Inside, Southern}, {{"default_location_src_id", None}, {"default_location_dest_id", None}, {"sequence_id", None}, {"warehouse_id", None}});
			LeaveAsBefore({Mixed}, {{"warehouse_id", Core::FVal::OfInt(Abroad)}}); // of another company than its warehouse
			LeaveAsBefore({Odd}, {{"sequence_code", Core::FVal::OfStr("%(week)s")}});
			LeaveAsBefore({Half}, {{"default_location_src_id", Core::FVal::OfInt(World.Vendors)}, {"default_location_dest_id", None}});
			std::vector<st_id> Numberings;
			for (int Time = 0; Time < 2; ++Time) // the second time there is nothing left to do
			{
				Upgrade();
				AsSystem([&](FEnv& Env)
				{
					const auto Works = [&](st_id Type, st_id From, st_id To, const char* Prefix)
					{ return LinkOf(Env, Type, "default_location_src_id") == From && LinkOf(Env, Type, "default_location_dest_id") == To && NumberingOf(Env, Type).Get("prefix").AsStr() == Prefix; };
					CHECK(Works(Returns, World.Vendors, World.HouseStock, "WH001/RET/"));
					CHECK(Works(Away, World.HouseStock, World.Customers, "AWAY/"));
					CHECK(Works(Inside, World.HouseStock, World.HouseStock, "INS/"));
					CHECK(Works(Southern, World.Vendors, AbroadStock, "SOU/"));
					CHECK(Works(Half, World.Vendors, World.Customers, "WH001/HALF/"));
					CHECK_EQ(LinkOf(Env, Odd, "sequence_id"), 0); // no numbering can start so: as before
					CHECK_EQ(LinkOf(Env, Odd, "default_location_src_id"), World.HouseStock);
					CHECK_EQ(LinkOf(Env, Mixed, "default_location_src_id"), 0);
					CHECK_EQ(LinkOf(Env, Away, "warehouse_id"), 0);
					CHECK_EQ(NumberingOf(Env, Southern).Related("company_id").Id(), World.South);
					const std::vector<st_id> Now = Env["stock.picking.type"].Browse({Returns, Away, Inside, Southern, Half}).Mapped("sequence_id").Ids();
					CHECK_EQ(Now.size(), 5U);
					CHECK(Numberings.empty() || Numberings == Now);
					Numberings = Now;
				});
			}
			CHECK_EQ(World.NumberOf(Returns), "WH001/RET/00001");
			// A company whose warehouse is archived has no usual places: its type stays as it is.
			LeaveAsBefore({Southern}, {{"default_location_src_id", None}, {"default_location_dest_id", None}});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.warehouse"].Browse({Abroad}), Env.Vals({{"active", false}}));
				Env["stock.picking.type"].CallDynamic("_bring_up_to_date");
				CHECK_EQ(LinkOf(Env, Southern, "default_location_src_id"), 0);
				CHECK_EQ(LinkOf(Env, Southern, "default_location_dest_id"), 0);
				Env.Rollback();
			});
		});

		Run("stock operation types: a copy of the version before gets a numbering of its own, and a new prefix changes no other type's numbers", []
		{
			const FTypeWorld World;
			const st_id Loans = World.Made({{"name", "Loans"}, {"sequence_code", "LOAN"}});
			const st_id Copy = World.Made({{"name", "Loans (copy)"}, {"sequence_code", "LOAN"}});
			const st_id Chosen = World.Made({{"name", "Chosen"}, {"sequence_code", "CH"}});
			CHECK_EQ(World.NumberOf(Loans), "WH001/LOAN/00001");
			st_id Shared = 0;
			AsSystem([&](FEnv& Env)
			{ Shared = NumberingOf(Env, Loans).Id(); });
			LeaveAsBefore({Copy, Chosen}, {{"sequence_id", Core::FVal::OfInt(Shared)}});
			CHECK_EQ(World.NumberOf(Copy), "WH001/LOAN/00002");
			// Before the upgrade reaches it too: a new prefix is the copy's alone.
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.picking.type"].Browse({Copy}), Env.Vals({{"sequence_code", "BACK"}}));
				CHECK_EQ(Next(Env, World, Copy), "WH001/BACK/00001");
				CHECK_EQ(LinkOf(Env, Loans, "sequence_id"), Shared);
				CHECK_EQ(std::string(NumberingOf(Env, Loans).Get("prefix").AsStr()), "WH001/LOAN/");
				Env.Rollback();
			});
			Upgrade();
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(LinkOf(Env, Loans, "sequence_id"), Shared);
				CHECK_EQ(LinkOf(Env, Chosen, "sequence_id"), Shared); // put there by hand: under another code
				CHECK(LinkOf(Env, Copy, "sequence_id") != Shared);
				CHECK_EQ(NextOf(Env, Copy), 3); // after the two given out
			});
			CHECK_EQ(World.NumberOf(Copy), "WH001/LOAN/00003");
			CHECK_EQ(World.Write(Loans, {{"sequence_code", "LN"}}).Status, 200);
			CHECK_EQ(World.NumberOf(Loans), "WH001/LN/00001");
			CHECK_EQ(World.NumberOf(Chosen), "WH001/LOAN/00004"); // passes the copy's over
			CHECK_EQ(World.Write(Copy, {{"sequence_code", "BACK"}}).Status, 200);
			CHECK_EQ(World.NumberOf(Copy), "WH001/BACK/00004"); // alone on its own, which goes on
		});
	}

	void RefusalTests()
	{
		Run("stock operation types: no places, another company and somebody without the right are refused", []
		{
			const FTypeWorld World;
			MultiCompany(true);
			st_id Abroad = 0;
			st_id AbroadStock = 0;
			AsSystem([&](FEnv& Env)
			{
				Abroad = FTypeWorld::FirstOf(Env, World.South).Id();
				AbroadStock = FTypeWorld::FirstOf(Env, World.South).Related("lot_stock_id").Id();
			});
			const FRemote Placeless = World.Create({{"name", "Nowhere"}, {"code", "internal"}, {"sequence_code", "NO"}, {"warehouse_id", nullptr}});
			CHECK(Placeless.Status != 200 && Has(Placeless.Body.dump(), "where this operation takes goods from"));
			const st_id Loans = World.Made({{"name", "Goods on loan"}, {"code", "outgoing"}, {"sequence_code", "LOAN"}});
			CHECK(World.Write(Loans, {{"default_location_dest_id", nullptr}}).Status != 200);
			// The administrator works in the main company here: South's warehouse and places are not theirs to name.
			CHECK(World.Create({{"name", "Spy"}, {"code", "outgoing"}, {"sequence_code", "SPY"}, {"warehouse_id", Abroad}}).Status != 200);
			CHECK(World.Create({{"name", "Spy"}, {"code", "outgoing"}, {"sequence_code", "SPY"}, {"default_location_src_id", AbroadStock}}).Status != 200);
			// Working in both, they may name them, but not in a type of the other company.
			const auto InBoth = [&](const char* Method, FJsonDoc Asked)
			{
				Asked["context"] = {{"allowed_company_ids", {World.Company, World.South}}};
				return On(World.AsAdmin, "stock.picking.type", Method, Asked);
			};
			CHECK(InBoth("create", {{"values", {{"name", "Mixed"}, {"code", "outgoing"}, {"sequence_code", "MIX"}, {"company_id", World.Company}, {"warehouse_id", Abroad}}}}).Status != 200);
			CHECK(InBoth("write", {{"ids", {Loans}}, {"values", {{"default_location_src_id", AbroadStock}}}}).Status != 200);
			const FRemote Moved = InBoth("write", {{"ids", {Loans}}, {"values", {{"company_id", World.South}}}});
			CHECK(Moved.Status != 200 && Has(Moved.Body.dump(), "stays in its company"));
			CHECK_EQ(InBoth("write", {{"ids", {Loans}}, {"values", {{"company_id", World.Company}}}}).Status, 200);
			// The warehouse alone says the company.
			const FRemote South = InBoth("create", {{"values", {{"name", "Southern"}, {"code", "outgoing"}, {"sequence_code", "S"}, {"warehouse_id", Abroad}}}});
			CHECK_EQ(South.Status, 200);
			uint32_t Before = 0;
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(LinkOf(Env, South.Body.at("id").get<st_id>(), "company_id"), World.South);
				CHECK_EQ(LinkOf(Env, South.Body.at("id").get<st_id>(), "default_location_src_id"), AbroadStock);
				Before = Base::Search(Env["ir.sequence"], FDomain()).Num();
			});
			// A clerk makes and changes none, and nothing is left of the try.
			CHECK_EQ(On(World.AsClerk, "stock.picking.type", "create", FJsonDoc{{"values", {{"name", "Clerk's"}, {"code", "outgoing"}, {"sequence_code", "C"}}}}).Status, 403);
			CHECK_EQ(On(World.AsClerk, "stock.picking.type", "write", FJsonDoc{{"ids", {Loans}}, {"values", {{"sequence_code", "MINE"}}}}).Status, 403);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Base::Search(Env["ir.sequence"], FDomain()).Num(), Before);
				CHECK_EQ(std::string(Env["stock.picking.type"].Browse({Loans}).Related("sequence_id").Get("prefix").AsStr()), "WH001/LOAN/");
			});
		});
	}

	// An action's domain as the client asks it of the server, for the record it is opened from.
	FJsonDoc AsAsked(std::string Domain, st_id Active)
	{
		for (size_t At = Domain.find("active_id"); At != std::string::npos; At = Domain.find("active_id"))
		{
			Domain.replace(At, std::string_view("active_id").size(), std::to_string(Active));
		}
		std::ranges::replace(Domain, '\'', '"');
		std::ranges::replace(Domain, '(', '[');
		std::ranges::replace(Domain, ')', ']');
		return ParseJson(Domain.c_str());
	}

	void FormTests()
	{
		Run("stock operation types: the form proposes places by the kind and the warehouse, and warns of a prefix used already", []
		{
			const FTypeWorld World;
			const auto Told = [&](const FJsonDoc& Values, const char* Field)
			{ return On(World.AsAdmin, "stock.picking.type", "onchange", FJsonDoc{{"values", Values}, {"field", Field}}).Body; };
			const st_id Other = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "Other"}, {"code", "OTH"}}}}).Body.at("id").get<st_id>();
			st_id OtherStock = 0;
			AsSystem([&](FEnv& Env)
			{ OtherStock = Env["stock.warehouse"].Browse({Other}).Related("lot_stock_id").Id(); });
			const auto Names = [](const FJsonDoc& Answer, const char* Field, st_id Place)
			{ return Answer.at("value").contains(Field) && Answer.at("value").at(Field).dump().find(std::to_string(Place)) != std::string::npos; };

			const FJsonDoc Leaving = Told({{"code", "outgoing"}, {"warehouse_id", Other}, {"company_id", World.Company}}, "code");
			CHECK(Names(Leaving, "default_location_src_id", OtherStock) && Names(Leaving, "default_location_dest_id", World.Customers));
			const FJsonDoc Coming = Told({{"code", "incoming"}, {"warehouse_id", Other}, {"company_id", World.Company}}, "warehouse_id");
			CHECK(Names(Coming, "default_location_src_id", World.Vendors) && Names(Coming, "default_location_dest_id", OtherStock));
			CHECK(!Has(Coming.dump(), "Storage Locations are off"));
			const FJsonDoc Inside = Told({{"code", "internal"}, {"warehouse_id", Other}, {"company_id", World.Company}}, "code");
			CHECK(Names(Inside, "default_location_src_id", OtherStock) && Names(Inside, "default_location_dest_id", OtherStock));
			CHECK(Has(Inside.dump(), "Storage Locations are off"));
			World.SwitchParts({{"group_stock_multi_locations", true}});
			CHECK(!Has(Told({{"code", "internal"}, {"warehouse_id", Other}, {"company_id", World.Company}}, "code").dump(), "Storage Locations are off"));

			CHECK(Has(Told({{"code", "incoming"}, {"sequence_code", "IN"}, {"warehouse_id", Other}, {"company_id", World.Company}}, "sequence_code").dump(), "used already"));
			CHECK(!Has(Told({{"code", "incoming"}, {"sequence_code", "NEW"}, {"warehouse_id", Other}, {"company_id", World.Company}}, "sequence_code").dump(), "used already"));
			CHECK(!Has(Told({{"code", "incoming"}, {"sequence_code", ""}, {"warehouse_id", Other}, {"company_id", World.Company}}, "sequence_code").dump(), "used already"));
		});

		Run("stock operation types: New is on the overview for administrators, and a warehouse's form leads to its types, routes and places", []
		{
			const FTypeWorld World;
			st_id Overview = 0;
			AsSystem([&](FEnv& Env)
			{ Overview = Env.Ref("stock.view_picking_type_overview").Id(); });
			const std::string Cards = On(World.AsAdmin, "stock.picking.type", "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({Overview, "kanban"})})}}).Body.at("views").at("kanban").at("arch").get<std::string>();
			CHECK(!Has(Cards, "create=\"0\""));
			CHECK(Has(FLocationWorld::Screen(World.AsAdmin, "stock.warehouse", "form"), "string=\"Operation Types\""));
			CHECK(!Has(FLocationWorld::Screen(World.AsAdmin, "stock.warehouse", "form"), "string=\"Routes\"")); // nobody sees routes yet
			CHECK(!Has(FLocationWorld::Screen(World.AsAdmin, "stock.picking.type", "form"), "default_location_src_id"));
			CHECK(Has(FLocationWorld::Screen(World.AsAdmin, "stock.picking.type", "form"), "return_picking_type_id"));
			CHECK(HasMenu(AskAs(World.AsAdmin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Settings"}));
			CHECK(!HasMenu(AskAs(World.AsClerk, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Settings"}));
			World.SwitchParts({{"group_stock_multi_locations", true}});
			const std::string House = FLocationWorld::Screen(World.AsAdmin, "stock.warehouse", "form");
			CHECK(Has(House, "string=\"Routes\"") && Has(House, "string=\"Locations\""));
			CHECK(Has(FLocationWorld::Screen(World.AsAdmin, "stock.picking.type", "form"), "default_location_src_id"));
			// What the buttons open: the types, routes and places of this warehouse and of no other.
			const st_id Second = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "Second"}, {"code", "SEC"}}}}).Body.at("id").get<st_id>();
			const auto Opens = [&](const char* Action, const char* Model, const char* Link)
			{
				std::string Domain;
				st_id Its = 0;
				st_id Others = 0;
				AsSystem([&](FEnv& Env)
				{
					Domain = std::string(Env.Ref(Action).Get("domain").AsStr());
					Its = Env["stock.warehouse"].Browse({Second}).Related(Link).Id();
					Others = Env["stock.warehouse"].Browse({World.House}).Related(Link).Id();
				});
				const FRemote Found = On(World.AsAdmin, Model, "search_read", FJsonDoc{{"domain", AsAsked(Domain, Second)}, {"fields", {"name"}}});
				CHECK_EQ(Found.Status, 200);
				const auto Holds = [&](st_id Id)
				{ return std::ranges::any_of(Found.Body.at("records"), [Id](const FJsonDoc& One)
				  { return One.at("id") == Id; }); };
				CHECK(Holds(Its) && !Holds(Others));
			};
			Opens("stock.action_warehouse_picking_types", "stock.picking.type", "in_type_id");
			Opens("stock.action_warehouse_routes", "stock.route", "delivery_route_id");
			Opens("stock.action_warehouse_locations", "stock.location", "lot_stock_id");
		});
	}

	// Whether the internal transfers of a warehouse are shown.
	bool ShowsInternal(st_id Warehouse)
	{
		bool bShown = false;
		AsSystem([&](FEnv& Env)
		{ bShown = Env["stock.warehouse"].Browse({Warehouse}).Related("int_type_id").Get("active").AsBool(); });
		return bShown;
	}

	void InternalTests()
	{
		Run("stock operation types: internal transfers are shown only while there is more than one place to move goods between", []
		{
			const FTypeWorld World;
			const auto HasInternalMenu = [&]
			{ return HasMenu(AskAs(World.AsClerk, "GET", "/api/menus").Body, {"Inventory", "Operations", "Internal Transfers"}); };
			const auto Steps = [&](const char* Value)
			{ CHECK_EQ(On(World.AsAdmin, "stock.warehouse", "write", FJsonDoc{{"ids", {World.House}}, {"values", {{"reception_steps", Value}}}}).Status, 200); };
			const auto Starts = [&]
			{ return On(World.AsClerk, "stock.picking", "default_get", FJsonDoc{{"context", {{"default_picking_type_code", "internal"}}}}).Body.at("values").value("picking_type_id", FJsonDoc()).dump(); };
			CHECK(!ShowsInternal(World.House) && !HasInternalMenu());
			CHECK_EQ(Starts(), "null");
			World.SwitchParts({{"group_stock_multi_locations", true}});
			CHECK(ShowsInternal(World.House) && HasInternalMenu());
			CHECK(Starts() != "null");
			World.SwitchParts({{"group_uom", true}}); // another setting changes nothing of it
			CHECK(ShowsInternal(World.House));
			Steps("two_steps");
			World.SwitchParts({{"group_stock_multi_locations", false}});
			CHECK(ShowsInternal(World.House)); // goods go from Input to Stock
			Steps("one_step");
			CHECK(!ShowsInternal(World.House));
			CHECK_EQ(On(World.AsAdmin, "stock.warehouse", "write", FJsonDoc{{"ids", {World.House}}, {"values", {{"delivery_steps", "pick_ship"}}}}).Status, 200);
			CHECK(ShowsInternal(World.House));
			// A clerk who asks for a receipt when the warehouse's own is archived gets the one made by hand.
			const st_id Arrivals = World.Made({{"name", "Arrivals"}, {"sequence_code", "ARR"}});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.warehouse"].Browse({World.House}).Related("in_type_id"), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			CHECK(Has(On(World.AsClerk, "stock.picking", "default_get", FJsonDoc{{"context", {{"default_picking_type_code", "incoming"}}}}).Body.at("values").at("picking_type_id").dump(), std::to_string(Arrivals)));
		});
	}

	void ByHandTests()
	{
		Run("stock operation types: internal transfers switched on or archived by hand stay so until the setting or the steps say something else", []
		{
			const FTypeWorld World;
			const auto House = [&](const FJsonDoc& Values)
			{ CHECK_EQ(On(World.AsAdmin, "stock.warehouse", "write", FJsonDoc{{"ids", {World.House}}, {"values", Values}}).Status, 200); };
			st_id Internal = 0;
			st_id Receipts = 0;
			AsSystem([&](FEnv& Env)
			{
				Internal = Env["stock.warehouse"].Browse({World.House}).Related("int_type_id").Id();
				Receipts = Env["stock.warehouse"].Browse({World.House}).Related("in_type_id").Id();
			});
			CHECK(!ShowsInternal(World.House));
			CHECK_EQ(World.Write(Internal, {{"active", true}}).Status, 200);
			CHECK_EQ(World.Write(Receipts, {{"default_location_dest_id", World.Customers}}).Status, 200);
			Upgrade();
			CHECK(ShowsInternal(World.House));
			House({{"name", "Renamed"}});
			CHECK(ShowsInternal(World.House));
			House({{"reception_steps", "one_step"}, {"delivery_steps", "ship_only"}, {"name", "Again"}}); // the steps it has
			CHECK(ShowsInternal(World.House));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(LinkOf(Env, Receipts, "default_location_dest_id"), World.Customers); // nor is this undone by a name
				CHECK(Has(std::string(Env["stock.warehouse"].Browse({World.House}).Related("reception_route_id").Get("name").AsStr()), "Again"));
			});
			House({{"reception_steps", "two_steps"}});
			CHECK_EQ(World.Write(Internal, {{"active", false}}).Status, 200);
			House({{"reception_steps", "three_steps"}}); // as many places to move between as before
			World.SwitchParts({{"group_stock_multi_locations", true}});
			World.SwitchParts({{"group_stock_multi_locations", false}});
			Upgrade();
			CHECK(!ShowsInternal(World.House));
			CHECK_EQ(World.Write(Internal, {{"active", true}}).Status, 200);
			House({{"reception_steps", "one_step"}});
			CHECK(!ShowsInternal(World.House));
			// A warehouse taken back from the archive shows what its steps use.
			House({{"active", false}});
			House({{"active", true}});
			CHECK(!ShowsInternal(World.House));
		});
	}

	void AppsStockOperationTypeTestsEach()
	{
		NumberingTests();
		OnceTests();
		GivenOutTests();
		UpgradeTests();
		RefusalTests();
		FormTests();
		InternalTests();
		ByHandTests();
	}
} // namespace

extern const FArea AppsStockOperationTypeTests;
constinit const FArea AppsStockOperationTypeTests("stock operation types", {}, AppsStockOperationTypeTestsEach);
