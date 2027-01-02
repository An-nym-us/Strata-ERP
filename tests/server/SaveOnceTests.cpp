// What is asked twice because no answer came: of a record, by the stamp it was read with (AsRead.h), and a new record by the id it was
// to get (new_id, save_id). It is done once, whoever asks it, whatever the app does meanwhile and also when both are under way at the
// same moment.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "records/Environment.h"
#include "storage/Store.h"
#include "worlds/DatabaseRelay.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constinit TOfTest<std::function<void(const FEnv&)>> GBeforeMade; // what the app does before an order is made
	constinit TOfTest<std::function<void(const FEnv&)>> GAfterMade;  // and once it is, in the same transaction
	constinit TOfTest<std::function<void(const FEnv&)>> GAfterWritten;
	constinit TOfTest<std::function<void(const FEnv&)>> GWork; // what the button "work" of an order does
} // namespace

// An order with lines, of an app that may do anything while one is saved.
struct FOnceOrder : TModel<FOnceOrder>
{
	STRATA_MODEL_CLASS(FOnceOrder)
	static constexpr auto _name = "tonce.order";
	static constexpr auto _description = "Order";
	FChar Name = Char("name");
	FFloat Weight = Float("weight").Digits(2);
	FOne2many LineIds = One2many("line_ids", "tonce.line", "order_id");

	STRATA_METHOD("create", OnCreate)
	FRecordset OnCreate_Implementation(FSuper Super, FVals Vals)
	{
		if (*GBeforeMade)
		{
			(*GBeforeMade)(Env());
		}
		FRecordset Made = Super(Vals);
		if (*GAfterMade)
		{
			(*GAfterMade)(Env());
		}
		return Made;
	}
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(FSuper Super, FVals Vals)
	{
		const bool bDone = Super(Vals);
		if (*GAfterWritten)
		{
			(*GAfterWritten)(Env());
		}
		return bDone;
	}
	STRATA_METHOD("work", Work)
	void Work_Implementation()
	{
		if (*GWork)
		{
			(*GWork)(Env());
		}
	}
};

// Made of an order of its own.
struct FOnceParcel : TModel<FOnceParcel>
{
	STRATA_MODEL_CLASS(FOnceParcel)
	static constexpr auto _name = "tonce.parcel";
	static constexpr auto _description = "Parcel";
	static constexpr std::pair _inherits{"tonce.order", "order_id"};
	FMany2one OrderId = Many2one("order_id", "tonce.order");
	FChar Label = Char("label");
};

STRATA_STATIC_APP(AppTonce, "tonce", "1.0", "")
{
	App.Register<FOnceOrder>();
	App.Register<FOnceParcel>();
	// With a rule, so that there are lines a person may not see.
	App.Model("tonce.line").Field("name", Char()).Field("order_id", Many2one("tonce.order").OnDelete(Cascade)).Rule("tonce_line_rule", NSLOCTEXT("Tests", "NotHidden", "Lines that are not hidden"), FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "hidden"}}, EPerm::All, true);
	App.Model("tonce.place").ParentStore().Field("name", Char()).Field("parent_id", Many2one("tonce.place"));
	App.Model("tonce.bare").LogAccess(false).Field("name", Char());
	App.Model("tonce.seen").Field("name", Char());
	App.Model("tonce.sheet").Abstract().Field("name", Char());
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "order_user,order,model_tonce_order,base.group_user,1,1,1,1\n"
	                                         "parcel_user,parcel,model_tonce_parcel,base.group_user,1,1,1,1\n"
	                                         "line_user,line,model_tonce_line,base.group_user,1,1,1,1\n"
	                                         "place_user,place,model_tonce_place,base.group_user,1,1,1,1\n"
	                                         "bare_user,bare,model_tonce_bare,base.group_user,1,1,1,1\n"
	                                         "seen_user,seen,model_tonce_seen,base.group_user,1,1,0,1\n");
}

namespace
{
	// The administrator and a salesperson, and no order yet.
	struct FOnceWorld
	{
		const FLoginWorld World{true, {"sale", "tonce"}};
		const Server::FHeaders Admin = LogIn("admin", AdminPw);
		const Server::FHeaders Sal = LogIn("sal", SalPw);

		FOnceWorld() = default;
		FOnceWorld(const FOnceWorld&) = delete;
		FOnceWorld(FOnceWorld&&) = delete;
		FOnceWorld& operator=(const FOnceWorld&) = delete;
		FOnceWorld& operator=(FOnceWorld&&) = delete;
		~FOnceWorld() = default;

		// An id for a save, as the page is given it.
		[[nodiscard]] std::string NewId(const std::string& Model, const Server::FHeaders& Who) const
		{
			const FRemote Got = On(Who, Model, "new_id");
			CHECK_EQ(Got.Status, 200);
			return Got.Body.value("id", "");
		}
		[[nodiscard]] std::string NewId(const std::string& Model = "tonce.order") const
		{
			return NewId(Model, Sal);
		}
		[[nodiscard]] FRemote Create(const std::string& SaveId, const FJsonDoc& Values, const std::string& Model = "tonce.order") const
		{
			return On(Sal, Model, "create", {{"values", Values}, {"save_id", SaveId}});
		}
		// What is answered to the question whether the record is there.
		[[nodiscard]] FJsonDoc IsThere(const std::string& SaveId) const
		{
			const FRemote Got = On(Sal, "tonce.order", "create", {{"save_id", SaveId}});
			CHECK_EQ(Got.Status, 200);
			return Got.Body;
		}
		// One order of sal's with lines of these names, and its lines' ids.
		[[nodiscard]] std::pair<st_id, std::vector<st_id>> Order(const FStrings& Lines) const
		{
			FJsonDoc Commands = FJsonDoc::array();
			for (const std::string& Name : Lines)
			{
				Commands.push_back(Line(Name));
			}
			const st_id Id = On(Sal, "tonce.order", "create", {{"values", {{"name", "Old"}, {"line_ids", Commands}}}}).Body.at("id").get<st_id>();
			return {Id, Read(Id).at("line_ids").get<std::vector<st_id>>()};
		}
		[[nodiscard]] FJsonDoc Read(st_id Id) const
		{
			return On(Sal, "tonce.order", "read", {{"ids", {Id}}, {"fields", {"name", "weight", "line_ids", "write_date"}}}).Body.at("records").at(0);
		}
		// The stamp an order has now, as a form reads it.
		[[nodiscard]] int64_t Stamp(st_id Id) const
		{
			return On(Sal, "tonce.order", "read", {{"ids", {Id}}, {"fields", FJsonDoc::array()}, {"stamps", true}}).Body.at("stamps").at(0).get<int64_t>();
		}
		// Asks something of an order as it was read with this stamp.
		[[nodiscard]] FRemote Ask(st_id Id, int64_t Read, const std::string& Action, const FJsonDoc& More = FJsonDoc::object()) const
		{
			FJsonDoc Body = More;
			Body["ids"] = FJsonDoc::array({Id});
			Body["stamps"] = FJsonDoc::array({Read});
			return On(Sal, "tonce.order", Action, Body);
		}
		// Asks the same of an order twice: the first is done, and the second, out of date by then, does nothing.
		void AskTwice(st_id Id, const std::string& Action) const
		{
			const int64_t Before = Stamp(Id);
			CHECK_EQ(Ask(Id, Before, Action).Status, 200);
			CHECK(Stamp(Id) != Before);
			CheckOutOfDate(Ask(Id, Before, Action), 1);
		}
		// That an answer says the record is out of date, and tells of so many records.
		static void CheckOutOfDate(const FRemote& Got, size_t Told)
		{
			CHECK_EQ(Got.Status, 409);
			CHECK_EQ(Got.Body.at("error").value("name", ""), "OutOfDate");
			CHECK_EQ(ToldOf(Got).size(), Told);
		}
		// The records an answer tells of, as they are now.
		static FJsonDoc ToldOf(const FRemote& Got)
		{
			return Got.Body.at("error").at("details").at("records");
		}
		// What answers a create whose record is there already.
		static FJsonDoc KeptBefore(const FRemote& First)
		{
			CHECK(!First.Body.contains("kept_before"));
			FJsonDoc Out = First.Body;
			Out["kept_before"] = true;
			return Out;
		}
		// The command that makes a line.
		static FJsonDoc Line(const std::string& Name)
		{
			return FJsonDoc::array({0, 0, {{"name", Name}}});
		}
	};

	int64_t CountOf(const char* Model)
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env[Model], FDomain()); });
		return Count;
	}
	void MakeOrder(const FEnv& Env, const char* Name)
	{
		Base::Create(Env["tonce.order"], Env.Vals({{"name", Name}}));
	}
	// Asks two things at one moment, and gives both answers.
	std::pair<FRemote, FRemote> AtOnce(const std::function<FRemote()>& One, const std::function<FRemote()>& Other)
	{
		std::pair<FRemote, FRemote> Out;
		std::atomic<int> Ready{0};
		const auto Start = [&](const std::function<FRemote()>& Work, FRemote& Into)
		{
			++Ready;
			while (Ready < 2)
			{
				std::this_thread::yield();
			}
			Into = Work();
		};
		std::thread Beside([&]
		{ Start(Other, Out.second); });
		Start(One, Out.first);
		Beside.join();
		return Out;
	}
	// Asks `Save` and, while it is made (`Hook` is called then) and not saved yet, the same once more, which has to wait for it. The
	// first fails then, if so asked. Gives both answers.
	std::pair<FRemote, FRemote> AskWhileUnderWay(std::function<void(const FEnv&)>& Hook, const std::function<FRemote()>& Save, bool bFirstFails)
	{
		std::pair<FRemote, FRemote> Out;
		std::atomic<bool> bOver = false;
		std::atomic<bool> bCame = false;
		std::thread Beside;
		Hook = [&](const FEnv&)
		{
			if (bCame.exchange(true))
			{
				return; // the second, or the first done again
			}
			Beside = std::thread([&]
			{
				Out.second = Save();
				bOver = true;
			});
			CHECK(Becomes([&]
			{ return bOver || SomeoneWaitsForALock(); }));
			CHECK(!bOver);
			if (bFirstFails)
			{
				throw FError("not this time");
			}
		};
		Out.first = Save();
		Beside.join();
		Hook = nullptr;
		return Out;
	}
	// Does `Work` the first time it is called, and nothing within it or later.
	std::function<void(const FEnv&)> Once(std::function<void(const FEnv&)> Work)
	{
		return [Inner = std::move(Work), bDone = false](const FEnv& Env) mutable
		{
			if (!std::exchange(bDone, true))
			{
				Inner(Env);
			}
		};
	}

	// ---- a record as it was read ----

	void StampTests()
	{
		Run("as read: a save, of lines alone, with the stamp the record was read with is done, and the same again does nothing and says how the record is now", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({"old"}).first;
			for (const FJsonDoc& Body : {FJsonDoc{{"ids", {Id}}}, FJsonDoc{{"ids", {Id}}, {"stamps", false}}})
			{
				CHECK(!On(World.Sal, "tonce.order", "read", Body).Body.contains("stamps"));
			}
			const int64_t Before = World.Stamp(Id);
			CHECK_EQ(World.Stamp(Id), Before); // reading changes nothing
			const FJsonDoc Save{{"values", {{"line_ids", {FOnceWorld::Line("new")}}}}};
			CHECK_EQ(World.Ask(Id, Before, "write", Save).Body, FJsonDoc({{"ok", true}}));
			CHECK_EQ(CountOf("tonce.line"), int64_t{2});
			const int64_t After = World.Stamp(Id);
			CHECK(After != Before);
			const FRemote Again = World.Ask(Id, Before, "write", Save);
			FOnceWorld::CheckOutOfDate(Again, 1);
			CHECK_EQ(CountOf("tonce.line"), int64_t{2});
			const FJsonDoc Now = FOnceWorld::ToldOf(Again).at(0);
			CHECK_EQ(Now.at("id"), FJsonDoc(Id));
			CHECK_EQ(Now.at("stamp"), FJsonDoc(After));
			CHECK_EQ(Now.at("write_uid").at("id"), FJsonDoc(World.World.Sal));
			CHECK_EQ(Now.at("write_date"), World.Read(Id).at("write_date"));
			CHECK_EQ(World.Ask(Id, After, "write", Save).Status, 200);
			CHECK_EQ(CountOf("tonce.line"), int64_t{3});
		});

		Run("as read: a first try that arrives after its repeat does nothing, also where other values were sent by then", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			const int64_t Read = World.Stamp(Id);
			CHECK_EQ(World.Ask(Id, Read, "write", {{"values", {{"name", "Later"}}}}).Status, 200);
			FOnceWorld::CheckOutOfDate(World.Ask(Id, Read, "write", {{"values", {{"name", "Earlier"}, {"line_ids", {FOnceWorld::Line("one")}}}}}), 1);
			CHECK_EQ(World.Read(Id).at("name"), FJsonDoc("Later"));
			CHECK_EQ(CountOf("tonce.line"), int64_t{0});
		});

		Run("as read: what somebody else did after the first try stays: a line they deleted, and values they gave or put back", []
		{
			const FOnceWorld World;
			const auto [Id, Lines] = World.Order({"one", "two"});
			const int64_t Read = World.Stamp(Id);
			const FJsonDoc Save{{"values", {{"name", "Mine"}, {"line_ids", {FJsonDoc::array({1, Lines.at(0), {{"name", "changed"}}})}}}}};
			CHECK_EQ(World.Ask(Id, Read, "write", Save).Status, 200);
			CHECK_EQ(On(World.Admin, "tonce.order", "write", {{"ids", {Id}}, {"values", {{"name", "Theirs"}, {"line_ids", {FJsonDoc::array({2, Lines.at(0)})}}}}}).Status, 200);
			const FRemote Again = World.Ask(Id, Read, "write", Save);
			FOnceWorld::CheckOutOfDate(Again, 1);
			CHECK(FOnceWorld::ToldOf(Again).at(0).at("write_uid").at("id") != FJsonDoc(World.World.Sal));
			CHECK_EQ(World.Read(Id).at("name"), FJsonDoc("Theirs"));
			CHECK_EQ(World.Read(Id).at("line_ids"), FJsonDoc::array({Lines.at(1)}));
			// What was shown ("was") would let this one through: they put the value back to what it was.
			const int64_t Later = World.Stamp(Id);
			const FJsonDoc Plain{{"values", {{"name", "Mine"}}}, {"was", {{"name", "Theirs"}}}};
			CHECK_EQ(World.Ask(Id, Later, "write", Plain).Status, 200);
			CHECK_EQ(On(World.Admin, "tonce.order", "write", {{"ids", {Id}}, {"values", {{"name", "Theirs"}}}}).Status, 200);
			FOnceWorld::CheckOutOfDate(World.Ask(Id, Later, "write", Plain), 1);
			CHECK_EQ(World.Read(Id).at("name"), FJsonDoc("Theirs"));
		});

		Run("as read: of two people who changed different fields both have theirs, once the second sends it with the stamp it was told; of the same field the second is told", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			for (const bool bSame : {false, true})
			{
				const int64_t Read = World.Stamp(Id);
				const FJsonDoc Save{{"values", {{"name", "Mine"}}}, {"was", {{"name", World.Read(Id).at("name")}}}};
				const FJsonDoc Theirs = bSame ? FJsonDoc{{"name", "Theirs"}} : FJsonDoc{{"weight", 3.5}};
				CHECK_EQ(On(World.Admin, "tonce.order", "write", {{"ids", {Id}}, {"values", Theirs}}).Status, 200);
				const FRemote First = World.Ask(Id, Read, "write", Save);
				FOnceWorld::CheckOutOfDate(First, 1);
				const FRemote Second = World.Ask(Id, FOnceWorld::ToldOf(First).at(0).at("stamp").get<int64_t>(), "write", Save);
				CHECK_EQ(Second.Status, bSame ? 409 : 200);
				CHECK(!bSame || Second.Body.at("error").at("name") == "ChangedMeanwhile");
				CHECK_EQ(World.Read(Id).at("name"), FJsonDoc(bSame ? "Theirs" : "Mine"));
				CHECK_EQ(World.Read(Id).at("weight"), FJsonDoc(3.5));
			}
		});

		Run("as read: of several records one that changed holds up all, and is told of alone; one that is gone or may not be seen is not told of", []
		{
			const FOnceWorld World;
			const std::vector<st_id> Lines = World.Order({"one", "two", "three"}).second;
			const auto Read = [&]
			{ return On(World.Sal, "tonce.line", "read", {{"ids", Lines}, {"fields", {"name"}}, {"stamps", true}}).Body.at("stamps"); };
			const auto Save = [&](const FJsonDoc& Stamps)
			{ return On(World.Sal, "tonce.line", "write", {{"ids", Lines}, {"values", {{"name", "mine"}}}, {"stamps", Stamps}}); };
			const auto Name = [&](size_t At, const char* As)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["tonce.line"].Browse({Lines.at(At)}), Env.Vals({{"name", As}}));
					Env.Commit();
				});
			};
			const FJsonDoc First = Read();
			Name(1, "theirs");
			const FRemote One = Save(First);
			FOnceWorld::CheckOutOfDate(One, 1);
			CHECK_EQ(FOnceWorld::ToldOf(One).at(0).at("id"), FJsonDoc(Lines.at(1)));
			const FJsonDoc Second = Read();
			Name(0, "hidden");
			Name(2, "theirs");
			CHECK_EQ(On(World.Admin, "tonce.line", "unlink", {{"ids", {Lines.at(1)}}}).Status, 200);
			const FRemote Three = Save(Second);
			FOnceWorld::CheckOutOfDate(Three, 1);
			CHECK_EQ(FOnceWorld::ToldOf(Three).at(0).at("id"), FJsonDoc(Lines.at(2)));
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["tonce.line"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "mine"}}), int64_t{0}); });
		});

		Run("as read: stamps are one for each record, and numbers a read gave", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			const int64_t Read = World.Stamp(Id);
			const FJsonDoc Ids = FJsonDoc::array({Id});
			const auto With = [&](const FJsonDoc& Of, const FJsonDoc& Stamps)
			{ return On(World.Sal, "tonce.order", "write", {{"ids", Of}, {"values", {{"name", "New"}}}, {"stamps", Stamps}}).Status; };
			for (const char* Wrong : {"[]", "[1, 2]", "[0]", "[-1]", "[\"1\"]", "[null]", "null", "1", "{}"})
			{
				CHECK_EQ(std::string(Wrong) + " " + std::to_string(With(Ids, FJsonDoc::parse(Wrong))), std::string(Wrong) + " 400");
			}
			CHECK_EQ(With(FJsonDoc::array({Id, Id}), FJsonDoc::array({Read, Read})), 400);
			CHECK(On(World.Sal, "tonce.order", "write", {{"each", FJsonDoc::array()}, {"stamps", FJsonDoc::array({Read})}}).Status >= 400);
			CHECK(On(World.Sal, "tonce.sheet", "read", {{"ids", Ids}, {"stamps", true}}).Status >= 400);
			CHECK_EQ(World.Read(Id).at("name"), FJsonDoc("Old"));
			CHECK_EQ(With(Ids, FJsonDoc::array({Read})), 200);
		});

		Run("as read: what one batch does to a record in turn is its own change, and no one else's", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			const FJsonDoc Call{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tonce.order.write"}, {"params", {{"ids", {Id}}, {"values", {{"line_ids", {FOnceWorld::Line("one")}}}}, {"stamps", FJsonDoc::array({World.Stamp(Id)})}}}};
			const FJsonDoc Both = AskAs(World.Sal, "POST", "/api/rpc/atomic", FJsonDoc::array({Call, Call})).Body;
			CHECK(Both.at(0).contains("result") && Both.at(1).contains("result"));
			CHECK_EQ(CountOf("tonce.line"), int64_t{2});
			const FJsonDoc Again = AskAs(World.Sal, "POST", "/api/rpc", FJsonDoc::array({Call, Call})).Body;
			CHECK(Again.at(0).contains("error") && Again.at(1).contains("error"));
			CHECK_EQ(CountOf("tonce.line"), int64_t{2});
		});
	}

	// Buttons, copies and deletions.
	void PressedTests()
	{
		Run("as read: a button, a copy and a deletion are each done once, also where only other records were made", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({"one"}).first;
			const FJsonDoc Before = World.Read(Id);
			size_t Heard = 0;
			*GAfterWritten = [&](const FEnv&)
			{ ++Heard; };
			*GWork = [](const FEnv& Env)
			{ MakeOrder(Env, "of the button"); };
			World.AskTwice(Id, "call/work");
			CHECK_EQ(CountOf("tonce.order"), int64_t{2});
			World.AskTwice(Id, "copy");
			CHECK_EQ(CountOf("tonce.order"), int64_t{3});
			CHECK_EQ(World.Read(Id), Before); // it has a new stamp, and nothing else
			CHECK_EQ(Heard, size_t{0});
			*GWork = [&](const FEnv& Env)
			{ Base::Write(Env["tonce.order"].Browse({Id}), Env.Vals({{"name", "Confirmed"}})); };
			World.AskTwice(Id, "call/work");
			CHECK_EQ(Heard, size_t{1});
			// A few plain values of one record wait until the end, and are a change all the same.
			const st_id Other = World.Order({}).first;
			*GWork = [Other](const FEnv& Env)
			{
				const FRecordset Counted = Env["tonce.order"].Browse({Other});
				Base::Write(Counted, Env.Vals({{"weight", Counted.Get("weight").AsFloat() + 1}}));
			};
			World.AskTwice(Id, "call/work");
			CHECK_EQ(World.Read(Other).at("weight"), FJsonDoc(1.0));
			const int64_t Read = World.Stamp(Id);
			CHECK_EQ(World.Ask(Id, Read, "unlink").Status, 200);
			FOnceWorld::CheckOutOfDate(World.Ask(Id, Read, "unlink"), 0); // gone is gone
		});

		Run("as read: a record the person may not see is told of as one that is gone, whether the stamp is the one it has or not", []
		{
			const FOnceWorld World;
			const st_id Line = World.Order({"one"}).second.at(0);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["tonce.line"].Browse({Line}), Env.Vals({{"name", "hidden"}}));
				Env.Commit();
			});
			int64_t Stamp = 0;
			AsSystem([&](FEnv& Env)
			{ Stamp = Core::Owner(Env.Raw())->Store().Read("tonce_line", {Line}, {std::string(Core::RowStampColumn)}).at(0).at(0).IntValue; });
			const FRemote Right = On(World.Sal, "tonce.line", "write", {{"ids", {Line}}, {"values", {{"name", "mine"}}}, {"stamps", {Stamp}}});
			const FRemote Wrong = On(World.Sal, "tonce.line", "write", {{"ids", {Line}}, {"values", {{"name", "mine"}}}, {"stamps", {Stamp + 1}}});
			FOnceWorld::CheckOutOfDate(Right, 0);
			CHECK_EQ(Right.Body, Wrong.Body);
		});

		Run("as read: a save of nothing gives the record a new stamp, so that an earlier try of it that comes later does nothing", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			const int64_t Read = World.Stamp(Id);
			CHECK_EQ(World.Ask(Id, Read, "write", {{"values", FJsonDoc::object()}}).Status, 200);
			FOnceWorld::CheckOutOfDate(World.Ask(Id, Read, "write", {{"values", {{"name", "Taken back"}}}}), 1);
			CHECK_EQ(World.Read(Id).at("name"), FJsonDoc("Old"));
		});

		Run("as read: a request that changed nothing leaves the stamp, and so does one that was refused", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			const int64_t Read = World.Stamp(Id);
			CHECK_EQ(World.Ask(Id, Read, "call/work").Status, 200);
			*GWork = [](const FEnv& Env)
			{
				MakeOrder(Env, "taken back");
				throw FError("not this time");
			};
			CHECK_EQ(World.Ask(Id, Read, "call/work").Status, 422);
			*GWork = [](const FEnv& Env)
			{
				MakeOrder(Env, "taken back");
				FEnv(Env).Rollback();
			};
			CHECK_EQ(World.Ask(Id, Read, "call/work").Status, 200);
			CHECK_EQ(World.Stamp(Id), Read);
			CHECK_EQ(CountOf("tonce.order"), int64_t{1});
		});

		Run("as read: an app that saves in the middle of its work, or takes back what it did, has it done once all the same", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			*GWork = [](const FEnv& Env)
			{
				MakeOrder(Env, "first half");
				FEnv(Env).Commit();
				throw FError("the second half fails");
			};
			const int64_t Read = World.Stamp(Id);
			CHECK_EQ(World.Ask(Id, Read, "call/work").Status, 422);
			FOnceWorld::CheckOutOfDate(World.Ask(Id, Read, "call/work"), 1);
			CHECK_EQ(CountOf("tonce.order"), int64_t{2});
			*GWork = [](const FEnv& Env)
			{
				MakeOrder(Env, "taken back");
				FEnv(Env).Rollback();
				MakeOrder(Env, "kept");
			};
			World.AskTwice(Id, "call/work");
			CHECK_EQ(CountOf("tonce.order"), int64_t{3});
			*GWork = [](const FEnv& Env)
			{
				FEnv(Env).Commit(); // of nothing yet
				MakeOrder(Env, "after it");
			};
			World.AskTwice(Id, "call/work");
			CHECK_EQ(CountOf("tonce.order"), int64_t{4});
		});

		Run("as read: what an app saved in the middle is not done again from the start where the rest clashes, and nobody is told that nothing was done", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			for (const bool bSaves : {false, true})
			{
				size_t Times = 0;
				*GWork = [&](const FEnv& Env)
				{
					++Times;
					MakeOrder(Env, "first half");
					if (bSaves)
					{
						FEnv(Env).Commit();
					}
					throw FError(std::string(Core::RefusalWords("40001")));
				};
				const int64_t Read = World.Stamp(Id);
				const int64_t Before = CountOf("tonce.order");
				const FRemote Got = World.Ask(Id, Read, "call/work");
				CHECK_EQ(Got.Status, bSaves ? 500 : 409);
				CHECK_EQ(Got.Body.at("error").at("name"), FJsonDoc(bSaves ? "connection_lost" : "Clash"));
				CHECK_EQ(Times == 1, bSaves);
				CHECK_EQ(CountOf("tonce.order"), Before + static_cast<int64_t>(bSaves));
				CHECK_EQ(World.Stamp(Id) == Read, !bSaves);
			}
		});

		Run("as read: an app cannot save half of a batch that is kept as a whole", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			*GWork = [](const FEnv& Env)
			{
				MakeOrder(Env, "half");
				FEnv(Env).Commit();
			};
			const auto Call = [](const char* Method, const FJsonDoc& Params)
			{ return FJsonDoc{{"jsonrpc", "2.0"}, {"id", 1}, {"method", Method}, {"params", Params}}; };
			const FJsonDoc Batch = FJsonDoc::array({Call("tonce.order.create", {{"values", {{"name", "before it"}}}}), Call("tonce.order.call/work", {{"ids", {Id}}})});
			const FJsonDoc Answer = AskAs(World.Sal, "POST", "/api/rpc/atomic", Batch).Body;
			CHECK(Answer.at(1).at("error").value("message", "").find("saved as a whole") != std::string::npos);
			CHECK_EQ(CountOf("tonce.order"), int64_t{1});
			CHECK(AskAs(World.Sal, "POST", "/api/rpc", Batch).Body.at(1).contains("result")); // each call for itself
			CHECK_EQ(CountOf("tonce.order"), int64_t{3});
		});

		Run("as read: where somebody changes the record as the app takes back what it did, nothing more is done for the old stamp", []
		{
			if (!OnPostgres())
			{
				Skip("in memory nobody can be let go on by taking back what was done");
				return;
			}
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			std::thread Beside;
			FRemote Theirs;
			*GWork = [&](const FEnv& Env)
			{
				Beside = std::thread([&]
				{ Theirs = On(World.Admin, "tonce.order", "write", {{"ids", {Id}}, {"values", {{"name", "Theirs"}}}}); });
				CHECK(Becomes([]
				{ return SomeoneWaitsForALock(); }));
				FEnv(Env).Rollback();
				MakeOrder(Env, "of the button");
			};
			const FRemote Got = World.Ask(Id, World.Stamp(Id), "call/work");
			Beside.join();
			CHECK_EQ(Theirs.Status, 200);
			if (Got.Status == 200)
			{ // this one had the record back first, and theirs came after all of it
				CHECK_EQ(CountOf("tonce.order"), int64_t{2});
				return;
			}
			FOnceWorld::CheckOutOfDate(Got, 1);
			CHECK_EQ(CountOf("tonce.order"), int64_t{1});
		});
	}

	void StampMomentTests()
	{
		Run("as read: of the same request twice at one moment one is done, whether it changes the record or only others", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			*GWork = [](const FEnv& Env)
			{ MakeOrder(Env, "of the button"); };
			const FJsonDoc Save{{"values", {{"line_ids", {FOnceWorld::Line("one")}}}}};
			for (int64_t Nth = 1; Nth <= 20; ++Nth)
			{
				for (const bool bSaves : {true, false})
				{
					const int64_t Read = World.Stamp(Id);
					const auto Ask = [&]
					{ return bSaves ? World.Ask(Id, Read, "write", Save) : World.Ask(Id, Read, "call/work"); };
					const auto [One, Other] = AtOnce(Ask, Ask);
					CHECK_EQ(One.Status + Other.Status, 200 + 409);
					FOnceWorld::CheckOutOfDate(One.Status == 200 ? Other : One, 1);
				}
				CHECK_EQ(CountOf("tonce.line"), Nth);
				CHECK_EQ(CountOf("tonce.order"), 1 + Nth);
			}
		});

		Run("as read: one that comes while the first is not saved yet waits for it, and does nothing once that is, or is done where that failed", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			for (const bool bFirstFails : {false, true})
			{
				const int64_t Read = World.Stamp(Id);
				const int64_t Before = CountOf("tonce.line");
				const auto [First, Second] = AskWhileUnderWay(*GAfterWritten, [&]
				{ return World.Ask(Id, Read, "write", {{"values", {{"line_ids", {FOnceWorld::Line("one")}}}}}); }, bFirstFails);
				CHECK_EQ(First.Status, bFirstFails ? 422 : 200);
				CHECK_EQ(Second.Status, bFirstFails ? 200 : 409);
				CHECK_EQ(CountOf("tonce.line"), Before + 1);
			}
		});
	}

	// ---- a new record ----

	void NewTests()
	{
		Run("save once: the same create sent twice makes one record with its lines once, and the second answer says so", []
		{
			const FOnceWorld World;
			const std::string SaveId = World.NewId();
			const FJsonDoc Values{{"name", "New"}, {"line_ids", {FOnceWorld::Line("one"), FOnceWorld::Line("two")}}};
			const FRemote First = World.Create(SaveId, Values);
			const FRemote Second = World.Create(SaveId, Values);
			CHECK_EQ(First.Status, 200);
			CHECK_EQ(Second.Status, 200);
			CHECK(First.Body.at("id").get<st_id>() > 0);
			CHECK_EQ(Second.Body, FOnceWorld::KeptBefore(First));
			// Other values by now change nothing of it: the answer is what tells the page.
			CHECK_EQ(World.Create(SaveId, {{"name", "Newer"}}).Body, Second.Body);
			CHECK_EQ(World.Read(First.Body.at("id").get<st_id>()).at("name"), FJsonDoc("New"));
			CHECK_EQ(CountOf("tonce.order"), int64_t{1});
			CHECK_EQ(CountOf("tonce.line"), int64_t{2});
			// Another id is another save, and without one each is made, as ever.
			const std::string Another = World.NewId();
			CHECK(Another != SaveId);
			CHECK(World.Create(Another, Values).Body != First.Body);
			for (const int64_t Made : {3, 4})
			{
				CHECK_EQ(On(World.Sal, "tonce.order", "create", {{"values", Values}}).Status, 200);
				CHECK_EQ(CountOf("tonce.order"), Made);
			}
		});

		Run("save once: whether a new record is there is asked without its values, and nothing is made by that, never made or deleted since", []
		{
			const FOnceWorld World;
			const std::string SaveId = World.NewId();
			const FJsonDoc NotThere{{"id", nullptr}, {"kept_before", false}};
			CHECK_EQ(World.IsThere(SaveId), NotThere);
			const FRemote Made = World.Create(SaveId, {{"name", "New"}});
			CHECK_EQ(Made.Status, 200); // asking did not use the id up
			CHECK_EQ(World.IsThere(SaveId), FOnceWorld::KeptBefore(Made));
			CHECK_EQ(On(World.Admin, "tonce.order", "unlink", {{"ids", {Made.Body.at("id")}}}).Status, 200);
			CHECK_EQ(World.IsThere(SaveId), NotThere);
			CHECK_EQ(CountOf("tonce.order"), int64_t{0});
			CHECK_EQ(On(World.Sal, "tonce.order", "create", FJsonDoc::object()).Status, 400);
		});

		Run("save once: an id for a save is given to whoever may make such a record, and for models that keep records", []
		{
			const FOnceWorld World;
			CHECK_EQ(On(World.Sal, "tonce.seen", "new_id").Status, 403);
			CHECK_EQ(On(World.Sal, "tonce.seen", "create", {{"values", {{"name", "x"}}}}).Status, 403);
			CHECK_EQ(On(World.Sal, "tonce.order", "new_id", {{"more", 1}}).Status, 400);
			CHECK(On(World.Admin, "tonce.sheet", "new_id").Status >= 400);
			CHECK_EQ(On({}, "tonce.order", "new_id").Status, 401);
		});

		Run("save once: the id of another person, of another model, a changed one and what is none are refused, and nothing is made", []
		{
			const FOnceWorld World;
			const FJsonDoc Values{{"name", "New"}};
			const std::string Own = World.NewId();
			std::string Changed = Own;
			char& Middle = Changed.at(Changed.size() / 2);
			Middle = Middle == '0' ? '1' : '0';
			for (const FJsonDoc& Wrong : {FJsonDoc(World.NewId("tonce.order", World.Admin)), FJsonDoc(World.NewId("tonce.line")), FJsonDoc(Changed), FJsonDoc("7"), FJsonDoc(""), FJsonDoc(7)})
			{
				CHECK_EQ(On(World.Sal, "tonce.order", "create", {{"values", Values}, {"save_id", Wrong}}).Status, 400);
				CHECK_EQ(On(World.Sal, "tonce.order", "create", {{"save_id", Wrong}}).Status, 400);
			}
			CHECK_EQ(On(World.Sal, "tonce.order", "create", {{"values", FJsonDoc::array({Values, Values})}, {"save_id", Own}}).Status, 400);
			CHECK_EQ(CountOf("tonce.order"), int64_t{0});
		});

		Run("save once: of another person's record with that id nothing is told", []
		{
			const FOnceWorld World;
			const std::string SaveId = World.NewId();
			const FRemote First = World.Create(SaveId, {{"name", "New"}});
			CHECK_EQ(First.Status, 200);
			PutRaw("tonce_order", First.Body.at("id").get<st_id>(), "create_uid", FValue::Ref(World.World.Eva));
			CHECK_EQ(World.IsThere(SaveId).at("id"), FJsonDoc(nullptr));
			const FRemote Second = World.Create(SaveId, {{"name", "New"}});
			CHECK(Second.Status >= 400);
			CHECK(!Second.Body.contains("id"));
			CHECK_EQ(CountOf("tonce.order"), int64_t{1});
		});
	}

	void NewMomentTests()
	{
		Run("save once: the same create twice at one moment makes one record each time, and neither is refused", []
		{
			const FOnceWorld World;
			for (int64_t Nth = 1; Nth <= 20; ++Nth)
			{
				const std::string SaveId = World.NewId();
				const auto Create = [&]
				{ return World.Create(SaveId, {{"name", "New"}, {"line_ids", {FOnceWorld::Line("one")}}}); };
				const auto [First, Second] = AtOnce(Create, Create);
				CHECK_EQ(First.Status, 200);
				CHECK_EQ(Second.Status, 200);
				CHECK_EQ(First.Body.at("id"), Second.Body.at("id"));
				CHECK(First.Body.contains("kept_before") != Second.Body.contains("kept_before"));
				CHECK_EQ(CountOf("tonce.order"), Nth);
			}
		});

		Run("save once: one that comes while the first is made and not saved yet waits for it, and finds it kept or makes it itself", []
		{
			const FOnceWorld World;
			for (const bool bFirstFails : {false, true})
			{
				const std::string SaveId = World.NewId();
				const int64_t Before = CountOf("tonce.order");
				const auto [First, Second] = AskWhileUnderWay(*GAfterMade, [&]
				{ return World.Create(SaveId, {{"name", "New"}}); }, bFirstFails);
				CHECK_EQ(First.Status, bFirstFails ? 422 : 200);
				CHECK_EQ(Second.Status, 200);
				CHECK_EQ(Second.Body.contains("kept_before"), !bFirstFails);
				CHECK(bFirstFails || Second.Body == FOnceWorld::KeptBefore(First));
				CHECK_EQ(CountOf("tonce.order"), Before + 1);
			}
		});

		Run("save once: in the storage an id that NewId gave is taken by one row, and a second with it is refused as any value that is taken", []
		{
			const FOnceWorld World;
			st_id Id = 0;
			AsSystem([&](const FEnv& Env)
			{
				Core::IStore& Store = Core::Owner(Env.Raw())->Store();
				Id = Store.NewId("tonce_bare");
				CHECK(Store.NewId("tonce_bare") != Id);
			});
			const auto Add = [&](bool bCertain)
			{
				AsSystem([&](const FEnv& Env)
				{
					CHECK_EQ(Core::Owner(Env.Raw())->Store().Insert("tonce_bare", {{"name", Core::FVal::OfStr("x")}}, {.bCertain = bCertain, .Links = {}, .Id = Id}), Id);
					Env.Commit();
				});
			};
			Add(true);
			CHECK_ERROR(std::string(Core::RefusalWords("23505")), Add(false)); // and not 40001, for which the request would be done again
			CHECK_EQ(CountOf("tonce.bare"), int64_t{1});
		});
	}

	// What an app does while the record is made.
	void AppTests()
	{
		Run("save once: a save an app refused is made by the next one with the same id", []
		{
			const FOnceWorld World;
			const std::string SaveId = World.NewId();
			*GAfterMade = Once(Throwing(FError("not yet")));
			CHECK_EQ(World.Create(SaveId, {{"name", "New"}}).Status, 422);
			CHECK_EQ(CountOf("tonce.order"), int64_t{0});
			const FRemote Made = World.Create(SaveId, {{"name", "New"}});
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(World.Create(SaveId, {{"name", "New"}}).Body, FOnceWorld::KeptBefore(Made));
			CHECK_EQ(CountOf("tonce.order"), int64_t{1});
		});

		Run("save once: an app that makes another record of the model, before or after, has both once", []
		{
			const FOnceWorld World;
			const std::string After = World.NewId();
			*GAfterMade = Once([](const FEnv& Env)
			{ MakeOrder(Env, "beside"); });
			const FRemote Made = World.Create(After, {{"name", "New"}});
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(World.Read(Made.Body.at("id").get<st_id>()).at("name"), FJsonDoc("New"));
			CHECK_EQ(World.Create(After, {{"name", "New"}}).Body, FOnceWorld::KeptBefore(Made));
			CHECK_EQ(CountOf("tonce.order"), int64_t{2});
			const std::string Before = World.NewId();
			*GBeforeMade = Once([](const FEnv& Env)
			{ MakeOrder(Env, "before"); });
			CHECK_EQ(World.Create(Before, {{"name", "New"}}).Status, 200);
			CHECK_EQ(World.Create(Before, {{"name", "New"}}).Status, 200);
			CHECK_EQ(CountOf("tonce.order"), int64_t{4});
		});

		Run("save once: a form worked out meanwhile does not use the id up, nor does a record that was taken back", []
		{
			const FOnceWorld World;
			const auto MadeWhile = [&](std::function<void(const FEnv&)> Work)
			{
				const std::string SaveId = World.NewId();
				const int64_t Before = CountOf("tonce.order");
				*GBeforeMade = Once(std::move(Work));
				const FRemote Made = World.Create(SaveId, {{"name", "New"}});
				CHECK_EQ(Made.Status, 200);
				CHECK_EQ(World.Create(SaveId, {{"name", "New"}}).Body, FOnceWorld::KeptBefore(Made)); // the one that was answered has the id
				CHECK_EQ(CountOf("tonce.order"), Before + 1);
			};
			MadeWhile([](const FEnv& Env)
			{ Base::Onchange(Env["tonce.order"], Env.Vals({{"name", "Only a form"}}), "name"); });
			MadeWhile([](const FEnv& Env)
			{
				CHECK_ERROR("taken back", Env.Atomic([&]
				{
					MakeOrder(Env, "taken back");
					throw FError("taken back");
				}));
			});
			MadeWhile([](const FEnv& Env)
			{
				MakeOrder(Env, "taken back");
				FEnv(Env).Rollback();
			});
			// One that was made before the work that is taken back keeps it.
			const std::string SaveId = World.NewId();
			*GAfterMade = Once([](const FEnv& Env)
			{
				CHECK_ERROR("taken back", Env.Atomic(Throwing(FError("taken back"))));
				MakeOrder(Env, "beside");
			});
			const int64_t Before = CountOf("tonce.order");
			const FRemote Made = World.Create(SaveId, {{"name", "New"}});
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(World.Create(SaveId, {{"name", "New"}}).Body, FOnceWorld::KeptBefore(Made));
			CHECK_EQ(CountOf("tonce.order"), Before + 2);
		});
	}

	void KindTests()
	{
		Run("save once: a record made of another one, one in a tree and one that keeps no note of who made it are saved once, each rightly", []
		{
			const FOnceWorld World;
			const std::string BareId = World.NewId("tonce.bare");
			const FRemote Bare = World.Create(BareId, {{"name", "x"}}, "tonce.bare");
			CHECK_EQ(Bare.Status, 200);
			CHECK_EQ(World.Create(BareId, {{"name", "x"}}, "tonce.bare").Body, FOnceWorld::KeptBefore(Bare));
			CHECK_EQ(CountOf("tonce.bare"), int64_t{1});
			// Nor does it keep who wrote last: of a change only the stamp is told.
			const FRemote Told = On(World.Sal, "tonce.bare", "write", {{"ids", {Bare.Body.at("id")}}, {"values", {{"name", "y"}}}, {"stamps", FJsonDoc::array({int64_t{1'000'000'000'000}})}});
			FOnceWorld::CheckOutOfDate(Told, 1);
			CHECK_EQ(FOnceWorld::ToldOf(Told).at(0).size(), size_t{2});

			const std::string ParcelId = World.NewId("tonce.parcel");
			const FJsonDoc Parcel{{"label", "P"}, {"name", "Its order"}};
			const FRemote Made = World.Create(ParcelId, Parcel, "tonce.parcel");
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(World.Create(ParcelId, Parcel, "tonce.parcel").Body, FOnceWorld::KeptBefore(Made));
			CHECK_EQ(CountOf("tonce.parcel"), int64_t{1});
			CHECK_EQ(CountOf("tonce.order"), int64_t{1});
			const FJsonDoc Ids = FJsonDoc::array({Made.Body.at("id")});
			CHECK_EQ(On(World.Sal, "tonce.parcel", "read", {{"ids", Ids}, {"fields", {"name"}}}).Body.at("records").at(0).at("name"), FJsonDoc("Its order"));
			// A save of what only its order holds is one of the parcel.
			const FJsonDoc Read = On(World.Sal, "tonce.parcel", "read", {{"ids", Ids}, {"fields", {"label"}}, {"stamps", true}}).Body.at("stamps");
			const auto Save = [&]
			{ return On(World.Sal, "tonce.parcel", "write", {{"ids", Ids}, {"values", {{"line_ids", {FOnceWorld::Line("one")}}}}, {"stamps", Read}}); };
			CHECK_EQ(Save().Status, 200);
			FOnceWorld::CheckOutOfDate(Save(), 1);
			CHECK_EQ(CountOf("tonce.line"), int64_t{1});

			const st_id Root = World.Create(World.NewId("tonce.place"), {{"name", "Root"}}, "tonce.place").Body.at("id").get<st_id>();
			const std::string PlaceId = World.NewId("tonce.place");
			const FJsonDoc Place{{"name", "Inside"}, {"parent_id", Root}};
			const st_id Inside = World.Create(PlaceId, Place, "tonce.place").Body.at("id").get<st_id>();
			CHECK_EQ(World.Create(PlaceId, Place, "tonce.place").Body.at("id").get<st_id>(), Inside);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(std::string(Env["tonce.place"].Browse({Inside}).Get("parent_path").AsStr()), std::to_string(Root) + "/" + std::to_string(Inside) + "/");
				CHECK_EQ(Base::SearchCount(Env["tonce.place"], FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = Root}}), int64_t{2});
			});
		});

		Run("save once: several creates of one request are made as before, and an id is for its own alone", []
		{
			const FOnceWorld World;
			const auto Call = [](const FJsonDoc& Params)
			{ return FJsonDoc{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tonce.order.create"}, {"params", Params}}; };
			const FJsonDoc Plain{{"values", {{"name", "New"}}}};
			for (const char* Path : {"/api/rpc", "/api/rpc/atomic"})
			{
				const int64_t Before = CountOf("tonce.order");
				CHECK_EQ(AskAs(World.Sal, "POST", Path, FJsonDoc::array({Call(Plain), Call(Plain)})).Status, 200);
				CHECK_EQ(CountOf("tonce.order"), Before + 2);
				FJsonDoc WithId = Plain;
				WithId["save_id"] = World.NewId();
				FJsonDoc Listed{{"values", FJsonDoc::array()}};
				Listed["values"].push_back({{"name", "Listed"}});
				const FJsonDoc Answer = AskAs(World.Sal, "POST", Path, FJsonDoc::array({Call(WithId), Call(Plain), Call(WithId), Call(Listed), Call(Plain)})).Body;
				CHECK_EQ(Answer.at(2).at("result"), FJsonDoc({{"id", Answer.at(0).at("result").at("id")}, {"kept_before", true}}));
				CHECK(Answer.at(0).at("result") != Answer.at(1).at("result"));
				CHECK_EQ(Answer.at(3).at("result").at("ids").size(), size_t{1});
				CHECK(Answer.at(4).contains("result"));
				CHECK_EQ(CountOf("tonce.order"), Before + 6);
			}
			const int64_t Before = CountOf("tonce.order");
			CHECK_EQ(On(World.Sal, "tonce.order", "create", {{"values", FJsonDoc::array({{{"name", "a"}}, {{"name", "b"}}})}}).Body.at("ids").size(), size_t{2});
			CHECK_EQ(CountOf("tonce.order"), Before + 2);
		});
	}

	void BrokenTests()
	{
		Run("save once: where the connection to the database breaks in a save, in a statement or at the COMMIT, the answer says that nobody knows whether it was done, and the same save is kept once", []
		{
			if (!OnPostgres())
			{
				Skip("in memory there is no connection that could break");
				return;
			}
			FDatabaseRelay Relay;
			const FOnceWorld World;
			const st_id Order = World.Order({}).first;
			for (const EBreak Where : {EBreak::AfterCommit, EBreak::BeforeCommit, EBreak::InStatement})
			{
				const bool bKept = Where == EBreak::AfterCommit;
				const bool bAtCommit = Where != EBreak::InStatement;
				const auto Breaks = [&Relay, Where, bAtCommit](const FEnv&)
				{
					if (bAtCommit) // the next one is the save's own
					{
						Relay.BreakNext(Where);
					}
				};
				// Asks the save in which the connection breaks, and then the same again: each makes one more line.
				const auto Twice = [&](const std::function<FRemote()>& Save)
				{
					const int64_t Before = CountOf("tonce.line");
					Relay.BreakNext(bAtCommit ? EBreak::Nowhere : Where);
					CheckLost(Save());
					CHECK_EQ(CountOf("tonce.line"), Before + static_cast<int64_t>(bKept)); // on another connection
					FRemote Again = Save();
					CHECK_EQ(CountOf("tonce.line"), Before + 1);
					return Again;
				};
				const int64_t Orders = CountOf("tonce.order");
				const std::string SaveId = World.NewId();
				*GAfterMade = Once(Breaks);
				const FRemote Made = Twice([&]
				{ return World.Create(SaveId, {{"name", "New"}, {"line_ids", {FOnceWorld::Line("one")}}}); });
				CHECK_EQ(Made.Status, 200);
				CHECK_EQ(Made.Body.contains("kept_before"), bKept);
				CHECK_EQ(CountOf("tonce.order"), Orders + 1);
				CHECK_EQ(World.Read(Made.Body.at("id").get<st_id>()).at("line_ids").size(), size_t{1});
				const int64_t Read = World.Stamp(Order);
				*GAfterWritten = Once(Breaks);
				const FRemote Written = Twice([&]
				{ return World.Ask(Order, Read, "write", {{"values", {{"line_ids", {FOnceWorld::Line("one")}}}}}); });
				CHECK_EQ(Written.Status, bKept ? 409 : 200);
			}
			CHECK(NoticesOf("server").empty());
		});

		Run("save once: where the connection to the database breaks as many rows are sent at once, the answer is the same and none of them is kept", []
		{
			if (!OnPostgres())
			{
				Skip("in memory there is no connection that could break");
				return;
			}
			FDatabaseRelay Relay;
			const FOnceWorld World;
			const FJsonDoc Lines(FJsonDoc::array_t(50, FJsonDoc{{"name", "one"}})); // from so many rows on they go by COPY
			const auto Make = [&]
			{ return On(World.Sal, "tonce.line", "create", {{"values", Lines}}); };
			Relay.BreakNext(EBreak::InCopy);
			CheckLost(Make());
			CHECK_EQ(CountOf("tonce.line"), int64_t{0});
			CHECK_EQ(Make().Status, 200);
			CHECK_EQ(CountOf("tonce.line"), int64_t{50});
		});

		Run("save once: while PostgreSQL cannot be reached everybody is told to come again, and once it is back the same save makes the record", []
		{
			if (!OnPostgres())
			{
				Skip("in memory there is no database that could go away");
				return;
			}
			FDatabaseRelay Relay;
			const FOnceWorld World;
			const st_id Order = World.Order({}).first;
			const FJsonDoc Save{{"values", {{"name", "New"}}}, {"save_id", World.NewId()}};
			const auto Ask = [&World](const std::string& Path, const FJsonDoc& Body)
			{ return Server::Handle("POST", "/api/" + Path, Body.dump(), World.Sal); };
			Relay.BeAway(true);
			for (const Server::FReply& Told : {Ask("models/tonce.order/create", Save),
			                                   Ask("models/tonce.order/write", {{"ids", {Order}}, {"values", {{"name", "New"}}}}),
			                                   Ask("models/tonce.order/search", FJsonDoc::object()),
			                                   Ask("session/login", {{"login", "sal"}, {"password", SalPw}})})
			{
				CHECK_EQ(Told.Status, 503);
				CHECK_EQ(JsonOf(Told), FJsonDoc({{"error", {{"message", "the database cannot be reached at the moment: try again in a moment"}, {"name", "busy"}}}}));
				CHECK_EQ(Told.Header("Retry-After"), "5");
			}
			Relay.BeAway(false);
			const Server::FReply Made = Ask("models/tonce.order/create", Save);
			CHECK_EQ(Made.Status, 200);
			CHECK(!JsonOf(Made).contains("kept_before"));
			CHECK_EQ(World.Read(JsonOf(Made).at("id").get<st_id>()).at("name"), FJsonDoc("New"));
			CHECK_EQ(World.Read(Order).at("name"), FJsonDoc("Old"));
			CHECK_EQ(CountOf("tonce.order"), int64_t{2});
			CHECK(NoticesOf("server").empty());
		});
	}

	void ServerSaveOnceTestsEach()
	{
		StampTests();
		PressedTests();
		StampMomentTests();
		NewTests();
		NewMomentTests();
		AppTests();
		KindTests();
		BrokenTests();
	}
} // namespace

extern const FArea ServerSaveOnceTests;
constinit const FArea ServerSaveOnceTests("saves sent again", {&AppTonce}, ServerSaveOnceTestsEach);
