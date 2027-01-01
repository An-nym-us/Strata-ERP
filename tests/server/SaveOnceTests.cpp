// A save that is sent again because no answer came (new_id, save_id, again): it is kept once, whoever sends it, whatever the app does
// while it is made and also when both are under way at the same moment.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "records/Environment.h"
#include "server/ServerRequest.h"
#include "storage/Store.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"
#include "worlds/PretendMail.h"

#include <libpq-fe.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constinit TOfTest<std::function<void(const FEnv&)>> GBeforeMade; // what the app does before an order is made
	constinit TOfTest<std::function<void(const FEnv&)>> GAfterMade;  // and once it is, in the same transaction
	constinit TOfTest<std::function<void(const FEnv&)>> GAfterWritten;
} // namespace

// An order with lines, of an app that may do anything while one is saved.
struct FOnceOrder : TModel<FOnceOrder>
{
	STRATA_MODEL_CLASS(FOnceOrder)
	static constexpr auto _name = "tonce.order";
	static constexpr auto _description = "Order";
	FChar Name = Char("name");
	FFloat Weight = Float("weight").Digits(2);
	FMany2one PartnerId = Many2one("partner_id", "res.partner");
	FReference About = Reference("about", {{"res.partner", "Contact"}});
	FOne2many LineIds = One2many("line_ids", "tonce.line", "order_id");
	FOne2many NoteIds = One2many("note_ids", "tonce.note", "order_id");
	FOne2many TaskIds = One2many("task_ids", "tonce.task", "order_id");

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
	// With a rule, so that whoever deletes a line must be able to see it: one that is gone is refused.
	App.Model("tonce.line").Field("name", Char()).Field("order_id", Many2one("tonce.order").OnDelete(Cascade)).Rule("tonce_line_rule", NSLOCTEXT("Tests", "NotHidden", "Lines that are not hidden"), FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "hidden"}}, EPerm::All, true);
	App.Model("tonce.note").Field("name", Char()).Field("order_id", Many2one("tonce.order").OnDelete(Cascade));
	App.Model("tonce.task").Field("name", Char()).Field("order_id", Many2one("tonce.order").OnDelete(Cascade));
	App.Model("tonce.place").ParentStore().Field("name", Char()).Field("parent_id", Many2one("tonce.place"));
	App.Model("tonce.bare").LogAccess(false).Field("name", Char());
	App.Model("tonce.seen").Field("name", Char());
	App.Model("tonce.sheet").Abstract().Field("name", Char());
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "order_user,order,model_tonce_order,base.group_user,1,1,1,1\n"
	                                         "parcel_user,parcel,model_tonce_parcel,base.group_user,1,1,1,1\n"
	                                         "line_user,line,model_tonce_line,base.group_user,1,1,1,1\n"
	                                         "note_user,note,model_tonce_note,base.group_user,1,1,1,1\n"
	                                         "task_user,task,model_tonce_task,base.group_user,1,1,1,1\n"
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
		// What a write brings as its "save_id": a new id for each of these models, in this order.
		[[nodiscard]] FJsonDoc NewIds(const FStrings& Models) const
		{
			FJsonDoc Out = FJsonDoc::array();
			for (const std::string& Model : Models)
			{
				Out.push_back({{"model", Model}, {"id", NewId(Model)}});
			}
			return Out;
		}
		[[nodiscard]] FRemote Create(const std::string& SaveId, const FJsonDoc& Values, const std::string& Model = "tonce.order") const
		{
			return On(Sal, Model, "create", {{"values", Values}, {"save_id", SaveId}});
		}
		[[nodiscard]] FRemote Write(const FJsonDoc& Body) const
		{
			return On(Sal, "tonce.order", "write", Body);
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
			return On(Sal, "tonce.order", "read", {{"ids", {Id}}, {"fields", {"name", "weight", "partner_id", "about", "line_ids"}}}).Body.at("records").at(0);
		}
		// What answers a save that was kept when it was asked before: what the first answer said, and that. `Models`: those a
		// write says it was found by.
		static FJsonDoc KeptBefore(const FRemote& First, const FStrings& Models = {})
		{
			CHECK(!First.Body.contains("kept_before") && !First.Body.contains("kept_models"));
			FJsonDoc Out = First.Body;
			Out["kept_before"] = true;
			if (!Models.empty())
			{
				Out["kept_models"] = Models;
			}
			return Out;
		}
		// The command that makes a line.
		static FJsonDoc Line(const std::string& Name)
		{
			return FJsonDoc::array({0, 0, {{"name", Name}}});
		}
		static FJsonDoc Deleted(st_id Id)
		{
			return FJsonDoc::array({2, Id});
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

	void TwiceTests()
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

		Run("save once: the same write with new lines sent twice makes each line once", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({"old"}).first;
			FJsonDoc Body{{"ids", {Id}},
			              {"values", {{"name", "New"}, {"line_ids", {FOnceWorld::Line("one"), FOnceWorld::Line("two")}}}},
			              {"was", {{"name", "Old"}}},
			              {"save_id", World.NewIds({"tonce.line"})}};
			const FRemote First = World.Write(Body);
			const FRemote Second = World.Write(Body);
			CHECK_EQ(First.Status, 200);
			CHECK_EQ(First.Body, FJsonDoc({{"ok", true}}));
			CHECK_EQ(Second.Status, 200);
			CHECK_EQ(Second.Body, FOnceWorld::KeptBefore(First, {"tonce.line"}));
			// With the new lines taken out again the page still learns of it by that id, and nothing is changed.
			Body["values"] = {{"name", "Newer"}};
			Body["again"] = true;
			CHECK_EQ(World.Write(Body).Body, Second.Body);
			CHECK_EQ(World.Read(Id).at("name"), FJsonDoc("New"));
			CHECK_EQ(CountOf("tonce.line"), int64_t{3});
			// Where no save with the id was kept, it goes like any that comes again.
			Body["save_id"] = World.NewIds({"tonce.line"});
			Body["was"] = {{"name", "New"}};
			CHECK_EQ(World.Write(Body).Body, First.Body);
			CHECK_EQ(World.Write(Body).Body, First.Body);
			CHECK_EQ(World.Read(Id).at("name"), FJsonDoc("Newer"));
		});

		Run("save once: a write that says it comes again finds what it gave and the lines it deleted gone; any other is told of both", []
		{
			const FOnceWorld World;
			const auto [Id, Lines] = World.Order({"one", "two", "three"});
			FJsonDoc Body{{"ids", {Id}}, {"values", {{"name", "New"}, {"line_ids", {FOnceWorld::Deleted(Lines.at(0))}}}}, {"was", {{"name", "Old"}}}};
			CHECK_EQ(World.Write(Body).Status, 200);
			const FRemote Refused = World.Write(Body);
			CHECK_EQ(Refused.Status, 409);
			CHECK_EQ(Refused.Body.at("error").at("name"), FJsonDoc("ChangedMeanwhile"));
			FJsonDoc Unasked = Body;
			Unasked.erase("was");
			CHECK(World.Write(Unasked).Status >= 400); // the line is gone
			Body["again"] = true;
			CHECK_EQ(World.Write(Body).Status, 200);
			CHECK_EQ(CountOf("tonce.line"), int64_t{2}); // and no other line went
			// Of several commands only the ones for lines that are gone are passed over.
			Body["values"]["line_ids"] = {FOnceWorld::Deleted(Lines.at(0)), FJsonDoc::array({1, Lines.at(1), {{"name", "changed"}}}), FOnceWorld::Deleted(Lines.at(2))};
			CHECK_EQ(World.Write(Body).Status, 200);
			CHECK_EQ(World.Read(Id).at("line_ids"), FJsonDoc({Lines.at(1)}));
			CHECK_EQ(On(World.Sal, "tonce.line", "read", {{"ids", {Lines.at(1)}}, {"fields", {"name"}}}).Body.at("records").at(0).at("name"), FJsonDoc("changed"));
			// What somebody else saved meanwhile is told of all the same.
			CHECK_EQ(On(World.Admin, "tonce.order", "write", {{"ids", {Id}}, {"values", {{"name", "Theirs"}}}}).Status, 200);
			CHECK_EQ(World.Write(Body).Status, 409);
			CHECK_EQ(World.Read(Id).at("name"), FJsonDoc("Theirs"));
		});

		Run("save once: a write that comes again knows a value of each kind for the one it gave", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			const st_id Partner = World.World.Partner;
			const auto Change = [&](const char* Field, const FJsonDoc& Given, const FJsonDoc& Other)
			{
				FJsonDoc Body{{"ids", {Id}}, {"values", {{Field, Given}}}, {"was", {{Field, World.Read(Id).at(Field)}}}};
				CHECK_EQ(World.Write(Body).Status, 200);
				CHECK_EQ(std::string(Field) + " " + std::to_string(World.Write(Body).Status), std::string(Field) + " 409");
				Body["again"] = true;
				CHECK_EQ(std::string(Field) + " " + std::to_string(World.Write(Body).Status), std::string(Field) + " 200");
				Body["values"][Field] = Other; // not what the field holds
				CHECK_EQ(std::string(Field) + " " + std::to_string(World.Write(Body).Status), std::string(Field) + " 409");
			};
			Change("name", "New", "Another");
			Change("name", nullptr, "Another");
			Change("weight", 1.2345, 1.3);
			Change("partner_id", Partner, nullptr);
			Change("about", "res.partner," + std::to_string(Partner), "res.partner," + std::to_string(World.World.Sal + 1000));
		});
	}

	// Saves with other lines each time, one after the other, as no answer came to the ones before: each brings their ids too.
	void OthersTests()
	{
		Run("save once: of three saves with other lines each time the one that was kept is found by the later ones, and no line is made twice", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			const std::vector<std::pair<std::string, std::string>> Lists{{"tonce.line", "line_ids"}, {"tonce.task", "task_ids"}, {"tonce.note", "note_ids"}};
			for (size_t Kept = 0; Kept < Lists.size(); ++Kept) // those before it were lost
			{
				const FJsonDoc Ids = World.NewIds({Lists.at(0).first, Lists.at(1).first, Lists.at(2).first});
				const auto Save = [&](size_t Nth)
				{
					FJsonDoc Brought = FJsonDoc::array();
					for (size_t Earlier = 0; Earlier <= Nth; ++Earlier)
					{
						Brought.push_back(Ids.at(Earlier));
					}
					return World.Write({{"ids", {Id}}, {"values", {{Lists.at(Nth).second, {FOnceWorld::Line("one")}}}}, {"save_id", Brought}, {"again", true}});
				};
				const FRemote First = Save(Kept);
				CHECK_EQ(First.Status, 200);
				CHECK_EQ(First.Body, FJsonDoc({{"ok", true}}));
				for (size_t Later = Kept; Later < Lists.size(); ++Later)
				{
					const FRemote Again = Save(Later);
					CHECK_EQ(Again.Status, 200);
					CHECK_EQ(Again.Body, FOnceWorld::KeptBefore(First, {Lists.at(Kept).first}));
				}
				for (size_t Nth = 0; Nth < Lists.size(); ++Nth)
				{
					CHECK_EQ(CountOf(Lists.at(Nth).first.c_str()), int64_t{Nth <= Kept ? 1 : 0});
				}
			}
		});

		Run("save once: of two saves that make lines of one model the one that comes second does nothing, whichever it is and whatever else each makes", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			for (const bool bInOrder : {true, false}) // the later one comes first, as the earlier one was stuck on its way
			{
				const std::vector<int64_t> Before{CountOf("tonce.line"), CountOf("tonce.note"), CountOf("tonce.task")};
				const FJsonDoc Ids = World.NewIds({"tonce.line", "tonce.note", "tonce.task"});
				const FJsonDoc Lines = FJsonDoc::array({FOnceWorld::Line("one")});
				const auto Earlier = [&]
				{ return World.Write({{"ids", {Id}}, {"values", {{"line_ids", Lines}, {"note_ids", Lines}}}, {"save_id", FJsonDoc::array({Ids.at(0), Ids.at(1)})}}); };
				// The lines were taken out, the notes are the same, and there is a task.
				const auto Later = [&]
				{ return World.Write({{"ids", {Id}}, {"values", {{"note_ids", Lines}, {"task_ids", Lines}}}, {"save_id", Ids}, {"again", true}}); };
				const FRemote First = bInOrder ? Earlier() : Later();
				const FRemote Second = bInOrder ? Later() : Earlier();
				CHECK_EQ(First.Status, 200);
				CHECK_EQ(Second.Status, 200);
				CHECK_EQ(Second.Body, FOnceWorld::KeptBefore(First, bInOrder ? FStrings{"tonce.line", "tonce.note"} : FStrings{"tonce.note"}));
				CHECK_EQ(CountOf("tonce.line"), Before.at(0) + static_cast<int64_t>(bInOrder));
				CHECK_EQ(CountOf("tonce.note"), Before.at(1) + 1);
				CHECK_EQ(CountOf("tonce.task"), Before.at(2) + static_cast<int64_t>(!bInOrder));
			}
		});

		Run("save once: each model's first line gets its own id, also after one that was taken back", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			const FJsonDoc Ids = World.NewIds({"tonce.line", "tonce.note"});
			const auto MakeNote = [Id](const FEnv& Env)
			{ Base::Create(Env["tonce.note"], Env.Vals({{"name", "beside"}, {"order_id", FValue::Ref(Id)}})); };
			*GAfterWritten = Once([MakeNote](const FEnv& Env)
			{
				CHECK_ERROR("taken back", Env.Atomic([&]
				{
					MakeNote(Env);
					throw FError("taken back");
				}));
				MakeNote(Env);
				MakeNote(Env);
			});
			const FJsonDoc Body{{"ids", {Id}}, {"values", {{"line_ids", {FOnceWorld::Line("one"), FOnceWorld::Line("two")}}}}, {"save_id", Ids}};
			const FRemote First = World.Write(Body);
			CHECK_EQ(First.Status, 200);
			CHECK_EQ(World.Write(Body).Body, FOnceWorld::KeptBefore(First, {"tonce.line", "tonce.note"}));
			CHECK_EQ(CountOf("tonce.line"), int64_t{2});
			CHECK_EQ(CountOf("tonce.note"), int64_t{2});
		});
	}

	void RefusedTests()
	{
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
			}
			CHECK_EQ(On(World.Sal, "tonce.order", "create", {{"values", FJsonDoc::array({Values, Values})}, {"save_id", Own}}).Status, 400);
			CHECK_EQ(CountOf("tonce.order"), int64_t{0});
			const st_id Id = World.Order({}).first;
			const auto WriteWith = [&](const FJsonDoc& SaveId)
			{ return World.Write({{"ids", {Id}}, {"values", {{"line_ids", {FOnceWorld::Line("one")}}}}, {"save_id", SaveId}}).Status; };
			const auto Named = [](const char* Model, const FJsonDoc& Sealed)
			{ return FJsonDoc{{"model", Model}, {"id", Sealed}}; };
			const std::string OfLine = World.NewId("tonce.line");
			CHECK_EQ(WriteWith(FJsonDoc::array({Named("tonce.line", Own)})), 400);
			CHECK_EQ(WriteWith(FJsonDoc::array({FJsonDoc{{"model", "tonce.line"}}})), 400);
			CHECK_EQ(WriteWith(FJsonDoc::array({Own})), 400);
			CHECK_EQ(WriteWith(Own), 400);
			CHECK_EQ(WriteWith(Named("tonce.line", OfLine)), 400); // one alone is a list of one
			CHECK_EQ(WriteWith(FJsonDoc::array({Named("no.such.model", Own)})), 404);
			// One that is right does not help another beside it, and a model is named once.
			CHECK_EQ(WriteWith(FJsonDoc::array({Named("tonce.line", OfLine), Named("tonce.note", World.NewId("tonce.note", World.Admin))})), 400);
			CHECK_EQ(WriteWith(FJsonDoc::array({Named("tonce.line", OfLine), Named("tonce.line", World.NewId("tonce.line"))})), 400);
			CHECK_EQ(WriteWith(FJsonDoc::array({Named("tonce.line", OfLine), Named("tonce.line", OfLine)})), 400);
			CHECK_EQ(CountOf("tonce.line"), int64_t{0});
			CHECK_EQ(WriteWith(FJsonDoc::array({Named("tonce.line", OfLine)})), 200);
			CHECK_EQ(WriteWith(FJsonDoc::array()), 200);
			CHECK_EQ(CountOf("tonce.line"), int64_t{2});
		});

		Run("save once: of another person's record with that id nothing is told", []
		{
			const FOnceWorld World;
			const std::string SaveId = World.NewId();
			const FRemote First = World.Create(SaveId, {{"name", "New"}});
			CHECK_EQ(First.Status, 200);
			PutRaw("tonce_order", First.Body.at("id").get<st_id>(), "create_uid", FValue::Ref(World.World.Eva));
			const FRemote Second = World.Create(SaveId, {{"name", "New"}});
			CHECK(Second.Status >= 400);
			CHECK(!Second.Body.contains("id"));
			CHECK_EQ(CountOf("tonce.order"), int64_t{1});
		});
	}

	void MomentTests()
	{
		Run("save once: the same save twice at one moment makes one record each time, and neither is refused", []
		{
			const FOnceWorld World;
			const st_id Order = World.Order({}).first;
			for (int Nth = 1; Nth <= 20; ++Nth)
			{
				const std::string SaveId = World.NewId();
				const FJsonDoc LinesId = World.NewIds({"tonce.line"});
				const auto Create = [&]
				{ return World.Create(SaveId, {{"name", "New"}, {"line_ids", {FOnceWorld::Line("one")}}}); };
				const auto [First, Second] = AtOnce(Create, Create);
				CHECK_EQ(First.Status, 200);
				CHECK_EQ(Second.Status, 200);
				CHECK_EQ(First.Body.at("id"), Second.Body.at("id"));
				CHECK(First.Body.contains("kept_before") != Second.Body.contains("kept_before"));
				CHECK_EQ(CountOf("tonce.order"), int64_t{1 + Nth});
				const auto Write = [&]
				{ return World.Write({{"ids", {Order}}, {"values", {{"name", "New " + std::to_string(Nth)}, {"line_ids", {FOnceWorld::Line("more")}}}}, {"was", {{"name", World.Read(Order).at("name")}}}, {"save_id", LinesId}}); };
				const auto [Changed, Again] = AtOnce(Write, Write);
				CHECK_EQ(Changed.Status, 200);
				CHECK_EQ(Again.Status, 200);
				CHECK_EQ(World.Read(Order).at("line_ids").size(), static_cast<size_t>(Nth));
			}
		});

		Run("save once: two saves that bring the same two ids in turned order at one moment wait for each other in one order, and each line is made once", []
		{
			const FOnceWorld World;
			const st_id Order = World.Order({}).first;
			for (int64_t Nth = 1; Nth <= 20; ++Nth)
			{
				const FJsonDoc Ids = World.NewIds({"tonce.line", "tonce.note"});
				const auto With = [&](const FJsonDoc& SaveId)
				{ return World.Write({{"ids", {Order}}, {"values", {{"line_ids", {FOnceWorld::Line("one")}}, {"note_ids", {FOnceWorld::Line("one")}}}}, {"save_id", SaveId}}); };
				const auto [First, Second] = AtOnce([&]
				{ return With(Ids); }, [&]
				{ return With(FJsonDoc::array({Ids.at(1), Ids.at(0)})); });
				CHECK_EQ(First.Status, 200);
				CHECK_EQ(Second.Status, 200);
				const bool bFirstMade = !First.Body.contains("kept_before");
				CHECK_EQ((bFirstMade ? Second : First).Body, FOnceWorld::KeptBefore(bFirstMade ? First : Second, {"tonce.line", "tonce.note"}));
				CHECK_EQ(CountOf("tonce.line"), Nth);
				CHECK_EQ(CountOf("tonce.note"), Nth);
			}
		});

		Run("save once: one that comes while the first is made and not saved yet waits for it, and finds it kept or makes it itself", []
		{
			const FOnceWorld World;
			for (const bool bFirstFails : {false, true})
			{
				const std::string SaveId = World.NewId();
				const int64_t Before = CountOf("tonce.order");
				FRemote Second;
				std::atomic<bool> bOver = false;
				std::thread Beside;
				std::atomic<bool> bCame = false;
				*GAfterMade = [&](const FEnv&)
				{
					if (bCame.exchange(true))
					{
						return; // the second, or the first done again
					}
					Beside = std::thread([&]
					{
						Second = World.Create(SaveId, {{"name", "New"}});
						bOver = true;
					});
					CHECK(Becomes([&]
					{ return bOver || SomeoneWaitsForALock(); }));
					if (bFirstFails)
					{
						throw FError("not this time");
					}
				};
				const FRemote First = World.Create(SaveId, {{"name", "New"}});
				Beside.join();
				*GAfterMade = nullptr;
				CHECK_EQ(First.Status, bFirstFails ? 422 : 200);
				CHECK_EQ(Second.Status, 200);
				CHECK_EQ(Second.Body.contains("kept_before"), !bFirstFails);
				CHECK(bFirstFails || Second.Body == FOnceWorld::KeptBefore(First));
				CHECK_EQ(CountOf("tonce.order"), Before + 1);
			}
		});

		Run("save once: a write that comes while the same one is not saved yet is no change of somebody else's", []
		{
			const FOnceWorld World;
			const auto [Id, Lines] = World.Order({"old"});
			const FJsonDoc Body{{"ids", {Id}},
			                    {"values", {{"name", "New"}, {"line_ids", {FOnceWorld::Line("one"), FOnceWorld::Deleted(Lines.at(0))}}}},
			                    {"was", {{"name", "Old"}}},
			                    {"save_id", World.NewIds({"tonce.line"})}};
			FRemote Second;
			std::atomic<bool> bOver = false;
			std::thread Beside;
			*GAfterWritten = Once([&](const FEnv&)
			{
				Beside = std::thread([&]
				{
					Second = World.Write(Body);
					bOver = true;
				});
				CHECK(Becomes([&]
				{ return bOver || SomeoneWaitsForALock(); }));
				CHECK(!bOver); // it waits before it looks at anything
			});
			const FRemote First = World.Write(Body);
			Beside.join();
			CHECK_EQ(First.Status, 200);
			CHECK_EQ(Second.Status, 200);
			CHECK_EQ(CountOf("tonce.line"), int64_t{1});
			CHECK_EQ(World.Read(Id).at("name"), FJsonDoc("New"));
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

	// What an app does while the save is made.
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

		Run("save once: a write's id is the lines' alone, whatever else the save makes", []
		{
			const FOnceWorld World;
			const st_id Id = World.Order({}).first;
			*GAfterWritten = [](const FEnv& Env)
			{ MakeOrder(Env, "beside"); };
			const FJsonDoc Body{{"ids", {Id}}, {"values", {{"line_ids", {FOnceWorld::Line("one")}}}}, {"save_id", World.NewIds({"tonce.line"})}};
			CHECK_EQ(World.Write(Body).Status, 200);
			CHECK_EQ(World.Write(Body).Status, 200);
			CHECK_EQ(CountOf("tonce.line"), int64_t{1});
			CHECK_EQ(CountOf("tonce.order"), int64_t{2});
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

			const std::string ParcelId = World.NewId("tonce.parcel");
			const FJsonDoc Parcel{{"label", "P"}, {"name", "Its order"}};
			const FRemote Made = World.Create(ParcelId, Parcel, "tonce.parcel");
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(World.Create(ParcelId, Parcel, "tonce.parcel").Body, FOnceWorld::KeptBefore(Made));
			CHECK_EQ(CountOf("tonce.parcel"), int64_t{1});
			CHECK_EQ(CountOf("tonce.order"), int64_t{1});
			CHECK_EQ(On(World.Sal, "tonce.parcel", "read", {{"ids", {Made.Body.at("id")}}, {"fields", {"name"}}}).Body.at("records").at(0).at("name"), FJsonDoc("Its order"));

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

	// Where a connection to PostgreSQL breaks: once an INSERT was carried out, whose answer does not arrive, or as the rows of a COPY
	// are sent, which do not; as a COMMIT is sent, which does not arrive, or once it was done, and its answer does not.
	enum class EBreak : uint8_t
	{
		Nowhere,
		InStatement,
		InCopy,
		BeforeCommit,
		AfterCommit
	};

	// Stands between the server and PostgreSQL for the storages opened while it is there: passes everything on both ways, and cuts one
	// connection at both ends where it is told to. It stands before the test's world.
	class FDatabaseRelay
	{
	public:
		FDatabaseRelay() noexcept(false)
			: OfAllTests(Program().Postgres)
		{
			std::ignore = NameOnServer("relay"); // from here the run has its own connections, which do not go through this
			const std::unique_ptr<PGconn, decltype(&PQfinish)> Direct(PQconnectdb(OfAllTests.c_str()), &PQfinish);
			const char* const Said = PQhostaddr(Direct.get());
			const std::string Address = Said == nullptr || *Said == '\0' ? "127.0.0.1" : Said; // none where it is reached by a file
			Listener = std::make_unique<Pretend::FListener>(false, [this, Address, Port = std::stoi(PQport(Direct.get()))](Pretend::FTalk& Server)
			{ Serve(Server, Address, Port); }, "127.0.0.1", std::nullopt, true);
			Program().Postgres += " host=127.0.0.1 hostaddr=127.0.0.1 port=" + std::to_string(Listener->Port) + " sslmode=disable gssencmode=disable password='"; // the last one named counts
			// The password is said as well: one of a password file goes by the port.
			for (const char Letter : std::string(PQpass(Direct.get())))
			{
				Program().Postgres += Letter == '\'' || Letter == '\\' ? std::string{'\\', Letter} : std::string{Letter};
			}
			Program().Postgres += "'";
		}
		~FDatabaseRelay()
		{
			TakeDown("ending the relay", [this]
			{
				Program().Postgres = OfAllTests;
				std::string ErrorText;
				Host::Close(ErrorText); // its connections go through this
				bStop = true;
				Listener.reset();
			});
		}
		FDatabaseRelay(const FDatabaseRelay&) = delete;
		FDatabaseRelay& operator=(const FDatabaseRelay&) = delete;
		FDatabaseRelay(FDatabaseRelay&&) = delete;
		FDatabaseRelay& operator=(FDatabaseRelay&&) = delete;

		// The next of these statements, on whichever connection, breaks it there.
		void BreakNext(EBreak Where) noexcept
		{
			Break = Where;
		}
		// PostgreSQL goes away, with every connection to it, and each new one ends before a word is said; or it is back.
		void BeAway(bool bNow)
		{
			bAway = bNow;
			CHECK(!bNow || Becomes([this]() noexcept
			{ return Connections == 0; }));
		}

	private:
		// The next message of PostgreSQL's protocol: a letter, but before a connection's very first one, its length in four bytes, which
		// counts itself, and what it says. Empty: the other end has gone.
		static std::string NextMessage(Pretend::FTalk& From, bool bVeryFirst)
		{
			const size_t Size = bVeryFirst ? 4 : 5;
			std::string Out = From.ReadBytes(Size);
			if (Out.size() < Size)
			{
				return "";
			}
			size_t Length = 0;
			for (const char Byte : Out.substr(Size - 4))
			{
				Length = Length * 256 + NumberCutTo<unsigned char>(Byte);
			}
			const std::string Says = From.ReadBytes(Length - 4);
			return Says.size() < Length - 4 ? "" : Out + Says;
		}
		// Passes on what one end says, all that is there at once, until either end has gone or the connection is cut. Both ways of a
		// connection share `bOver` and `bCommits`: a COMMIT was passed on whose answer is not.
		void PassOn(Pretend::FTalk& From, Pretend::FTalk& To, std::atomic<bool>& bOver, std::atomic<bool>& bCommits, bool bAsks)
		{
			for (bool bVeryFirst = bAsks; !bStop && !bAway && !bOver;)
			{
				if (!From.Wait(20))
				{
					continue;
				}
				std::string Said;
				for (bool bMore = true; bMore; bMore = !bOver && From.Wait(0))
				{
					const std::string Message = NextMessage(From, std::exchange(bVeryFirst, false));
					if (Message.empty() || IsCut(Message, bCommits, bAsks))
					{
						bOver = true;
					}
					Said += Message;
				}
				if (!bOver)
				{
					To.Write(Said);
				}
			}
		}
		// Whether the connection ends before this message of the server's (`bAsks`) or of PostgreSQL's is passed on.
		bool IsCut(const std::string& Message, std::atomic<bool>& bCommits, bool bAsks) noexcept
		{
			const EBreak Where = Break;
			const bool bCommit = bAsks && Message.starts_with('Q') && Message.ends_with(std::string_view("COMMIT\0", 7));
			bCommits = bCommits || (bCommit && Where == EBreak::AfterCommit);
			const bool bUnsent = bAsks && ((bCommit && Where == EBreak::BeforeCommit) || (Message.starts_with('d') && Where == EBreak::InCopy));
			// 'C': a statement is done, and which kind it was is said after the letter and the length.
			const bool bUnheard = !bAsks && Message.starts_with('C') && (bCommits || (Message.find("INSERT") == 5 && Where == EBreak::InStatement));
			const bool bCut = bUnsent || bUnheard;
			if (bCut)
			{
				Break = EBreak::Nowhere;
			}
			return bCut;
		}
		void Serve(Pretend::FTalk& Server, const std::string& Address, int Port)
		{
			++Connections;
			std::ignore = !bAway && Pretend::TalkTo(Address, Port, [&](Pretend::FTalk& Postgres)
			{
				std::atomic<bool> bOver = false;
				std::atomic<bool> bCommits = false;
				std::thread Back([&]
				{ PassOn(Postgres, Server, bOver, bCommits, false); });
				PassOn(Server, Postgres, bOver, bCommits, true);
				Back.join();
			});
			--Connections;
		}

		std::string OfAllTests; // the settings the other tests go on with
		std::atomic<EBreak> Break = EBreak::Nowhere;
		std::atomic<bool> bStop = false;
		std::atomic<bool> bAway = false;
		std::atomic<int> Connections = 0;
		std::unique_ptr<Pretend::FListener> Listener{}; // the last, so that it stops first
	};

	// What is answered where the connection to the database broke: not that nothing was done, and nothing of PostgreSQL's words.
	void CheckLost(const FRemote& Got)
	{
		CHECK_EQ(Got.Status, 500);
		CHECK_EQ(Got.Body, FJsonDoc({{"error", {{"message", "the connection to the database was lost: whether this was done is not known"}, {"name", "connection_lost"}}}}));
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
					const FRemote Again = Save();
					CHECK_EQ(Again.Status, 200);
					CHECK_EQ(Again.Body.contains("kept_before"), bKept);
					CHECK_EQ(CountOf("tonce.line"), Before + 1);
					return Again;
				};
				const int64_t Orders = CountOf("tonce.order");
				const std::string SaveId = World.NewId();
				*GAfterMade = Once(Breaks);
				const FRemote Made = Twice([&]
				{ return World.Create(SaveId, {{"name", "New"}, {"line_ids", {FOnceWorld::Line("one")}}}); });
				CHECK_EQ(CountOf("tonce.order"), Orders + 1);
				const FJsonDoc Kept = World.Read(Made.Body.at("id").get<st_id>());
				CHECK_EQ(Kept.at("name"), FJsonDoc("New"));
				CHECK_EQ(Kept.at("line_ids").size(), size_t{1});
				const FJsonDoc LinesId = World.NewIds({"tonce.line"});
				*GAfterWritten = Once(Breaks);
				Twice([&]
				{ return World.Write({{"ids", {Order}}, {"values", {{"line_ids", {FOnceWorld::Line("one")}}}}, {"save_id", LinesId}}); });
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
			const FJsonDoc Tasks(FJsonDoc::array_t(50, FJsonDoc{{"name", "one"}})); // from so many rows on they go by COPY
			const auto Make = [&]
			{ return On(World.Sal, "tonce.task", "create", {{"values", Tasks}}); };
			Relay.BreakNext(EBreak::InCopy);
			CheckLost(Make());
			CHECK_EQ(CountOf("tonce.task"), int64_t{0});
			CHECK_EQ(Make().Status, 200);
			CHECK_EQ(CountOf("tonce.task"), int64_t{50});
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
		TwiceTests();
		OthersTests();
		RefusedTests();
		MomentTests();
		AppTests();
		KindTests();
		BrokenTests();
	}
} // namespace

extern const FArea ServerSaveOnceTests;
constinit const FArea ServerSaveOnceTests("saves sent again", {&AppTonce}, ServerSaveOnceTestsEach);
