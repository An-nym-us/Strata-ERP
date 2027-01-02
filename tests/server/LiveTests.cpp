// Open screens that follow what others save: POST /api/live, the notes answers come with, the log of changes and who has a
// record open. That every model is followed is asked in EveryModelTests.cpp, and that every kind of view follows by
// tools/journeys/live-journeys.mjs.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "base/models/ir_sequence.h"
#include "login/AuthParts.h"
#include "mounting/Runtime.h"
#include "records/Connections.h"
#include "records/Environment.h"
#include "storage/PostgresConnection.h"
#include "worlds/DatabaseRelay.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"

#include "basics/Crypto.h"
#include "basics/Secrets.h"
#include "live/ChangeLog.h"
#include "live/Presence.h"
#include "server/PersonsShare.h"
#include "storage/Store.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using Strata::Server::FHeaders;

// A folder of items, with nothing worked out from its list: what tells a screen of the list is the item itself.
static constexpr TMethod<std::string_view()> TakeLiveNumber{"t_take_number"};
// How many contacts there are, and what happens before they are counted.
static constexpr TMethod<int64_t()> CountLiveContacts{"t_count_contacts"};
static constinit TOfTest<std::function<void()>> GBeforeCounted;
STRATA_STATIC_APP(AppTlive, "tlive", "1.0", "")
{
	App.Model("t.folder").Field("name", Char()).Field("item_ids", One2many("t.item", "folder_id"));
	App.Extend("res.partner")
		.Method(TakeLiveNumber, [](TCall<std::string_view()>& Self)
	{ return Self.Env().Hold(FIrSequence::Next(Self.Env(), "t.live")); })
		.Method(CountLiveContacts, [](TCall<int64_t()>& Self)
	{
		if (*GBeforeCounted)
		{
			(*GBeforeCounted)();
		}
		return Base::SearchCount(Self.Env()["res.partner"], FDomain());
	});
	App.Model("t.item").Field("name", Char()).Field("folder_id", Many2one("t.folder"));
}

namespace
{
	// A question a screen asked, with the note its answer came with.
	struct FFollowed
	{
		FHeaders Who;
		std::string Model, Action;
		FJsonDoc Body, Answer{};
		std::string Note{};
		bool bMine = false; // the last new answer was said to come of something the person did

		FFollowed(FHeaders InWho, std::string InModel, std::string InAction, FJsonDoc InBody)
			: Who(std::move(InWho)), Model(std::move(InModel)), Action(std::move(InAction)), Body(std::move(InBody))
		{
			FJsonDoc Asked = Body;
			Asked["live"] = true;
			Answer = On(Who, Model, Action, Asked).Body;
			Note = Answer.value("live", "");
			Answer.erase("live");
		}
		[[nodiscard]] FJsonDoc Question() const
		{
			return {{"model", Model}, {"action", Action}, {"body", Body}, {"basis", Note}};
		}
		// Another question, with this one's note as if it had been sealed for that: what a browser cannot do.
		void Become(std::string InModel, std::string InAction, FJsonDoc InBody)
		{
			Model = std::move(InModel);
			Action = std::move(InAction);
			Body = std::move(InBody);
			FJsonDoc Kept = FJsonDoc::parse(Core::OpenWith(KeyOfNotes(), Purpose, Note));
			Kept[6] = Core::Crypto::Sha256Hex(FJsonDoc::array({Model, Action, Body}).dump());
			Note = Core::SealWith(KeyOfNotes(), Purpose, Kept.dump());
		}
		// Asks whether it is different now: the new answer, null for none, or "gone".
		FJsonDoc Look(const std::vector<const FFollowed*>& Beside = {})
		{
			FJsonDoc Questions = FJsonDoc::array({Question()});
			for (const FFollowed* Other : Beside)
			{
				Questions.push_back(RequirePointed(Other).Question());
			}
			const FRemote Got = AskAs(Who, "POST", "/api/live", {{"questions", Questions}});
			if (Got.Status != 200)
			{
				return Got.Body;
			}
			const FJsonDoc& Mine = Got.Body["answers"][0];
			if (Mine.contains("gone"))
			{
				return "gone";
			}
			Note = Mine["basis"];
			bMine = Mine.value("mine", false);
			CHECK_EQ(Mine.contains("mine"), Mine.contains("answer"));
			return Mine.value("answer", FJsonDoc());
		}
		static constexpr const char* Purpose = "live, 2";
		// The note as it was sealed: with the secret every server of this database has.
		static std::string KeyOfNotes()
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{ Out = Core::Crypto::SealBytes(Core::Owner(Env.Raw())->Store().KeptSecret("live screens"), "the notes of open screens"); });
			return Out;
		}
		// The note says when its answer was made: as if that were so many milliseconds earlier.
		int64_t MadeEarlier(int64_t Milliseconds)
		{
			FJsonDoc Kept = FJsonDoc::parse(Core::OpenWith(KeyOfNotes(), Purpose, Note));
			Kept[4] = Kept[4].get<int64_t>() - Milliseconds;
			Note = Core::SealWith(KeyOfNotes(), Purpose, Kept.dump());
			return Kept[4];
		}
		// Looks again, and says whether the question was asked again for it, rather than its note only moved on.
		bool AskedAgain(int64_t Earlier = 1)
		{
			const int64_t Made = MadeEarlier(Earlier);
			Look();
			return FJsonDoc::parse(Core::OpenWith(KeyOfNotes(), Purpose, Note)).at(4).get<int64_t>() != Made;
		}
	};

	// Makes an order of sal's.
	st_id MakeOrderOfSal(const FLoginWorld& World, const char* Name)
	{
		st_id Id = 0;
		AsSystem([&](FEnv& Env)
		{
			Id = Base::Create(Env["sale.order"], Env.Vals({{"name", Name}, {"partner_id", FValue::Ref(World.Partner)}, {"user_id", FValue::Ref(World.Sal)}, {"company_id", FValue::Ref(World.Company)}})).Id();
			Env.Commit();
		});
		return Id;
	}

	// Makes contacts of these names in one go, archived or not.
	void MakeContacts(const std::vector<std::string>& Names, bool bActive = true)
	{
		AsSystem([&](FEnv& Env)
		{
			for (const std::string& Name : Names)
			{
				Base::Create(Env["res.partner"], Env.Vals({{"name", Name}, {"active", bActive}}));
			}
			Env.Commit();
		});
	}

	void WriteAs(st_id Order, const char* Name)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["sale.order"].Browse({Order}), Env.Vals({{"name", Name}}));
			Env.Commit();
		});
	}

	void FollowTests()
	{
		Run("live: a list is told of a record somebody changed, once, and of nothing else", []
		{
			FLoginWorld const World;
			const FHeaders Sal = LogIn("sal", SalPw);
			FFollowed List(Sal, "sale.order", "search", {{"domain", FJsonDoc::array()}, {"fields", {"name"}}});
			CHECK(List.Note.starts_with("sealed") || !List.Note.empty());
			CHECK(!Strata::HasPart(List.Note, "sale")); // it tells its holder nothing
			CHECK(List.Look().is_null());
			WriteAs(World.Own, "O-new name");
			const FJsonDoc Told = List.Look();
			CHECK_EQ(Told["records"][0]["name"], "O-new name");
			CHECK(List.Look().is_null());
			WriteAs(World.Other, "O-of another"); // sam's: sal may not see it, and is not told
			CHECK(List.Look().is_null());
			WriteAs(World.Own, "O-new name"); // saved, and the same as before
			CHECK(List.Look().is_null());
		});
		Run("live: a number added to in one step is told of as any other change", []
		{
			FLoginWorld World;
			const FHeaders Sal = LogIn("sal", SalPw);
			FFollowed Form(Sal, "res.company", "read", {{"ids", {World.Company}}, {"fields", {"sequence"}}});
			AsSystem([&](FEnv& Env)
			{
				Env["res.company"].Browse({World.Company}).Increment("sequence", 3);
				Env.Commit();
			});
			CHECK_EQ(Form.Look()["records"][0]["sequence"], 13);
		});
		Run("live: who changed something themselves is told that it was they, and nobody is told that it was another", []
		{
			FLoginWorld World;
			const FHeaders Sal = LogIn("sal", SalPw);
			FFollowed List(Sal, "sale.order", "search", {{"domain", FJsonDoc::array()}, {"fields", {"name"}}});
			WriteAs(World.Own, "O-by the system");
			CHECK(!List.Look().is_null());
			CHECK(!List.bMine);
			CHECK_EQ(On(Sal, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"name", "O-by sal"}}}}).Status, 200);
			WriteAs(World.Other, "O-hidden from sal"); // which says nothing to sal
			CHECK(!List.Look().is_null());
			CHECK(List.bMine);
			WriteAs(World.Own, "O-by the system again"); // what sal did before counts no more
			CHECK(!List.Look().is_null());
			CHECK(!List.bMine);
		});
		Run("live: what a batch changed is told of once the work around it is saved", []
		{
			FLoginWorld World;
			const FHeaders Sal = LogIn("sal", SalPw);
			FFollowed List(Sal, "sale.order", "search", {{"domain", FJsonDoc::array()}, {"fields", {"name"}}});
			AsSystem([&](FEnv& Env)
			{
				Env["sale.order"].ForEachBatch(FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = NumberAs<int64_t>(World.Own)}}, 10, [](const FRecordset& Batch)
				{ Base::Write(Batch, Batch.Env().Vals({{"name", "O-in a batch"}})); });
				CHECK(List.Look().is_null());
				Env.Commit();
			});
			CHECK_EQ(List.Look()["records"][0]["name"], "O-in a batch");
		});
		Run("live: a new record is told of where the search finds it, and nowhere else", []
		{
			FLoginWorld const World;
			const FHeaders Sal = LogIn("sal", SalPw);
			const auto Named = [&](const char* Text)
			{
				return FFollowed(Sal, "sale.order", "search", {{"domain", {{"name", "ilike", Text}}}, {"fields", {"name"}}});
			};
			FFollowed Mine = Named("fresh");
			FFollowed Elsewhere = Named("other words");
			MakeOrderOfSal(World, "O-fresh");
			CHECK_EQ(Mine.Look()["records"].size(), size_t{1});
			CHECK(!Elsewhere.AskedAgain());
		});
		Run("live: what a record shows of others is followed too, and a list it got another line in", []
		{
			FLoginWorld World;
			const FHeaders Sal = LogIn("sal", SalPw);
			FFollowed Form(Sal, "sale.order", "read", {{"ids", {World.Own}}, {"fields", {"partner_id", "line_ids", "amount_total"}}});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.partner"].Browse({World.Partner}), Env.Vals({{"name", "Renamed"}}));
				Env.Commit();
			});
			CHECK_EQ(Form.Look()["records"][0]["partner_id"]["name"], "Renamed");
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["sale.order.line"], Env.Vals({{"name", "more"}, {"order_id", FValue::Ref(World.Own)}, {"price", 5.0}}));
				Env.Commit();
			});
			CHECK_EQ(Form.Look()["records"][0]["line_ids"].size(), size_t{2});
			CHECK(Form.Look().is_null());
		});
		Run("live: a record that is gone, or no longer the person's to see, is said to be gone", []
		{
			FLoginWorld World;
			const FHeaders Sal = LogIn("sal", SalPw);
			FFollowed Form(Sal, "sale.order", "read", {{"ids", {World.Own}}, {"fields", {"name"}}});
			FFollowed List(Sal, "sale.order", "search", {{"fields", {"name"}}});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"user_id", FValue::Ref(World.Sam)}}));
				Env.Commit();
			});
			CHECK_EQ(Form.Look(), "gone");
			CHECK_EQ(List.Look()["records"].size(), size_t{0});
			FFollowed Again(Sal, "sale.order", "search", {{"fields", {"name"}}});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(std::vector<st_id>{})}}));
				Env.Commit();
			});
			CHECK_EQ(Again.Look(), "gone"); // no role that reads orders any more
		});
		Run("live: totals are counted again every ten seconds at most, or at once beside a list that came out different", []
		{
			FLoginWorld const World;
			const FHeaders Sal = LogIn("sal", SalPw);
			const FJsonDoc Everything = {{"domain", FJsonDoc::array()}};
			FFollowed Alone(Sal, "sale.order", "count", Everything);
			FFollowed Beside = Alone;
			FFollowed const List(Sal, "sale.order", "search", {{"fields", {"name"}}});
			MakeOrderOfSal(World, "O-2");
			CHECK(Alone.Look().is_null());
			CHECK_EQ(Beside.Look({&List})["count"], 2);
			Alone.MadeEarlier(10'000); // ten seconds later
			CHECK_EQ(Alone.Look()["count"], 2);
			// Counted by a server whose clock is ahead, or before this one's was put back: at once, not when that moment comes (730).
			FFollowed Ahead(Sal, "sale.order", "count", Everything);
			MakeOrderOfSal(World, "O-2a");
			Ahead.MadeEarlier(-3'600'000);
			CHECK_EQ(Ahead.Look()["count"], 3);
			// And the note is of the clock every server has, not of the one that began with this computer (730).
			const int64_t Made = Ahead.MadeEarlier(0);
			const int64_t Seconds = Now().Micros / 1000;
			const double Later = static_cast<double>(Made) - static_cast<double>(Seconds);
			CHECK(Later <= 1000 && Later > -3.6e6);
			// Added up by group, the same.
			const FJsonDoc ByNothing = {{"groupby", FJsonDoc::array()}, {"aggregates", {"__count"}}};
			FFollowed Groups(Sal, "sale.order", "read_group", ByNothing);
			MakeOrderOfSal(World, "O-3");
			CHECK(Groups.Look().is_null());
			Groups.MadeEarlier(10'000);
			const FJsonDoc Told = Groups.Look();
			CHECK(Told.contains("groups") && Told != Groups.Answer);
			CHECK_EQ(Told, On(Sal, "sale.order", "read_group", ByNothing).Body);
		});
		Run("live: a question is asked again only when something it read, or might find now, was changed", []
		{
			FLoginWorld World;
			const FHeaders Sal = LogIn("sal", SalPw);
			FFollowed List(Sal, "sale.order", "search", {{"fields", {"name"}}});
			FFollowed Form(Sal, "sale.order", "read", {{"ids", {World.Own}}, {"fields", {"name"}}});
			FFollowed Count(Sal, "sale.order", "count", FJsonDoc::object());
			CHECK(!Count.AskedAgain(10'000));     // nothing changed, ten seconds on
			WriteAs(World.Other, "O-of another"); // sam's: neither shown nor found
			CHECK(!List.AskedAgain());
			MakeOrderOfSal(World, "O-second"); // found by the list, not shown by the form
			CHECK(!Form.AskedAgain());
			CHECK(List.AskedAgain());
			CHECK(Count.AskedAgain(10'000));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.partner"].Browse({World.Partner}), Env.Vals({{"name", "Renamed"}}));
				Env.Commit();
			});
			CHECK(!Count.AskedAgain(10'000)); // a contact counts no order
			FFollowed WithContacts(Sal, "sale.order", "search", {{"fields", {"name", "partner_id"}}});
			AsSystem([&](FEnv& Env) { // a contact not shown, whose number is that of an order shown
				CHECK(World.Own != World.Partner && !Env["res.partner"].Browse({World.Own}).Exists().IsEmpty());
				Base::Write(Env["res.partner"].Browse({World.Own}), Env.Vals({{"name", "Number one"}}));
				Env.Commit();
			});
			CHECK(!WithContacts.AskedAgain());
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"user_id", FValue::Ref(World.Sam)}}));
				Env.Commit();
			});
			Count.MadeEarlier(10'000);
			CHECK_EQ(Count.Look()["count"], 1); // what is no longer found counts too
		});
		Run("live: what changed out of sight is told where it shows: past many records, many changes, archived ones, a method's answer, new rights", []
		{
			FLoginWorld World;
			const FHeaders Sal = LogIn("sal", SalPw);
			std::vector<std::string> Crowd;
			Crowd.reserve(501);
			for (int Nth = 0; Nth < 501; ++Nth)
			{
				Crowd.push_back("Crowd " + std::to_string(Nth));
			}
			MakeContacts(Crowd);
			const auto Search = [&](const char* Text)
			{ return FJsonDoc{{"domain", {{"name", "ilike", Text}}}, {"limit", 0}, {"fields", {"name"}}}; };
			FFollowed Many(Sal, "res.partner", "search", Search("Crowd"));
			FFollowed Flood(Sal, "res.partner", "search", Search("Flood"));
			FJsonDoc Archived = Search("Shelved");
			Archived["active_test"] = false;
			FFollowed Shelf(Sal, "res.partner", "search", Archived);
			FFollowed Method(Sal, "res.partner", "call/search_count", {{"args", {{{"active", "=", false}}}}});
			FFollowed Count(Sal, "sale.order", "count", FJsonDoc::object());
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Base::Search(Env["res.partner"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Crowd 7"}}), Env.Vals({{"name", "Gone away"}}));
				Env.Commit();
			});
			CHECK_EQ(Many.Look()["records"].size(), size_t{500}); // too many to name: any change is looked at
			CHECK(Shelf.Look().is_null());
			CHECK(Method.Look().is_null());
			MakeContacts({"Shelved"}, false);
			CHECK_EQ(Shelf.Look()["records"].size(), size_t{1});
			CHECK_EQ(Method.Look()["result"], Method.Answer["result"].get<int64_t>() + 1);
			MakeContacts(std::vector<std::string>(1001, "Flood")); // too many changes to name
			CHECK_EQ(Flood.Look()["records"].size(), size_t{1001});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("sale.group_sale_salesman_all_leads").Id()})}}));
				Env.Commit();
			});
			CHECK_EQ(Count.Look()["count"], 2); // new rights: counted again at once
		});
		Run("live: rights taken away through another server are looked at with the next look (603)", []
		{
			const FLoginWorld World(true, {"sale"});
			if (Program().Postgres.empty())
			{ // the store in memory is this process's alone: there is no other server
				Skip("nobody else can change what this process keeps in memory");
				return;
			}
			FFollowed Orders(LogIn("sal", SalPw), "sale.order", "search_read", {{"fields", {"name"}}});
			CHECK_EQ(Orders.Answer["records"].size(), size_t{1});
			CHECK(Orders.Look().is_null());
			const Core::FModelClass& Users = RequirePointed(Core::TheRuntime().OwningDatabase().ModelRegistry->Get(Core::MakePermanentName("res.users")));
			const Core::FField& Roles = RequirePointed(Users.FieldNamed(Core::MakePermanentName("group_ids")));
			const std::unique_ptr<Core::IStore> Other = Core::TheRuntime().OwningDatabase().Connections.Schema().Connect();
			Other->Begin();
			Other->RelRemove({.Table = Roles.RelationTableName, .HolderColumn = Roles.RelationColumn1, .LinkedColumn = Roles.RelationColumn2}, {World.Sal}, nullptr);
			Other->Commit();
			CHECK_EQ(Orders.Look(), "gone");
		});
	}

	// What a whole look is told that says nothing of its questions.
	FJsonDoc ComeAgain()
	{
		return {{"error", {{"message", Core::NoTurnCame}, {"name", "busy"}}}};
	}

	void BrokenTests()
	{
		Run("live: where the connection to the database breaks under a question, the look ends and the screen keeps its note, and any other fault ends that question alone", []
		{
			FLoginWorld const World(true, {"sale", "tlive"});
			const FHeaders Sal = LogIn("sal", SalPw);
			FFollowed Count(Sal, "res.partner", "call/t_count_contacts", FJsonDoc::object());
			FFollowed List(Sal, "sale.order", "search", {{"fields", {"name"}}});
			const int64_t Before = Count.Answer["result"].get<int64_t>();
			MakeContacts({"One more"});
			bool bLost = true;
			bool bFault = false;
			*GBeforeCounted = [&]
			{
				if (bLost)
				{
					throw Core::FConnectionLost(Core::ConnectionLost);
				}
				if (bFault)
				{
					throw FFault("a mistake in the app");
				}
			};
			CHECK_EQ(Count.Look(), ComeAgain());
			CHECK_EQ(List.Look({&Count}), ComeAgain()); // its other questions, too, are asked again later
			bLost = false;
			CHECK_EQ(Count.Look()["result"], Before + 1);
			MakeContacts({"Another"});
			WriteAs(World.Own, "O-new name");
			bFault = true;
			CHECK_EQ(List.Look({&Count})["records"][0]["name"], "O-new name");
			CHECK_EQ(Count.Look(), "gone");
		});

		Run("live: a statement of a second look whose connection is cut ends the look, and the same note is followed afterwards", []
		{
			if (!OnPostgres())
			{
				Skip("in memory there is no connection that could break");
				return;
			}
			FDatabaseRelay Relay;
			FLoginWorld const World(true, {"sale", "tlive"});
			FFollowed Count(LogIn("sal", SalPw), "res.partner", "call/t_count_contacts", FJsonDoc::object());
			const int64_t Before = Count.Answer["result"].get<int64_t>();
			MakeContacts({"One more"});
			*GBeforeCounted = [&Relay]() noexcept
			{ Relay.BreakNext(EBreak::InQuestion); };
			CHECK_EQ(Count.Look(), ComeAgain());
			*GBeforeCounted = nullptr;
			CHECK_EQ(Count.Look()["result"], Before + 1);
			CHECK(Count.Look().is_null());
		});
	}

	void AskingTests()
	{
		Run("live: only one's own notes are good, for questions alone, and for so many", []
		{
			FLoginWorld World;
			const FHeaders Sal = LogIn("sal", SalPw);
			const FHeaders Admin = LogIn("admin", AdminPw);
			FFollowed List(Sal, "sale.order", "search", {{"fields", {"name"}}});
			FFollowed Stolen = List;
			Stolen.Who = Admin;
			CHECK_EQ(Stolen.Look(), "gone");
			FFollowed Made = List;
			Made.Note = "made up";
			CHECK_EQ(Made.Look(), "gone");
			// The note of one question under another: it would tell of every change, also of what sal may not see (494).
			const FJsonDoc Nothing{{"domain", {{"id", "<", 0}}}};
			const FFollowed Total(Sal, "sale.order", "count", Nothing);
			const auto IsGone = [&](const char* Model, const char* Action, const FJsonDoc& Body)
			{
				FFollowed Other = Total;
				Other.Model = Model;
				Other.Action = Action;
				Other.Body = Body;
				CHECK_EQ(Other.Look(), "gone");
				WriteAs(World.Other, "O-hidden from sal");
				CHECK_EQ(Other.Look(), "gone");
			};
			IsGone("sale.order", "search", Nothing);
			IsGone("res.partner", "count", Nothing);
			IsGone("sale.order", "count", FJsonDoc::object());
			FFollowed Same = Total;
			CHECK(Same.Look().is_null());
			// What its body names in another order is the same question.
			const FFollowed Turned(Sal, "sale.order", "search", {{"fields", {"name"}}, {"limit", 5}});
			const FRemote Reordered = AskAs(Sal, "POST", "/api/live", ParseJson((R"({"questions": [{"model": "sale.order", "action": "search", "body": {"limit": 5, "fields": ["name"]}, "basis": ")" + Turned.Note + "\"}]}").c_str()));
			CHECK(Reordered.Status == 200 && Reordered.Body["answers"][0].contains("basis"));
			FFollowed Writes = List;
			Writes.Action = "write";
			CHECK(Strata::HasPart(Writes.Look().dump(), "only questions can be asked again"));
			for (const auto& [Action, Body] : {std::pair<const char*, FJsonDoc>{"search", FJsonDoc(FJsonDoc::value_t::array)}, {"call/", FJsonDoc(FJsonDoc::value_t::object)}})
			{
				FFollowed Odd = List;
				Odd.Action = Action;
				Odd.Body = Body;
				CHECK(Strata::HasPart(Odd.Look().dump(), "only questions can be asked again"));
			}
			const FRemote Listless = AskAs(Sal, "POST", "/api/live", {{"questions", "all"}});
			CHECK(Listless.Status == 400 && Has(Listless.Error(), "is a list of 60 at the most"));
			const auto Many = [&](size_t Count)
			{
				return AskAs(Sal, "POST", "/api/live", {{"questions", std::vector<FJsonDoc>(Count, List.Question())}}).Status;
			};
			CHECK_EQ(Many(60), 200);
			CHECK_EQ(Many(61), 400);
			CHECK_EQ(AskAs(Sal, "GET", "/api/live").Status, 405);
			CHECK_EQ(AskAs({}, "POST", "/api/live", FJsonDoc::object()).Status, 401);
			CHECK(Has(On(Sal, "sale.order", "search", {{"live", 1}}).Error(), "\"live\" is true for an answer that can be followed"));
			CHECK_EQ(On(Sal, "sale.order", "search", {{"domain", {{"name", "=", "live"}}}}).Status, 200); // the word alone is no wish to follow
			CHECK(On(Sal, "sale.order", "search_read", {{"fields", {"name"}}, {"live", true}}).Body.contains("live"));
			CHECK(!On(Sal, "sale.order", "search", {{"live", false}}).Body.contains("live"));
			CHECK_EQ(On(Sal, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"name", "x"}}}, {"live", true}}).Status, 400);
		});
		Run("live: a method that only tells something can be followed, one that changes something is no question", []
		{
			FLoginWorld World(true, {"sale", "mail"});
			const FHeaders Sal = LogIn("sal", SalPw);
			FFollowed Bell(Sal, "mail.notification", "call/inbox", {{"args", {true, 0}}});
			CHECK(!Bell.Note.empty());
			CHECK(Bell.Look().is_null());
			const FFollowed Read(Sal, "mail.notification", "call/mark_all_read", {{"args", FJsonDoc::array()}});
			CHECK(Read.Note.empty() || Read.Answer["result"] == true); // nothing was unread: it had nothing to change
			const FFollowed Confirmed(Sal, "sale.order", "call/confirm", {{"ids", {World.Own}}});
			CHECK(Confirmed.Note.empty());
			CHECK_EQ(On(Sal, "sale.order", "read", {{"ids", {World.Own}}, {"fields", {"state"}}}).Body.at("records").at(0).at("state"), "sale"); // asked for, so it was done
			FFollowed Sly(Sal, "sale.order", "search", {{"fields", {"name"}}});                                                                  // its note under a method's name
			Sly.Become("sale.order", "call/confirm", {{"ids", {World.Own}}});
			AsSystem([&](FEnv& Env)
			{
				for (const char* State : {"cancel", "draft"})
				{
					Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"state", State}}));
				}
				Env.Commit();
			});
			CHECK_EQ(Sly.Look(), "gone");
			CHECK_EQ(On(Sal, "sale.order", "read", {{"ids", {World.Own}}, {"fields", {"state"}}}).Body.at("records").at(0).at("state"), "draft");
		});
		Run("live: a method that takes a number is no question: an open screen takes no more of them by itself", []
		{
			FLoginWorld const World(true, {"sale", "tlive"});
			const FHeaders Admin = LogIn("admin", AdminPw);
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.sequence"], Env.Vals({{"name", "Live"}, {"code", "t.live"}}));
				Env.Commit();
			});
			const FFollowed Asked(Admin, "res.partner", "call/t_take_number", FJsonDoc::object());
			CHECK(Asked.Answer["result"] == "1" && Asked.Note.empty());            // asked for, so it was given; not to be followed
			FFollowed Sly(Admin, "ir.sequence", "search", {{"fields", {"name"}}}); // its note under the method's name
			Sly.Become("res.partner", "call/t_take_number", FJsonDoc::object());
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Base::Search(Env["ir.sequence"], FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = "t.live"}}), Env.Vals({{"name", "Live numbers"}}));
				Env.Commit();
			});
			CHECK_EQ(Sly.Look(), "gone");
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(FIrSequence::Next(Env, "t.live"), std::string("2")); }); // the look took none
		});
		Run("live: switched off in the settings, screens follow nothing", []
		{
			FLoginWorld const World;
			const FHeaders Sal = LogIn("sal", SalPw);
			CHECK(AskAs(Sal, "POST", "/api/live", FJsonDoc::object()).Body.contains("wait"));
			AsSystem([&](FEnv& Env)
			{
				Env.SetSetting("live_screens", false);
				Env.Commit();
			});
			const FFollowed List(Sal, "sale.order", "search", {{"fields", {"name"}}});
			CHECK(List.Note.empty());
			CHECK_EQ(List.Answer["records"].size(), size_t{1});
			CHECK_EQ(AskAs(Sal, "POST", "/api/live", FJsonDoc::object()).Body.dump(), R"({"off":true})");
		});
		Run("live: a screen left open does not keep its login alive", []
		{
			FLoginWorld World;
			const FHeaders Sal = LogIn("sal", SalPw);
			const auto Logins = [&](FEnv& Env)
			{ return Base::Search(Env["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = "session"}}); };
			const auto Seen = [&]
			{
				int64_t Micros = 0;
				AsSystem([&](FEnv& Env)
				{ Micros = Logins(Env).Get("last_seen").AsDatetime().Micros; });
				return Micros;
			};
			const int64_t LongAgo = Seen() - (int64_t{86'400} * 1'000'000);
			AsSystem([&](FEnv& Env)
			{
				Core::Auth::ChangeKeyRows(Logins(Env), Env.Vals({{"last_seen", FValue(FDatetimeValue{LongAgo})}}));
				Env.Commit();
			});
			CHECK_EQ(AskAs(Sal, "POST", "/api/live", FJsonDoc::object()).Status, 200);
			CHECK_EQ(Seen(), LongAgo);
			// What the window asks by itself over a connection: the bell and the jobs, once a minute.
			Server::FServer Server;
			std::string ErrorText;
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const auto Count = [&](const char* ByItself)
			{
				Server::FHeaders Headers = Sal;
				Headers.emplace_back(Server::AskedByItself, ByItself);
				return Server::Request("127.0.0.1", Server.Port(), "POST", "/api/models/sale.order/count", "{}", Headers).Status;
			};
			CHECK_EQ(Count("1"), 200);
			CHECK_EQ(Seen(), LongAgo);
			CHECK_EQ(Count("0"), 200);
			CHECK(Seen() > LongAgo);
			Server.Stop();
			CHECK_EQ(AskAs(Sal, "GET", "/api/session").Status, 200);
			CHECK_EQ(On(Sal, "sale.order", "count", FJsonDoc::object()).Status, 200);
			CHECK(Seen() > LongAgo);
		});
	}

	void PresenceTests()
	{
		Run("live: who else has a record open is told to those who may see the record and the person", []
		{
			FLoginWorld const World;
			const FHeaders Sal = LogIn("sal", SalPw);
			const FHeaders Nia = LogIn("nia", NiaPw);
			const FHeaders Admin = LogIn("admin", AdminPw);
			const auto At = [&](const FHeaders& Who, const char* Model, st_id Id)
			{
				return AskAs(Who, "POST", "/api/live", {{"open", {{"model", Model}, {"id", Id}}}});
			};
			CHECK_EQ(At(Admin, "sale.order", World.Own).Body.at("others").size(), size_t{0});
			const FJsonDoc Told = At(Sal, "sale.order", World.Own).Body.at("others");
			CHECK_EQ(Told.size(), size_t{1});
			CHECK_EQ(Told[0]["name"], "Administrator");
			CHECK_EQ(At(Admin, "sale.order", World.Own).Body.at("others").at(0).at("id"), World.Sal);
			CHECK_EQ(At(Admin, "sale.order", World.Other).Body.at("others").size(), size_t{0});
			CHECK_EQ(At(Sal, "sale.order", World.Other).Body.at("others").size(), size_t{0});   // the administrator has it open, sal may not see it
			CHECK_EQ(At(Admin, "sale.order", World.Other).Body.at("others").size(), size_t{0}); // and is not shown there either
			CHECK_EQ(At(Nia, "sale.order", World.Own).Status, 404);                             // a model there is not for nia
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}}));
				Env.Commit();
			});
			CHECK_EQ(At(Sal, "sale.order", World.Own).Status, 404); // the role gone, nor is it for sal, from the next look on (510)
		});
		Run("live: somebody who looks no more is gone after twelve seconds", []
		{
			Live::FPresence People;
			const Live::FOpened Record{"sale.order", 7};
			const Live::FOpened Next{"sale.order", 8};
			const std::string Rights = "as they are";
			const Live::FMoment Start = std::chrono::steady_clock::now();
			const auto After = [&](int Seconds)
			{ return Start + std::chrono::seconds(Seconds); };
			CHECK(!People.Renew(Record, 1, Rights, Start));
			People.Add(Record, 1, Rights, Start);
			People.Add(Record, 2, Rights, Start);
			CHECK(People.Others(Record, 1, After(12)) == std::vector<int64_t>{2});
			CHECK(People.Others(Next, 1, Start).empty());
			CHECK(People.Renew(Record, 1, Rights, After(12)));
			CHECK(!People.Renew(Record, 2, Rights, After(13)));
			CHECK(People.Others(Record, 2, After(24)) == std::vector<int64_t>{1});
			CHECK(People.Others(Record, 2, After(25)).empty());
			People.Add(Next, 3, Rights, After(40)); // the others are cleared away with it
			CHECK(!People.Renew(Record, 1, Rights, After(24)));
			// Whether they may read it is asked again every half a minute.
			People.Add(Record, 4, Rights, After(50));
			CHECK(People.Renew(Record, 4, Rights, After(60)) && People.Renew(Record, 4, Rights, After(70)) && People.Renew(Record, 4, Rights, After(80)));
			CHECK(!People.Renew(Record, 4, Rights, After(81)));
			People.Add(Record, 4, Rights, After(81));
			CHECK(People.Renew(Record, 4, Rights, After(90)));
			CHECK(!People.Renew(Record, 5, Rights, After(90))); // somebody who never opened it
			CHECK(!People.Renew(Record, 4, "changed since", After(90)) && People.Renew(Record, 4, Rights, After(90)));
			// Clearing away who is gone keeps whoever is there to the very moment: one looked again at 100, one comes at 112.
			CHECK(People.Renew(Record, 4, Rights, After(100)));
			People.Add(Next, 6, Rights, After(112));
			CHECK(People.Others(Next, 6, After(112)).empty());
			CHECK(People.Others(Record, 6, After(112)) == std::vector<int64_t>{4});
		});
		Run("live: screens that only look leave room for what people do: one too many is told to come again", []
		{
			FLoginWorld const World(true, {"sale"});
			const FHeaders Sal = LogIn("sal", SalPw);
			const FHeaders Eva = LogIn("eva", EvaPw);
			// Looks of one person until there is no turn for one more.
			const auto LooksOf = [](int64_t Who)
			{
				std::vector<Server::FHeldTurn> Out;
				for (;;)
				{
					Server::FHeldTurn One = Server::TakeTurn(Server::LookTurns(), Who, Server::EWhenFull::GoWithout);
					if (!One)
					{
						return Out;
					}
					Out.push_back(std::move(One));
				}
			};
			{ // of one person no more than a quarter, and others are answered beside them (544)
				const std::vector<Server::FHeldTurn> Theirs = LooksOf(World.Eva);
				CHECK(Theirs.size() >= 2);
				CHECK(AskAs(Eva, "POST", "/api/live", FJsonDoc::object()).Body.contains("later"));
				CHECK(AskAs(Sal, "POST", "/api/live", FJsonDoc::object()).Body.contains("answers"));
				CHECK_EQ(AskAs({}, "POST", "/api/live", FJsonDoc::object()).Status, 401);
			}
			{
				std::vector<std::vector<Server::FHeldTurn>> Crowd;
				for (int64_t Who = 1000; !Crowd.emplace_back(LooksOf(Who)).empty(); ++Who)
				{
				}
				CHECK(Crowd.size() > 4);                                                  // four with a quarter each, and one too many
				CHECK_EQ(AskAs({}, "POST", "/api/live", FJsonDoc::object()).Status, 401); // a stranger is not even told to come again
				const auto Got = AskAs(Sal, "POST", "/api/live", FJsonDoc::object());
				CHECK_EQ(Got.Status, 200);
				CHECK_EQ(Got.Body, (FJsonDoc{{"later", true}, {"wait", 1000}}));
				CHECK(On(Sal, "sale.order", "count", FJsonDoc::object()).Body.contains("count")); // what people do is not kept waiting
				const FRemote Menus = AskAs(Sal, "GET", "/api/menus");
				CHECK(Menus.Status == 200 && !Menus.Body.contains("later"));
			}
			CHECK(AskAs(Sal, "POST", "/api/live", FJsonDoc::object()).Body.contains("answers"));
		});
		Run("live: screens ask every second, and less often when thousands do", []
		{
			Live::FPace Pace;
			Live::FMoment Now = std::chrono::steady_clock::now();
			const auto Screens = [&](int Count, int Seconds) { // that many ask, each once a wait
				int Wait = 0;
				for (int Second = 0; Second < Seconds; ++Second)
				{
					const int Asks = Wait ? Count * 1000 / Wait : Count;
					for (int Ask = 0; Ask < Asks; ++Ask)
					{
						Wait = Pace.Next(Now, Ask);
					}
					Now += std::chrono::seconds(1);
				}
				return Wait;
			};
			CHECK_EQ(Screens(1000, 12), 1000);
			{ // worked out again five seconds on, to the very moment
				Live::FPace Fresh;
				const Live::FMoment Start = std::chrono::steady_clock::now();
				int Wait = 0;
				for (int Ask = 0; Ask < 10'000; ++Ask)
				{
					Wait = Fresh.Next(Start, Ask);
				}
				CHECK_EQ(Wait, 1000);
				CHECK_EQ(Fresh.Next(Start + std::chrono::seconds(5), 0), 1600); // 2,000 screens a second, of 1,250 that fit
			}
			const auto WaitAfter = [](int People, int Looks)
			{
				Live::FPace Fresh;
				const Live::FMoment Start = std::chrono::steady_clock::now();
				for (int Look = 0; Look < People * Looks; ++Look)
				{
					Fresh.Next(Start, Look % People);
				}
				return Fresh.Next(Start + std::chrono::seconds(5), 0);
			};
			CHECK_EQ(WaitAfter(1, 100'000), 1000); // one person, as fast as they can: nobody else's screens wait longer for it (510)
			CHECK_EQ(WaitAfter(200, 50), 1600);    // ten screens each, once a second
			CHECK_EQ(WaitAfter(200, 500), 1600);
			CHECK_EQ(WaitAfter(200, 49), 1568);
			const int Busy = Screens(2500, 30);
			CHECK(Busy > 1900 && Busy < 2100);
			CHECK_EQ(Screens(9000, 30), 4000);
			Now += std::chrono::seconds(60);
			CHECK_EQ(Screens(10, 12), 1000);
		});
	}

	void LogTests()
	{
		Run("live: the log of changes says what changed after a place, or that it cannot say", []
		{
			Live::FChangeLog Log(3);
			Live::FChangeLog const Another(3);
			const std::string Before = Log.Place();
			const auto Since = [&](const std::string& Place, const char* Model)
			{
				const auto Found = Log.Since(Place, Model);
				return Found ? std::to_string(Found->size()) : std::string("unknown");
			};
			Log.Add({{"a", {1}}}); // nobody listens yet: nothing is kept, and it knows that
			Log.Listen();
			CHECK_EQ(Since(Before, "a"), "unknown");
			const std::string Start = Log.Place();
			CHECK_EQ(Since(Start, "a"), "0");
			Log.Add({{"a", {1, 2}}, {"b", {5}}});
			const std::string Middle = Log.Place();
			CHECK_EQ(Since(Start, "a"), "2");
			CHECK_EQ(Since(Start, "c"), "0");
			CHECK_EQ(Since(Middle, "a"), "0");
			Log.Add({{"a", {3}}});
			CHECK_EQ(Since(Start, "a"), "3");
			CHECK_EQ(Since(Middle, "a"), "1");
			Log.Add({{"a", {4}}}); // one more than it keeps
			CHECK_EQ(Since(Start, "a"), "unknown");
			CHECK_EQ(Since(Start, "b"), "1");
			CHECK_EQ(Since(Middle, "a"), "2");
			Log.Add({{"b", {0}}}); // any of them
			CHECK_EQ(Since(Middle, "b"), "unknown");
			CHECK_EQ(Since(Log.Place(), "b"), "0");
			std::string Forged = Log.Place(); // another log's name, with a place of this one's
			Forged.at(0) = Forged.at(0) == '1' ? '2' : '1';
			for (const std::string& Wrong : {Forged, Another.Place(), std::string(), Log.Place().substr(0, Log.Place().find('.')), Log.Place().substr(0, Log.Place().find('.') + 1) + "x"})
			{
				CHECK_EQ(Since(Wrong, "a"), "unknown");
			}
		});
		Run("live: the log says whether a person changed something after a place, also when it no longer says what", []
		{
			Live::FChangeLog Log(3);
			const std::string Unheard = Log.Place();
			Log.Add({{"a", {1}}}, 7);
			Log.Listen();
			const std::string Start = Log.Place();
			CHECK(!Log.HasFrom(7, Start, "a"));
			Log.Add({{"a", {1}}}, 7);
			const std::string Then = Log.Place();
			CHECK(Log.HasFrom(7, Start, "a"));
			CHECK(!Log.HasFrom(8, Start, "a"));
			CHECK(!Log.HasFrom(7, Start, "b"));
			CHECK(!Log.HasFrom(7, Then, "a"));
			CHECK(!Log.HasFrom(7, Unheard, "a"));
			CHECK(!Log.HasFrom(7, "no place", "a"));
			Log.Add({{"a", {0}}}, 8); // any of them
			CHECK(Log.HasFrom(8, Then, "a"));
			CHECK(!Log.Since(Then, "a"));
		});
		Run("live: a place with anything after its count is not one this log gave", []
		{
			Live::FChangeLog Log(3);
			Log.Listen();
			for (int At = 0; At < 12; ++At)
			{
				Log.Add({{"a", {NumberAs<st_id>(At) + 1}}});
			}
			const std::string Name = Log.Place().substr(0, Log.Place().find('.'));
			const std::string Valid = Name + ".12";
			const std::string Trailing = Valid + "xyz";
			Log.Add({{"a", {13}}}, 7);
			const auto Found = Log.Since(Valid, "a");
			CHECK(Found && Found->size() == 1);
			CHECK(Log.HasFrom(7, Valid, "a"));
			CHECK(!Log.Since(Trailing, "a"));
			CHECK(!Log.HasFrom(7, Trailing, "a"));
		});
		Run("live: the log listens from the first time on, keeps no more than it may, and what it forgot stays unknown", []
		{
			Live::FChangeLog Log(3);
			const auto Since = [&](const std::string& Place)
			{
				const auto Found = Log.Since(Place, "a");
				return Found ? std::to_string(Found->size()) : std::string("unknown");
			};
			const std::string Unheard = Log.Place();
			Log.Add({{"a", {1}}});
			CHECK_EQ(Since(Unheard), "unknown"); // nobody listened
			Log.Listen();
			const std::string First = Log.Place();
			Log.Add({{"a", {1}}});
			Log.Listen(); // a second time changes nothing
			CHECK_EQ(Since(First), "1");
			const std::string Second = Log.Place();
			Log.Add({{"a", {2}}});
			Log.Add({{"a", {3}}});
			Log.Add({{"a", {4}}});
			CHECK_EQ(Since(Second), "3");
			Log.Add({{"a", {5}}}); // the oldest kept goes, and with it what came after `Second`
			CHECK_EQ(Since(Second), "unknown");
			const std::string BeforeAll = Log.Place();
			Log.Add({{"a", {0}}}); // any of them: what it had is let go
			for (const int64_t Id : {6, 7, 8})
			{
				Log.Add({{"a", {Id}}});
			}
			CHECK_EQ(Since(BeforeAll), "unknown");
		});
		Run("live: the log knows the place it had ten seconds ago, or up to a second before, and who saved something since", []
		{
			static std::atomic<int64_t> Milliseconds = 1'000'000;
			Milliseconds = 1'000'000;
			Live::SetClock([]() noexcept
			{ return Live::FMoment(std::chrono::milliseconds(Milliseconds)); });
			Live::FChangeLog Log(3);
			const auto Since = [&](const std::string& Place)
			{
				const auto Found = Log.Since(Place, "a");
				return Found ? std::to_string(Found->size()) : std::string("unknown");
			};
			Log.Listen();
			CHECK_EQ(Since(Log.PlaceBefore()), "unknown"); // what changed before it listened is not known
			Milliseconds += 9'999;
			CHECK_EQ(Since(Log.PlaceBefore()), "unknown");
			Milliseconds += 1;
			CHECK_EQ(Log.PlaceBefore(), Log.Place());
			Log.Add({{"a", {1}}}, 7);
			Milliseconds += 900;
			Log.Add({{"a", {2}}}, 8);
			Milliseconds += 100;
			Log.Add({{"a", {3}}}, 9);
			CHECK_EQ(Since(Log.PlaceBefore()), "3");
			CHECK(!Log.HasJustSaved(7)); // there is no database to read from
			Milliseconds += 9'899;       // the second was less than ten seconds ago
			CHECK_EQ(Since(Log.PlaceBefore()), "3");
			Milliseconds += 101; // and now it is not, nor is its second
			CHECK_EQ(Since(Log.PlaceBefore()), "1");
			Milliseconds += 1'000;
			CHECK_EQ(Since(Log.PlaceBefore()), "0");
			CHECK_EQ(Log.PlaceBefore(), Log.Place());
			Log.KeepSavers();
			Log.Add({{"a", {4}}}, 7);
			Log.NoteSaver(8);
			CHECK(Log.HasJustSaved(7) && Log.HasJustSaved(8) && !Log.HasJustSaved(9));
			Milliseconds += 9'999;
			CHECK(Log.HasJustSaved(7));
			Milliseconds += 1;
			CHECK(!Log.HasJustSaved(7) && !Log.HasJustSaved(8));
			for (int64_t Person = 1; Person <= 1000; ++Person)
			{
				Log.NoteSaver(Person);
			}
			CHECK(Log.HasJustSaved(1000) && !Log.HasJustSaved(5000));
			Log.NoteSaver(1001); // one more than it keeps: it may have been anybody
			CHECK(Log.HasJustSaved(1) && Log.HasJustSaved(1001) && Log.HasJustSaved(5000));
			Milliseconds += 10'000;
			CHECK(!Log.HasJustSaved(1) && !Log.HasJustSaved(5000));
			Live::SetClock(nullptr);
		});
		Run("live: where something was not heard of no place given before says anything, and for ten seconds anybody may have saved something", []
		{
			static std::atomic<int64_t> Milliseconds = 1'000'000;
			Milliseconds = 1'000'000;
			Live::SetClock([]() noexcept
			{ return Live::FMoment(std::chrono::milliseconds(Milliseconds)); });
			Live::FChangeLog Log(3);
			Log.KeepSavers();
			const std::string Older = Log.Place();
			Log.Add({{"a", {1}}}, 7);
			Milliseconds += 10'000;
			const std::string Latest = Log.Place();
			CHECK((Log.Since(Older, "a") == std::vector<int64_t>{1}) && Log.Since(Latest, "a") && Log.HasFrom(7, Older, "a"));
			CHECK(!Log.PlaceBefore().empty() && !Log.HasJustSaved(5));
			Log.ForgetPlaces();
			CHECK(!Log.Since(Older, "a") && !Log.Since(Latest, "a") && !Log.Since(Latest, "b") && !Log.HasFrom(7, Older, "a"));
			const std::string After = Log.Place();
			Log.Add({{"a", {2}}}, 8);
			CHECK((Log.Since(After, "a") == std::vector<int64_t>{2}));
			CHECK(Log.HasFrom(8, After, "a"));
			Milliseconds += 9'999;
			CHECK(Log.PlaceBefore().empty() && Log.HasJustSaved(5));
			Milliseconds += 1;
			CHECK((Log.Since(Log.PlaceBefore(), "a") == std::vector<int64_t>{2}));
			CHECK(!Log.HasJustSaved(5));
			Live::FChangeLog Alone(3);
			Alone.Listen();
			Alone.ForgetPlaces();
			CHECK(!Alone.HasJustSaved(5)); // there is no database to read from
			Live::SetClock(nullptr);
		});
		Run("live: what is saved is handed over when it is kept, never when it is taken back or only a form's", []
		{
			FLoginWorld World;
			CHECK(Install({"tlive"}));
			Live::FChangeLog& Log = Live::Changes();
			Log.Listen();
			const std::string Before = Log.Place();
			const auto Told = [&](const char* Model)
			{
				const auto Found = Log.Since(Before, Model);
				return Found ? std::set<st_id>(Found->begin(), Found->end()) : std::set<st_id>{0};
			};
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"name", "taken back"}}));
				CHECK_EQ(Base::SearchCount(Env["sale.order"], FDomain{{"name", ST_EQ, "taken back"}}), int64_t{1}); // stored
				CHECK(Told("sale.order").empty());
				Env.Rollback();
				Env.Commit();
			});
			CHECK(Told("sale.order").empty());
			const FHeaders Sal = LogIn("sal", SalPw);
			CHECK_EQ(On(Sal, "sale.order", "onchange", {{"id", World.Own}, {"values", {{"name", "typed"}}}, {"field", "name"}}).Status, 200);
			CHECK(Told("sale.order").empty());
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["sale.order.line"].Browse({World.OwnLine}));
				Env.Commit();
			});
			CHECK(Told("sale.order.line").count(World.OwnLine) == 1);
			CHECK(Told("sale.order").count(World.Own) == 1); // its total is worked out again
			st_id Folder = 0;
			AsSystem([&](FEnv& Env)
			{
				Folder = Base::Create(Env["t.folder"], Env.Vals({{"name", "F"}})).Id();
				Env.Commit();
			});
			const std::string Then = Log.Place();
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["t.item"], Env.Vals({{"name", "I"}, {"folder_id", FValue::Ref(Folder)}}));
				Env.Commit();
			});
			const auto InFolder = Log.Since(Then, "t.folder");
			CHECK(InFolder && std::ranges::count(*InFolder, Folder) == 1); // its list has another line
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["res.partner"], Env.Vals({{"name", "Somebody there"}, {"parent_id", FValue::Ref(World.Partner)}}));
				Env.Commit();
			});
			CHECK(Told("res.partner").count(World.Partner) == 1);        // it has another contact
			MakeContacts(std::vector<std::string>(1001, "One of many")); // more than are named one by one
			CHECK(Told("res.partner") == std::set<st_id>{0});
		});
		Run("live: a place whose count is too large is not one this log gave", []
		{
			Live::FChangeLog Log(3);
			Log.Listen(); // nobody changed anything yet: the log begins at count zero
			Log.Add({{"a", {1}}});
			const std::string Name = Log.Place().substr(0, Log.Place().find('.'));
			const std::string Huge = Name + "." + std::string(40, '9'); // too large for the count it is read into
			CHECK(!Log.Since(Huge, "a"));
			CHECK(!Log.HasFrom(0, Huge, "a"));
		});
		Run("live: a change of any record of a model lets go of the changes before it", []
		{
			Live::FChangeLog Log(2);
			Log.Listen();
			Log.Add({{"a", {1}}});
			Log.Add({{"a", {2}}}); // the two changes it keeps are full
			const std::string Before = Log.Place();
			Log.Add({{"a", {0}}}); // any of them: what came before is forgotten
			CHECK(!Log.Since(Before, "a"));
			const std::string After = Log.Place();
			CHECK(Log.Since(After, "a") == std::vector<int64_t>{});
			Log.Add({{"a", {3}}});
			CHECK((Log.Since(After, "a") == std::vector<int64_t>{3}));
		});
	}

	void ServerLiveTestsEach()
	{
		FollowTests();
		BrokenTests();
		AskingTests();
		PresenceTests();
		LogTests();
	}
} // namespace

extern const FArea ServerLiveTests;
constinit const FArea ServerLiveTests("live", {&AppTlive}, ServerLiveTestsEach);
