// Forms on the website: what a stranger may send, that nothing else gets in, and what an editor makes of it.
#include "WebsiteWorld.h"
#include "basics/Values.h"
#include "Harness.h"
#include "records/Environment.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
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
		if (!Body.contains("edition"))
		{
			const std::string Path = Body["path"].is_string() ? Body["path"].get<std::string>() : std::string();
			Body["edition"] = EditionAt(HasPart(Path, '\0') ? std::string() : Path);
		}
		const std::string Route = [] { // where the website's own script sends it
			const std::string Script = Visit("/site/assets/site.js").Body;
			const std::string Sends = "await post('";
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
					 R"( data-path="" data-failed="This could not be sent. Try again in a while, please."><div class="question" data-kind="line">)",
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
			CHECK(Has(Page.Body, R"(<form class="form" data-form="f1" data-edition=")" + EditionAt("") + "\"") && !Has(EditionAt(""), "\""));
			CHECK(!Has(Page.Body, "\"stage\"") && !Has(Page.Body, "data-if") && !Has(Page.Body, "data-next") && !Has(Page.Body, "only-after"));
			CHECK(Has(World.Drawn(PageOf(FJsonDoc::array({EveryQuestion()}))), R"(<button class="button full" type="button" data-label="label">Send it</button>)"));
			World.Release(World.Home, GoodContent(), 1);
			CHECK(!Has(Visit("/site").Header("Content-Security-Policy"), "connect-src"));
		});
	}

	void StepTests()
	{
		Run("website forms: steps stand below each other for who has no script, each with its name, and ask no answer themselves", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [
			{"title": "Bike"}, {"title": "You", "kind": "step", "hint": "So that we can call"}, {"title": "Name", "kind": "name"}, {"kind": "step"}, {"title": "Day", "kind": "date"}]})"));
			const std::string Page = Visit("/site").Body;
			for (const char* const Part : {
					 R"( data-next="Next" data-back="Back" data-steps="Step {0} of {1}"><fieldset class="stage"><legend class="unseen">Step 1</legend><div class="question" data-kind="line"><label for="f1-1">Bike</label>)",
					 R"(</div></fieldset><fieldset class="stage"><legend>You</legend><p>So that we can call</p><div class="question" data-kind="name"><label for="f1-2">)",
					 R"(</div></fieldset><fieldset class="stage"><legend class="unseen">Step 3</legend><div class="question" data-kind="date"><label for="f1-3">)",
					 R"(<input id="f1-3" type="date"></div></fieldset><label class="unseen")",
				 })
			{
				CHECK(Has(Page, Part));
			}
			CHECK_EQ(Send(FJsonDoc::array({"Old", "", "Mia", "", ""})).Error(), std::string("The form was changed in the meantime. Load the page again, please."));
			CHECK_EQ(Send(FJsonDoc::array({"Old", "Mia", "2027-02-28"})).Error(), std::string());
			CHECK_EQ(World.Messages(World.Writer)[0]["answers"].get<std::string>(), std::string("Bike\nOld\n\nName\nMia\n\nDay\n2027-02-28"));
			const FRemote Refused = Send(FJsonDoc::array({"Old", "Mia", "soon"}));
			CHECK(Refused.Status == 422 && Refused.Body["error"]["question"] == 2 && Refused.Error() == "\"Day\" has to be a day.");
		});

		Run("website forms: a form that begins with a step has no other before it", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [{"title": "You", "kind": "step"}, {"title": "Name"}]})"));
			CHECK(Has(Visit("/site").Body, R"("><fieldset class="stage"><legend>You</legend><div class="question")"));
		});

		Run("website forms: answers to a form that asks something else by now are not taken for its own", []
		{
			const auto Edition = [](const FJsonDoc& Lines)
			{
				const FFormWorld World(FJsonDoc{{"id", "f1"}, {"type", "form"}, {"list", Lines}});
				return EditionAt("");
			};
			const FJsonDoc Lines = ParseJson(R"([{"title": "Size", "kind": "one", "choices": "S\nL", "key": "a"}, {"title": "Colour", "if_key": "a", "if_how": "is", "if_what": "L"}])");
			const std::string First = Edition(Lines);
			CHECK_EQ(First.size(), size_t{8});
			const std::tuple<size_t, const char*, const char*> Changes[] = {{0U, "title", "Width"}, {0U, "kind", "many"}, {0U, "choices", "S\nL\nXL"}, {1U, "if_how", "not"}, {1U, "if_what", "S"}};
			for (const auto& [Nth, Key, Value] : Changes)
			{
				FJsonDoc Other = Lines;
				Other[Nth][Key] = Value;
				CHECK(Edition(Other) != First);
			}
			CHECK(Edition(FJsonDoc::array({Lines[0], {{"title", "Colour"}}})) != First);
			CHECK(Edition(ParseJson(R"([{"title": "B"}, {"title": "A"}])")) != Edition(ParseJson(R"([{"title": "A"}, {"title": "B"}])")));
			// What a visitor answers is the same: another hint, a step more, an answer that is needed now.
			FJsonDoc Same = Lines;
			Same[0]["hint"] = "In cm";
			Same[0]["needed"] = true;
			Same.insert(Same.begin(), FJsonDoc{{"title", "First"}, {"kind", "step"}});
			CHECK_EQ(Edition(Same), First);
		});

		Run("website forms: an answer without the mark of the form, or with an older one, is not taken", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [{"title": "From"}, {"title": "To"}]})"));
			const FJsonDoc Answers = FJsonDoc::array({"Here", "There"});
			const std::string Older = EditionAt("");
			const std::string Changed = "The form was changed in the meantime. Load the page again, please.";
			World.Release(World.Home, PageOf(FJsonDoc::array({ParseJson(R"({"id": "f1", "type": "form", "list": [{"title": "To"}, {"title": "From"}]})")})), 1);
			CHECK_EQ(Send(Answers, {{"edition", Older}}).Error(), Changed);
			CHECK_EQ(Send(Answers, {{"edition", nullptr}}).Error(), Changed);
			CHECK_EQ(Send(Answers, {{"edition", ""}}).Error(), Changed);
			CHECK_EQ(World.Messages(World.Writer).size(), size_t{0});
			CHECK_EQ(Send(Answers).Status, 200);
		});
	}

	// What becomes of these answers: the message, or why there is none.
	std::string Taken(const FFormWorld& World, const FJsonDoc& Answers)
	{
		const FRemote Sent = Send(Answers);
		const FJsonDoc Newest = On(World.Writer, "website.message", "search", {{"fields", {"answers"}}, {"order", "id desc"}}).Body.at("records");
		return Sent.Status == 200 ? Newest[0]["answers"].get<std::string>() : Sent.Error();
	}

	void RuleTests()
	{
		Run("website forms: a question that waits for an answer is needed once that is given, and not kept before", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [
			{"title": "Size", "kind": "one", "choices": "Small\nLarge", "key": "size"},
			{"title": "Step", "kind": "step"},
			{"title": "Mail", "kind": "email", "needed": true, "if_key": "size", "if_how": "is", "if_what": "Large"}]})"));
			CHECK_EQ(Taken(World, FJsonDoc::array({"Small", ""})), std::string("Size\nSmall"));
			// Whatever is sent for what was not asked, even what no answer could be, is not looked at.
			for (const FJsonDoc& Odd : {FJsonDoc("mia@example.com"), FJsonDoc("none"), FJsonDoc(7), FJsonDoc(nullptr), FJsonDoc::array({"a"}), FJsonDoc(std::string(20000, 'x'))})
			{
				CHECK_EQ(Taken(World, FJsonDoc::array({"Small", Odd})), std::string("Size\nSmall"));
			}
			CHECK(World.Messages(World.Writer)[0]["email"] == "");
			const FRemote Open = Send(FJsonDoc::array({"Large", " "}));
			CHECK(Open.Status == 422 && Open.Error() == "\"Mail\" is still open." && Open.Body["error"]["question"] == 1);
			CHECK_EQ(Taken(World, FJsonDoc::array({"Large", "mia@example.com"})), std::string("Size\nLarge\n\nMail\nmia@example.com"));
			CHECK_EQ(Taken(World, FJsonDoc::array({"", "mia@example.com"})), std::string("Nothing is filled in yet."));
		});

		Run("website forms: a question waits for a choice, for another one, for any answer or for none", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [
			{"title": "Extras", "kind": "many", "choices": "Bell\nBell and lock\nLock", "key": "x"},
			{"title": "Is", "if_key": "x", "if_how": "is", "if_what": "Bell"},
			{"title": "Not", "if_key": "x", "if_how": "not", "if_what": "Bell"},
			{"title": "Any", "if_key": "x", "if_how": "any"},
			{"title": "None", "if_key": "x", "if_how": "none"},
			{"title": "Plain", "if_key": "x", "if_what": "Lock"}]})"));
			const auto Asked = [&](const FJsonDoc& Extras)
			{
				std::string Out;
				const std::string Said = "\n" + Taken(World, FJsonDoc::array({Extras, "1", "1", "1", "1", "1"})) + "\n";
				for (const char* const Title : {"Is", "Not", "Any", "None", "Plain"})
				{
					Out += Has(Said, "\n" + std::string(Title) + "\n1\n") ? std::string(Title) + " " : "";
				}
				return Out;
			};
			CHECK_EQ(Asked(FJsonDoc::array()), std::string("Not None "));
			CHECK_EQ(Asked(FJsonDoc::array({"Bell"})), std::string("Is Any "));
			CHECK_EQ(Asked(FJsonDoc::array({"Bell and lock"})), std::string("Not Any "));
			CHECK_EQ(Asked(FJsonDoc::array({"Bell and lock", "Bell", "Lock"})), std::string("Is Any Plain "));
		});

		Run("website forms: a question waits for a tick, or for there being none", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [
			{"title": "Tick", "kind": "yes", "key": "t"},
			{"title": "Is", "if_key": "t", "if_how": "is", "if_what": "yes"},
			{"title": "Not", "if_key": "t", "if_how": "not", "if_what": "yes"}]})"));
			CHECK_EQ(Taken(World, FJsonDoc::array({"yes", "1", "1"})), std::string("Tick\nYes\n\nIs\n1"));
			CHECK_EQ(Taken(World, FJsonDoc::array({"", "1", "1"})), std::string("Not\n1"));
		});

		Run("website forms: who was not asked a question answered nothing to the ones that wait for it", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [
			{"title": "A", "kind": "one", "choices": "1\n2", "key": "a"},
			{"title": "B", "kind": "one", "choices": "1\n2", "key": "b", "if_key": "a", "if_what": "1"},
			{"title": "Is", "if_key": "b", "if_what": "1"},
			{"title": "Not", "if_key": "b", "if_how": "not", "if_what": "1"},
			{"title": "None", "if_key": "b", "if_how": "none"}]})"));
			CHECK_EQ(Taken(World, FJsonDoc::array({"1", "1", "x", "x", "x"})), std::string("A\n1\n\nB\n1\n\nIs\nx"));
			CHECK_EQ(Taken(World, FJsonDoc::array({"1", "2", "x", "x", "x"})), std::string("A\n1\n\nB\n2\n\nNot\nx"));
			CHECK_EQ(Taken(World, FJsonDoc::array({"2", "1", "x", "x", "x"})), std::string("A\n2\n\nNone\nx"));
		});

		Run("website forms: the page tells the script by numbers when a question is asked, and people in words", []
		{
			const FJsonDoc Form = ParseJson(R"({"id": "f1", "type": "form", "list": [
			{"title": "First", "kind": "step"},
			{"title": "Size <cm>", "kind": "one", "choices": "Small\nLarge", "key": "secretkey"},
			{"title": "Tick", "kind": "yes", "key": "tickkey"},
			{"title": "Is", "needed": true, "if_key": "secretkey", "if_what": "Large"},
			{"title": "Not", "kind": "yes", "needed": true, "if_key": "secretkey", "if_how": "not", "if_what": "Small"},
			{"title": "Any", "kind": "many", "choices": "a", "needed": true, "if_key": "secretkey", "if_how": "any"},
			{"title": "None", "if_key": "secretkey", "if_how": "none"},
			{"title": "Ticked", "if_key": "tickkey", "if_what": "yes"},
			{"title": "Unticked", "if_key": "tickkey", "if_how": "none"}]})");
			const FFormWorld World(Form);
			const std::string Page = Visit("/site").Body;
			const std::string Editor = World.Drawn(PageOf(FJsonDoc::array({Form})));
			for (const char* const Part : {
					 R"(<div class="question" data-kind="line" data-if="0" data-how="is" data-what="1" data-needed><label for="f1-3">Is<i aria-hidden="true"> *</i></label><input id="f1-3" type="text"><noscript><small class="only-after">Only if your answer to &quot;Size &lt;cm&gt;&quot; is &quot;Large&quot;.</small></noscript></div>)",
					 R"(data-kind="yes" data-if="0" data-how="not" data-what="0" data-needed><label class="tick"><input type="checkbox"><span>)",
					 R"(is not &quot;Small&quot;.</small>)",
					 R"(<fieldset class="question" data-kind="many" data-if="0" data-how="any"><legend>)",
					 R"(<small class="only-after">Only if you answered &quot;Size &lt;cm&gt;&quot;.</small>)",
					 R"( data-if="0" data-how="none"><label)",
					 R"(Only if you did not answer &quot;Size &lt;cm&gt;&quot;.)",
					 R"( data-if="1" data-how="is"><label)",
					 R"(Only if you ticked &quot;Tick&quot;.)",
					 R"( data-if="1" data-how="none"><label)",
					 R"(Only if you did not tick &quot;Tick&quot;.)",
				 })
			{
				CHECK(Has(Page, Part));
			}
			// What is long is named by its first hundred letters.
			std::string Hundred;
			for (int Nth = 0; Nth < 100; ++Nth)
			{
				Hundred += "é";
			}
			const auto Named = [&](const std::string& Title, const std::string& Choice)
			{
				FJsonDoc Long = Form;
				Long["list"][1]["title"] = Title;
				Long["list"][1]["choices"] = "Small\n" + Choice;
				Long["list"][3]["if_what"] = Choice;
				return World.Drawn(PageOf(FJsonDoc::array({Long})));
			};
			CHECK(Has(Named(Hundred, Hundred), "answer to &quot;" + Hundred + "&quot; is &quot;" + Hundred + "&quot;."));
			CHECK(Has(Named(Hundred + "é", Hundred + "é"), "answer to &quot;" + Hundred + "…&quot; is &quot;" + Hundred + "…&quot;."));
			CHECK(!Has(Page, "secretkey") && !Has(Page, "tickkey") && !Has(Editor, "secretkey"));
			CHECK(Has(Editor, R"(<input id="f1-3" type="text"><small class="only-after">Only if your)") && !Has(Editor, "<noscript>"));
		});

		Run("website forms: a rule that cannot be followed asks its question, whatever came past every check", []
		{
			const FFormWorld World(ParseJson(R"({"id": "f1", "type": "form", "list": [{"title": "Later"}]})"));
			for (const char* const Lines : {
					 R"([{"title": "Asked", "if_key": "k", "if_how": "any"}, {"title": "K", "key": "k"}])",                               // only a later one has it
					 R"([{"title": "Asked", "key": "k", "if_key": "k", "if_how": "any"}, {"title": "K"}])",                               // itself
					 R"([{"title": "K", "kind": "one", "choices": "a", "key": "k"}, {"title": "Asked", "if_key": "k", "if_what": "b"}])", // no such choice
					 R"([{"title": "K", "key": "k"}, {"title": "Asked", "if_key": "k", "if_what": ""}])",                                 // nothing to choose from
					 R"([{"title": "K", "kind": "yes", "key": "k"}, {"title": "Asked", "if_key": "k", "if_what": "no"}])",
					 R"([{"title": "K", "kind": "step", "key": "k"}, {"title": "K"}, {"title": "Asked", "if_key": "k", "if_how": "any"}])", // a step is no question
				 })
			{
				PutRaw("website_page", World.Home, "content", FValue(std::string_view(PageOf(FJsonDoc::array({{{"id", "f1"}, {"type", "form"}, {"list", ParseJson(Lines)}}})).dump())));
				CHECK(!Has(Visit("/site").Body, "data-if"));
				CHECK(Has(Taken(World, FJsonDoc::array({"", "x"})) + Taken(World, FJsonDoc::array({"x", ""})), "Asked\nx"));
			}
		});
	}

	void InboxTests()
	{
		Run("website forms: a form on a page hidden from search engines is taken as any other", []
		{
			const FFormWorld World;
			CHECK_EQ(On(World.Writer, "website.page", "write", {{"ids", {World.Home}}, {"values", {{"is_unlisted", true}}}}).Error(), std::string());
			CHECK_EQ(Send(GoodAnswers()).Status, 200);
			CHECK_EQ(World.Messages(World.Writer).size(), 1U);
		});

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
			const FJsonDoc Before = FFormWorld::Messages(World.Writer);
			for (const char* Said : {"name", "person", "email", "phone", "answers", "path"})
			{
				CHECK_EQ(On(World.Writer, "website.message", "write", {{"ids", {Id}}, {"values", {{Said, "Other words"}}}}).Error(), std::string("What a visitor wrote stays as it was sent."));
			}
			CHECK_EQ(On(World.Writer, "website.message", "write", {{"ids", {Id}}, {"values", {{"email", Before[0]["email"]}}}}).Error(), std::string()); // nothing is changed by it
			CHECK(World.Messages(World.Writer) == Before);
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
				CHECK_EQ(Base::SearchCount(Env["website.message"], {{.Field = "partner_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Mia.Id())}}), 2);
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
		StepTests();
		RuleTests();
		InboxTests();
	}
} // namespace

extern const FArea AppsWebsiteFormTests;
constinit const FArea AppsWebsiteFormTests("website forms", {}, AppsWebsiteFormTestsEach);
