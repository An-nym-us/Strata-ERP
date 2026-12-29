// Notices to the operator: one for each thing that happened until somebody sees to it, told of in the bell of whoever holds
// Settings and in a letter to the address chosen for notices; nobody else sees them, and nobody writes one by hand.
#include "worlds/HeardLog.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "worlds/LetterWorld.h"
#include "worlds/LoginWorld.h"

#include "server/ServerReply.h"

#include <base/models/ir_notice.h>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

using namespace Strata;

namespace
{
	// "<kind> <times>: <notice>", the oldest first.
	FStrings Notices()
	{
		FStrings Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& Notice : Base::Search(Env["ir.notice"], FDomain().OrderBy("id")))
			{
				Out.push_back(std::string(Notice.Get("kind").AsStr()) + " " + std::to_string(Notice.Get("times").AsInt()) + ": " + std::string(Notice.Get("name").AsStr()));
			}
		});
		return Out;
	}
	st_id LastNotice()
	{
		st_id Id = 0;
		AsSystem([&](FEnv& Env)
		{ Id = Base::Search(Env["ir.notice"], FDomain().OrderBy("id desc").Limit(1)).Id(); });
		return Id;
	}
	// How many notices are in this person's bell.
	int64_t InBell(st_id Person)
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env["mail.notification"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Person)}, {.Field = "reason", .OperatorCode = ST_EQ, .Value = "notice"}}); });
		return Count;
	}
	// The subjects of the letters to this address.
	FStrings LettersTo(const char* Address)
	{
		FStrings Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& Letter : Base::Search(Env["mail.mail"], FDomain{{.Field = "email_to", .OperatorCode = ST_EQ, .Value = Address}}.OrderBy("id")))
			{
				Out.emplace_back(Letter.Get("subject").AsStr());
			}
		});
		return Out;
	}
	// A request that ends in a fault of the server's.
	int Broken(const std::string& What, const std::string& Why = "the disk is full")
	{
		return Server::AnswerOrProblem(What, Throwing<Server::FReply>(std::runtime_error(Why)))
		    .Status;
	}
	void ChooseNoticeAddress(const char* Address)
	{
		AsSystem([&](FEnv& Env)
		{
			Env.SetSetting("notice_address", Address);
			Env.Commit();
		});
	}

	void TellingTests()
	{
		Run("notices: a request the server could not carry out is one notice, counted again for other records, told of once in the bell of who holds Settings and in a letter", []
		{
			const FOutWorld World;
			ChooseNoticeAddress("it@house.example");
			CHECK_EQ(Broken("GET /api/models/sale.order/12"), 500);
			CHECK_EQ(Broken("GET /api/models/sale.order/345"), 500);
			CHECK_EQ(Notices(), (FStrings{"server 2: GET /api/models/sale.order/345 failed: the disk is full"}));
			const st_id Admin = Administrator();
			CHECK(InBell(Admin) == 1 && InBell(World.Sal) == 0 && InBell(World.Eva) == 0);
			CHECK_EQ(LettersTo("it@house.example"), (FStrings{"A notice about the server"}));
			// Seen to: the same again is a notice of its own, told of again.
			CHECK_EQ(On(World.AsAdmin, "ir.notice", "write", {{"ids", {LastNotice()}}, {"values", {{"done", true}}}}).Status, 200);
			CHECK_EQ(Broken("GET /api/models/sale.order/7"), 500);
			CHECK(Notices().size() == 2 && InBell(Admin) == 2 && LettersTo("it@house.example").size() == 2);
			// No address, or no address at all: the bell alone.
			ChooseNoticeAddress("");
			CHECK_EQ(Broken("POST /api/models/res.partner/call/rename"), 500);
			ChooseNoticeAddress("not an address");
			CHECK_EQ(Broken("POST /api/models/res.partner/call/merge"), 500);
			CHECK(Notices().size() == 4 && InBell(Admin) == 4 && LettersTo("it@house.example").size() == 2 && LettersTo("not an address").empty());
			// A company with no address to send from writes no letter either.
			ChooseNoticeAddress("it@house.example");
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("mail_from", "");
				Env.Commit();
			});
			CHECK_EQ(Broken("POST /api/models/res.partner/call/split"), 500);
			CHECK(InBell(Admin) == 5 && LettersTo("it@house.example").size() == 2);
			// Numbers in a request's address are one kind of request.
			CHECK_EQ(Server::WithoutNumbers("GET /api/files/12/content/3x45"), "GET /api/files/#/content/#x#");
			CHECK_EQ(Server::WithoutNumbers("7"), "#");
		});
		Run("notices: what broke names no folder and no password there, and the log says which folder, on one line (463)", []
		{
			const FOutWorld World;
			const FHeardLog Log;
			CHECK_EQ(Broken("GET /api/menus\nstrata: made up", "cannot open /srv/files/one\npassword=hunter2"), 500);
			CHECK_EQ(Notices(), (FStrings{"server 1: GET /api/menus strata: made up failed: cannot open [path] password=[hidden]"}));
			CHECK(Has(Log.Text(), "strata server: GET /api/menus strata: made up failed: cannot open /srv/files/one password=[hidden]\n"));
		});
		Run("notices: only who holds Settings sees them; nobody makes one, and of a notice only whether it was seen to changes", []
		{
			const FOutWorld World;
			Broken("GET /api/menus");
			const st_id Notice = LastNotice();
			for (const Server::FHeaders* Who : {&World.AsSal, &World.AsNia})
			{
				CHECK_EQ(On(*Who, "ir.notice", "search", {{"fields", {"name"}}}).Status, 404); // for them there is no such thing
				CHECK_EQ(On(*Who, "ir.notice", "write", {{"ids", {Notice}}, {"values", {{"done", true}}}}).Status, 404);
			}
			CHECK_EQ(On(World.AsAdmin, "ir.notice", "create", {{"values", {{"kind", "server"}, {"key", "x"}, {"name", "made up"}}}}).Status, 422); // read-only fields
			CHECK_EQ(On(World.AsAdmin, "ir.notice", "create", {{"values", {{"done", true}}}}).Status, 403);
			On(World.AsAdmin, "ir.notice", "write", {{"ids", {Notice}}, {"values", {{"name", "nothing happened"}, {"times", 0}}}});
			CHECK_EQ(Notices(), (FStrings{"server 1: GET /api/menus failed: the disk is full"}));
			CHECK_EQ(On(World.AsAdmin, "ir.notice", "search", {{"fields", {"name"}}}).Body.at("records").size(), size_t(1));
			CHECK_EQ(On(World.AsAdmin, "ir.notice", "unlink", {{"ids", {Notice}}}).Status, 200);
		});
		Run("notices: a long notice is cut where a letter begins, never inside one", []
		{
			const FOutWorld World;
			const auto Euros = [](size_t Count)
			{
				std::string Out;
				for (size_t At = 0; At < Count; ++At)
				{
					Out += "\xE2\x82\xAC"; // three bytes each, so both limits fall inside a letter
				}
				return Out;
			};
			AsSystem([&](FEnv& Env)
			{
				Base::NoteForOperator(Env, "server", Euros(100), Euros(700));
				Env.Commit();
			});
			FStrings Kept;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Notice = Env["ir.notice"].Browse({LastNotice()});
				Kept = {std::string(Notice.Get("key").AsStr()), std::string(Notice.Get("name").AsStr())};
			});
			CHECK_EQ(Kept, (FStrings{Euros(66), Euros(666)}));
		});
	}

	void AppsNoticeTestsEach()
	{
		TellingTests();
	}
} // namespace

extern const FArea AppsNoticeTests;
constinit const FArea AppsNoticeTests("notices", {}, AppsNoticeTestsEach);
