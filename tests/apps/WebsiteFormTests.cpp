// Forms on the website: what a stranger may send, that nothing else gets in, and what an editor makes of it.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	// A form with a question of every kind; the answers below fit it.
	FJsonDoc EveryQuestion()
	{
		return ParseJson(R"({"id": "f1", "type": "form", "name": "Repairs", "label": "Send it", "thanks": "We call you.\nSoon.", "to": "", "list": [
			{"title": "Bike", "needed": true},
			{"title": "Story", "kind": "long", "hint": "Take your time"},
			{"title": "Name", "kind": "name"},
			{"title": "Mail", "kind": "email", "needed": true},
			{"title": "Phone", "kind": "phone"},
			{"title": "Gears", "kind": "number"},
			{"title": "Day", "kind": "date"},
			{"title": "Size", "kind": "one", "choices": "Small\n Large & wide \n\n"},
			{"title": "Extras", "kind": "many", "choices": "Bell\nLock\nLight"},
			{"title": "Agreed", "kind": "yes", "needed": true}]})");
	}
	FJsonDoc GoodAnswers()
	{
		return ParseJson(R"(["  Old\nblue one ", "It\r\nsqueaks\u007f\u0007", "Mia", "mia@example.com", "+32 (0)2 555-01.00/1", "-7.5", "2027-02-28", "Large & wide", ["Bell", "Light"], "yes"])");
	}

	struct FFormWorld : FWebsiteWorld
	{
		explicit FFormWorld(const FJsonDoc& Form = EveryQuestion()) noexcept(false)
		{
			Release(Home, PageOf(FJsonDoc::array({Form})), 0);
		}
		FFormWorld(const FFormWorld&) = delete;
		FFormWorld& operator=(const FFormWorld&) = delete;
		FFormWorld(FFormWorld&&) = delete;
		FFormWorld& operator=(FFormWorld&&) = delete;
		~FFormWorld() = default;
		[[nodiscard]] static FJsonDoc Messages(const Server::FHeaders& Who)
		{
			return On(Who, "website.message", "search", {{"fields", {"name", "person", "email", "phone", "answers", "path", "is_done", "partner_id"}}}).Body.at("records");
		}
	};
	FRemote SendFrom(const std::string& Address, const FJsonDoc& Answers, const FJsonDoc& More = FJsonDoc::object())
	{
		FJsonDoc Body{{"path", ""}, {"form", "f1"}, {"answers", Answers}, {"website", ""}};
		Body.update(More);
		const std::string Route = [] { // where the website's own script sends it
			const std::string Script = Visit("/site/assets/site.js").Body;
			const std::string Sends = "await fetch('";
			const size_t At = Script.find(Sends) + Sends.size();
			return Script.substr(At, Script.find('\'', At) - At);
		}();
		return AskAs({{Server::RemoteAddress, Address}}, "POST", Route, Body);
	}
	// From somebody else each time.
	FRemote Send(const FJsonDoc& Answers, const FJsonDoc& More = FJsonDoc::object())
	{
		static int Senders = 0;
		++Senders;
		return SendFrom("10.1." + std::to_string(Senders / 250) + "." + std::to_string(Senders % 250), Answers, More);
	}
	FJsonDoc With(size_t Nth, const FJsonDoc& Answer)
	{
		FJsonDoc Out = GoodAnswers();
		Out[Nth] = Answer;
		return Out;
	}

	void SendingTests()
	{
		Run("website forms: a stranger's answers become one message, cleaned of what no keyboard types", []
		{
			const FFormWorld World;
			const FRemote Sent = Send(GoodAnswers());
			CHECK_EQ(Sent.Error(), std::string());
			CHECK(Sent.Body == FJsonDoc({{"thanks", "We call you.\nSoon."}, {"onward", ""}}));
			const FJsonDoc Messages = FFormWorld::Messages(World.Second);
			CHECK_EQ(Messages.size(), size_t{1});
			CHECK(Messages[0]["name"] == "Repairs" && Messages[0]["person"] == "Mia" && Messages[0]["email"] == "mia@example.com" && Messages[0]["phone"] == "+32 (0)2 555-01.00/1" && Messages[0]["path"] == "/site" && Messages[0]["is_done"] == false);
			CHECK_EQ(Messages[0]["answers"].get<std::string>(), std::string("Bike\nOld blue one\n\nStory\nIt\nsqueaks\n\nName\nMia\n\nMail\nmia@example.com\n\nPhone\n+32 (0)2 555-01.00/1\n\nGears\n-7.5\n\nDay\n2027-02-28\n\nSize\nLarge & wide\n\nExtras\nBell\nLight\n\nAgreed\nYes"));
		});

		Run("website forms: an answer that does not fit its question is refused by its name, and nothing is kept", []
		{
			const FFormWorld World;
			const auto Wrong = std::to_array<std::pair<FJsonDoc, const char*>>({
				{With(0, " \n "), "\"Bike\" is still open."},
				{With(9, ""), "\"Agreed\" is still open."},
				{With(0, 7), "\"Bike\" cannot be read."},
				{With(0, FJsonDoc::array({"a"})), "\"Bike\" cannot be read."},
				{With(0, std::string(301, 'x')), "What you wrote for \"Bike\" is too long."},
				{With(1, std::string(5001, 'x')), "What you wrote for \"Story\" is too long."},
				{With(4, "12"), "\"Phone\" has to be a phone number."},
				{With(4, "+1 (2)"), "\"Phone\" has to be a phone number."},
				{With(4, "call 555 01 00"), "\"Phone\" has to be a phone number."},
				{With(5, "7 gears"), "\"Gears\" has to be a number."},
				{With(5, "nan"), "\"Gears\" has to be a number."},
				{With(6, "2027-02-29"), "\"Day\" has to be a day."},
				{With(7, "Huge"), "For \"Size\", choose from what is offered."},
				{With(8, "Bell"), "\"Extras\" cannot be read."},
				{With(8, FJsonDoc::array({"Horn"})), "For \"Extras\", choose from what is offered."},
				{With(8, FJsonDoc::array({"Bell", "Bell", "Bell", "Bell"})), "\"Extras\" cannot be read."},
				{FJsonDoc::array({"one"}), "The form was changed in the meantime. Load the page again, please."},
				{FJsonDoc(FJsonDoc::value_t::object), "The form was changed in the meantime. Load the page again, please."},
			});
			for (const auto& [Answers, Said] : Wrong)
			{
				const FRemote Refused = Send(Answers);
				CHECK_EQ(Refused.Status, 422);
				CHECK_EQ(Refused.Error(), std::string(Said));
			}
			for (const char* const Address : {"mia", "@example.com", "mia@", "mia@example", "mia@.com", "mia@example.", "mia@a@b.com", "mia mia@example.com"})
			{
				CHECK(Has(Send(With(3, Address)).Error(), "\"Mail\" has to be an e-mail address"));
			}
			CHECK_EQ(World.Messages(World.Writer).size(), size_t{0});
			CHECK_EQ(Send(With(0, std::string(300, 'x'))).Status, 200);
			CHECK_EQ(Send(With(1, std::string(5000, 'x'))).Status, 200);
			CHECK_EQ(Send(With(4, "009")).Status, 200);
		});

		Run("website forms: only a form that is published takes anything, on its page or in the footer", []
		{
			const FFormWorld World;
			const auto Gone = [](const FJsonDoc& More)
			{ return Send(GoodAnswers(), More).Status == 404; };
			CHECK(Gone({{"path", std::string("a\0b", 3)}}));
			CHECK(Gone({{"form", "f2"}}) && Gone({{"form", 1}}) && Gone({{"form", nullptr}}) && Gone({{"path", "none"}}) && Gone({{"path", "NONE"}}) && Gone({{"path", nullptr}, {"form", "p1"}}));
			CHECK_EQ(Keep(World.Writer, World.Home, GoodContent(), 1).Status, 200);
			CHECK_EQ(Send(GoodAnswers()).Status, 200); // a draft without it changes nothing for visitors
			CHECK_EQ(On(World.Writer, "website.page", "call/take_down", {{"ids", {World.Home}}, {"args", FJsonDoc::array()}}).Status, 200);
			CHECK(Gone(FJsonDoc::object()));
			FJsonDoc Shared = World.Shared();
			Shared["footer"] = PageOf(FJsonDoc::array({EveryQuestion(), {{"type", "title"}}})).at("sections");
			World.Share(Shared, 0);
			CHECK_EQ(Send(GoodAnswers()).Status, 200);
			CHECK_EQ(Send(GoodAnswers(), {{"path", "assets"}}).Status, 200); // from "there is no page here"
			CHECK(Gone({{"form", "p2"}}));                                   // the title beside it
			CHECK_EQ(World.Messages(World.Writer)[0]["path"], "/site");
		});

		Run("website forms: what is no message is refused, and a robot is thanked and forgotten", []
		{
			const FFormWorld World;
			for (const char* const Body : {"", "[]", "7", "{", "null"})
			{
				const int Status = Server::Handle("POST", "/site/assets/send", Body, {}).Status;
				CHECK(Status == 422 || Status == 404);
			}
			CHECK_EQ(Server::Handle("POST", "/site/assets/send", "{", {}).Status, 422);
			CHECK_EQ(Visit("/site/assets/send").Status, 404);
			CHECK_EQ(Server::Handle("POST", "/site", "{}", {}).Status, 405);
			const FRemote Robot = Send(FJsonDoc::array(), {{"website", "http://spam.example"}});
			CHECK(Robot.Status == 200 && Robot.Body["thanks"] == "We call you.\nSoon.");
			CHECK_EQ(World.Messages(World.Writer).size(), size_t{0});
		});

		Run("website forms: a form of which nothing must be answered takes no empty message, and has words of its own to say", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "to": "/site/thanks", "list": [{"title": "Words"}]})"));
			CHECK_EQ(Send(FJsonDoc::array({" "})).Error(), std::string("Nothing is filled in yet."));
			CHECK_EQ(Send("Hello").Error(), std::string("The form was changed in the meantime. Load the page again, please.")); // one answer, but in no list
			const FRemote Sent = Send(FJsonDoc::array({"Hello"}));
			CHECK(Sent.Body == FJsonDoc({{"thanks", "Thank you. We have your message."}, {"onward", "/site/thanks"}}));
			CHECK_EQ(World.Messages(World.Writer)[0]["name"], "Message");
		});

		Run("website forms: a message is from the first name that is filled in, where several are asked for", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [{"title": "Rider", "kind": "name"}, {"title": "Parent", "kind": "name"}]})"));
			CHECK_EQ(Send(FJsonDoc::array({"Ann", "Bob"})).Status, 200);
			CHECK_EQ(Send(FJsonDoc::array({"", "Bob"})).Status, 200);
			const FJsonDoc Sent = On(World.Writer, "website.message", "search", {{"fields", {"person"}}, {"order", "id"}}).Body.at("records");
			CHECK(Sent.size() == 2 && Sent[0]["person"] == "Ann" && Sent[1]["person"] == "Bob");
		});

		Run("website forms: a choice is taken as a browser sends it back, however it was written and however long", []
		{
			const std::string Long(400, 'x');
			FJsonDoc Form = ParseJson(R"({"id": "f1", "type": "form", "list": [{"title": "Size", "kind": "one"}, {"title": "Extras", "kind": "many", "choices": "A\tbell\u007f\nA lock"}]})");
			Form["list"][0]["choices"] = " Large \t (blue) \r\n" + Long;
			const FFormWorld World(Form);
			CHECK(Has(Visit("/site").Body, "<option>Large (blue)</option><option>" + Long + "</option>"));
			CHECK_EQ(Send(FJsonDoc::array({"Large (blue)", FJsonDoc::array({"A bell"})})).Status, 200);
			CHECK_EQ(Send(FJsonDoc::array({Long, FJsonDoc::array()})).Status, 200);
			CHECK_EQ(Send(FJsonDoc::array({Long + "x", FJsonDoc::array()})).Error(), std::string("For \"Size\", choose from what is offered."));
			CHECK_EQ(Send(FJsonDoc::array({"", FJsonDoc::array({"A bell", "A dog"})})).Error(), std::string("For \"Extras\", choose from what is offered."));
		});

		Run("website forms: who sent ten within ten minutes is asked to wait, and nobody else is", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [{"title": "Words"}]})"));
			const FJsonDoc Hello = FJsonDoc::array({"Hello"});
			for (int Nth = 0; Nth < 10; ++Nth)
			{
				CHECK_EQ(SendFrom("203.0.113.7", Hello).Status, 200);
			}
			const Server::FReply Late = Server::Handle("POST", "/site/assets/send", "{}", {{Server::RemoteAddress, "203.0.113.7"}});
			CHECK_EQ(Late.Status, 429);
			const int Wait = std::stoi("0" + Late.Header("Retry-After"));
			CHECK(Wait > 60 && Wait <= 600);
			CHECK_EQ(SendFrom("198.51.100.7", Hello).Status, 200);
			CHECK_EQ(World.Messages(World.Writer).size(), size_t{11});
			CHECK_EQ(Server::Handle("GET", "/site", "", {{Server::RemoteAddress, "203.0.113.7"}}).Status, 200); // the pages are theirs to read
		});

		Run("website forms: all answers of a message together are ten thousand characters at the most", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [{"title": "A", "kind": "long"}, {"title": "B", "kind": "long"}, {"title": "C"}]})"));
			const std::string Long(5000, 'x');
			CHECK_EQ(Send(FJsonDoc::array({Long, Long, ""})).Status, 200);
			const FRemote Refused = Send(FJsonDoc::array({Long, Long, "x"}));
			CHECK_EQ(Refused.Error(), std::string("Your answers are too long together. Make them shorter, please."));
			CHECK_EQ(World.Messages(World.Writer).size(), size_t{1});
		});

		// So many messages, all sent so many seconds ago; below 0: ahead, so that they are of this minute however slow the computer is.
		const auto Kept = [](size_t Count, int64_t SecondsAgo)
		{
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Ids = Env["website.message"].CreateMany(std::vector<FVals>(Count, Env.Vals({{"name", "x"}, {"answers", "y"}}))).Ids();
				Core::Owner(Env.Raw())->Store().Update("website_message", Ids, {{"create_date", Core::FVal::From(FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (SecondsAgo * 1000000)}).Raw)}});
				Env.Commit();
			});
		};
		static const auto OneLine = []
		{ return ParseJson(R"({"id": "f1", "type": "form", "list": [{"title": "Words"}]})"); };
		const auto Sent = []
		{ return Send(FJsonDoc::array({"Hello"})).Status; };

		Run("website forms: after ten thousand in a day seven hundred in ten minutes are taken, and none is kept out for long", [=]
		{
			struct FKept
			{
				size_t Older;
				int64_t SecondsAgo;
				size_t Newer;
				int64_t NewerSecondsAgo; // 90: of the ten minutes and not of the minute, for eight minutes more if the computer is slow
				int Then;
			};
			for (const auto& [Older, SecondsAgo, Newer, NewerSecondsAgo, Then] : {FKept{.Older = 9299, .SecondsAgo = 7200, .Newer = 700, .NewerSecondsAgo = 90, .Then = 429}, {.Older = 9301, .SecondsAgo = 7200, .Newer = 699, .NewerSecondsAgo = 90, .Then = 429}, {.Older = 10000, .SecondsAgo = 86401, .Newer = 700, .NewerSecondsAgo = 90, .Then = 200}, {.Older = 9300, .SecondsAgo = 7200, .Newer = 700, .NewerSecondsAgo = 601, .Then = 200}})
			{ // one short of the day's; of the ten minutes'; those of yesterday; and those of before the ten minutes
				const FFormWorld World(OneLine());
				Kept(Older, SecondsAgo);
				Kept(Newer, NewerSecondsAgo);
				CHECK_EQ(Sent(), 200);
				CHECK_EQ(Sent(), Then);
			}
		});

		Run("website forms: whoever sends while another's message is being kept waits for it, and is counted after it", [=]
		{
			const FFormWorld World(OneLine());
			Kept(699, -300);
			const Host::FEnvPtr Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			Env.LockKey("website.message taken"); // as the message that is the seven hundredth does
			const st_id Last = Base::Create(Env["website.message"], Env.Vals({{"name", "x"}, {"answers", "y"}})).Id();
			Core::Owner(Env.Raw())->Store().Update("website_message", {Last}, {{"create_date", Core::FVal::From(FValue(FDatetimeValue{FDatetimeValue::Now().Micros + (int64_t{300} * 1000000)}).Raw)}});
			int Told = 0;
			std::atomic<bool> bAnswered = false;
			std::thread Sending([&]
			{
				Told = Sent();
				bAnswered = true;
			});
			std::this_thread::sleep_for(std::chrono::milliseconds(200)); // whether it waits by now or comes later, the answer is the same
			const bool bWaited = !bAnswered;
			Env.Commit();
			Sending.join();
			CHECK(bWaited);
			CHECK_EQ(Told, 429);
		});

		Run("website forms: all networks of one customer together have eighty messages taken in ten minutes, and others go on", []
		{
			const FFormWorld World(OneLine());
			const auto SentFrom = [](int Network)
			{ return SendFrom(std::format("2001:db8:1:{:x}::1", Network), FJsonDoc::array({"Hello"})).Status; };
			for (int Nth = 0; Nth < 80; ++Nth)
			{
				CHECK_EQ(SentFrom(Nth), 200);
			}
			CHECK_EQ(SentFrom(80), 429);
			CHECK_EQ(SendFrom("2001:db8:2::1", FJsonDoc::array({"Hello"})).Status, 200);
		});

		Run("website forms: the seven hundred and first message within a minute is asked to wait, whoever sends it", [=]
		{
			const FFormWorld World(OneLine());
			Kept(699, -300);
			CHECK_EQ(Sent(), 200);
			CHECK_EQ(Sent(), 429);
			CHECK_EQ(On(World.Writer, "website.message", "count").Body.at("count"), 700);
			const FFormWorld Later(OneLine());
			Kept(700, 61);
			CHECK_EQ(Sent(), 200);
		});
	}

	void DrawingTests()
	{
		Run("website forms: a form asks each question as it may be answered, and may be sent to this server alone", []
		{
			const FFormWorld World;
			const Server::FReply Page = Visit("/site");
			CHECK(Has(Page.Header("Content-Security-Policy"), "; connect-src 'self'"));
			for (const char* const Part : {
					 R"(<form class="form" data-form="f1" data-path="" data-failed="This could not be sent. Try again in a while, please.">)",
					 R"(<div class="question" data-kind="line"><label for="f1-1">Bike<i aria-hidden="true"> *</i></label><input id="f1-1" type="text" required></div>)",
					 R"(<div class="question" data-kind="long"><label for="f1-2">Story</label><textarea id="f1-2" rows="5"></textarea><small>Take your time</small></div>)",
					 R"(<input id="f1-3" type="text" autocomplete="name">)",
					 R"(<input id="f1-4" type="email" autocomplete="email" required>)",
					 R"(<input id="f1-5" type="tel" autocomplete="tel">)",
					 R"(<input id="f1-6" type="number" step="any">)",
					 R"(<input id="f1-7" type="date">)",
					 R"(<select id="f1-8"><option value="">Choose</option><option>Small</option><option>Large &amp; wide</option></select>)",
					 R"(<fieldset class="question" data-kind="many"><legend>Extras</legend><label class="tick"><input type="checkbox" value="Bell"><span>Bell</span></label>)",
					 R"(<div class="question" data-kind="yes"><label class="tick"><input type="checkbox" required><span>Agreed<i aria-hidden="true"> *</i></span></label></div>)",
					 R"(<label class="unseen" aria-hidden="true">Website<input name="website" tabindex="-1" autocomplete="off"></label>)",
					 "<noscript><p>This form is sent with JavaScript, which is switched off in your browser.</p></noscript>",
					 R"(<button class="button full" type="submit">Send it</button></form>)",
				 })
			{
				CHECK(Has(Page.Body, Part));
			}
			CHECK(Has(World.Drawn(PageOf(FJsonDoc::array({EveryQuestion()}))), R"(<button class="button full" type="button" data-label="label">Send it</button>)"));
			World.Release(World.Home, GoodContent(), 1);
			CHECK(!Has(Visit("/site").Header("Content-Security-Policy"), "connect-src"));
		});
	}

	void InboxTests()
	{
		Run("website forms: editors alone read the messages, and nobody writes one from inside", []
		{
			const FFormWorld World;
			CHECK_EQ(Send(GoodAnswers()).Status, 200);
			const FJsonDoc Id = On(World.Writer, "website.message", "search", FJsonDoc::object()).Body.at("ids").at(0);
			for (const Server::FHeaders& Who : {World.Reader, Server::FHeaders{}})
			{
				CHECK(On(Who, "website.message", "read", {{"ids", {Id}}, {"fields", {"answers"}}}).Status != 200);
			}
			CHECK(On(World.Writer, "website.message", "create", {{"values", {{"name", "x"}, {"answers", "y"}}}}).Status != 200);
			CHECK_EQ(On(World.Writer, "website.message", "write", {{"ids", {Id}}, {"values", {{"is_done", true}}}}).Status, 200);
			CHECK_EQ(On(World.Writer, "website.message", "unlink", {{"ids", {Id}}}).Status, 200);
		});

		Run("website forms: who sent a message becomes a contact once, made with the editor's own rights", []
		{
			const FFormWorld World;
			CHECK_EQ(Send(GoodAnswers()).Status, 200);
			CHECK_EQ(Send(With(2, "Mia again")).Status, 200);
			FJsonDoc Nameless = With(2, "");
			Nameless[3] = "someone@example.com";
			CHECK_EQ(Send(Nameless).Status, 200);
			const FJsonDoc Ids = On(World.Writer, "website.message", "search", {{"order", "id"}}).Body.at("ids");
			const FRemote Made = On(World.Writer, "website.message", "call/make_contact", {{"ids", Ids}, {"args", FJsonDoc::array()}});
			CHECK_EQ(Made.Error(), std::string());
			CHECK(Made.Body["result"] == true);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Mia = Base::Search(Env["res.partner"], FDomain{{.Field = "email", .OperatorCode = ST_EQ, .Value = "mia@example.com"}});
				const FRecordset Other = Base::Search(Env["res.partner"], FDomain{{.Field = "email", .OperatorCode = ST_EQ, .Value = "someone@example.com"}});
				CHECK(Mia.Num() == 1 && Mia.Get("name").AsStr() == "Mia" && Mia.Get("phone").AsStr() == "+32 (0)2 555-01.00/1");
				CHECK(Other.Num() == 1 && Other.Get("name").AsStr() == "someone@example.com");
				CHECK_EQ(Base::SearchCount(Env["website.message"], {{"partner_id", ST_EQ, FValue::Ref(Mia.Id())}}), 2);
			});
		});

		Run("website forms: an editor who may not make contacts makes none from a message either", []
		{
			const FFormWorld World;
			CHECK_EQ(Send(GoodAnswers()).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const st_id Editor = Env.Ref("website.group_website_editor").Id();
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids(&Editor, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const FJsonDoc Ids = On(Nia, "website.message", "search", FJsonDoc::object()).Body.at("ids");
			CHECK_EQ(Ids.size(), size_t{1});
			CHECK_EQ(On(Nia, "website.message", "call/make_contact", {{"ids", Ids}, {"args", FJsonDoc::array()}}).Status, 403);
			CHECK(World.Messages(World.Writer)[0]["partner_id"].is_null());
		});

		Run("website forms: two who say a name and no address are two contacts", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [{"title": "Name", "kind": "name"}]})"));
			CHECK_EQ(Send(FJsonDoc::array({"Ann"})).Status, 200);
			CHECK_EQ(Send(FJsonDoc::array({"Bob"})).Status, 200);
			const FJsonDoc Ids = On(World.Writer, "website.message", "search", FJsonDoc::object()).Body.at("ids");
			CHECK_EQ(On(World.Writer, "website.message", "call/make_contact", {{"ids", Ids}, {"args", FJsonDoc::array()}}).Error(), std::string());
			for (const FJsonDoc& Message : FFormWorld::Messages(World.Writer))
			{
				CHECK_EQ(Message["partner_id"]["name"], Message["person"]);
			}
		});

		Run("website forms: a message that names nobody makes no contact", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [{"title": "Words"}]})"));
			CHECK_EQ(Send(FJsonDoc::array({"Hello"})).Status, 200);
			const FJsonDoc Ids = On(World.Writer, "website.message", "search", FJsonDoc::object()).Body.at("ids");
			CHECK(Has(On(World.Writer, "website.message", "call/make_contact", {{"ids", Ids}, {"args", FJsonDoc::array()}}).Error(), "neither a name nor an e-mail address"));
		});
	}

	void AppsWebsiteFormTestsEach()
	{
		SendingTests();
		DrawingTests();
		InboxTests();
	}
} // namespace

extern const FArea AppsWebsiteFormTests;
constinit const FArea AppsWebsiteFormTests("website forms", {}, AppsWebsiteFormTestsEach);
