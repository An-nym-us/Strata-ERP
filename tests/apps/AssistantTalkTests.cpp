// How the assistant's providers are talked to (apps/studio/AssistantTalk.h): the question of each of the three ways, letter for letter
// as the documentation named there has it, where the key stands, and what is made of whatever comes back. Nothing is asked of anybody:
// the answers are made up after the documentation. No database.
#include "Harness.h"
#include "Strata/Sdk.h"
#include "worlds/FixedText.h"

#include <studio/AssistantTalk.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace Studio::Assistant;

namespace
{
	constexpr std::array<EWay, 3> AllWays{{EWay::Claude, EWay::OpenAi, EWay::DeepSeek}};

	std::string WordOfEnd(EEnd End)
	{
		const std::vector<std::pair<EEnd, const char*>> Names{{EEnd::Answered, "Answered"}, {EEnd::CutOff, "CutOff"}, {EEnd::WillNot, "WillNot"}, {EEnd::WrongKey, "WrongKey"}, {EEnd::NoMoney, "NoMoney"}, {EEnd::TooMany, "TooMany"}, {EEnd::NoSuchModel, "NoSuchModel"}, {EEnd::Away, "Away"}, {EEnd::Unreadable, "Unreadable"}};
		return std::ranges::find(Names, End, &std::pair<EEnd, const char*>::first)->second;
	}
	// All of what was read: how it ended, the units in and out, the words.
	std::string Told(EWay Way, int Status, std::string_view Body)
	{
		const FSaid Said = Read(Way, Status, Body);
		return WordOfEnd(Said.End) + " " + std::to_string(Said.UnitsIn) + " " + std::to_string(Said.UnitsOut) + " " + Said.Text;
	}
	// How it ended, where nothing was answered and nothing counted.
	std::string EndOf(EWay Way, int Status, std::string_view Body)
	{
		const std::string All = Told(Way, Status, Body);
		const std::string Nothing = " 0 0 ";
		return All.ends_with(Nothing) ? All.substr(0, All.size() - Nothing.size()) : "not nothing: " + All;
	}

	// ---- questions ----

	constexpr FFixedText ShapeText = R"({"type":"object","properties":{"text":{"type":"string"},"kind":{"type":"string"}},"required":["text","kind"],"additionalProperties":false})";

	FQuestion AskedOnce()
	{
		return {.Model = "a-model", .Rules = "Be brief.", .Told = {R"({"page":"Teapots"})", "Shorter, please."}, .Correction = {}, .Shape = FInOrder::parse(ShapeText)};
	}
	FQuestion AskedAgain()
	{
		FQuestion Out = AskedOnce();
		Out.Correction = FCorrection{R"({"text":"Pots"})", "It has no kind."};
		return Out;
	}
	std::string HeadersOf(const FToSend& Sent)
	{
		std::string Out;
		for (const auto& [Name, Value] : Sent.Headers)
		{
			Out += Name + ": " + Value + "\n";
		}
		return Out;
	}

	// ---- answers, as the documentation shows them, each with members nobody told us of ----

	// Of Claude: what stands in "content", and why it stopped.
	std::string Message(const std::string& Blocks, const std::string& Stop, const std::string& Usage = "{}")
	{
		return R"({"id":"msg_1","type":"message","role":"assistant","model":"a-model","content":[)" + Blocks + R"(],"stop_reason":")" + Stop + R"(","stop_details":null,"later":{"new":[1]},"usage":)" + Usage + "}";
	}
	// Of OpenAI and DeepSeek: what stands in "output", the status, and what more is said of it.
	std::string Response(const std::string& Items, const std::string& Status, const std::string& More = R"("error":null,"incomplete_details":null)", const std::string& Usage = "null")
	{
		return R"({"id":"resp_1","object":"response","status":")" + Status + R"(",)" + More + R"(,"output":[)" + Items + R"(],"later":{"new":[1]},"usage":)" + Usage + "}";
	}
	std::string Block(const std::string& Text)
	{
		return R"({"type":"text","text":")" + Text + R"(","citations":null})";
	}
	std::string Part(const std::string& Text)
	{
		return R"({"type":"output_text","text":")" + Text + R"(","annotations":[]})";
	}
	std::string Item(const std::string& Parts, const std::string& More = "")
	{
		return R"({"type":"message","id":"msg_1","role":"assistant",)" + More + R"("content":[)" + Parts + "]}";
	}
	// A whole answer of any of them.
	std::string Whole(EWay Way, const std::string& Text, const std::string& Usage = "{}")
	{
		return Way == EWay::Claude ? Message(Block(Text), "end_turn", Usage) : Response(Item(Part(Text)), "completed", R"("error":null)", Usage);
	}
	// An error as each writes it: with its code and its type.
	std::string Error(EWay Way, const std::string& Code, const std::string& Type)
	{
		return Way == EWay::Claude ? R"({"type":"error","error":{"type":")" + Type + R"(","message":"secret words","details":{"error_code":")" + Code + R"("}},"request_id":"req_1"})" : R"({"error":{"message":"secret words","type":")" + Type + R"(","param":null,"code":")" + Code + R"("}})";
	}
	// An error that names no code and is known by its sentence, if at all.
	std::string ErrorSaying(const std::string& Sentence, const std::string& Type = "invalid_request_error")
	{
		return R"({"type":"error","error":{"message":")" + Sentence + R"(","type":")" + Type + R"("}})";
	}
	// A whole answer of OpenAI or DeepSeek that repeats the question's settings, with all that was thought, sealed.
	std::string Repeating(const std::string& Shape, const std::string& Sealed)
	{
		const std::string Settings = R"("error":null,"incomplete_details":null,"instructions":"Be brief.","store":false,"text":{"format":{"type":"json_schema","name":"answer","description":null,"strict":true,"schema":)" + Shape + "}}";
		return Response(R"({"type":"reasoning","id":"rs_1","summary":[],"encrypted_content":")" + Sealed + R"("},)" + Item(Part("words")), "completed", Settings);
	}
	// A shape of so many brackets within brackets.
	std::string DeepShape(size_t Brackets)
	{
		std::string Out = "{}";
		for (size_t Deep = 1; Deep < Brackets; ++Deep)
		{
			Out = R"({"items":)" + Out + "}";
		}
		return Out;
	}

	void WritingTests()
	{
		Run("assistant talk: a question to Claude is written as its documentation has it", []
		{
			const FToSend Sent = Write(EWay::Claude, AskedOnce(), "sk-1");
			CHECK_EQ(Sent.Path, "/v1/messages");
			CHECK_EQ(HeadersOf(Sent), "Content-Type: application/json\nAuthorization: Bearer sk-1\nanthropic-version: 2026-10-21\n");
			CHECK_EQ(Sent.Body, R"({"model":"a-model","max_tokens":33000,"system":"Be brief.","messages":[{"role":"user","content":"{\"page\":\"Teapots\"}"},{"role":"user","content":"Shorter, please."}],"output_config":{"effort":"medium","format":{"type":"json_schema","schema":)" + ShapeText + "}}}");
			CHECK_EQ(Write(EWay::Claude, AskedAgain(), "sk-1").Body, R"({"model":"a-model","max_tokens":33000,"system":"Be brief.","messages":[{"role":"user","content":"{\"page\":\"Teapots\"}"},{"role":"user","content":"Shorter, please."},{"role":"assistant","content":"{\"text\":\"Pots\"}"},{"role":"user","content":"It has no kind."}],"output_config":{"effort":"medium","format":{"type":"json_schema","schema":)" + ShapeText + "}}}");
		});
		Run("assistant talk: a question to OpenAI is written as its documentation has it, and says that the answer is not to be stored", []
		{
			const FToSend Sent = Write(EWay::OpenAi, AskedOnce(), "sk-1");
			CHECK_EQ(Sent.Path, "/v1/responses");
			CHECK_EQ(HeadersOf(Sent), "Content-Type: application/json\nAuthorization: Bearer sk-1\n");
			CHECK_EQ(Sent.Body, R"({"model":"a-model","store":false,"max_output_tokens":33000,"reasoning":{"effort":"medium"},"input":[{"role":"developer","content":"Be brief."},{"role":"user","content":"{\"page\":\"Teapots\"}"},{"role":"user","content":"Shorter, please."}],"text":{"format":{"type":"json_schema","name":"answer","strict":true,"schema":)" + ShapeText + "}}}");
			CHECK_EQ(Write(EWay::OpenAi, AskedAgain(), "sk-1").Body, R"({"model":"a-model","store":false,"max_output_tokens":33000,"reasoning":{"effort":"medium"},"input":[{"role":"developer","content":"Be brief."},{"role":"user","content":"{\"page\":\"Teapots\"}"},{"role":"user","content":"Shorter, please."},{"role":"assistant","content":"{\"text\":\"Pots\"}","phase":"final_answer"},{"role":"user","content":"It has no kind."}],"text":{"format":{"type":"json_schema","name":"answer","strict":true,"schema":)" + ShapeText + "}}}");
		});
		Run("assistant talk: a question to DeepSeek is written as its documentation has it", []
		{
			const FToSend Sent = Write(EWay::DeepSeek, AskedOnce(), "sk-1");
			CHECK_EQ(Sent.Path, "/responses");
			CHECK_EQ(HeadersOf(Sent), "Content-Type: application/json\nAuthorization: Bearer sk-1\n");
			CHECK_EQ(Sent.Body, R"({"model":"a-model","instructions":"Be brief.","max_output_tokens":12000,"reasoning":{"effort":"none"},"input":[{"role":"user","content":"{\"page\":\"Teapots\"}"},{"role":"user","content":"Shorter, please."}],"text":{"format":{"type":"json_schema","name":"answer","schema":)" + ShapeText + "}}}");
			CHECK_EQ(Write(EWay::DeepSeek, AskedAgain(), "sk-1").Body, R"({"model":"a-model","instructions":"Be brief.","max_output_tokens":12000,"reasoning":{"effort":"none"},"input":[{"role":"user","content":"{\"page\":\"Teapots\"}"},{"role":"user","content":"Shorter, please."},{"role":"assistant","content":"{\"text\":\"Pots\"}"},{"role":"user","content":"It has no kind."}],"text":{"format":{"type":"json_schema","name":"answer","schema":)" + ShapeText + "}}}");
		});
		Run("assistant talk: the limit of an answer goes with what is asked for, and broken bytes are sent as a sign for none", []
		{
			FQuestion Question = AskedOnce();
			Question.LongestAnswer = 100;
			Question.Rules = "a\xff z";
			for (const auto& [Way, Limit] : std::vector<std::pair<EWay, std::string>>{{EWay::Claude, R"("max_tokens":25100,)"}, {EWay::OpenAi, R"("max_output_tokens":25100,)"}, {EWay::DeepSeek, R"("max_output_tokens":150,)"}})
			{
				const std::string Body = Write(Way, Question, "sk-1").Body;
				CHECK(Body.find(Limit) != std::string::npos);
				CHECK(Body.find("\"a\xef\xbf\xbd z\"") != std::string::npos);
			}
		});
	}

	void KeyTests()
	{
		Run("assistant talk: the key stands in one header and nowhere else", []
		{
			for (const EWay Way : AllWays)
			{
				const FToSend Sent = Write(Way, AskedAgain(), "!sk-~");
				CHECK_EQ(std::ranges::count_if(Sent.Headers, [](const auto& Header) noexcept
				{ return Header.second.find("!sk-~") != std::string::npos; }),
				         1);
				CHECK(Sent.Path.find("!sk-~") == std::string::npos);
				CHECK(Sent.Body.find("!sk-~") == std::string::npos);
			}
		});
		Run("assistant talk: a key that cannot stand in a header is refused, in words that do not repeat it", []
		{
			for (const std::string& Key : {std::string(), std::string("sk 1"), std::string(" sk"), std::string("sk\n"), std::string("sk\r\nX-More: 1"), std::string("sk\t"), std::string("sk\x7f"), std::string("sk\xc3\xa4"), std::string("sk\xe2\x80\x8b"), std::string("\xc2\xa0sk"), std::string("s\0k", 3)})
			{
				for (const EWay Way : AllWays)
				{
					CHECK_ERROR("This is not a key: one is a single word of plain letters, digits and signs.", Write(Way, AskedOnce(), Key));
					try
					{
						Write(Way, AskedOnce(), Key);
					}
					catch (const Strata::FError& Refused)
					{
						CHECK(Key.empty() || std::string_view(Refused.what()).find(Key) == std::string_view::npos);
					}
				}
			}
		});
	}

	void AnswerTests()
	{
		Run("assistant talk: an answer of Claude is its last text, and what it kept in store counts as sent", []
		{
			const std::string Usage = R"({"input_tokens":420,"cache_creation_input_tokens":30,"cache_read_input_tokens":5,"output_tokens":260,"output_tokens_details":{"thinking_tokens":190},"server_tool_use":null})";
			const std::string Thought = R"({"type":"thinking","thinking":"","signature":"RVg="},{"type":"redacted_thinking","data":"RVg="},)";
			CHECK_EQ(Told(EWay::Claude, 200, Message(Thought + Block(R"({\"text\":\"Pots\"})"), "end_turn", Usage)), R"(Answered 455 260 {"text":"Pots"})");
			CHECK_EQ(Told(EWay::Claude, 200, Message(Block("Here it is:") + "," + Block("{}") + R"(,{"type":"new_kind","text":"no"})", "end_turn")), "Answered 0 0 {}");
		});
		Run("assistant talk: an answer of OpenAI or DeepSeek is every text of its messages, but not what it thought or said on the way", []
		{
			const std::string Usage = R"({"input_tokens":140,"input_tokens_details":{"cached_tokens":9},"output_tokens":60,"output_tokens_details":{"reasoning_tokens":25},"total_tokens":200})";
			const std::string Thought = R"({"type":"reasoning","id":"rs_1","summary":[],"content":[{"type":"reasoning_text","text":"no"},{"type":"output_text","text":"no"}]},)";
			const std::string OnTheWay = Item(Part("no"), R"("phase":"commentary",)") + ",";
			for (const EWay Way : {EWay::OpenAi, EWay::DeepSeek})
			{
				const std::string Items = Thought + OnTheWay + Item(Part(R"({\"text\":)") + R"(,{"type":"new_kind","text":"no"},)" + Part(R"(\"Po)"), R"("phase":"final_answer",)") + "," + Item(Part(R"(ts\"})"), R"("phase":null,)");
				CHECK_EQ(Told(Way, 200, Response(Items, "completed", R"("error":null,"incomplete_details":null)", Usage)), R"(Answered 140 60 {"text":"Pots"})");
				CHECK_EQ(Told(Way, 200, "\n\n\r\n" + Whole(Way, "{}")), "Answered 0 0 {}"); // DeepSeek sends empty lines while one waits
			}
		});
		Run("assistant talk: every way an answer ends has its end, and only a whole one has words", []
		{
			for (const auto& [Stop, End] : std::vector<std::pair<std::string, std::string>>{{"max_tokens", "CutOff"}, {"model_context_window_exceeded", "CutOff"}, {"server_timeout", "CutOff"}, {"refusal", "WillNot"}, {"schema_enforcement_failed", "Away"}, {"stop_sequence", "Unreadable"}, {"tool_use", "Unreadable"}, {"pause_turn", "Unreadable"}, {"something_new", "Unreadable"}, {"", "Unreadable"}})
			{
				CHECK_EQ(Told(EWay::Claude, 200, Message(Block("half"), Stop, R"({"input_tokens":7,"output_tokens":3})")), End + " 7 3 ");
			}
			const std::string Refusal = R"({"type":"refusal","refusal":"secret words"})";
			for (const EWay Way : {EWay::OpenAi, EWay::DeepSeek})
			{
				for (const auto& [Status, More, End] : std::vector<std::tuple<std::string, std::string, std::string>>{
						 {"incomplete", R"("incomplete_details":{"reason":"max_output_tokens"})", "CutOff"},
						 {"incomplete", R"("incomplete_details":{"reason":"reasoning_deadline_exceeded"})", "CutOff"},
						 {"incomplete", R"("incomplete_details":null)", "CutOff"},
						 {"incomplete", R"("incomplete_details":{"reason":"content_filter"})", "WillNot"},
						 {"failed", R"("error":{"code":"server_error","message":"secret words"})", "Away"},
						 {"failed", R"("error":{"code":"rate_limit_exceeded","message":"secret words"})", "TooMany"},
						 {"failed", R"("error":{"code":"bio_policy","message":"secret words"})", "WillNot"},
						 {"failed", R"("error":{"code":"data_residency_mismatch","message":"secret words"})", "WrongKey"},
						 {"failed", R"("error":null)", "Away"},
						 {"queued", R"("error":null)", "Unreadable"},
						 {"in_progress", R"("error":null)", "Unreadable"},
						 {"cancelled", R"("error":null)", "Unreadable"},
						 {"something_new", R"("error":null)", "Unreadable"}})
				{
					CHECK_EQ(Told(Way, 200, Response(Item(Part("half")), Status, More, R"({"input_tokens":7,"output_tokens":3})")), End + " 7 3 ");
				}
				CHECK_EQ(EndOf(Way, 200, Response(Item(Refusal), "completed")), "WillNot");
				CHECK_EQ(EndOf(Way, 200, Response(Item(Refusal + "," + Part("half")), "completed")), "WillNot");
			}
		});
	}

	void ErrorTests()
	{
		Run("assistant talk: every error word of a provider has its end, whatever status it comes with", []
		{
			for (const auto& [Word, End] : std::vector<std::pair<std::string, std::string>>{{"authentication_error", "WrongKey"}, {"permission_error", "WrongKey"}, {"billing_error", "NoMoney"}, {"not_found_error", "NoSuchModel"}, {"request_too_large", "CutOff"}, {"rate_limit_error", "TooMany"}, {"conflict_error", "Away"}, {"api_error", "Away"}, {"timeout_error", "Away"}, {"overloaded_error", "Away"}, {"invalid_request_error", "Unreadable"}, {"something_new", "Unreadable"}})
			{
				CHECK_EQ(EndOf(EWay::Claude, 418, Error(EWay::Claude, "something_new", Word)), End);
			}
			CHECK_EQ(EndOf(EWay::Claude, 429, Error(EWay::Claude, "enforced_spend_limit_reached", "rate_limit_error")), "NoMoney");
			CHECK_EQ(EndOf(EWay::Claude, 429, Error(EWay::Claude, "contract_spend_limit_reached", "rate_limit_error")), "NoMoney");
			CHECK_EQ(EndOf(EWay::Claude, 400, Error(EWay::Claude, "organization_on_hold", "invalid_request_error")), "WrongKey");
			CHECK_EQ(EndOf(EWay::Claude, 400, Error(EWay::Claude, "claude_code_key_creator_not_member", "invalid_request_error")), "WrongKey");
			CHECK_EQ(EndOf(EWay::Claude, 503, Error(EWay::Claude, "authorization_check_inconclusive", "api_error")), "WrongKey");
			CHECK_EQ(EndOf(EWay::Claude, 503, Error(EWay::Claude, "authorization_check_unavailable", "api_error")), "Away");
			CHECK_EQ(EndOf(EWay::Claude, 429, Error(EWay::Claude, "ramp_limit_exceeded", "rate_limit_error")), "TooMany");
			CHECK_EQ(EndOf(EWay::Claude, 404, R"({"type":"error","error":{"type":"not_found_error","message":"secret words"}})"), "NoSuchModel");
			for (const auto& [Word, End] : std::vector<std::pair<std::string, std::string>>{{"credit_balance_exhausted", "NoMoney"}, {"organization_spend_limit_exceeded", "NoMoney"}, {"project_spend_limit_exceeded", "NoMoney"}, {"api_key_spend_limit_exceeded", "NoMoney"}, {"organization_usage_limit_exceeded", "NoMoney"}, {"insufficient_quota", "NoMoney"}, {"model_not_found", "NoSuchModel"}, {"context_length_exceeded", "CutOff"}, {"invalid_prompt", "WillNot"}, {"misalignment_policy_violation", "WillNot"}, {"bio_policy", "WillNot"}, {"data_residency_mismatch", "WrongKey"}, {"rate_limit_exceeded", "TooMany"}, {"slow_down", "TooMany"}, {"rate_limit_error", "TooMany"}, {"invalid_request_error", "Unreadable"}, {"something_new", "Unreadable"}})
			{
				for (const EWay Way : {EWay::OpenAi, EWay::DeepSeek})
				{
					CHECK_EQ(EndOf(Way, 418, Error(Way, Word, "something_new")), End);
					CHECK_EQ(EndOf(Way, 418, Error(Way, "something_new", Word)), End);
				}
			}
			CHECK_EQ(EndOf(EWay::OpenAi, 429, Error(EWay::OpenAi, "credit_balance_exhausted", "rate_limit_error")), "NoMoney"); // the code comes before the type
			CHECK_EQ(EndOf(EWay::OpenAi, 503, Error(EWay::OpenAi, "server_is_overloaded", "service_unavailable_error")), "Away");
		});
		Run("assistant talk: DeepSeek's filter names no code and is known by its sentence, which means nothing from the others", []
		{
			const std::string Filtered = R"({"error":{"message":"Content Exists Risk","type":"invalid_request_error","param":null,"code":"invalid_request_error"}})";
			CHECK_EQ(EndOf(EWay::DeepSeek, 400, Filtered), "WillNot");
			CHECK_EQ(EndOf(EWay::OpenAi, 400, Filtered), "Unreadable");
			CHECK_EQ(EndOf(EWay::Claude, 400, Filtered), "Unreadable");
		});
		Run("assistant talk: a limit in money set at Claude is known by how its sentence begins, which means nothing from the others", []
		{
			for (const std::string& Whose : {std::string(), std::string("workspace ")})
			{
				const std::string Sentence = "You have reached your specified " + Whose + "API usage limits. You will regain access on 2027-01-01 at 00:00 UTC.";
				CHECK_EQ(EndOf(EWay::Claude, 400, ErrorSaying(Sentence)), "NoMoney");
				CHECK_EQ(EndOf(EWay::OpenAi, 400, ErrorSaying(Sentence)), "Unreadable");
				CHECK_EQ(EndOf(EWay::DeepSeek, 400, ErrorSaying(Sentence)), "Unreadable");
				CHECK_EQ(EndOf(EWay::Claude, 400, ErrorSaying("messages.0: " + Sentence)), "Unreadable"); // it may repeat what was sent
				CHECK_EQ(EndOf(EWay::Claude, 429, ErrorSaying(Sentence, "rate_limit_error")), "TooMany");
			}
			CHECK_EQ(EndOf(EWay::Claude, 400, ErrorSaying("You have reached your specified")), "Unreadable");
		});
		Run("assistant talk: where no word says it the status does, and an answer that came with one is none", []
		{
			for (const EWay Way : AllWays)
			{
				for (const auto& [Status, End] : std::vector<std::pair<int, std::string>>{{400, "Unreadable"}, {401, "WrongKey"}, {402, "NoMoney"}, {403, "WrongKey"}, {404, "Unreadable"}, {408, "Away"}, {409, "Away"}, {413, "CutOff"}, {422, "Unreadable"}, {429, "TooMany"}, {499, "Unreadable"}, {500, "Away"}, {503, "Away"}, {504, "Away"}, {529, "Away"}, {599, "Away"}, {600, "Unreadable"}, {0, "Unreadable"}, {-1, "Unreadable"}, {201, "Unreadable"}, {302, "Unreadable"}})
				{
					for (const std::string& Body : {std::string(), std::string("<html>Bad gateway</html>"), std::string(R"({"error":"text"})"), std::string(R"({"error":{"type":7,"code":[],"message":{},"details":"text"}})"), Whole(Way, "words", R"({"input_tokens":7})"), std::string(LongestBody + 1, ' ')})
					{
						CHECK_EQ(EndOf(Way, Status, Body), End);
					}
				}
			}
		});
	}

	void StrangerTests()
	{
		Run("assistant talk: an answer that is no JSON or of another shape cannot be read", []
		{
			for (const EWay Way : AllWays)
			{
				for (const std::string& Body : {std::string(), std::string("  \n"), std::string("words"), std::string("null"), std::string("7"), std::string("[]"), std::string("{}"), std::string("\"text\""), std::string("\xff\xfe"), Error(Way, "a", "b"), Whole(Way, "words") + "}",
				                                std::string(R"({"content":[{"type":"text","text":"words"}],"stop_reason":7})"), std::string(R"({"content":[{"type":"text","text":"words"}]})"), std::string(R"({"status":["completed"],"output":[]})")})
				{
					CHECK_EQ(EndOf(Way, 200, Body), "Unreadable");
				}
			}
		});
		Run("assistant talk: an answer that ended well but holds no words is none, and the same question may do when sent again", []
		{
			for (const EWay Way : AllWays)
			{
				CHECK_EQ(EndOf(Way, 200, Whole(Way, "")), "Away");
				CHECK_EQ(EndOf(Way, 200, Whole(Way, "  \\n ")), "Away"); // DeepSeek sends spaces now and then
				CHECK_EQ(Told(Way, 200, Whole(Way, " a ")), "Answered 0 0  a ");
			}
			for (const std::string& Body : {Message("", "end_turn"), Message("7,null,[],\"text\",{}", "end_turn"), Message(R"({"type":"text"})", "end_turn"), Message(R"({"type":"text","text":7})", "end_turn"), Message(R"({"type":["text"],"text":"words"})", "end_turn"), std::string(R"({"content":"words","stop_reason":"end_turn"})")})
			{
				CHECK_EQ(EndOf(EWay::Claude, 200, Body), "Away");
				CHECK_EQ(EndOf(EWay::OpenAi, 200, Body), "Unreadable");
			}
			for (const std::string& Body : {Response("", "completed"), Response("7,null,[],\"text\",{}", "completed"), Response(Item(""), "completed"), Response(Item("7,null,[],{}"), "completed"), Response(Item(R"({"type":"output_text","text":7})"), "completed"), std::string(R"({"status":"completed","output":{"type":"message"}})"), std::string(R"({"status":"completed","output":[{"type":"message","content":"words"}]})")})
			{
				CHECK_EQ(EndOf(EWay::OpenAi, 200, Body), "Away");
				CHECK_EQ(EndOf(EWay::DeepSeek, 200, Body), "Away");
				CHECK_EQ(EndOf(EWay::Claude, 200, Body), "Unreadable");
			}
		});
		Run("assistant talk: an answer that repeats our rules and a shape 29 brackets deep, with all it thought, is read; one deeper is not", []
		{
			for (const EWay Way : {EWay::OpenAi, EWay::DeepSeek})
			{
				CHECK_EQ(Told(Way, 200, Repeating(ShapeText, std::string(150000, 'A'))), "Answered 0 0 words");
				CHECK_EQ(Told(Way, 200, Repeating(DeepShape(29), "")), "Answered 0 0 words");
				CHECK_EQ(EndOf(Way, 200, Repeating(DeepShape(30), "")), "Unreadable");
			}
		});
		Run("assistant talk: counts that are missing, odd or below zero are none", []
		{
			for (const EWay Way : AllWays)
			{
				for (const auto& [Count, Units] : std::vector<std::pair<std::string, std::string>>{{"0", "0"}, {"1", "1"}, {"-1", "0"}, {"1.5", "0"}, {"\"7\"", "0"}, {"null", "0"}, {"[7]", "0"}, {"true", "0"}, {"1000000000000", "1000000000000"}, {"1000000000001", "0"}, {"9223372036854775807", "0"}, {"9223372036854775808", "0"}, {"18446744073709551615", "0"}, {"99999999999999999999999", "0"}})
				{
					const std::string Usage = R"({"input_tokens":)" + Count + R"(,"output_tokens":)" + Count + "}";
					CHECK_EQ(Told(Way, 200, Whole(Way, "{}", Usage)), "Answered " + Units + " " + Units + " {}");
				}
				CHECK_EQ(Told(Way, 200, Whole(Way, "{}", R"({"input_tokens":4})")), "Answered 4 0 {}");
				CHECK_EQ(Told(Way, 200, Whole(Way, "{}", R"({"output_tokens":4})")), "Answered 0 4 {}");
				CHECK_EQ(Told(Way, 200, Whole(Way, "{}", "[4]")), "Answered 0 0 {}");
			}
		});
		Run("assistant talk: 256 KB and 32 brackets within brackets are read, and one more is not", []
		{
			for (const EWay Way : AllWays)
			{
				const std::string Answer = Whole(Way, "{}");
				const std::string Filled = Answer + std::string(262144 - Answer.size(), ' ');
				CHECK_EQ(Told(Way, 200, Filled), "Answered 0 0 {}");
				CHECK_EQ(EndOf(Way, 200, Filled + " "), "Unreadable");
				const auto Deep = [&](size_t Brackets) // within the bracket of the answer itself
				{ return R"({"deep":)" + std::string(Brackets, '[') + std::string(Brackets, ']') + "," + Answer.substr(1); };
				CHECK_EQ(Told(Way, 200, Deep(31)), "Answered 0 0 {}");
				CHECK_EQ(EndOf(Way, 200, Deep(32)), "Unreadable");
			}
		});
		Run("assistant talk: an answer broken off or changed anywhere is read without a fault, and has words only when it is whole", []
		{
			for (const EWay Way : AllWays)
			{
				const std::string Answer = Whole(Way, "words", R"({"input_tokens":7,"output_tokens":3})");
				for (size_t At = 0; At < Answer.size(); ++At)
				{
					CHECK_EQ(EndOf(Way, 200, std::string_view(Answer).substr(0, At)), "Unreadable");
					for (const char Letter : {'"', '{', ']', ',', '9', '\\', '\0', '\xff'})
					{
						std::string Changed = Answer;
						Changed[At] = Letter;
						const FSaid Said = Read(Way, 200, Changed);
						CHECK_EQ(Said.Text.empty(), Said.End != EEnd::Answered);
						CHECK(Read(Way, 500, Changed).Text.empty());
					}
				}
			}
		});
	}

	void AppsAssistantTalkTestsEach()
	{
		WritingTests();
		KeyTests();
		AnswerTests();
		ErrorTests();
		StrangerTests();
	}
} // namespace

extern const FArea AppsAssistantTalkTests;
constinit const FArea AppsAssistantTalkTests("assistant talk", {}, AppsAssistantTalkTestsEach);
