// A route that changes the classes of the database (FApp::RouteThatChangesClasses, src/server/ServerClassRoutes.cpp): what it
// publishes is there at once and filled, or nothing at all has happened; who finds it; how often it may be tried; and the same
// done by a background job.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "access/AgentLimits.h"
#include "basics/WithoutThrowing.h"
#include "login/Auth.h"
#include "mounting/ClassesChange.h"
#include "mounting/ClassesTries.h"
#include "mounting/Runtime.h"
#include "records/ClassesAlone.h"
#include "records/Database.h"
#include "server/Gate.h"
#include "server/ServerAppRoutes.h"
#include "worlds/LoginWorld.h"
#include "worlds/OtherServer.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <latch>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

using namespace Strata;

namespace
{
	std::atomic<bool> GSlowBegan{false}; // the slow request is under way
	std::atomic<int> GBefore{0};         // how often Before ran

	// What the request's body asks for: one word, which is the field's name too.
	bool Asks(const FRouteRequest& Request, const char* Word) noexcept
	{
		return Has(Request.Body, Word);
	}

	void WriteDeclared(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		++GBefore;
		std::string Name = "x_size";
		for (const char* const Word : {"misfit", "unread"})
		{
			if (Asks(Request, Word))
			{
				Name = "x_" + std::string(Word);
			}
		}
		Base::Create(Env["t.publish"], Env.Vals({{"name", Name}}));
		if (Asks(Request, "saves"))
		{
			Env.Commit();
		}
		Reply.Status = Asks(Request, "refused before") ? 400 : 200;
		Reply.Body = R"({"said": "before"})";
	}

	void WorkWithIt(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		int64_t Sum = 0;
		for (const FRecordset&& One : Base::Search(Env["t.publish.thing"], {}))
		{
			Sum += One.Get("x_size").AsInt();
		}
		Base::Create(Env["t.publish.thing"], Env.Vals({{"name", "made after"}, {"x_size", 1}}));
		if (Asks(Request, "throws"))
		{
			throw FError("it lost its way");
		}
		Reply.Status = Asks(Request, "refused after") ? 409 : 200;
		Reply.Body = R"({"said": "after", "sum": )" + std::to_string(Sum) + "}";
	}
} // namespace

STRATA_STATIC_APP(AppTpublishes, "tpublishes", "1.0", "")
{
	App.Model("t.publish").Field("name", Char());
	App.Model("t.publish.thing").Field("name", Char());
	App.DeclareFromRecords([](FEnv Env, FDeclaring& Made)
	{
		for (const FRecordset&& Row : Base::Search(Env["t.publish"], {}))
		{
			const std::string Name(Row.Get("name").AsStr());
			if (Name == "x_unread")
			{
				throw FError("this row says nothing");
			}
			FModelBuilder Thing = Made.Extend("t.publish.thing");
			if (Name == "x_misfit")
			{
				Thing.Field(Name, Many2one("t.nowhere"));
			}
			else
			{
				Thing.Field(Name, Integer().Default(int64_t{7}));
			}
		}
	});
	const auto Before = [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ WriteDeclared(Env, Request, Reply); };
	const auto After = [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ WorkWithIt(Env, Request, Reply); };
	App.RouteThatChangesClasses("/api/tpublish", Before, After);
	App.RouteThatChangesClasses("/api/tpublishonly", Before);
	App.Route("/api/tlater", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		Env.ChangeClassesAfterThis("/api/tpublish", Request.Body);
		Reply.Status = 200;
		Reply.Body = "{}";
	});
	// Ends once somebody waits for it to end.
	App.Route("/api/tslow", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& /*Request*/, FRouteReply& Reply)
	{
		const int64_t Things = Base::SearchCount(Env["t.publish.thing"], {});
		GSlowBegan = true;
		const bool bWaitedFor = Becomes([]
		{ return Server::IsChangeWaiting(); });
		Reply.Status = bWaitedFor && Base::SearchCount(Env["t.publish.thing"], {}) == Things ? 200 : 500;
		Reply.Body = "{}";
	});
}

namespace
{
	// The app, two things, an administrator, and somebody who is none. Nothing ends because the computer is busy, and nobody
	// waits from one try to the next.
	struct FPublishWorld
	{
		static constexpr int Long = 600000;
		Server::FHeaders AsAdmin{}, AsSomebody{};

		FPublishWorld() noexcept(false)
		{
			GBefore = 0;
			GSlowBegan = false;
			Core::ClassesTryLimits().Pause = 0;
			Core::ClassesChangeLimits().Patience = Long;
			Core::ClassesChangeLimits().TimeOfRequest = Long;
			Core::GClassesAlonePatienceMs = Long;
			Begin({"tpublishes"});
			AsSystem([](FEnv& Env)
			{
				Base::Create(Env["t.publish.thing"], Env.Vals({{"name", "one"}}));
				Base::Create(Env["t.publish.thing"], Env.Vals({{"name", "two"}}));
				Base::Create(Env["res.users"], Env.Vals({{"name", "nia"}, {"login", "nia"}, {"password", NiaPw}}));
				Env.Commit();
			});
			AsAdmin = AdminHeaders();
			AsSomebody = MustLogIn("nia", NiaPw);
		}
		~FPublishWorld()
		{
			Core::ClassesTryLimits().Pause = 5000;
			Core::ClassesTryLimits().MostInHour = 60;
			Core::ClassesChangeLimits().Patience = 5000;
			Core::ClassesChangeLimits().TimeOfRequest = 60000;
			Core::ClassesChangeLimits().ValuesOfRequest = 20000;
			Core::GClassesAlonePatienceMs = 5000;
		}
		FPublishWorld(const FPublishWorld&) = delete;
		FPublishWorld& operator=(const FPublishWorld&) = delete;
		FPublishWorld(FPublishWorld&&) = delete;
		FPublishWorld& operator=(FPublishWorld&&) = delete;

		[[nodiscard]] FRemote Publish(const std::string& What, const char* Path = "/api/tpublish") const
		{
			return AskAs(AsAdmin, "POST", Path, FJsonDoc{{"do", What}});
		}
		static bool IsThere()
		{
			const Core::FModelClass* const Thing = Core::TheRuntime().OwningDatabase().ModelRegistry->Get(Core::FindPermanentName("t.publish.thing"));
			return Thing != nullptr && Thing->FieldNamed(Core::FindPermanentName("x_size")) != nullptr;
		}
		// The rows there are, and what says which classes: what has to be as it was.
		static std::string All()
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{ Out = std::to_string(Base::SearchCount(Env["t.publish"], {})) + " declared, " + std::to_string(Base::SearchCount(Env["t.publish.thing"], {})) + " things, "; });
			return Out + WhatIsStored();
		}
	};

	void EachThatIsPublished()
	{
		Run("publish: the field is there, filled and described, in the same answer; a request that began before ends well, and open screens are told", []
		{
			const FPublishWorld World;
			const FRemote First = AskAs(World.AsAdmin, "GET", "/api");
			const std::string Mark = First.Text("screens");
			const int64_t Number = ClassesNumberHere();
			int Slow = 0;
			std::thread Other([&]
			{ Slow = AskAs(World.AsAdmin, "GET", "/api/tslow").Status; });
			CHECK(Becomes([]
			{ return GSlowBegan.load(); }));
			const FRemote Got = World.Publish("fits");
			Other.join();
			CHECK_EQ(Slow, 200);
			CHECK_EQ(Got.Status, 200);
			CHECK_EQ(Got.Text("said"), "after");
			CHECK_EQ(Got.Body.value("sum", 0), 14);
			CHECK_EQ(GBefore.load(), 2); // the rehearsal, and once for good
			CHECK(FPublishWorld::IsThere());
			CHECK(ClassesNumberHere() != Number);
			AsSystem([](FEnv& Env)
			{
				CHECK_EQ(Base::SearchCount(Env["t.publish"], {}), 1);
				CHECK_EQ(Base::SearchCount(Env["t.publish.thing"], {}), 3);
				CHECK_EQ(Base::SearchCount(Env["t.publish.thing"], FDomain{{.Field = "x_size", .OperatorCode = ST_EQ, .Value = 7}}), 2);
			});
			CHECK(Has(WhatIsStored(), ".x_size of tpublishes"));
			const FRemote Live = AskAs(World.AsAdmin, "POST", "/api/live", FJsonDoc{{"screens", Mark}});
			CHECK_EQ(Live.Body.value("screens_new", false), true);
			const FRemote Again = AskAs(World.AsAdmin, "POST", "/api/live", FJsonDoc{{"screens", Live.Text("screens")}});
			CHECK_EQ(Again.Body.value("screens_new", true), false);
			CHECK_EQ(AskAs(World.AsSomebody, "POST", "/api/models/t.publish.thing/search", FJsonDoc::object()).Status, 404); // no access row, so it is not there for them
		});
		Run("publish: without an After what Before says is the answer", []
		{
			const FPublishWorld World;
			CHECK_EQ(World.Publish("fits", "/api/tpublishonly").Text("said"), "before");
			CHECK(FPublishWorld::IsThere());
		});
	}

	void EachThatIsRefused()
	{
		Run("publish: what is refused, does not fit, breaks or would save half changes nothing at all, and the next one succeeds", []
		{
			const FPublishWorld World;
			const std::string Before = FPublishWorld::All();
			const auto Classes = Core::TheRuntime().OwningDatabase().ModelRegistry;
			const auto Refused = [&](const char* What, int Status, const char* Words)
			{
				const FRemote Got = World.Publish(What);
				CHECK_EQ(Got.Status, Status);
				CHECK(Has(Got.Body.dump(), Words));
				CHECK_EQ(FPublishWorld::All(), Before);
				CHECK(Core::TheRuntime().OwningDatabase().ModelRegistry == Classes);
			};
			Refused("refused before", 400, "before");
			Refused("misfit", 422, "x_misfit");
			Refused("unread", 422, "this row says nothing");
			Refused("saves", 500, ""); // what an app's route throws is answered so, whichever the route
			Refused("refused after", 409, "after");
			Refused("throws", 500, "");
			Core::ClassesChangeLimits().ValuesOfRequest = 1;
			Refused("fits", 422, "background job");
			Core::ClassesChangeLimits().ValuesOfRequest = 2;
			CHECK_EQ(World.Publish("fits").Status, 200);
			CHECK(FPublishWorld::IsThere());
		});
		Run("publish: for everybody but administrators, for an agent and for another method there is no such route", []
		{
			const FPublishWorld World;
			const FJsonDoc Body{{"do", "fits"}};
			const auto Same = [&](const Server::FHeaders& Who, const char* Method)
			{
				const FRemote Got = AskAs(Who, Method, "/api/tpublish", Body);
				const FRemote Missing = AskAs(Who, Method, "/api/tpublisx", Body);
				CHECK_EQ(Got.Status, 404);
				CHECK_EQ(Missing.Status, 404);
				std::string Said = Got.Error();
				const size_t At = Said.find("tpublish'");
				CHECK(At != std::string::npos);
				CHECK_EQ(Said.replace(At, 8, "tpublisx"), Missing.Error());
			};
			Same(World.AsSomebody, "POST");
			Same(World.AsAdmin, "GET");
			Core::Auth::FWho Agent;
			Agent.Uid = Administrator();
			Agent.Agent = std::make_shared<Core::FAgentLimits>();
			CHECK(!Server::AnswerUserAppRoute(Agent, "POST", "/api/tpublish", Body.dump(), {}).has_value());
			CHECK_EQ(GBefore.load(), 0);
		});
		Run("publish: too soon after another try, or too often in an hour, it is refused with how long to wait", []
		{
			const FPublishWorld World;
			CHECK_EQ(World.Publish("refused after").Status, 409);
			const auto WaitSaid = [&]
			{
				const Server::FReply Got = Server::Handle("POST", "/api/tpublish", R"({"do": "fits"})", World.AsAdmin);
				return std::to_string(Got.Status) + " " + Got.Header("Retry-After");
			};
			Core::ClassesTryLimits().MostInHour = 1;
			CHECK(Has(WaitSaid(), "429 3"));
			Core::ClassesTryLimits().MostInHour = 60;
			Core::ClassesTryLimits().Pause = 3600000;
			CHECK(Has(WaitSaid(), "429 3"));
			CHECK_EQ(GBefore.load(), 2);
			Core::ClassesTryLimits().Pause = 0;
			CHECK_EQ(World.Publish("fits").Status, 200);
		});
	}

	void EachThatComesAgain()
	{
		Run("publish: while somebody else changes the apps it is answered busy, with when to come again, and nothing has changed", []
		{
			const FPublishWorld World;
			const std::string Before = FPublishWorld::All();
			Core::ClassesChangeLimits().Patience = 1;
			std::latch Held(1);
			std::latch Over(1);
			std::thread Other([&]
			{
				const std::scoped_lock<std::timed_mutex> Lock(Core::TheRuntime().ClassesChange);
				Held.count_down();
				Over.wait();
			});
			Held.wait();
			const Server::FReply Got = Server::Handle("POST", "/api/tpublish", R"({"do": "fits"})", World.AsAdmin);
			Over.count_down();
			Other.join();
			CHECK_EQ(Got.Status, 503);
			CHECK_EQ(Got.Header("Retry-After"), "5");
			CHECK_EQ(FPublishWorld::All(), Before);
			Core::ClassesChangeLimits().Patience = FPublishWorld::Long;
			CHECK_EQ(World.Publish("fits").Status, 200);
		});
	}

	// "done ", or "failed " with why, once the only job there is has ended.
	std::string EndOfJob()
	{
		std::string Out;
		CHECK(Becomes([&]
		{
			const Server::FInside Inside(Server::Gate()); // as every request: not while the classes change
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Job = Base::Search(Env["ir.job"], FDomain{{.Field = "method_name", .OperatorCode = ST_EQ, .Value = Core::ClassesJob}}.OrderBy("id desc").Limit(1));
				const FValue Why = Job.Get("problem");
				Out = std::string(Job.Get("state").AsStr()) + " " + (Why.IsNull() ? std::string() : std::string(Why.AsStr()));
			});
			return Out.starts_with("done") || Out.starts_with("failed");
		}));
		return Out;
	}

	void EachThatIsDoneLater()
	{
		Run("publish: a background job does it once, for an administrator alone, and one that is refused is not tried again", []
		{
			const FPublishWorld World;
			Core::ClassesChangeLimits().ValuesOfRequest = 1; // which does not hold for a job
			CHECK_EQ(AskAs(World.AsSomebody, "POST", "/api/tlater", FJsonDoc{{"do", "fits"}}).Status, 500);
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["ir.job"], FDomain{{.Field = "method_name", .OperatorCode = ST_EQ, .Value = Core::ClassesJob}}), 0); });
			Server::FServer Server;
			Server.StartJobs(1, 3600);
			const int64_t Number = ClassesNumberHere();
			CHECK_EQ(AskAs(World.AsAdmin, "POST", "/api/tlater", FJsonDoc{{"do", "misfit"}}).Status, 200);
			const std::string Refused = EndOfJob();
			CHECK_EQ(Refused.substr(0, Refused.find(':')), "failed this does not fit, so nothing was changed. 't.publish.thing.x_misfit'");
			CHECK_EQ(ClassesNumberHere(), Number);
			CHECK(!FPublishWorld::IsThere());
			CHECK_EQ(AskAs(World.AsAdmin, "POST", "/api/tlater", FJsonDoc{{"do", "fits"}}).Status, 200);
			CHECK_EQ(EndOfJob(), "done ");
			Server.Stop();
			CHECK(FPublishWorld::IsThere());
			CHECK_EQ(GBefore.load(), 2); // with no rehearsal
			AsSystem([](FEnv& Env)
			{
				CHECK_EQ(Base::SearchCount(Env["t.publish"], {}), 1);
				CHECK_EQ(Base::SearchCount(Env["t.publish.thing"], {}), 3);
				CHECK_ERROR("only an administrator", Env.ChangeClassesAfterThis("/api/tpublish", ""));
			});
		});
	}

	void ServerClassRouteTestsEach()
	{
		EachThatIsPublished();
		EachThatIsRefused();
		EachThatComesAgain();
		EachThatIsDoneLater();
	}
} // namespace

extern const FArea ServerClassRouteTests;
constinit const FArea ServerClassRouteTests("routes that change the models", {&AppTpublishes}, ServerClassRouteTestsEach);

