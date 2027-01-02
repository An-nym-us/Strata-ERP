// What one request, and all of them together, may take: the memory of an answer as it grows, of a batch's answers together
// and of everybody's; how long a whole request lasts; and in a public demo how much one writes, and how full its disk gets.
#include "access/PublicDemo.h"
#include "Harness.h"
#include "OutgoingRule.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "basics/HeldMemory.h"
#include "basics/MemoryLimits.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "models/Registry.h"
#include "mounting/Runtime.h"
#include "records/EnvParts.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "server/HttpEdge.h"
#include "server/PublicDemo.h"
#include "wire/ServerConnection.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"
#include "worlds/SmallMemory.h"

#include <base/models/ir_job.h>
#include <storage/Store.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constexpr TMethod<void()> Nap{"nap"};
	constexpr TMethod<int64_t()> Clash{"clash"};
	constexpr TMethod<int64_t()> Hoard{"hoard"};
	constexpr TMethod<void()> LoseRoles{"lose_roles"};
	constexpr TMethod<void()> MakeShown{"_t_make_shown"}, KeepShown{"_t_keep_shown"};
	std::atomic<int> GClashes{0};
	std::atomic<size_t> GHoarded{0}; // how many bytes "hoard" takes for itself, which nothing counts
	std::atomic<bool> bHoardedAtOnce{false}, bHoardHoldsText{false};

	// Limits as they were, once this goes.
	struct FLimitsRestored
	{
		FLimitsRestored() = default;
		FLimitsRestored(const FLimitsRestored&) = delete;
		FLimitsRestored& operator=(const FLimitsRestored&) = delete;
		FLimitsRestored(FLimitsRestored&&) = delete;
		FLimitsRestored& operator=(FLimitsRestored&&) = delete;
		~FLimitsRestored()
		{
			Core::GMemoryLimit = 0;
			Core::GWholeMemoryLimit = 0;
			Core::GWholeRequestSeconds = 0;
			Core::GBatchSeconds = 0;
			Core::GPublicDemo = false;
			TakeDown("putting the room of a demo back", []
			{ Server::LimitDemoDisk(2048); });
		}
	};
} // namespace

STRATA_STATIC_APP(AppTlimit, "tlimit", "1.0", "sale")
{
	App.Model("t.node")
		.ParentStore()
		.Field("name", Char())
		.Field("note", Char())
		.Field("amount", Float())
		.Field("seen", Integer())
		.Field("plan", Json())
		.Field("parent_id", Many2one("t.node"))
		.Field("friend_ids", Many2many("t.node"))
		.Field("parent_name", Related("parent_id.name").Stored())
		.Field("shown", Char().Compute(MakeShown).Depends({"seen"}).Stored().Inverse("_t_keep_shown"))
		.Method(MakeShown, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("shown", "seen");
		}
	}).Method(KeepShown, [](TCall<void()>&) {})
		.Method(Nap, [](TCall<void()>&)
	{ std::this_thread::sleep_for(std::chrono::milliseconds(1200)); })
		.Method(Hoard, [](TCall<int64_t()>& Self)
	{
		const size_t Each = bHoardedAtOnce ? GHoarded.load() : size_t{1000};
		std::list<std::string> Kept;
		for (size_t Made = 0; Made < GHoarded; Made += Each)
		{
			Kept.emplace_back(Each, 'x');
		}
		if (bHoardHoldsText)
		{
			return static_cast<int64_t>(Self.Env().Hold(std::string(100'000, 'x')).size());
		}
		return Base::SearchCount(Self.Env()["t.node"], FDomain()) + static_cast<int64_t>(Kept.size()); // it asks the database, as any work does
	}).Method(Clash, [](TCall<int64_t()>&)
	{
		if (GClashes-- > 0)
		{
			throw FError(std::string(Core::RefusalWords("40001")));
		}
		return int64_t{7};
	}).Method(LoseRoles, [](TCall<void()>& Self) { // as another server does it, whose user manager takes every role from whoever asks
		Core::FDatabase& Database = Core::TheRuntime().OwningDatabase();
		const Core::FModelClass& Users = RequirePointed(Database.ModelRegistry->Get(Core::MakePermanentName("res.users")));
		const Core::FField& Roles = RequirePointed(Users.FieldNamed(Core::MakePermanentName("group_ids")));
		const std::unique_ptr<Core::IStore> Other = Database.Connections.Schema().Connect();
		Other->Begin();
		Other->RelRemove({.Table = Roles.RelationTableName, .HolderColumn = Roles.RelationColumn1, .LinkedColumn = Roles.RelationColumn2}, {Self.Env().Uid()}, nullptr);
		Other->Commit();
	});
	App.Model("t.sealed").ParentStore().Field("name", Char()).Field("parent_id", Many2one("t.sealed")).Field("key", Char().Secret());
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\nnode,Nodes,model_t_node,base.group_user,1,1,1,1\n");
}

namespace
{
	struct FLimitWorld : FLoginWorld
	{
		Server::FHeaders Admin;
		FLimitWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "tlimit"}), Admin(LogIn("admin", AdminPw))
		{
		}
		FLimitWorld(const FLimitWorld&) = delete;
		FLimitWorld& operator=(const FLimitWorld&) = delete;
		FLimitWorld(FLimitWorld&&) = delete;
		FLimitWorld& operator=(FLimitWorld&&) = delete;
		~FLimitWorld() = default;
		// Records of the model, each with these values and the notes; their ids.
		static std::vector<st_id> Make(size_t Count, const std::string& Note, st_id Parent = 0, const std::string& Name = "one")
		{
			std::vector<st_id> Out;
			AsSystem([&](FEnv& Env)
			{
				for (size_t Index = 0; Index < Count; ++Index)
				{
					Out.push_back(Base::Create(Env["t.node"], Env.Vals({{"name", Name}, {"note", Note}, {"parent_id", Parent ? FValue::Ref(Parent) : FValue()}})).Id());
				}
				Env.Commit();
			});
			return Out;
		}
		[[nodiscard]] FRemote Ask(const std::string& Action, const FJsonDoc& Body) const
		{
			return On(Admin, "t.node", Action, Body);
		}
		FJsonDoc Batch(const std::vector<std::pair<std::string, FJsonDoc>>& Calls, const char* Path = "/api/rpc") const
		{
			FJsonDoc All = FJsonDoc::array();
			for (const auto& [Action, Params] : Calls)
			{
				All.push_back({{"jsonrpc", "2.0"}, {"id", All.size()}, {"method", "t.node." + Action}, {"params", Params}});
			}
			return AskAs(Admin, "POST", Path, All).Body;
		}
	};

	FJsonDoc Notes(const std::vector<st_id>& Ids)
	{
		return {{"ids", Ids}, {"fields", {"note"}}};
	}

	std::string ErrorOf(const FJsonDoc& Reply)
	{
		return Reply.contains("error") ? Reply["error"]["message"].get<std::string>() : std::string();
	}

	constexpr FFixedText TooLarge = "MB of memory: ask for fewer records or fields at once";
	constexpr FFixedText TooLargeToRead = "this request would take more than 1 MB of memory to read: send it in smaller parts";

	void AnswerTests()
	{
		Run("limits: a record named again and again is answered once, where it first stood", []
		{
			const FLimitWorld World;
			const std::vector<st_id> Ids = FLimitWorld::Make(3, "n");
			const FRemote Got = World.Ask("read", {{"ids", {Ids.at(2), Ids.at(0), Ids.at(2), Ids.at(2), Ids.at(1), Ids.at(0)}}, {"fields", {"note"}}});
			CHECK_EQ(Got.Status, 200);
			std::vector<st_id> Answered;
			for (const FJsonDoc& One : Got.Body["records"])
			{
				Answered.push_back(One["id"]);
			}
			CHECK(Answered == std::vector<st_id>({Ids.at(2), Ids.at(0), Ids.at(1)}));
			CHECK_EQ(World.Ask("exists", {{"ids", {Ids.at(0), Ids.at(0)}}}).Body.at("ids").size(), size_t{1});
		});

		Run("limits: an answer counts as it grows, with what is said again for every record", []
		{
			const FLimitWorld World;
			const FLimitsRestored Restored;
			// One name of 60 KB stands in every record's link: the records hold it once, the answer thirty times.
			const st_id Parent = FLimitWorld::Make(1, "", 0, std::string(60000, 'n')).at(0);
			const std::vector<st_id> Ids = FLimitWorld::Make(30, "", Parent);
			AsSystem([&](FEnv& Env) { // a number each: grouped by it, every record is a group of its own
				for (size_t Index = 0; Index < Ids.size(); ++Index)
				{
					Base::Write(Env["t.node"].Browse({Ids.at(Index)}), Env.Vals({{"seen", static_cast<int64_t>(Index)}}));
				}
				Env.Commit();
			});
			const FJsonDoc Read{{"ids", Ids}, {"fields", {"parent_id"}}};
			const FJsonDoc Few{{"ids", {Ids.at(0), Ids.at(1)}}, {"fields", {"parent_id"}}};
			const FJsonDoc Grouped{{"groupby", {"parent_id", "seen"}}, {"domain", {{"id", "in", Ids}}}};
			CHECK_EQ(World.Ask("read", Read).Status, 200);
			CHECK_EQ(World.Ask("read_group", Grouped).Body.at("groups").size(), size_t{30});
			Host::SetMemoryLimit(1);
			const FRemote Refused = World.Ask("read", Read);
			CHECK(Refused.Status == 422 && Has(Refused.Error(), "more than 1 " + TooLarge));
			CHECK_EQ(World.Ask("read", Few).Status, 200);
			CHECK(Has(World.Ask("read_group", Grouped).Error(), TooLarge));
			// A letter that is written out as six counts for what it becomes.
			const st_id Plain = FLimitWorld::Make(1, std::string(100000, 'x')).at(0);
			const st_id Signs = FLimitWorld::Make(1, std::string(100000, '\x01')).at(0);
			CHECK_EQ(World.Ask("read", Notes({Plain})).Status, 200);
			CHECK(Has(World.Ask("read", Notes({Signs})).Error(), TooLarge));
			// A document counts for what reading it makes of it, before it is read, though it goes out as less.
			Host::SetMemoryLimit(0);
			const auto Document = [&](size_t Numbers)
			{
				CHECK_EQ(World.Ask("write", {{"ids", {Plain}}, {"values", {{"plan", std::vector<int>(Numbers, 0)}}}}).Status, 200);
				Host::SetMemoryLimit(1);
				const FRemote Got = World.Ask("read", {{"ids", {Plain}}, {"fields", {"plan"}}});
				Host::SetMemoryLimit(0);
				return Got;
			};
			CHECK_EQ(Document(1000).Body.at("records").at(0).at("plan").size(), size_t{1000});
			CHECK(Has(Document(20000).Error(), TooLarge));
		});

		Run("limits: a search names linked records a thousand times at the most, and any other condition as often as before", []
		{
			const FLimitWorld World;
			AsSystem([](FEnv& Env)
			{
				Core::FEnv* const Mine = Core::Owner(Env.Raw());
				// What storage is asked for the same condition so many times over, all of which must hold.
				const auto Asked = [&](const char* Model, const FDomain& One, uint32_t Times)
				{
					const std::vector<st_term> Terms(Times, *One.Raw().terms);
					const st_domain Often{.terms = Terms.data(), .n = Times, .limit = 0, .offset = 0, .norder = 0, .order = nullptr};
					return Core::SearchTerms(Mine, Mine->ModelRegistry->Get(Core::FindPermanentName(Model)), Often).size();
				};
				const FDomain ByList{{.Field = "friend_ids", .OperatorCode = ST_EQ, .Value = false}};
				const FDomain ByLink{{.Field = "parent_id.name", .OperatorCode = ST_EQ, .Value = "one"}};
				const FDomain ByParent{{.Field = "email", .OperatorCode = ST_EQ, .Value = "one"}};
				for (const auto& [Model, One] : {std::pair{"t.node", &ByList}, std::pair{"t.node", &ByLink}, std::pair{"res.users", &ByParent}}) // a user's address stands with their contact
				{
					CHECK(Asked(Model, *One, 1000) >= 1000);
					CHECK(Asked(Model, *One, 1000) >= 1000); // each search counts its own
					CHECK_ERROR("at most 1000 conditions on linked records", Asked(Model, *One, 1001));
				}
				const FDomain ByTwoLinks{{.Field = "parent_id.parent_id.name", .OperatorCode = ST_EQ, .Value = "one"}}; // each of them counts
				CHECK(Asked("t.node", ByTwoLinks, 500) >= 500);
				CHECK_ERROR("at most 1000 conditions on linked records", Asked("t.node", ByTwoLinks, 501));
				CHECK(Asked("t.node", FDomain{{"name", ST_EQ, "one"}}, 1001) >= 1001);
				CHECK(Asked("t.node", FDomain{{"parent_id", ST_NE, 1}}, 1001) >= 1001); // a link the record keeps itself is a number like any other
			});
		});

		Run("limits: the answers of a batch count together, and what a call could not have is free for the next", []
		{
			const FLimitWorld World;
			const FLimitsRestored Restored;
			const std::vector<st_id> Ids = FLimitWorld::Make(5, std::string(100000, 'x'));
			const std::pair<std::string, FJsonDoc> One{"read", Notes({Ids.at(0)})};
			const std::pair<std::string, FJsonDoc> Two{"read", Notes({Ids.at(0), Ids.at(1)})};
			const std::pair<std::string, FJsonDoc> All{"read", Notes(Ids)};
			const std::pair<std::string, FJsonDoc> Count{"count", FJsonDoc(FJsonDoc::value_t::object)};
			const auto Failed = [](const FJsonDoc& Replies)
			{ return std::ranges::count_if(Replies, [](const FJsonDoc& Reply)
			  { return Has(ErrorOf(Reply), TooLarge); }); };
			// Small answers are held until the last is done; a long one is put by as soon as it is there, and counts no more.
			const st_id Short = FLimitWorld::Make(1, std::string(14000, 'x')).at(0);
			const std::vector Forty(40, std::pair<std::string, FJsonDoc>{"read", Notes({Short})});
			const std::vector Ten(10, One);
			CHECK_EQ(Failed(World.Batch(Forty)), 0);
			Host::SetMemoryLimit(1);
			const FJsonDoc Replies = World.Batch(Forty);
			CHECK(Replies.size() == 40 && Replies[0].contains("result") && Failed(Replies) > 10 && Failed(Replies) < 40);
			CHECK_EQ(Failed(World.Batch(Ten)), 0);
			const FJsonDoc Again = World.Batch({All, Two, Count});
			CHECK(Has(ErrorOf(Again[0]), TooLarge) && Again[1].contains("result") && Again[2].contains("result"));
			// All or nothing: nobody gets anything, and one that is done again after a clash counts from the beginning.
			CHECK_EQ(World.Batch(Forty, "/api/rpc/atomic")[0].contains("result"), false);
			GClashes = 2;
			const FJsonDoc AfterClash = World.Batch({Two, {"call/clash", FJsonDoc(FJsonDoc::value_t::object)}}, "/api/rpc/atomic");
			CHECK(GClashes < 0 && AfterClash[0].contains("result") && AfterClash[1].contains("result"));
		});

		Run("limits: calls that are kept together go on by the rights there are when each begins, whichever server took some away (602)", []
		{
			const FLimitWorld World;
			if (Program().Postgres.empty())
			{ // the store in memory is this process's alone: there is no other server
				Skip("nobody else can change what this process keeps in memory");
				return;
			}
			const auto Call = [](int Id, const char* Method)
			{ return FJsonDoc{{"jsonrpc", "2.0"}, {"id", Id}, {"method", Method}, {"params", FJsonDoc::object()}}; };
			const auto Sent = [&](const FJsonDoc& Calls)
			{ return AskAs(LogIn("sal", SalPw), "POST", "/api/rpc/atomic", Calls).Body; };
			CHECK(Sent({Call(1, "t.node.count"), Call(2, "t.node.count")})[1].contains("result"));
			const FJsonDoc After = Sent({Call(1, "t.node.count"), Call(2, "t.node.lose_roles"), Call(3, "t.node.count")});
			CHECK(Has(ErrorOf(After[0]), "call 3 of this batch failed"));
			CHECK_EQ(After[2].contains("result"), false);
		});

		Run("limits: a list longer than a piece counts a piece at a time", []
		{
			const FLimitWorld World;
			const FLimitsRestored Restored;
			AsSystem([](FEnv& Env)
			{
				std::vector<FVals> Rows;
				Rows.reserve(2500);
				for (int Index = 0; Index < 2500; ++Index)
				{
					Rows.push_back(Env.Vals({{"name", "piece"}, {"note", Env.Hold(std::string(2000, 'x'))}}));
				}
				(void)Env["t.node"].CreateMany(Rows);
				Env.Commit();
			});
			Host::SetMemoryLimit(9); // a piece counts six and more, all of it fifteen and more
			const FJsonDoc Pieces{{"domain", {{"name", "=", "piece"}}}, {"limit", 0}, {"fields", {"note"}}};
			CHECK_EQ(World.Ask("search", Pieces).Body.at("records").size(), size_t{2500});
		});

		Run("limits: values that wait to be worked out count toward what the work may hold, and are refused before they are noted", []
		{
			const FLimitWorld World;
			const FLimitsRestored Restored;
			const st_id Few = FLimitWorld::Make(1, "").at(0);
			const st_id Many = FLimitWorld::Make(1, "").at(0);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Nodes = Env["t.node"];
				for (const auto& [Parent, Count] : {std::pair{Few, size_t{10}}, std::pair{Many, size_t{8000}}})
				{
					(void)Nodes.CreateMany(std::vector<FVals>(Count, Env.Vals({{"name", "below"}, {"parent_id", FValue::Ref(Parent)}})));
				}
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				const Core::FEnv& Mine = RequirePointed(Core::Owner(Env.Raw()));
				const auto Rename = [&](st_id Parent) // the name of a parent is kept with every record below it
				{ Base::Write(Env["t.node"].Browse({Parent}), Env.Vals({{"name", "another"}})); };
				constexpr size_t OfAll = size_t{8000} * 48;
				const size_t Before = Mine.MemoryUsed();
				Rename(Many);
				CHECK(Mine.MemoryUsed() >= Before + OfAll);
				Env.Rollback();
				Core::GMemoryLimit = Mine.MemoryUsed() + OfAll - 4000;
				Rename(Few);
				CHECK_ERROR("a batch at a time", Rename(Many));
				Core::GMemoryLimit = 0;
				Env.Rollback();
			});
		});

		Run("limits: what reading a request makes of it counts before it is read", []
		{
			const FLimitWorld World;
			const FLimitsRestored Restored;
			Host::SetMemoryLimit(1);
			CHECK_EQ(AskAs(World.Admin, "POST", "/api/models/t.node/count", FJsonDoc::object()).Status, 200);
			std::string Many = "{\"ids\":[1";
			for (int Index = 0; Index < 20000; ++Index)
			{
				Many += ",1";
			}
			const Server::FReply Refused = Server::Handle("POST", "/api/models/t.node/read", Many + "]}", World.Admin);
			CHECK(Refused.Status == 413 && Has(Refused.Body, TooLargeToRead));
			const Server::FReply Rpc = Server::Handle("POST", "/api/rpc", R"({"jsonrpc":"2.0","id":1,"method":"t.node.read","params":)" + Many + "]}}", World.Admin);
			CHECK(Rpc.Status == 413 && Has(Rpc.Body, TooLargeToRead));
			// Whoever reads the body, and whoever sent it: a route added tomorrow is asked as well (840).
			int Asked = 0;
			std::string Uncounted;
			for (const std::string& Path : Server::Paths())
			{
				if (Path.starts_with("/api/files"))
				{
					continue; // bytes, of which nothing is made
				}
				for (const Server::FHeaders& Who : {World.Admin, Server::FHeaders()})
				{
					const Server::FReply Out = Server::Handle("POST", Path, Many + "]}", Who);
					Uncounted += Out.Status == 413 && Has(Out.Body, TooLargeToRead) ? "" : Path + " " + std::to_string(Out.Status) + "; ";
					++Asked;
				}
			}
			CHECK_EQ(Uncounted, "");
			CHECK(Asked > 100);
		});
	}

	// Memory nobody counts is on the account of the work all the same (src/basics/HeldMemory.h).
	void UncountedTests()
	{
		Run("limits: work that takes too much memory where nobody counts it is refused in words, and the next has what it needs", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FLimitWorld World;
			const FLimitsRestored Restored;
			const FJsonDoc Nothing = FJsonDoc::object();
			GHoarded = 25 * Megabyte; // more than it may take, and not so much that small blocks are refused before it asks the database
			for (const bool bAtOnce : {false, true})
			{
				bHoardedAtOnce = bAtOnce;
				CHECK_EQ(World.Ask("call/hoard", Nothing).Status, 200);
				Host::SetMemoryLimit(1);
				const FRemote Refused = World.Ask("call/hoard", Nothing);
				CHECK_EQ(Refused.Status, 422);
				CHECK_EQ(Refused.Error(), Core::TooMuchHeld);
				for (const char* Path : {"/api/rpc", "/api/rpc/atomic"})
				{
					const FJsonDoc Replies = World.Batch({{"count", Nothing}, {"call/hoard", Nothing}, {"count", Nothing}}, Path);
					CHECK_EQ(ErrorOf(Replies[1]), Core::TooMuchHeld);
				}
				CHECK_EQ(World.Ask("count", Nothing).Status, 200);
				Host::SetMemoryLimit(0);
				const size_t Before = Core::FMemoryShare::AllHeld();
				Core::GWholeMemoryLimit = Before + (10 * Megabyte);
				const FRemote Busy = World.Ask("call/hoard", Nothing);
				CHECK(Busy.Status == 503 && Busy.Error() == Core::NoMemoryNow);
				Core::GWholeMemoryLimit = 0;
				CHECK_EQ(Core::FMemoryShare::AllHeld(), Before);
			}
		});

		Run("limits: an app that is given no memory for a text it holds, as its work has too much, is told why", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FLimitWorld World;
			const FLimitsRestored Restored;
			GHoarded = 25 * Megabyte;
			bHoardedAtOnce = false;
			bHoardHoldsText = true;
			CHECK_EQ(World.Ask("call/hoard", FJsonDoc::object()).Status, 200);
			Host::SetMemoryLimit(1);
			const FRemote Refused = World.Ask("call/hoard", FJsonDoc::object());
			bHoardHoldsText = false;
			CHECK_EQ(Refused.Status, 422); // the app itself says only that it was given none, which is a fault (500)
			CHECK_EQ(Refused.Error(), Core::TooMuchHeld);
		});

		Run("limits: a background job that takes too much memory where nobody counts it fails, and says why", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FLimitWorld World;
			const FLimitsRestored Restored;
			GHoarded = 25 * Megabyte; // more than it may take, and not so much that small blocks are refused before it asks the database
			bHoardedAtOnce = false;
			AsSystem([](FEnv& Env)
			{
				Base::Later(Env["t.node"], "hoard", "Hoards");
				Env.Commit();
			});
			Host::SetMemoryLimit(1);
			std::string Problems;
			Host::RunDueJobs(Problems);
			CHECK(Has(Problems, Core::TooMuchHeld));
		});
	}

	void WholeServerTests()
	{
		Run("limits: all requests together hold no more than the server may, one too many comes again, and all is given back", []
		{
			const FLimitWorld World;
			const FLimitsRestored Restored;
			const std::vector<st_id> Ids = FLimitWorld::Make(10, std::string(100000, 'x'));
			const size_t Before = Core::FMemoryShare::AllHeld();
			CHECK_EQ(World.Ask("read", Notes(Ids)).Status, 200);
			CHECK_EQ(Core::FMemoryShare::AllHeld(), Before);
			Core::FMemoryShare Others;
			Core::GWholeMemoryLimit = Before + (100 * Megabyte);
			Others.Hold(99 * Megabyte);
			const FRemote Busy = World.Ask("read", Notes(Ids));
			CHECK(Busy.Status == 503 && Busy.Error() == Core::NoMemoryNow && Busy.Body["error"]["name"] == "busy");
			Others.Hold(50 * Megabyte);
			CHECK_EQ(World.Ask("read", Notes(Ids)).Status, 200);
			CHECK_EQ(Core::FMemoryShare::AllHeld(), Before + (50 * Megabyte));
		});

		Run("limits: an answer counts until its reader has it, and one the server has no room for says so", []
		{
			struct FLarge : Server::IAnswers
			{
				FLarge() = default;
				FLarge(const FLarge&) = delete;
				FLarge& operator=(const FLarge&) = delete;
				FLarge(FLarge&&) = delete;
				FLarge& operator=(FLarge&&) = delete;
				~FLarge() override = default;

				size_t Bytes = 0;
				std::atomic<int> Asked{0};
				bool IsThere(const Server::FHeaders& /*In*/) noexcept override
				{
					return true;
				}
				bool IsKnown(const std::string& /*Path*/, const Server::FHeaders& /*In*/) noexcept override
				{
					return true;
				}
				std::optional<Server::FReply> RefuseForm(const std::string& /*Path*/, const Server::FHeaders& /*In*/, uint64_t /*Length*/) noexcept override
				{
					return std::nullopt;
				}
				int64_t WhoSends(const std::string& /*Path*/, const Server::FHeaders& /*In*/) noexcept override
				{
					return 0;
				}
				Server::FReply Answer(const std::string& /*Method*/, const std::string& /*Path*/, const std::string& /*Body*/, const Server::FHeaders& /*In*/) override
				{
					++Asked;
					Server::FReply Out;
					Out.Body = std::string(Bytes, 'x');
					return Out;
				}
			};
			const FLimitsRestored Restored;
			const auto Answers = std::make_shared<FLarge>();
			Server::FServer Http;
			Http.AnswerWith(Answers);
			std::string ErrorText;
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			const size_t Before = Core::FMemoryShare::AllHeld();
			const auto Ask = [&](const char* Method)
			{ return Server::Request("127.0.0.1", Http.Port(), Method, "/api/x", std::string_view(Method).starts_with('P') ? "{}" : "", {}); };
			// Far more than a connection holds by itself: when the first of it is read, the rest is still the server's.
			Answers->Bytes = 32 * Megabyte;
			Network::FConnection Slow(Network::FServerAddress{.Host = "127.0.0.1", .Port = Http.Port(), .Safety = Network::ESafety::None, .Patience = std::chrono::minutes(5), .Rule = Network::OperatorsOwnRule()});
			Slow.Write("GET /api/x HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
			CHECK(Has(Slow.ReadLine(), "200"));
			CHECK(Core::FMemoryShare::AllHeld() >= Before + Answers->Bytes);
			while (!Slow.ReadLine().empty())
			{
			}
			CHECK_EQ(Slow.ReadBytes(Answers->Bytes).size(), Answers->Bytes);
			const auto HoldsOnly = [](size_t Held) // an answer is let go a moment after its reader has the last of it
			{ return Becomes([Held]() noexcept
			  { return Core::FMemoryShare::AllHeld() == Held; }); };
			CHECK(HoldsOnly(Before));
			// No room for a large one, which is not "come again" (503): what it answers is done, and would be done twice. A small
			// one goes out all the same.
			Core::GWholeMemoryLimit = Before + Megabyte;
			const Server::FReply Refused = Ask("POST");
			CHECK(Refused.Status == 507 && Has(Refused.Body, "What was changed is kept") && !Has(Refused.Body, "busy") && Refused.Header("Retry-After").empty());
			CHECK(HoldsOnly(Before));
			Core::FMemoryShare Others;
			Others.Keep(Megabyte - 1000);
			const size_t Nearly = Core::FMemoryShare::AllHeld();
			Answers->Bytes = 60000;
			CHECK(Ask("GET").Status == 200 && HoldsOnly(Nearly) && Ask("POST").Status == 200 && HoldsOnly(Nearly));
			// Full: nothing is begun.
			Others.Keep(Megabyte);
			const int Asked = Answers->Asked;
			CHECK(Ask("GET").Status == 503 && Has(Ask("POST").Body, Core::NoMemoryNow));
			CHECK_EQ(Answers->Asked.load(), Asked);
		});

		Run("limits: a whole request lasts as long as it may, all its calls together", []
		{
			const FLimitWorld World;
			const FLimitsRestored Restored;
			const std::vector<std::pair<std::string, FJsonDoc>> Calls{{"call/nap", FJsonDoc(FJsonDoc::value_t::object)}, {"count", FJsonDoc(FJsonDoc::value_t::object)}};
			CHECK(World.Batch(Calls)[1].contains("result"));
			Core::GWholeRequestSeconds = 1;
			CHECK(Has(ErrorOf(World.Batch(Calls)[1]), "limit_time_request"));
			CHECK_EQ(World.Ask("count", FJsonDoc::object()).Status, 200); // the next request has its own time
		});

		Run("limits: an all-or-nothing batch lasts as long as it may, nothing of a longer one is kept, and no other request is asked (511)", []
		{
			const FLimitWorld World;
			const FLimitsRestored Restored;
			const FJsonDoc Values{{"values", {{"name", "kept?"}}}};
			const FJsonDoc Kept{{"domain", {{"name", "=", "kept?"}}}};
			const std::vector<std::pair<std::string, FJsonDoc>> Calls{{"create", Values}, {"call/nap", FJsonDoc(FJsonDoc::value_t::object)}, {"count", FJsonDoc(FJsonDoc::value_t::object)}};
			Core::GBatchSeconds = 1;
			const FJsonDoc Stopped = World.Batch(Calls, "/api/rpc/atomic");
			CHECK(Has(ErrorOf(Stopped[2]), "limit_time_batch") && Has(ErrorOf(Stopped[0]), "not kept"));
			CHECK_EQ(World.Ask("count", Kept).Body.at("count"), 0);
			CHECK(World.Batch(Calls)[2].contains("result")); // each of these is kept by itself
			CHECK_EQ(World.Ask("count", Kept).Body.at("count"), 1);
			Core::GBatchSeconds = 86400;
			CHECK(World.Batch(Calls, "/api/rpc/atomic")[2].contains("result"));
			CHECK_EQ(World.Ask("count", Kept).Body.at("count"), 2);
		});
	}

	// Every way to storage counts what it is about to write: `Exactly` bytes may be written, one less may not.
	void WrittenTests()
	{
		Run("limits: whatever writes counts its rows and the texts in each before they are sent", []
		{
			const FLimitWorld World;
			const std::string Note(1000, 'x');
			const std::vector<st_id> Ids = FLimitWorld::Make(10, "");
			const st_id Root = FLimitWorld::Make(1, "").at(0);
			const st_id Top = FLimitWorld::Make(1, "").at(0);
			FLimitWorld::Make(10, "", Root);
			const auto IsRefused = [&](size_t Most, const std::function<void(FEnv&)>& Does)
			{
				const Core::FWorkMeasure Measure;
				Core::FWorkMeasure::MayWrite(Most, "no more than that");
				const Host::FEnvPtr Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				try
				{
					Does(Env);
					Env.Commit();
					return false;
				}
				catch (const FError& Refused)
				{
					CHECK_EQ(std::string(Refused.what()), "no more than that");
					return true;
				}
			};
			const auto Refuses = [&](const char* What, size_t Too, size_t Enough, const std::function<void(FEnv&)>& Does)
			{
				CHECK_EQ(std::string(IsRefused(Too, Does) ? "" : What), "");
				CHECK_EQ(std::string(IsRefused(Enough, Does) ? What : ""), "");
			};
			constexpr size_t Row = 200;
			const auto Ten = [&](FEnv& Env)
			{ return Env["t.node"].Browse(Ids); };
			Refuses("a write", (10 * (Row + 1000)) - 1, 10 * (Row + 1000), [&](FEnv& Env)
			{ Base::Write(Ten(Env), Env.Vals({{"note", Note}})); });
			Refuses("a new record", Row + 1000 - 1, (10 * Row) + 1000, [&](FEnv& Env)
			{ Base::Create(Env["t.node"], Env.Vals({{"note", Note}})); });
			Refuses("a field with an inverse", (10 * (Row + 1000)) - 1, 30 * (Row + 1000), [&](FEnv& Env)
			{ Base::Write(Ten(Env), Env.Vals({{"shown", Note}})); });
			Refuses("values worked out", 10 * (Row + 1000), 13 * (Row + 1000), [&](FEnv& Env)
			{ Base::Write(Env["t.node"].Browse({Root}), Env.Vals({{"name", Note + std::to_string(Env.Uid())}})); });
			Refuses("links", (10 * Row) - 1, 13 * Row, [&](FEnv& Env)
			{ Base::Write(Env["t.node"].Browse({Top}), Env.Vals({{"friend_ids", FValue::Ids(Ids)}})); });
			Refuses("amounts added", (10 * Row) - 1, 10 * Row, [&](FEnv& Env)
			{ Ten(Env).AddTo("amount", std::vector<double>(10, 1.5)); });
			Refuses("one added", Row - 1, 4 * Row, [&](FEnv& Env)
			{ Env["t.node"].Browse({Top}).Increment("seen"); });
			Refuses("a moved tree", 11 * Row, 20 * Row, [&](FEnv& Env)
			{ Base::Write(Env["t.node"].Browse({Root}), Env.Vals({{"parent_id", FValue::Ref(Top)}})); });
		});
	}

	void DemoTests()
	{
		Run("public demo: one request writes 4 MB at the most, however short it is, all its calls together", []
		{
			const FOwnDatabase Own;
			const FLimitWorld World;
			const FLimitsRestored Restored;
			const std::vector<st_id> Ids = FLimitWorld::Make(50, "");
			const auto Write = [&](size_t Count)
			{ return FJsonDoc{{"ids", std::vector<st_id>(Ids.begin(), Ids.begin() + NumberAs<std::ptrdiff_t>(Count))}, {"values", {{"note", std::string(100000, 'x')}}}}; };
			const std::string TooMuch = "writes no more than 4 MB at once";
			CHECK_EQ(World.Ask("write", Write(50)).Status, 200);
			Core::GPublicDemo = true;
			Server::LimitDemoDisk(1024 * 1024);
			CHECK(Has(World.Ask("write", Write(50)).Error(), TooMuch));
			CHECK_EQ(World.Ask("write", Write(30)).Status, 200);
			const FJsonDoc Both = World.Batch({{"write", Write(30)}, {"write", Write(30)}});
			CHECK(Both[0].contains("result") && Has(ErrorOf(Both[1]), TooMuch));
			CHECK(Has(World.Ask("copy", {{"ids", Ids}}).Error(), TooMuch) || World.Ask("copy", {{"ids", Ids}}).Status >= 400);
		});

		Run("public demo: a tree of an app's records may be changed, and one that keeps a key as well may not", []
		{
			const FOwnDatabase Own;
			const FLimitWorld World;
			const FLimitsRestored Restored;
			const FJsonDoc New{{"values", {{"name", "new"}}}};
			Core::GPublicDemo = true;
			Server::LimitDemoDisk(1024 * 1024);
			CHECK_EQ(World.Ask("create", New).Error(), std::string());
			CHECK(Has(On(World.Admin, "t.sealed", "create", New).Error(), "switched off here"));
		});

		Run("public demo: when its part of the disk is full, records are read and deleted and nothing new is written", []
		{
			const FOwnDatabase Own;
			const FLimitWorld World;
			const FLimitsRestored Restored;
			const st_id One = FLimitWorld::Make(1, "").at(0);
			constexpr int Large = 1000; // megabytes, far more than what this test adds to its database
			int64_t Database = 0;
			AsSystem([&](FEnv& Env)
			{
				Database = Core::Owner(Env.Raw())->Store().BytesOnDisk();
				// Its size is what is said of it: no such file is kept.
				Core::NoteBytesStored(Core::Owner(Env.Raw()), "none"); // else a row that names them is refused
				Base::Create(Env["ir.attachment"], Env.Vals({{"name", "large"}, {"file_size", int64_t{Large} * 1024 * 1024}, {"store_key", "none"}}));
				Env.Commit();
			});
			CHECK_EQ(Database > 1000000, OnPostgres());
			const int Megabytes = NumberAs<int>(Database / (int64_t{1024} * 1024));
			const FJsonDoc New{{"values", {{"name", "new"}}}};
			Server::LimitDemoDisk(1);
			CHECK_EQ(World.Ask("create", New).Status, 200); // this is no demo yet
			Core::GPublicDemo = true;
			Server::LimitDemoDisk(Megabytes + (Large / 2));
			const std::string Full = "no room for anything new";
			CHECK(Has(World.Ask("create", New).Error(), Full) && Has(World.Ask("write", {{"ids", {One}}, {"values", {{"name", "x"}}}}).Error(), Full));
			CHECK_EQ(World.Ask("read", {{"ids", {One}}, {"fields", {"name"}}}).Status, 200);
			CHECK(!LogIn("admin", AdminPw).empty());
			CHECK_EQ(World.Ask("unlink", {{"ids", {One}}}).Error(), "");
			Server::LimitDemoDisk(Megabytes + (Large / 2 * 3));
			CHECK_EQ(World.Ask("create", New).Status, 200);
			if (OnPostgres())
			{ // the database's own size counts, too
				Server::LimitDemoDisk(1);
				CHECK(Has(World.Ask("create", New).Error(), Full));
			}
		});

		Run("public demo: the files made for all visitors together take a quarter of its disk at the most", []
		{
			const FOwnDatabase Own;
			const FLimitWorld World;
			const FLimitsRestored Restored;
			const FKeptFiles Kept;
			constexpr int Large = 100000; // megabytes, far more than the database, which counts as well
			{                             // somebody else's
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Nia);
				const FEnv Env = FEnv(Handle.get()).Sudo();
				Env.SetSetting("unsaved_files_mb", int64_t{1024} * 1024); // what one person may have is not asked here
				Core::NoteBytesStored(Core::Owner(Env.Raw()), "none");    // else a row that names them is refused
				Base::Create(Env["ir.attachment"], Env.Vals({{"name", "large"}, {"file_size", int64_t{Large} * 1024 * 1024}, {"store_key", "none"}}));
				Env.Commit();
			}
			const auto Export = [&]
			{ return World.Ask("export", {{"ids", FJsonDoc::array()}, {"fields", {"name"}}, {"later", "Export of Nodes"}}); };
			CHECK_EQ(Export().Error(), "");
			Core::GPublicDemo = true;
			Server::LimitDemoDisk(4 * Large);
			CHECK_EQ(Export().Error(), ""); // as much as they may
			Server::LimitDemoDisk((4 * Large) - 4);
			CHECK_EQ(Export().Status, 429);
		});
	}

	void ServerLimitTestsEach()
	{
		AnswerTests();
		UncountedTests();
		WholeServerTests();
		WrittenTests();
		DemoTests();
	}
} // namespace

extern const FArea ServerLimitTests;
constinit const FArea ServerLimitTests("limits", {&AppTlimit}, ServerLimitTestsEach);
