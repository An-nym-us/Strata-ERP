// What becomes of a message from the website: who may read it, whom an answer can go to, who is told of it and in which words, how
// long it is kept, and how many one sender has taken in a day.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "records/Environment.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <base/models/ir_config_parameter.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

static constexpr TMethod<void()> TellColleagues{"_cron_tell"};
static constexpr TMethod<void()> DeleteOldMessages{"_cron_delete_old"};
static constexpr TMethod<void()> ForgetSenders{"_cron_forget_senders"};

namespace
{
	constexpr const char *SendRoute = "/site/assets/send", *Visitor = "mia@visitor.example";

	// Nia answers visitors and arranges nothing; the company can send letters, which wait and are not sent here.
	struct FMessageWorld : FWebsiteWorld
	{
		FMessageWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Env.Ref("website.group_website_messages").Id();
				Base::Write(Env["res.users"].Browse({Nia}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}, {"email", "nia@house.example"}}));
				Env.SetSetting("mail_from", "mail@house.example");
				static_cast<void>(Base::Create(Env["ir.mail_server"], Env.Vals({{"name", "Ours"}, {"smtp_host", "smtp.house.example"}})));
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://erp.example");
				Env.Commit();
			});
		}
		FMessageWorld(const FMessageWorld&) = delete;
		FMessageWorld& operator=(const FMessageWorld&) = delete;
		FMessageWorld(FMessageWorld&&) = delete;
		FMessageWorld& operator=(FMessageWorld&&) = delete;
		~FMessageWorld() = default;

		// The front page with a form that tells these.
		static FJsonDoc Telling(const std::vector<st_id>& People)
		{
			FJsonDoc Form = ParseJson(R"({"id": "f1", "type": "form", "name": "Contact form", "list": [{"title": "Name", "kind": "name"}, {"title": "Mail", "kind": "email"}, {"title": "Words"}]})");
			Form["tell"] = People;
			return PageOf(FJsonDoc::array({Form}));
		}
		// What a visitor sends, from this address of a device.
		static FRemote Send(const char* From = "203.0.113.7")
		{
			FJsonDoc Body{{"path", ""}, {"form", "f1"}, {"answers", {"Mia Visitor", Visitor, "Secret wish"}}, {"website", ""}};
			const std::string Edition = EditionAt("");
			Body["edition"] = Edition;
			return AskAs({{Server::RemoteAddress, From}}, "POST", SendRoute, Body);
		}
	};

	// One message as it is stored, made by the system.
	st_id Kept(const std::function<void(FVals&)>& Change)
	{
		st_id Id = 0;
		AsSystem([&](FEnv& Env)
		{
			FVals Vals = Env.Vals({{"name", "Contact form"}, {"answers", "Words\nHello"}});
			Change(Vals);
			Id = Base::Create(Env["website.message"], Vals).Id();
			Env.Commit();
		});
		return Id;
	}
	void RunMethod(const TMethod<void()>& Method)
	{
		AsSystem([&](FEnv& Env)
		{
			Method(Env["website.message"]);
			Env.Commit();
		});
	}
	// How many entries of the bell, or letters, are about a message.
	int64_t AboutMessages(const char* Model)
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env[Model], FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = "website.message"}}); });
		return Count;
	}
	std::vector<st_id> NumbersFor(const Server::FHeaders& Who)
	{
		return On(Who, "website.message", "search", {{"order", "id"}}).Body.at("ids").get<std::vector<st_id>>();
	}
	FRemote WriteAs(const Server::FHeaders& Who, st_id Message, const FJsonDoc& Values)
	{
		return On(Who, "website.message", "write", {{"ids", {Message}}, {"values", Values}});
	}

	void RoleTests()
	{
		Run("website messages: the role reads and marks what came from pages for everybody, and an editor every message", []
		{
			const FMessageWorld World;
			const st_id Open = Kept([](FVals&) {});
			const st_id Private = Kept([](FVals& Vals)
			{ Vals.Set("is_private", FValue(true)); });
			CHECK(NumbersFor(World.Reader) == std::vector<st_id>({Open}));
			CHECK(NumbersFor(World.Writer) == std::vector<st_id>({Open, Private}));
			CHECK_EQ(WriteAs(World.Reader, Open, {{"is_done", true}}).Error(), std::string());
			CHECK(WriteAs(World.Reader, Private, {{"is_done", true}}).Status != 200);
			CHECK_EQ(On(World.Reader, "website.message", "unlink", {{"ids", {Open}}}).Status, 403);
			CHECK_EQ(On(World.Reader, "website.message", "create", {{"values", {{"name", "x"}, {"answers", "y"}}}}).Status, 403);
			CHECK(WriteAs(World.Writer, Open, {{"tell_ids", {World.Nia}}}).Status != 200);
			CHECK_EQ(On(World.Reader, "website.page", "write", {{"ids", {World.Home}}, {"values", {{"name", "x"}}}}).Status, 403);
		});

		Run("website messages: the visitor's address is offered for an answer, not ticked, by no name, and never a colleague's", []
		{
			const FMessageWorld World;
			const auto OfferedFor = [&](const char* Address)
			{
				const st_id Message = Kept([&](FVals& Vals)
				{
					Vals.Set("person", FValue("Your bank"));
					Vals.Set("email", FValue(Address));
				});
				const FRemote Answer = On(World.Reader, "website.message", "call/message_recipients", {{"ids", {Message}}, {"args", FJsonDoc::array()}});
				CHECK_EQ(Answer.Error(), std::string());
				return FJsonDoc::parse(Answer.Body.at("result").get<std::string>()).at("people");
			};
			const FJsonDoc People = OfferedFor(Visitor);
			CHECK_EQ(People.size(), size_t{1});
			CHECK(People.at(0).at("name") == Visitor && People.at(0).at("email") == Visitor && People.at(0).at("reason") == "typed" && People.at(0).at("ticked") == false);
			CHECK_EQ(OfferedFor("nia@house.example").size(), size_t{0});
			CHECK_EQ(OfferedFor("nobody").size(), size_t{0});
		});
	}

	void TellingTests()
	{
		Run("website messages: a form tells only who may read messages, and neither a visitor's page nor a stranger learns whom", []
		{
			const FMessageWorld World;
			const FRemote People = On(World.Writer, "website.page", "call/form_people", {{"ids", {World.Home}}, {"args", FJsonDoc::array()}});
			CHECK_EQ(People.Error(), std::string());
			const std::string Named = People.Body.at("result").get<std::string>();
			CHECK(Has(Named, "\"nia\"") && Has(Named, "\"sal\"") && !Has(Named, "\"sam\"") && !Has(Named, "@"));
			CHECK_EQ(On(World.Reader, "website.page", "call/form_people", {{"ids", {World.Home}}, {"args", FJsonDoc::array()}}).Status, 403);

			CHECK_EQ(Keep(World.Writer, World.Home, FMessageWorld::Telling({World.Sam})).Error(), std::string());
			CHECK_EQ(Publish(World.Writer, World.Home, "", 0).Error(), std::string("sam can no longer read messages. Choose somebody else."));
			World.Release(World.Home, FMessageWorld::Telling({World.Nia}), 0);
			CHECK(!Has(Visit("/site").Body, "tell"));
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Env.Ref("website.group_website_messages").Id();
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_REMOVE)}}));
				Env.Commit();
			});
			World.Release(World.Home, FMessageWorld::Telling({World.Nia}), 1); // who stood there already keeps nobody from publishing
		});

		Run("website messages: a round tells each colleague once, by the bell and one letter without a word of the visitor", []
		{
			const FMessageWorld World;
			World.Release(World.Home, FMessageWorld::Telling({World.Nia}), 0);
			CHECK_EQ(FMessageWorld::Send().Error(), std::string());
			CHECK_EQ(FMessageWorld::Send().Error(), std::string());
			RunMethod(TellColleagues);
			RunMethod(TellColleagues);
			CHECK_EQ(AboutMessages("mail.notification"), int64_t{1});
			CHECK_EQ(AboutMessages("mail.mail"), int64_t{1});
			AsSystem([](FEnv& Env)
			{
				const FRecordset Letter = Base::Search(Env["mail.mail"], FDomain());
				CHECK_EQ(Letter.Get("subject").AsStr(), std::string("New messages from the website (2)"));
				CHECK_EQ(Letter.Get("email_to").AsStr(), std::string("nia@house.example"));
				std::string All;
				for (const std::string_view Said : {"subject", "body", "page", "from_name", "email_from", "reply_to", "to_name", "email_to"})
				{
					All += std::string(Letter.Get(Said).AsStr()) + "\n";
				}
				CHECK(Has(All, "2 messages came since ") && Has(All, "Contact form (2).") && Has(All, "https://erp.example"));
				CHECK(!Has(All, "Mia") && !Has(All, "visitor.example") && !Has(All, "Secret"));
				CHECK_EQ(Base::SearchCount(Env["website.message"], FDomain{{.Field = "told_at", .OperatorCode = ST_EQ, .Value = FValue()}}), int64_t{0});
			});
		});

		Run("website messages: nobody is told of what they may not read by now, nor of what is older than a day", []
		{
			const FMessageWorld World;
			const auto ForNia = [&](bool bPrivate)
			{
				return Kept([&](FVals& Vals)
				{
					Vals.Set("tell_ids", FValue::Ids({World.Nia}));
					Vals.Set("is_private", FValue(bPrivate));
				});
			};
			static_cast<void>(ForNia(true));
			PutRaw("website_message", ForNia(false), "create_date", FValue(Now().AddDays(-2)));
			RunMethod(TellColleagues);
			CHECK_EQ(AboutMessages("mail.notification"), int64_t{0});
			CHECK_EQ(AboutMessages("mail.mail"), int64_t{0});
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["website.message"], FDomain{{.Field = "told_at", .OperatorCode = ST_EQ, .Value = FValue()}}), int64_t{0}); });
		});
	}

	void KeepingTests()
	{
		Run("website messages: what is done is deleted after the months that were chosen, and nothing before anybody chose", []
		{
			const FMessageWorld World;
			const auto DaysOld = [](int Days, bool bDone)
			{
				const st_id Id = Kept([&](FVals& Vals)
				{ Vals.Set("is_done", FValue(bDone)); });
				PutRaw("website_message", Id, "write_date", FValue(Now().AddDays(-Days)));
				return Id;
			};
			static_cast<void>(DaysOld(200, true));
			const st_id Open = DaysOld(200, false);
			const st_id Late = DaysOld(100, true);
			RunMethod(DeleteOldMessages);
			CHECK_EQ(NumbersFor(World.Writer).size(), size_t{3});
			const FJsonDoc Window = On(World.Writer, "website.message.keeping", "create", {{"values", {{"keep_messages", "6"}}}}).Body;
			CHECK_EQ(On(World.Writer, "website.message.keeping", "call/keep_so_long", {{"ids", {Window.at("id")}}, {"args", FJsonDoc::array()}}).Error(), std::string());
			CHECK_EQ(On(World.Reader, "website.message.keeping", "create", {{"values", {{"keep_messages", "6"}}}}).Status, 404); // not even its name
			RunMethod(DeleteOldMessages);
			CHECK(NumbersFor(World.Writer) == std::vector<st_id>({Open, Late}));
		});

		Run("website messages: one sender has twenty taken in a day, and is a stranger again after two", []
		{
			const FMessageWorld World;
			World.Release(World.Home, FMessageWorld::Telling({}), 0);
			CHECK_EQ(FMessageWorld::Send().Error(), std::string());
			AsSystem([](FEnv& Env)
			{
				const FRecordset First = Base::Search(Env["website.message"], FDomain());
				const std::string Sender(First.Get("sender").AsStr());
				CHECK(!Sender.empty() && !Has(Sender, "203.0.113"));
				static_cast<void>(Env["website.message"].CreateMany(std::vector<FVals>(18, Env.Vals({{"name", "x"}, {"answers", "y"}, {"sender", Sender}}))));
				Env.Commit();
			});
			CHECK_EQ(FMessageWorld::Send().Status, 200);
			CHECK_EQ(FMessageWorld::Send().Status, 429);
			CHECK_EQ(FMessageWorld::Send("198.51.100.7").Status, 200);
			for (const st_id Message : NumbersFor(World.Writer))
			{
				PutRaw("website_message", Message, "create_date", FValue(Now().AddDays(-3)));
			}
			RunMethod(ForgetSenders);
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["website.message"], FDomain{{.Field = "sender", .OperatorCode = ST_NE, .Value = FValue()}}), int64_t{0}); });
		});
	}

	void AppsWebsiteMessageTestsEach()
	{
		RoleTests();
		TellingTests();
		KeepingTests();
	}
} // namespace

extern const FArea AppsWebsiteMessageTests;
constinit const FArea AppsWebsiteMessageTests("website messages", {}, AppsWebsiteMessageTestsEach);
