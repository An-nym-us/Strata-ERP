// Reads and calls over the wire that name what is not to be read, records kept from the one who asks, and those that ask for
// more than one request may.
#include "worlds/EveryWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "records/Environment.h"
#include "storage/Store.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using Everything::Hold;

namespace
{
	void HiddenRecordTests()
	{
		Run("reads: in a batch of calls, what the server read for one is not served to the user by the next (519)", []
		{
			const FLoginWorld World(true, {"sale", "thide", "mail"});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Batch = [&](st_id Kept)
			{
				const auto Call = [Place = 0](const char* Method, const FJsonDoc& Params) mutable
				{
					++Place;
					return FJsonDoc{{"jsonrpc", "2.0"}, {"id", Place}, {"method", Method}, {"params", Params}};
				};
				auto Next = Call;
				// The first only names the records. The line's link is told with the order's name, which the server reads for itself.
				return SaidOf(AskAs(Sal, "POST", "/api/rpc/atomic", FJsonDoc::array({Next("sale.order.exists", {{"ids", {World.Own}}}), Next("sale.order.exists", {{"ids", {World.Own, Kept}}}), Next("sale.order.line.read", {{"ids", {World.OwnLine}}, {"fields", {"order_id"}}}), Next("sale.order.read", {{"ids", {Kept}}, {"fields", {"name", "amount"}}})})),
				              Kept);
			};
			const std::string Hidden = Batch(World.Other);
			CHECK(!Has(Hidden, "O-other") && !Has(Hidden, "777"));
			CHECK(Has(Hidden, "sale.order(N) does not exist, or you may not read it"));
			CHECK_EQ(Hidden, Batch(987654));
		});
		Run("reads: a method called on a hidden record is not run, and answers as for one that is not there (519, 491)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const auto Confirm = [](const Server::FHeaders& Who, std::initializer_list<st_id> Ids)
			{ return On(Who, "sale.order", "call/confirm", FJsonDoc{{"ids", IdList(Ids)}}); };
			const FRemote Hidden = Confirm(Sal, {World.Own, World.Other});
			const FRemote Missing = Confirm(Sal, {World.Own, 987654});
			CHECK(Hidden.Status == 403 && Has(Hidden.Error(), "sale.order(" + std::to_string(World.Other) + ") does not exist, or you may not read it"));
			CHECK(Missing.Status == 403 && Has(Missing.Error(), "sale.order(987654) does not exist, or you may not read it"));
			CHECK_EQ(Confirm(Nia, {World.Own}).Status, 404); // no right to orders at all: no such model
			AsSystem([&](FEnv& Env)
			{ CHECK(Env["sale.order"].Browse({World.Own}).Get("state").AsStr() != "sale"); });
			CHECK_EQ(Confirm(Sal, {World.Own}).Status, 200);
			CHECK_EQ(Confirm(Sal, {}).Status, 200); // of no records there is nothing to ask
		});
	}

	void RefusedQuestionTests()
	{
		Run("reads: a name looked for through a link finds only what the person may read, and nothing by a field they may not see", []
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const auto Found = [&](const Server::FHeaders& Who, const char* Operator, const char* Name)
			{ return On(Who, "res.partner", "search", {{"domain", {{"order_ids", Operator, Name}, {"id", "=", World.Partner}}}}); };
			CHECK_EQ(Found(Sal, "ilike", "o-OWN").Body["ids"], IdList({World.Partner}));
			CHECK_EQ(Found(Sal, "ilike", "o-other").Body["ids"], FJsonDoc::array());
			CHECK_EQ(Found(Sal, "not ilike", "o-other").Body["ids"], IdList({World.Partner}));
			CHECK_EQ(Found(Sal, "not ilike", "o-own").Body["ids"], FJsonDoc::array());
			CHECK_EQ(Found(Admin, "ilike", "o-other").Body["ids"], IdList({World.Partner}));
			CHECK_EQ(Found(Eva, "ilike", "o-own").Status, 400);
		});
		Run("reads: a search or a total the database could not answer is refused, not a fault of the server (508)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const auto Asks = [&](const char* Action, const FJsonDoc& Body)
			{ return On(Admin, "res.partner", Action, Body); };
			for (const char* Total : {"active:max", "active:min"})
			{
				for (const FJsonDoc& By : {FJsonDoc::array(), FJsonDoc{"parent_id"}})
				{
					const FRemote Answer = Asks("read_group", {{"groupby", By}, {"aggregates", {Total}}});
					CHECK(Answer.Status >= 400 && Answer.Status < 500 && Has(Answer.Error(), "the least and the greatest are of numbers, dates and texts"));
				}
			}
			for (const char* Total : {"name:max", "create_date:min", "active:count", "active:count_distinct"})
			{
				CHECK_EQ(Total + std::to_string(Asks("read_group", {{"aggregates", {Total}}}).Status), Total + std::string("200"));
			}
			for (const char* Operator : {"like", "ilike", "not like", "not ilike", "=like", "=ilike"})
			{
				for (const char* Path : {"id", "create_uid.id"})
				{
					const FRemote Answer = Asks("search", {{"domain", {{Path, Operator, 1}}}});
					CHECK(Answer.Status >= 400 && Answer.Status < 500 && Has(Answer.Error(), "compares a record's number"));
				}
			}
			for (const char* Operator : {"=", "!=", "<", "<=", ">", ">="})
			{
				CHECK_EQ(Asks("search", {{"domain", {{"id", Operator, 1}}}}).Status, 200);
			}
			// As many conditions as one search takes, and one more; the words between them count.
			const auto Many = [&](size_t Conditions)
			{
				FJsonDoc Domain = FJsonDoc::array();
				for (size_t Index = 0; Index + 1 < Conditions; Index += 2)
				{
					Domain.push_back("|");
					Domain.push_back(FJsonDoc::array({"name", "=", "nobody"}));
				}
				Domain.push_back(FJsonDoc::array({"id", "=", World.Partner}));
				return Asks("search", {{"domain", Domain}});
			};
			const FRemote Most = Many(4999);
			const FRemote Over = Many(5001);
			CHECK(Most.Status == 200 && Most.Body["ids"] == IdList({World.Partner}));
			CHECK(Over.Status >= 400 && Over.Status < 500 && Has(Over.Error(), "a search takes at most 5000 conditions"));
		});
		Run("reads: a link is given as a record's number, in the values and in the context's defaults alike (530)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Make = [&](const FJsonDoc& Values, const FJsonDoc& Context)
			{
				FJsonDoc With = Values;
				With["name"] = "O-new";
				return On(Sal, "sale.order", "create", {{"values", With}, {"context", Context}});
			};
			const FJsonDoc None = FJsonDoc::object();
			const FJsonDoc Theirs{{"partner_id", World.Partner}};
			for (const FJsonDoc& NoLink : {FJsonDoc(true), FJsonDoc(1.0), FJsonDoc("1")})
			{ // read as a number, true would be record 1
				const FRemote Default = Make(None, {{"default_partner_id", NoLink}});
				CHECK(Default.Status >= 400 && Default.Status < 500 && Has(Default.Error(), "expects a record id"));
				CHECK(Make({{"partner_id", NoLink}}, None).Status >= 400);
			}
			CHECK_EQ(Make(Theirs, {{"default_user_id", false}}).Status, 200);
			// One that names a record is asked for: a hidden one reads as one that is not there.
			CHECK_EQ(Make(None, {{"default_partner_id", 987654}}).Status, 403);
			const FRemote Made = Make(None, {{"default_partner_id", World.Partner}});
			CHECK_EQ(Made.Status, 200);
		});
		Run("reads: what a field is worked out from is told without the fields that are not there for the user (595)", []
		{
			const FLoginWorld World;
			const auto Told = [](const char* Login, const char* Password)
			{
				FJsonDoc Out;
				const FRemote Described = On(LogIn(Login, Password), "res.partner", "fields_get");
				for (const FJsonDoc& Field : Described.Body["fields"])
				{
					Out[Field["name"].get<std::string_view>()] = Field;
				}
				return Out;
			};
			const FJsonDoc Eva = Told("eva", EvaPw);
			const FJsonDoc Sal = Told("sal", SalPw);
			CHECK(!Eva.contains("t_remark") && Eva.contains("t_told_remark") && !Has(Eva["t_told_remark"].dump(), "t_remark")); // reads contacts, is no salesperson
			CHECK(Eva["t_told_remark"]["computed"] == true && Eva["t_told_remark"]["depends"] == FJsonDoc::array() && !Eva["t_told_remark"].contains("related"));
			CHECK(Sal.contains("t_remark") && !Sal.contains("t_told_remark"));
			CHECK(Sal["t_parent_remark"]["related"] == "parent_id.t_remark" && Sal["t_parent_remark"]["depends"] == FJsonDoc::array({"parent_id.t_remark"}));
		});
	}

	// A list of `Count` of these, and `Last` after them: what a request says where the last is read, and not when the list is
	// refused for its length before.
	FJsonDoc ManyAnd(size_t Count, const FJsonDoc& One, const FJsonDoc& Last)
	{
		FJsonDoc Out = std::vector<FJsonDoc>(Count, One);
		Out.push_back(Last);
		return Out;
	}

	void LimitTests()
	{
		Run("reads: a search of too many conditions is refused before they are read, wherever they stand (547)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Says = [&](const FJsonDoc& Domain, const char* Expected)
			{
				const FRemote Answer = On(Sal, "res.partner", "search", {{"domain", Domain}});
				Hold(Answer.Status >= 400 && Answer.Status < 500 && Has(Answer.Error(), Expected), Expected, Answer.Error());
			};
			const char* const TooMany = "a search takes at most 5000 conditions";
			const char* const Unread = "a search condition is [field, operator, value]";
			const char* const NoValue = "cannot be an object";
			const FJsonDoc One = {"name", "=", "x"};
			const FJsonDoc Wrong = FJsonDoc::array();
			const FJsonDoc Object = FJsonDoc::object();
			Says(ManyAnd(4999, One, Wrong), Unread);
			Says(ManyAnd(5000, One, Wrong), TooMany);
			// A list of values is one condition, and as long as a list of records may be.
			for (const char* In : {"in", "not in"})
			{
				Says({{"name", In, ManyAnd(999999, "x", Object)}}, NoValue);
				Says({{"name", In, ManyAnd(1000000, "x", Object)}}, "is one of at most 1000000 values");
			}
			// Those asked of linked records count with the rest: two lists that would each pass.
			const FJsonDoc Half = {"child_ids", "any", std::vector<FJsonDoc>(2499, One)};
			Says({Half, {"child_ids", "any", ManyAnd(2498, One, Wrong)}}, Unread);
			Says({Half, {"child_ids", "any", ManyAnd(2499, One, Wrong)}}, TooMany);
			CHECK_EQ(On(Sal, "res.partner", "search", {{"domain", {{"name", "in", std::vector<std::string>(70000, "nobody")}}}}).Body.at("ids"), FJsonDoc::array());
		});
		Run("reads: the commands of a request are counted before one of them is carried out, those on the lines of a list too (547)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const auto Says = [&](const char* Action, const FJsonDoc& Commands, const char* Expected)
			{
				const FRemote Answer = On(Admin, "res.partner", Action, {{"values", {{"name", "n"}, {"child_ids", Commands}}}});
				Hold(Answer.Status == 400 && Has(Answer.Error(), Expected), Expected, Answer.Error());
			};
			const char* const TooMany = "one request gives at most 50000 commands";
			const char* const Unread = "takes a list of record ids, or commands";
			const FJsonDoc Clear = FJsonDoc::array({5});
			for (const char* Action : {"create", "onchange"})
			{
				Says(Action, ManyAnd(49999, Clear, "x"), Unread);
				Says(Action, ManyAnd(50000, Clear, "x"), TooMany);
			}
			const auto OnLine = [&](size_t Count)
			{ return FJsonDoc::array({FJsonDoc::array({0, 0, {{"name", "line"}, {"child_ids", ManyAnd(Count, Clear, "x")}}})}); };
			Says("create", OnLine(49998), Unread);
			Says("create", OnLine(49999), TooMany);
		});
		Run("reads: a list of values finds what so many comparisons joined by an or find, in every kind of field (547)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			AsSystem([&](FEnv& Env)
			{
				const st_id Parent = Base::Create(Env["res.partner"], Env.Vals({{"name", "a\"b,{c}\\"}, {"email", ""}, {"company_ids", FValue::Ids({World.Company})}})).Id();
				Base::Create(Env["res.partner"], Env.Vals({{"name", "NULL"}, {"email", "x@y.example"}, {"parent_id", FValue::Ref(Parent)}, {"active", false}}));
				Env.Commit();
			});
			const auto Found = [&](const FJsonDoc& Domain)
			{
				const FRemote Answer = On(Admin, "res.partner", "search", {{"domain", Domain}, {"limit", 0}, {"active_test", false}, {"order", "id"}});
				Hold(Answer.Status == 200, Domain.dump(), Answer.Error());
				return Answer.Body["ids"];
			};
			const std::vector<std::pair<const char*, FJsonDoc>> Lists{
				{"name", {"NULL", "a\"b,{c}\\", "nobody"}}, {"name", FJsonDoc::array({false})}, {"email", {"x@y.example", false}}, {"email", {""}}, {"email", {nullptr, false}}, {"parent_id.name", {"a\"b,{c}\\", "x"}}, {"active", {false, true}}, {"active", FJsonDoc::array({false})}, {"parent_id", {World.Partner, false}}, {"parent_id", FJsonDoc::array({false})}, {"company_ids", {World.Company, false}}, {"id", {World.Partner, false}}, {"create_uid", {false, 1, 2}}, {"create_date", {"2001-02-03 04:05:06", false}}};
			for (const auto& [Path, Values] : Lists)
			{
				FJsonDoc Either = FJsonDoc::array();
				for (size_t Index = 1; Index < Values.size(); ++Index)
				{
					Either.push_back("|");
				}
				for (const FJsonDoc& Value : Values)
				{
					Either.push_back(FJsonDoc::array({Path, "=", Value}));
				}
				const FJsonDoc All = Found(FJsonDoc::array());
				const FJsonDoc Expected = Found(Either);
				const FJsonDoc Among = Found(FJsonDoc::array({FJsonDoc::array({Path, "in", Values})}));
				Hold(Among == Expected, Path + (" in " + Values.dump()), Among.dump() + " is not " + Expected.dump());
				FJsonDoc Others = FJsonDoc::array();
				for (const FJsonDoc& Id : All)
				{
					if (std::ranges::find(Expected, Id) == Expected.end())
					{
						Others.push_back(Id);
					}
				}
				const FJsonDoc NotAmong = Found(FJsonDoc::array({FJsonDoc::array({Path, "not in", Values})}));
				Hold(NotAmong == Others, Path + (" not in " + Values.dump()), NotAmong.dump() + " is not " + Others.dump());
			}
			CHECK_EQ(Found({{"name", "in", {"NULL"}}}).size(), size_t{1});
			// What an integration sends: thousands of codes in one search, and of record numbers with a "none" among them.
			std::vector<std::string> Codes(40000, "code");
			Codes.emplace_back("Customer");
			CHECK_EQ(Found({{"name", "in", Codes}}), IdList({World.Partner}));
			FJsonDoc Numbers = std::vector<int64_t>(40000, 987654);
			Numbers.push_back(false);
			CHECK_EQ(Found({{"parent_id", "in", Numbers}}), Found({{"parent_id", "=", false}}));
			// A value the field cannot hold is refused as it is by itself.
			CHECK(On(Admin, "res.partner", "search", {{"domain", {{"create_date", "in", {"no date"}}}}}).Status / 100 == 4);
			CHECK(Has(On(Admin, "res.partner", "search", {{"domain", {{"parent_id", "in", ManyAnd(5000, "1", "1")}}}}).Error(), "a"));
		});
		Run("reads: what the values of a write give is counted for each record it changes, and a record named twice is one (547)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			std::vector<st_id> Two;
			AsSystem([&](FEnv& Env)
			{
				for (const char* Name : {"first", "second"})
				{
					Two.push_back(Base::Create(Env["res.partner"], Env.Vals({{"name", Name}})).Id());
				}
				Env.Commit();
			});
			const FJsonDoc Clear = FJsonDoc::array({5});
			const char* const TooMany = "one request gives at most 50000 commands";
			const char* const Unread = "takes a list of record ids, or commands";
			const auto Says = [&](const char* Action, const FJsonDoc& Ids, const FJsonDoc& Lines, const char* Expected)
			{
				const FJsonDoc Values{{"company_ids", Lines}};
				const FRemote Answer = On(Admin, "res.partner", Action, std::string(Action).starts_with("call") ? FJsonDoc{{"ids", Ids}, {"args", {Values}}} : FJsonDoc{{"ids", Ids}, {"values", Values}});
				Hold(Answer.Status == 400 && Has(Answer.Error(), Expected), std::string(Action) + ": " + Expected, Answer.Body.dump().substr(0, 300));
			};
			for (const char* Action : {"write", "copy"})
			{
				Says(Action, Two, ManyAnd(24999, Clear, "x"), Unread);
				Says(Action, Two, ManyAnd(25000, Clear, "x"), TooMany);
				Says(Action, {Two.at(0), Two.at(0)}, ManyAnd(49999, Clear, "x"), Unread);
			}
			Says("call/write", Two, ManyAnd(25000, Clear, "x"), TooMany);
			// A list of ids is a command for each record of several, and its links count for each.
			const FJsonDoc Many = std::vector<st_id>(500001, World.Company);
			for (const FJsonDoc& List : {Many, FJsonDoc{{"add", Many}}, FJsonDoc{{"remove", Many}}, FJsonDoc::array({FJsonDoc::array({6, 0, Many})})})
			{
				Says("write", Two, List, "one request makes at most 1000000 links");
			}
			std::vector<st_id> Crowd;
			for (st_id Number = 1000000; Number <= 1050000; ++Number)
			{
				Crowd.push_back(Number);
			}
			Says("write", Crowd, FJsonDoc{{"add", {World.Company}}}, TooMany);
			// The next call of a batch starts with one record again, and one that names a record twice copies it once.
			const FRemote Copied = On(Admin, "res.partner", "copy", {{"ids", {Two.at(0), Two.at(0)}}});
			CHECK(Copied.Status == 200 && Copied.Body["ids"].size() == 1);
			CHECK_EQ(On(Admin, "res.partner", "write", {{"ids", {Two.at(1), Two.at(0), Two.at(1)}}, {"values", {{"company_ids", {{"add", {World.Company}}}}}}}).Status, 200);
			const auto Call = [](const char* Method, const FJsonDoc& Params)
			{ return FJsonDoc{{"jsonrpc", "2.0"}, {"id", 1}, {"method", Method}, {"params", Params}}; };
			const auto InBatch = [&](size_t Count)
			{
				return AskAs(Admin, "POST", "/api/rpc/atomic", FJsonDoc::array({Call("res.partner.write", {{"ids", Two}, {"values", {{"name", "both"}}}}), Call("res.partner.create", {{"values", {{"name", "n"}, {"company_ids", ManyAnd(Count, Clear, "x")}}}})})).Body.dump();
			};
			CHECK(Has(InBatch(49999), Unread));
			CHECK(Has(InBatch(50000), TooMany));
		});
		Run("reads: records are grouped by at most two lists of links, and by none of them twice (483)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const auto Status = [&](const FJsonDoc& Body, const std::string& Expected)
			{
				const FRemote Answer = On(Admin, "res.groups", "read_group", Body);
				Hold((Expected.empty() ? Answer.Status == 200 : Answer.Status / 100 == 4) && Has(Answer.Error(), Expected), Body.dump(), Answer.Body.dump().substr(0, 200));
			};
			Status({{"groupby", {"user_ids", "implied_ids", "name", "name"}}}, "");
			Status({{"groupby", {"implied_by_ids", "implied_ids"}}}, ""); // one table, read from its two ends
			Status({{"groupby", {"user_ids", "name", "user_ids"}}}, "by the same list of links twice");
			Status({{"groupby", {"user_ids", "user_ids"}}, {"grouping_sets", {{"user_ids"}}}}, "by the same list of links twice");
			Status({{"groupby", {"user_ids", "implied_ids", "rule_groups"}}}, "by at most two lists of links");
		});
		Run("reads: a statement of more values than the database takes is refused in words, not with a fault (508)", []
		{
			const FLoginWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Search = [&](size_t Values)
				{
					Core::FStoreTerm Any;
					Any.Group = Core::FStoreTerm::Any;
					Any.Parts.resize(Values);
					for (Core::FStoreTerm& One : Any.Parts)
					{
						One.Column = "name";
						One.OperatorCode = ST_EQ;
						One.Value = Core::FVal::OfStr("Customer");
					}
					return Core::Owner(Env.Raw())->Store().Search("res_partner", {Any}, Core::FStorePage{});
				};
				if (Program().Postgres.empty())
				{ // no statement is sent, and so there is no most
					CHECK_EQ(Search(65536), std::vector<st_id>{World.Partner});
					Skip("in memory no statement is sent, and so there is no most");
					return;
				}
				CHECK_ERROR("this asks the database about 65536 values at once, and it takes 65535", Search(65536));
				CHECK_EQ(Search(65535), std::vector<st_id>{World.Partner}); // and the transaction goes on
			});
		});
		Run("reads: the records that commands name are asked about together, and a hidden one refuses them all (547)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Said = [&](const char* Lines, st_id Line)
			{ return SaidOf(On(Sal, "sale.order", "onchange", ParseJsonWithIds((R"({"values": {"line_ids": )" + std::string(Lines) + "}}").c_str(), {World.OwnLine, Line})), Line); };
			for (const char* Lines : {"[[4, #], [4, #]]", "[[4, #], [6, 0, [#]]]", "[[4, #], [1, #, {}]]", "[[4, #], [2, #]]"})
			{
				CHECK(Has(Said(Lines, World.OtherLine), "does not exist, or you may not read it"));
				CHECK_EQ(Said(Lines, World.OtherLine), Said(Lines, 987654));
			}
		});
		Run("reads: what a read_group groups by, adds up and orders by, and what a search orders by, is a short list (483)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Status = [&](const char* Action, const FJsonDoc& Body, const std::string& Expected)
			{
				const FRemote Answer = On(Sal, "res.partner", Action, Body);
				Hold(Answer.Status == (Expected.empty() ? 200 : 400) && Has(Answer.Error(), Expected), Action, Answer.Body.dump().substr(0, 200));
			};
			const auto Order = [](size_t Count)
			{
				std::string Out = "name";
				for (size_t Index = 1; Index < Count; ++Index)
				{
					Out += ", name";
				}
				return Out;
			};
			const auto Names = [](size_t Count, const char* Name)
			{ return std::vector<std::string>(Count, Name); };
			Status("read_group", {{"groupby", Names(32, "name")}}, "");
			Status("read_group", {{"groupby", Names(33, "name")}}, "\"groupby\" is a list of at most 32 texts");
			Status("read_group", {{"groupby", Names(1000000, "name")}}, "\"groupby\" is a list of at most 32 texts");
			Status("read_group", {{"groupby", Names(65, "name")}, {"grouping_sets", {{"name"}}}}, "\"groupby\" is a list of at most 32 texts");
			Status("read_group", {{"aggregates", Names(64, "name:count")}}, "");
			Status("read_group", {{"aggregates", Names(65, "name:count")}}, "\"aggregates\" is a list of at most 64 texts");
			Status("read_group", {{"groupby", {"name"}}, {"order", Order(32)}}, "");
			Status("read_group", {{"groupby", {"name"}}, {"order", Order(33)}}, "\"order\" names at most 32 fields");
			Status("read_group", {{"groupby", {"name"}}, {"order", 5}}, R"("order" is text, like "amount_total:sum desc")");
			Status("search", {{"order", Order(32)}}, "");
			Status("search", {{"order", Order(33)}}, "\"order\" names at most 32 fields");
			// A grouping named twice is one: its sets are what they are for it named once.
			const FJsonDoc Sets = FJsonDoc::array({FJsonDoc::array({"name"}), FJsonDoc::array({"email", "name"})});
			const FRemote Twice = On(Sal, "res.partner", "read_group", {{"groupby", {"email", "email", "name"}}, {"grouping_sets", Sets}});
			const FRemote One = On(Sal, "res.partner", "read_group", {{"groupby", {"email", "name"}}, {"grouping_sets", Sets}});
			CHECK(One.Status == 200 && One.Body["sets"].size() == 2 && !One.Body["sets"][0].empty());
			CHECK_EQ(Twice.Body, One.Body);
			// A field asked for again is the same field.
			const FJsonDoc Once = On(Sal, "res.partner", "read", {{"ids", {World.Partner}}, {"fields", {"name", "email"}}}).Body;
			CHECK(Once["records"].size() == 1 && Once["records"][0].contains("email"));
			CHECK_EQ(On(Sal, "res.partner", "read", {{"ids", {World.Partner}}, {"fields", {"name", "email", "name", "email"}}}).Body, Once);
		});
	}

	void ServerReadTestsEach()
	{
		HiddenRecordTests();
		RefusedQuestionTests();
		LimitTests();
	}
} // namespace

extern const FArea ServerReadTests;
constinit const FArea ServerReadTests("reads", {}, ServerReadTestsEach);
