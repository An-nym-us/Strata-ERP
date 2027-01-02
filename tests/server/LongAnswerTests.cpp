// Long answers, written out in pieces (src/server/LongAnswer.h): however many records one is made from, it says what short
// ones say, in memory or read from a file while it is sent, and nothing of a person's that they may not see.
#include "basics/LongText.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "mounting/Runtime.h"
#include "records/Connections.h"
#include "server/Gate.h"
#include "server/HttpEdge.h"
#include "server/PersonsShare.h"
#include "server/ServerReply.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresSql.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"
#include "worlds/PretendMail.h"
#include "worlds/SharePatience.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constinit TOfTest<std::function<void()>> GWhileReading; // what the test does once the first records of an answer are being read
	std::atomic<int> GComputed = 0;                         // how many records were computed
	constinit TOfTest<std::set<const void*>> GReadIn;       // the environments they were computed in: each piece after the first has its own
} // namespace

struct FLongRow : TModel<FLongRow>
{
	STRATA_MODEL_CLASS(FLongRow)
	static constexpr auto _name = "tlong.row";
	static constexpr auto _description = "Row";
	FChar Name = Char("name");
	FInteger Place = Integer("place");
	FText Note = Text("note");
	FMany2one OtherId = Many2one("other_id", "tlong.row");
	FInteger Doubled = Integer("doubled").Compute("_compute_doubled").Depends({"place"});

	STRATA_METHOD("_compute_doubled", ComputeDoubled)
	void ComputeDoubled_Implementation()
	{
		for (const FRecordset& One : *this)
		{
			One.Set("doubled", One.Get("place").AsInt() * 2);
			++GComputed;
			GReadIn->insert(RawEnv());
		}
		if (const std::function<void()> Now = std::exchange(*GWhileReading, nullptr))
		{
			Now();
		}
	}
};

// A model whose app has a say in what is found: never the row called "hidden".
struct FLongPicked : TModel<FLongPicked>
{
	STRATA_MODEL_CLASS(FLongPicked)
	static constexpr auto _name = "tlong.picked";
	static constexpr auto _description = "Picked";
	FChar Name = Char("name");

	STRATA_METHOD("search", OnSearch)
	FRecordset OnSearch_Implementation(FSuper Super, FDomain Domain)
	{
		return Super(FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "hidden"}} && Domain);
	}
	STRATA_METHOD("name_search", OnNameSearch)
	FRecordset OnNameSearch_Implementation(FSuper Super, std::string_view Asked, FDomain Domain, int64_t Limit)
	{
		return Super(Asked == "all" ? "" : Asked, Domain, Limit);
	}
};

STRATA_STATIC_APP(AppTlong, "tlong", "1.0", "")
{
	App.Register<FLongRow>();
	App.Register<FLongPicked>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "row_user,row,model_tlong_row,base.group_user,1,1,1,1\n"
	                                         "picked_user,picked,model_tlong_picked,base.group_user,1,0,0,0\n");
}

namespace
{
	constexpr int Many = 2'500; // two pieces and a half

	// Many rows, whose names are in another order than they were made in, and somebody to ask for them.
	struct FLongWorld : FLoginWorld
	{
		FLongWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "thide", "tlong"})
		{
			AsSystem([&](FEnv& Env)
			{
				std::vector<FVals> Rows;
				std::vector<FVals> Picked;
				Rows.reserve(Many);
				for (int Index = 0; Index < Many; ++Index)
				{
					Rows.push_back(Env.Vals({{"name", Env.Hold("Row " + std::to_string(10'000 + (Index * 7 % Many)))}, {"place", Index}}));
				}
				Picked.reserve(1'200);
				for (int Index = 0; Index < 1'200; ++Index)
				{
					Picked.push_back(Env.Vals({{"name", Index == 600 ? "hidden" : "shown"}}));
				}
				Ids = Env["tlong.row"].CreateMany(Rows).Ids();
				Env["tlong.picked"].CreateMany(Picked);
				Env.Commit();
			});
			Who = LogIn("sal", SalPw);
		}
		FLongWorld(const FLongWorld&) = delete;
		FLongWorld& operator=(const FLongWorld&) = delete;
		FLongWorld(FLongWorld&&) = delete;
		FLongWorld& operator=(FLongWorld&&) = delete;
		~FLongWorld() = default;
		FJsonDoc Ask(const std::string& Action, const FJsonDoc& Body, const char* Model = "tlong.row") const
		{
			const FRemote Out = On(Who, Model, Action, Body);
			CHECK_EQ(Out.Status, 200);
			return Out.Body;
		}
		// Asks over the network and closes the connection at once, without waiting for the answer.
		void AskAndLeave(int Port, const std::string& Path, const std::string& Body) const
		{
			std::string Head = "POST " + Path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\nContent-Type: application/json\r\n";
			for (const auto& [Name, Value] : Who)
			{
				Head.append(Name).append(": ").append(Value).append("\r\n");
			}
			Pretend::SentAsWritten(Port, {Head + "Content-Length: " + std::to_string(Body.size()) + "\r\n\r\n" + Body}, {}, true);
		}
		std::vector<st_id> Ids{};
		Server::FHeaders Who{};
	};

	// For as long as this lives, no long answer is held in memory: each is read while it is sent.
	struct FNothingInMemory
	{
		FNothingInMemory() noexcept(false)
		{
			Core::FLongText::SetMostInMemory(1);
		}
		~FNothingInMemory()
		{
			TakeDown("holding answers in memory again", []() noexcept
			{ Core::FLongText::SetMostInMemory(0); });
		}
		FNothingInMemory(const FNothingInMemory&) = delete;
		FNothingInMemory& operator=(const FNothingInMemory&) = delete;
		FNothingInMemory(FNothingInMemory&&) = delete;
		FNothingInMemory& operator=(FNothingInMemory&&) = delete;
	};

	// Answers of a megabyte, read while they are sent or held in memory, and a short one.
	struct FLongOnes : Server::IAnswers
	{
		FLongOnes() = default;
		FLongOnes(const FLongOnes&) = delete;
		FLongOnes& operator=(const FLongOnes&) = delete;
		FLongOnes(FLongOnes&&) = delete;
		FLongOnes& operator=(FLongOnes&&) = delete;
		~FLongOnes() override = default;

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
		Server::FReply Answer(const std::string& /*Method*/, const std::string& Path, const std::string& /*Body*/, const Server::FHeaders& /*In*/) override
		{
			Server::FReply Out;
			const auto Turn = std::make_shared<int>(1);
			Holds = Turn;
			Out.Held = Turn;
			Out.Status = Path == "/changed" ? 409 : 200;
			if (Path == "/read")
			{
				Out.Size = Size;
				Out.Read = [this](uint64_t, size_t Most)
				{
					bHeld = bHeld && !Holds.expired();
					return std::string(Most, 'x');
				};
			}
			else
			{
				Out.Body = std::string(Path == "/short" ? 100 : Size, 'x');
			}
			return Out;
		}
		static constexpr size_t Size = size_t{1} << 20U;
		std::weak_ptr<int> Holds{};
		std::atomic<bool> bHeld = true;
	};

	void SearchTests()
	{
		Run("long answers: a search of all says what its pages say, in their order, whole or from its end, with as many as were asked for", []
		{
			const FLongWorld World;
			FJsonDoc Pages = FJsonDoc::array();
			const FJsonDoc Fields{"name", "place", "doubled", "create_uid"};
			for (int At = 0; At < Many; At += 500)
			{
				const FJsonDoc Page = World.Ask("search", {{"order", "name desc"}, {"fields", Fields}, {"limit", 500}, {"offset", At}});
				for (const FJsonDoc& One : Page["records"])
				{
					Pages.push_back(One);
				}
			}
			CHECK(Pages.size() == size_t(Many) && Pages[0]["doubled"] == Pages[0]["place"].get<int>() * 2 && Pages[0]["create_uid"].contains("name"));
			const auto Said = [&](size_t From, size_t Until)
			{
				FJsonDoc Out{{"ids", FJsonDoc::array()}, {"records", FJsonDoc::array()}};
				for (size_t At = From; At < Until; ++At)
				{
					Out["ids"].push_back(Pages[At]["id"]);
					Out["records"].push_back(Pages[At]);
				}
				Out["more"] = Until - From < size_t{Many};
				return Out;
			};
			const auto Compare = [&]
			{
				const FJsonDoc Order{{"order", "name desc"}, {"fields", Fields}};
				for (const size_t Limit : {size_t{0}, size_t{999}, size_t{1000}, size_t{1001}, size_t{2000}, size_t{Many} - 1, size_t{Many}})
				{ // about a piece, two of them, and all there are
					FJsonDoc Asked = Order;
					Asked["limit"] = Limit;
					CHECK(World.Ask("search", Asked) == Said(0, Limit ? Limit : size_t(Many)));
					Asked["last"] = true;
					CHECK(World.Ask("search", Asked) == Said(Limit ? size_t(Many) - Limit : 0, size_t(Many)));
					Asked.erase("fields");
					CHECK(World.Ask("search", Asked)["ids"] == Said(Limit ? size_t(Many) - Limit : 0, size_t(Many))["ids"]);
				}
			};
			Compare();
			const FNothingInMemory Sent;
			Compare();
			CHECK(World.Ask("search", {{"domain", {{"name", "=", "nobody"}}}, {"limit", 0}, {"fields", {"name"}}}) == ParseJson(R"({"ids": [], "more": false, "records": []})"));
		});

		Run("long answers: names, groups and records asked for by number are all there; one that is missing refuses the whole", []
		{
			const FLongWorld World;
			const FNothingInMemory Sent;
			const FJsonDoc Names = World.Ask("name_search", {{"name", "Row"}, {"limit", 0}})["result"];
			CHECK(Names.size() == size_t(Many) && Names[0] == FJsonDoc::array({World.Ids.at(0), "Row 10000"}) && Names[Many - 1][0] == World.Ids.at(Many - 1));
			CHECK_EQ(World.Ask("name_search", {{"name", "Row 1000"}, {"limit", 0}})["result"].size(), size_t{10}); // 10000 to 10009
			CHECK_EQ(World.Ask("name_search", {{"name", "Row"}, {"limit", 1500}})["result"].size(), size_t{1500});

			const FJsonDoc Groups = World.Ask("read_group", {{"groupby", {"name"}}, {"aggregates", {"__count", "place:sum"}}})["groups"];
			CHECK(Groups.size() == size_t(Many) && Groups[0] == ParseJson(R"(["Row 10000", 1, 0])") && Groups[Many - 1][0] == "Row 12499" && Groups[1500][1] == 1);

			FJsonDoc Asked{{"ids", World.Ids}, {"fields", {"place"}}};
			const FJsonDoc Read = World.Ask("read", Asked)["records"];
			CHECK(Read.size() == size_t(Many) && Read[0] == FJsonDoc({{"id", World.Ids.at(0)}, {"place", 0}}) && Read[Many - 1]["place"] == Many - 1);
			Asked["ids"].push_back(World.Ids.back() + 1000);
			CHECK_EQ(On(World.Who, "tlong.row", "read", Asked).Status, 404);
			CHECK_EQ(On(World.Who, "tlong.row", "read", {{"fields", {"place"}}}).Status, 400);
		});

		Run("long answers: what an app's own search leaves out is left out of a long list, too", []
		{
			const FLongWorld World;
			const FJsonDoc Found = World.Ask("search", {{"limit", 0}, {"fields", {"name"}}}, "tlong.picked");
			CHECK(Found["ids"].size() == 1'199 && Found["records"].size() == 1'199 && !Has(Found["records"].dump(), "hidden"));
			CHECK_EQ(World.Ask("name_search", {{"name", "all"}, {"limit", 0}}, "tlong.picked")["result"].size(), size_t(1'199));
		});

		Run("long answers: a person is told of the records their rules let them see, and of no others", []
		{
			const FLongWorld World;
			AsSystem([&](FEnv& Env)
			{
				std::vector<FVals> Orders;
				Orders.reserve(3'000);
				for (int Index = 0; Index < 3'000; ++Index)
				{
					Orders.push_back(Env.Vals({{"name", "Crowd"}, {"partner_id", FValue::Ref(World.Partner)}, {"user_id", FValue::Ref(Index % 2 != 0 ? World.Sal : World.Sam)}, {"company_id", FValue::Ref(World.Company)}}));
				}
				Env["sale.order"].CreateMany(Orders);
				Env.Commit();
			});
			const FNothingInMemory Sent;
			const FJsonDoc Found = World.Ask("search", {{"limit", 0}, {"fields", {"user_id"}}}, "sale.order");
			std::set<st_id> Whose;
			for (const FJsonDoc& One : Found["records"])
			{
				Whose.insert(One["user_id"]["id"].get<st_id>());
			}
			CHECK_EQ(Found["records"].size(), size_t(1'501)); // half of them, and the order of the world's own
			CHECK(Whose == std::set<st_id>{World.Sal});
			CHECK_EQ(World.Ask("name_search", {{"name", "O-"}, {"limit", 0}}, "sale.order")["result"].size(), size_t{1});
		});

		Run("long answers: a record deleted while the list is written is in neither the ids nor the records, and the rest is there", []
		{
			const FLongWorld World;
			*GWhileReading = [&]
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Unlink(Env["tlong.row"].Browse({World.Ids.at(1'700), World.Ids.at(2'499)}));
					Env.Commit();
				});
			};
			const FJsonDoc Found = World.Ask("search", {{"limit", 0}, {"order", "id"}, {"fields", {"doubled"}}});
			CHECK(!*GWhileReading);
			CHECK(Found["ids"].size() == size_t(Many) - 2 && Found["records"].size() == size_t(Many) - 2);
			CHECK(Found["ids"][1'699] == World.Ids.at(1'699) && Found["ids"][1'700] == World.Ids.at(1'701) && Found["records"][1'700] == FJsonDoc({{"id", World.Ids.at(1'701)}, {"doubled", 3'402}}));
		});
	}

	void SendingTests()
	{
		Run("long answers: one that is read while it is sent holds no connection, is kept by nobody, and arrives whole over the network", []
		{
			const FLongWorld World;
			const std::string Path = "/api/models/tlong.row/search";
			const std::string Body = R"({"limit": 0, "fields": ["name", "place"]})";
			const std::string Whole = Server::Handle("POST", Path, Body, World.Who).Body;
			CHECK(Whole.size() > 100'000);
			const FNothingInMemory Sent;
			const Server::FReply Reply = Server::Handle("POST", Path, Body, World.Who);
			CHECK(Reply.Status == 200 && Reply.Body.empty() && Reply.Read && Reply.Size == Whole.size());
			CHECK(Reply.Header("Content-Type") == "application/json" && Reply.Header("Cache-Control") == "no-store");
			CHECK_EQ(Core::TheRuntime().OwningDatabase().Connections.TurnsHeld(), 0); // while its reader takes their time
			CHECK_EQ(Server::PersonsTurns().Held(), 0);
			CHECK(TextOfReply(Reply) == Whole);

			Server::FServer Http;
			std::string ErrorText;
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			const Server::FReply Came = Server::Request("127.0.0.1", Http.Port(), "POST", Path, Body, World.Who);
			CHECK(Came.Status == 200 && Came.Body == Whole);
			CHECK(Came.Header("Content-Type") == "application/json" && Came.Header("Cache-Control") == "no-store" && Came.Header("X-Content-Type-Options") == "nosniff");
		});

		Run("long answers: when the server has no room for one, it says so, and answers short ones", []
		{
			const FLongWorld World;
			const FNothingInMemory Sent;
			Core::FLongText::SetMostOnDisk(1);
			const Server::FReply Refused = Server::Handle("POST", "/api/models/tlong.row/search", R"({"limit": 0})", World.Who);
			CHECK(Refused.Status == 507 && Refused.Body == Server::NoRoomForAnswer().Body);
			CHECK_EQ(World.Ask("search", {{"limit", 5}})["ids"].size(), size_t{5});
			Core::FLongText::SetMostOnDisk(0);
		});

		Run("long answers: when what a batch did is kept and its answer finds no room, nobody is told to send it again", []
		{
			const FLongWorld World;
			const FNothingInMemory Sent;
			const FJsonDoc Named{{"domain", {{"name", "=", "Made once"}}}};
			const FJsonDoc All{{"limit", 0}};
			// Room for the list as it is put by, but not for the whole answer beside it. A person has a quarter of what there is.
			const size_t Length = World.Ask("search", All)["ids"].dump().size();
			Core::FLongText::SetMostOnDisk(4 * (Length + (Length / 2)));
			const FJsonDoc Calls = {{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tlong.row.create"}, {"params", {{"values", {{"name", "Made once"}}}}}},
			                        {{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tlong.row.search"}, {"params", All}}};
			for (const char* Path : {"/api/rpc", "/api/rpc/atomic"})
			{
				const Server::FReply Refused = Server::Handle("POST", Path, Calls.dump(), World.Who);
				CHECK(Refused.Status == 507 && Has(Refused.Body, "What was changed is kept") && !Has(Refused.Body, "try again") && Refused.Header("Retry-After").empty());
			}
			Core::FLongText::SetMostOnDisk(0);
			CHECK_EQ(World.Ask("count", Named)["count"], 2); // one of each
		});

		Run("long answers: one person has so many under way at a time; more is refused before the work, not after it, and nobody else notices", []
		{
			const FLongWorld World;
			const FNothingInMemory Sent;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const auto Get = [&](const Server::FHeaders& Who)
			{ return Server::Handle("POST", "/api/models/tlong.row/search", R"({"limit": 0})", Who); };
			const auto Make = [&]
			{ return Server::Handle("POST", "/api/models/tlong.row/create", FJsonDoc{{"values", {{"name", "Made once"}}}}.dump(), World.Who); };
			const auto Made = [&]
			{ return JsonOf(Server::Handle("POST", "/api/models/tlong.row/count", R"({"domain": [["name", "=", "Made once"]]})", Admin)).at("count"); };
			std::vector<Server::FReply> Unread;
			for (int Left = Server::MostSentToOne + Server::PersonsShare(); Left != 0; --Left)
			{
				Unread.push_back(Get(World.Who));
				CHECK_EQ(Unread.back().Status, 200);
			}
			const FSharePatience Short(20);
			const Server::FReply Refused = Get(World.Who);
			CHECK(Refused.Status == 503 && !Refused.Read && Has(Refused.Body, "being sent to you already") && Refused.Header("Retry-After") == "5");
			CHECK_EQ(Make().Status, 503); // whether its answer is long is known only when the record is there
			CHECK_EQ(Made(), 0);
			CHECK_EQ(Get(Admin).Status, 200);
			CHECK_EQ(AskAs(World.Who, "GET", "/api/session").Status, 200);
			Unread.pop_back();
			CHECK_EQ(Make().Status, 200);
			CHECK_EQ(Made(), 1);
			CHECK_EQ(Get(World.Who).Status, 200);
			Unread.clear();
			CHECK_EQ(Server::SendingTurns().Held(), 0);
		});

		Run("long answers: one counts as its person's until it is sent, also when it is held in memory; a short one does not", []
		{
			const FLongWorld World;
			const auto Get = [&](int Limit)
			{ return Server::Handle("POST", "/api/models/tlong.row/search", FJsonDoc{{"limit", Limit}, {"fields", {"name", "place"}}}.dump(), World.Who); };
			{
				const Server::FReply Long = Get(0);
				CHECK(!Long.Read && Long.Body.size() > Server::SentAtOnce && Server::SendingTurns().Held() == 1);
			}
			const Server::FReply Short = Get(5);
			CHECK(Short.Body.size() < Server::SentAtOnce && Server::SendingTurns().Held() == 0);
		});

		Run("long answers: one is sent for as long as its reader takes enough of it, and what it holds is let go when it is over", []
		{
			const auto Answers = std::make_shared<FLongOnes>();
			Server::FServer Http;
			std::string ErrorText;
			Http.AnswerWith(Answers);
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			// What arrived of it: a client that is given less than it was told says so its own way, this one only counts.
			const auto Arrives = [&](const std::string& Path)
			{
				const std::string Got = Pretend::SentAsWritten(Http.Port(), {"GET " + Path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n"});
				const size_t Head = Got.find("\r\n\r\n");
				CHECK(Head != std::string::npos);
				return Got.size() - Head - 4;
			};
			for (const char* Path : {"/read", "/held", "/changed"})
			{
				CHECK_EQ(Arrives(Path), FLongOnes::Size);
				CHECK(Becomes([&]() noexcept
				{ return Answers->Holds.expired(); }));
				Server::SetLargeBodyStretch(std::chrono::milliseconds(0)); // each piece took its reader a minute, however busy the computer is
				CHECK(Arrives(Path) < FLongOnes::Size / 2);
				CHECK_EQ(Arrives("/short"), size_t{100});
				Server::SetLargeBodyStretch(Server::FBodyPace::Stretch);
			}
			CHECK(Answers->bHeld);
			CHECK_EQ(Server::Request("127.0.0.1", Http.Port(), "GET", "/changed", "", {}).Status, 409);
			Http.Stop();
		});

		Run("long answers: one that keeps a change of the apps waiting, or that nobody waits for any more, stops between two pieces", []
		{
			const FLongWorld World;
			const std::string Path = "/api/models/tlong.row/search";
			const std::string Body = R"({"limit": 0, "fields": ["doubled"]})";
			std::thread Changing;
			*GWhileReading = [&]
			{
				Changing = std::thread([]
				{
					Server::Gate().Alone();
					Server::Gate().Open();
				});
				CHECK(Becomes([]
				{ return Server::Gate().IsTaken(); }));
			};
			const Server::FReply Stopped = Server::Handle("POST", Path, Body, World.Who);
			Changing.join();
			CHECK(Stopped.Status == 503 && Has(Stopped.Body, "the apps are being changed") && Stopped.Header("Retry-After") == "5");
			CHECK_EQ(Server::Handle("POST", Path, Body, World.Who).Status, 200);

			Server::FServer Http;
			std::string ErrorText;
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			std::atomic<bool> bGone = false;
			*GWhileReading = [&]
			{
				bGone = Becomes([]
				{ return Server::HasAskerGone(); });
			};
			GComputed = 0;
			World.AskAndLeave(Http.Port(), Path, Body);
			CHECK(Becomes([&]
			{ return bGone && Server::PersonsTurns().Held() == 0; }));
			CHECK_EQ(GComputed.load(), 1000); // the first piece, and none after it
			Http.Stop();
		});
	}

	void LeavingTests()
	{
		Run("long answers: PostgreSQL stops a search once whoever asked for it has left, and what somebody saves is saved though they left (1049)", []
		{
			if (!OnPostgres())
			{
				Skip("only PostgreSQL has a statement to stop");
				return;
			}
			const FLongWorld World;
			Server::FServer Http;
			std::string ErrorText;
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			const std::string& Where = Program().Opened;
			Core::FPostgresConnection Looking(Program().Postgres, Where.substr(Where.find('[') + 1, Where.find(']') - Where.find('[') - 1), false);
			const auto Says = [&](Core::FSqlView Question)
			{
				const Core::FQueryResult Found = Looking.RunPrepared(Question, Core::FParams{}, "looking");
				return std::string(PQgetvalue(Found.get(), 0, 0));
			};
			RunByHand(Where, "CREATE FUNCTION t_slow_row() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN PERFORM pg_sleep(1.5); RETURN NULL; END $$; "
			                 "CREATE TRIGGER t_slow_row AFTER INSERT ON tlong_row FOR EACH STATEMENT EXECUTE FUNCTION t_slow_row()");
			World.AskAndLeave(Http.Port(), "/api/models/tlong.row/create", R"({"values": {"name": "saved", "place": 1}})");
			CHECK(Becomes([&]
			{ return Says("SELECT count(*) FROM tlong_row WHERE name = 'saved'") == "1"; }));

			RunByHand(Where, "CREATE SEQUENCE t_begun; ALTER TABLE tlong_row RENAME TO tlong_kept; "
			                 "CREATE VIEW tlong_row AS SELECT * FROM tlong_kept WHERE (SELECT CASE WHEN nextval('t_begun') > 0 THEN pg_sleep(3600)::text IS NOT NULL END)");
			for (const char* const Body : {R"({"limit": 5, "fields": ["name"]})", R"({"limit": 5, "fields": ["name"], "live": true})"})
			{
				const std::string Before = Says("SELECT CASE WHEN is_called THEN last_value ELSE 0 END FROM t_begun");
				World.AskAndLeave(Http.Port(), "/api/models/tlong.row/search", Body);
				CHECK(Becomes([&]
				{ return Says("SELECT CASE WHEN is_called THEN last_value ELSE 0 END FROM t_begun") != Before; }));
				CHECK(Becomes([&]
				{ return Says("SELECT count(*) FROM pg_stat_activity WHERE wait_event = 'PgSleep' AND query LIKE '%tlong_row%'") == "0"; }));
			}
			RunByHand(Where, "DROP VIEW tlong_row; ALTER TABLE tlong_kept RENAME TO tlong_row");
			CHECK_EQ(World.Ask("search", {{"limit", 5}, {"fields", {"name"}}})["records"].size(), size_t{5});
			Http.Stop();
		});
	}

	void LargeTextTests()
	{
		// Twelve rows with a text of a megabyte each, which is a piece and a half.
		struct FLargeWorld : FLongWorld
		{
			FLargeWorld() noexcept(false)
			{
				AsSystem([&](FEnv& Env)
				{
					std::vector<FVals> Rows;
					for (int Index = 0; Index < 12; ++Index)
					{
						const std::string Long = std::to_string(100 + Index) + std::string(size_t{1} << 20U, 'x');
						Rows.push_back(Env.Vals({{"name", Env.Hold("Large " + Long)}, {"note", Env.Hold(Long)}, {"place", 5'000 + Index}}));
					}
					Large = Env["tlong.row"].CreateMany(Rows).Ids();
					for (size_t Index = 0; Index < Large.size(); ++Index)
					{
						Base::Write(Env["tlong.row"].Browse({Large.at(Index)}), Env.Vals({{"other_id", FValue::Ref(Large.at(Large.size() - 1 - Index))}}));
					}
					Env.Commit();
				});
			}
			FLargeWorld(const FLargeWorld&) = delete;
			FLargeWorld& operator=(const FLargeWorld&) = delete;
			FLargeWorld(FLargeWorld&&) = delete;
			FLargeWorld& operator=(FLargeWorld&&) = delete;
			~FLargeWorld() = default;
			std::vector<st_id> Large{};
		};

		Run("long answers: records with long texts end a piece before there are a thousand of them, and all of them come", []
		{
			const FLargeWorld World;
			const FNothingInMemory Sent;
			const auto AreThere = [&](const FJsonDoc& Records)
			{
				bool bAll = Records.size() == World.Large.size();
				for (size_t Index = 0; bAll && Index < World.Large.size(); ++Index)
				{
					const std::string Note = Records[Index]["note"];
					bAll = Records[Index]["id"] == World.Large.at(Index) && Note.size() == (size_t{1} << 20U) + 3 && Note.starts_with(std::to_string(100 + Index));
				}
				return bAll;
			};
			const FJsonDoc Fields{"note", "doubled"};
			const FJsonDoc Domain = FJsonDoc::array({FJsonDoc::array({"place", ">=", 5'000})});
			GReadIn->clear();
			CHECK(AreThere(World.Ask("search", {{"domain", Domain}, {"order", "id"}, {"limit", 0}, {"fields", Fields}})["records"]));
			CHECK_EQ(GReadIn->size(), size_t{2}); // eight fill a piece
			GReadIn->clear();
			CHECK(AreThere(World.Ask("read", {{"ids", World.Large}, {"fields", Fields}})["records"]));
			CHECK_EQ(GReadIn->size(), size_t{2});
			const FJsonDoc Names = World.Ask("name_search", {{"name", "Large"}, {"limit", 0}})["result"];
			CHECK_EQ(Names.size(), World.Large.size());
			const FJsonDoc Groups = World.Ask("read_group", {{"domain", Domain}, {"groupby", {"other_id"}}, {"aggregates", {"__count"}}})["groups"];
			CHECK_EQ(Groups.size(), World.Large.size());
			const FJsonDoc Others = World.Ask("read", {{"ids", World.Large}, {"fields", {"other_id"}}})["records"];
			for (size_t Index = 0; Index < World.Large.size(); ++Index)
			{
				const std::string Begin = "Large " + std::to_string(100 + Index);
				CHECK(Names[Index][0] == World.Large.at(Index) && Names[Index][1].get<std::string>().starts_with(Begin));
				CHECK(Others[11 - Index]["other_id"]["id"] == World.Large.at(Index) && Others[11 - Index]["other_id"]["name"].get<std::string>().starts_with(Begin));
			}
		});
	}

	void SeveralTests()
	{
		Run("long answers: several in one JSON-RPC request are each in their place, whether they are one work or each their own", []
		{
			const FLongWorld World;
			const FNothingInMemory Sent;
			const auto Call = [](int Id, const char* Method, const FJsonDoc& Params)
			{ return FJsonDoc{{"jsonrpc", "2.0"}, {"id", Id}, {"method", Method}, {"params", Params}}; };
			const FJsonDoc All{{"limit", 0}, {"order", "id"}, {"fields", {"place"}}};
			const FJsonDoc Few{{"ids", {World.Ids.at(3)}}, {"fields", {"place"}}};
			const FJsonDoc Batch = FJsonDoc::array({Call(1, "tlong.row.search", All), Call(2, "tlong.row.read", Few), Call(3, "tlong.row.nonsense", Few), Call(4, "tlong.row.name_search", {{"limit", 0}})});
			const FJsonDoc Got = AskAs(World.Who, "POST", "/api/rpc", Batch).Body;
			CHECK(Got[0]["id"] == 1 && Got[0]["result"] == World.Ask("search", All));
			CHECK_EQ(Got[1]["result"], World.Ask("read", Few));
			CHECK(Got[2].contains("error") && !Got[2].contains("result"));
			CHECK_EQ(Got[3]["result"]["result"].size(), size_t(Many));
			const FJsonDoc Together = AskAs(World.Who, "POST", "/api/rpc/atomic", FJsonDoc::array({Batch[0], Batch[1], Batch[3]})).Body;
			CHECK(Together == FJsonDoc::array({Got[0], Got[1], Got[3]}));
			CHECK(AskAs(World.Who, "POST", "/api/rpc", Batch[0]).Body == Got[0]); // one call, and no list
		});

		Run("long answers: a screen that follows one is told of a change to any of its records, and of nothing while there is none", []
		{
			const FLongWorld World;
			const FNothingInMemory Sent;
			for (const FJsonDoc& Fields : {FJsonDoc{"place"}, FJsonDoc()})
			{ // the records, and their ids alone, of which a search by place then finds one less
				FJsonDoc Body{{"limit", 0}, {"domain", {{"place", "<", Many + 1}}}};
				if (!Fields.is_null())
				{
					Body["fields"] = Fields;
				}
				FJsonDoc Asked = Body;
				Asked["live"] = true;
				const FJsonDoc First = World.Ask("search", Asked);
				CHECK_EQ(First["ids"].size(), size_t(Many));
				const auto Look = [&](const std::string& Basis)
				{
					const FJsonDoc Question{{"model", "tlong.row"}, {"action", "search"}, {"body", Body}, {"basis", Basis}};
					return AskAs(World.Who, "POST", "/api/live", {{"questions", FJsonDoc::array({Question})}}).Body.at("answers").at(0);
				};
				const FJsonDoc Same = Look(First["live"]);
				CHECK(Same.contains("basis") && !Same.contains("answer"));
				const auto Move = [&](int64_t Place)
				{
					AsSystem([&](FEnv& Env)
					{
						Base::Write(Env["tlong.row"].Browse({World.Ids.at(1'700)}), Env.Vals({{"place", Place}}));
						Env.Commit();
					});
				};
				Move(1'700); // written, and the same as before: looked at again, and nothing to tell
				const FJsonDoc Still = Look(First["live"]);
				CHECK(Still.contains("basis") && !Still.contains("answer"));
				Move(Many + 5);
				const FJsonDoc News = Look(Still["basis"]);
				CHECK(News.contains("answer") && News["answer"]["ids"].size() == size_t(Many) - 1);
				CHECK(News["answer"] == World.Ask("search", Body));
				Move(1'700);
			}
		});
	}

	void ServerLongAnswerTestsEach()
	{
		SearchTests();
		SendingTests();
		LeavingTests();
		LargeTextTests();
		SeveralTests();
	}
} // namespace

extern const FArea ServerLongAnswerTests;
constinit const FArea ServerLongAnswerTests("long answers", {&AppTlong}, ServerLongAnswerTestsEach);
