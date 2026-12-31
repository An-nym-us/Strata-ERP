// How the assistant's providers are talked to: a question written the way Claude, OpenAI or DeepSeek takes it, and what one of them
// sends back read as if a stranger had sent it. Functions over texts alone: nothing here connects anywhere, knows a record or logs.
// What a provider's documentation says stands beside the page it was read on and the day; when one changes, that page is looked up again.
#pragma once

#include "Documents.h"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace Studio::Assistant
{
	enum class EWay : uint8_t
	{
		Claude,
		OpenAi,
		DeepSeek
	};

	// JSON that is written in the order it was made in: a provider answers in the order a shape names its members in (read 2026-12-24:
	// https://developers.openai.com/api/docs/guides/structured-outputs).
	using FInOrder = nlohmann::ordered_json;

	// What one answered and why it did not fit, for the one time it is asked again. Only a whole answer can be corrected: every other
	// end leaves FSaid::Text empty, and then the question goes again as it was or not at all.
	struct FCorrection
	{
		std::string Answered;
		std::string WhyNot;
	};

	// None of the texts may be empty: Claude refuses an empty one.
	struct FQuestion
	{
		std::string Model;             // the provider's name for it
		std::string Rules;             // ours, the same for everybody
		std::vector<std::string> Told; // each in a turn of its own: the page, the wish
		std::optional<FCorrection> Correction;
		// The JSON Schema the answer should keep to. Each object names all its members in "required" and has "additionalProperties": false.
		// It may be 29 brackets deep: it comes back within the answer, three brackets down (LongestBody), and 32 are read.
		FInOrder Shape;
		int64_t LongestAnswer = 8000; // in the provider's units, without what it thinks before it answers
	};

	// What goes to the provider. The key stands in one of the headers: they are never logged.
	struct FToSend
	{
		std::string Path{};
		std::vector<std::pair<std::string, std::string>> Headers{};
		std::string Body{};
	};

	enum class EEnd : uint8_t
	{
		Answered,
		CutOff,      // the answer, or what was sent, is too long for it
		WillNot,     // it declined, or its filter did
		WrongKey,    // unknown, run out, not allowed to do this, or its account is held: somebody has to look after it
		NoMoney,     // nothing left, or a limit in money is reached
		TooMany,     // asked too often just now
		NoSuchModel, // unknown, withdrawn, or not for this key
		Away,        // out of order, overloaded, or nothing usable came this time: the same question may do when sent again
		Unreadable   // one side could not read the other: the same question will not do later either
	};

	struct FSaid
	{
		std::string Text{};   // of an answer that is whole; empty for every other end
		int64_t UnitsIn = 0;  // as the provider counts them; 0 where it does not say
		int64_t UnitsOut = 0; // with what it thought
		EEnd End = EEnd::Unreadable;
	};

	// Of what a provider sends back, in bytes. That is more than the answer: OpenAI and DeepSeek repeat the question's settings, so our
	// rules and the shape may stand in it again, and with "store" false OpenAI adds all it thought, sealed ("encrypted_content"). Read
	// 2026-12-24: https://developers.openai.com/api/reference/resources/responses/methods/create,
	// https://developers.openai.com/api/docs/guides/reasoning and https://api-docs.deepseek.com/api/create-response/.
	inline constexpr size_t LongestBody = 262144;

	// Units beside the answer for thinking, which counts towards the limit of Claude and of OpenAI. OpenAI names the number to begin with
	// (read 2026-12-24: https://developers.openai.com/api/docs/guides/reasoning).
	inline constexpr int64_t RoomToThink = 25000;

	// ---- the question ----

	// Whether a text can be a key: letters, digits and signs of ASCII alone. A line break would begin a header of its own.
	inline bool CanBeKey(std::string_view Key)
	{
		return !Key.empty() && std::ranges::all_of(Key, [](char Letter) noexcept
		{ return Letter > ' ' && Letter < '\x7f'; });
	}

	inline FInOrder TurnOf(const char* Role, const std::string& Text)
	{
		return {{"role", Role}, {"content", Text}};
	}

	// Everything said so far, the last by our side. An earlier answer goes back as plain text, without what was thought for it:
	// Claude takes an assistant's message without thinking blocks, but no conversation that ends with one (read 2026-12-24:
	//   https://platform.claude.com/docs/en/build-with-claude/thinking/reference/blocks and https://platform.claude.com/docs/en/api/errors);
	// OpenAI shows earlier turns as plain text (read 2026-12-24: https://developers.openai.com/api/docs/guides/conversation-state);
	// DeepSeek reads an assistant's message of plain text (read 2026-12-24: https://api-docs.deepseek.com/api/create-response/).
	inline void AddTurns(FInOrder& Turns, const FQuestion& Question)
	{
		for (const std::string& Text : Question.Told)
		{
			Turns.push_back(TurnOf("user", Text));
		}
		if (Question.Correction)
		{
			Turns.push_back(TurnOf("assistant", Question.Correction->Answered));
			Turns.push_back(TurnOf("user", Question.Correction->WhyNot));
		}
	}

	// POST /v1/messages at https://api.anthropic.com. All read 2026-12-24:
	//   the members              https://platform.claude.com/docs/en/api/messages/create
	//   the limit: about twice what is expected, thinking included. With OpenAI's room that holds up to 8,500 units of thinking beside
	//   an answer of 8,000. A high limit costs nothing by itself
	//                            https://platform.claude.com/docs/en/build-with-claude/structured-outputs/troubleshooting
	//                            https://platform.claude.com/docs/en/api/rate-limits
	//   the shape                https://platform.claude.com/docs/en/build-with-claude/structured-outputs
	//   the effort, said and not left to the model
	//                            https://platform.claude.com/docs/en/build-with-claude/effort
	//   no temperature: refused  https://platform.claude.com/docs/en/api/migration-2026-10-21
	inline FInOrder MessageBody(const FQuestion& Question)
	{
		FInOrder Turns = FInOrder::array();
		AddTurns(Turns, Question);
		return {
			{"model", Question.Model},
			{"max_tokens", Question.LongestAnswer + RoomToThink},
			{"system", Question.Rules},
			{"messages", std::move(Turns)},
			{"output_config", {{"effort", "medium"}, {"format", {{"type", "json_schema"}, {"schema", Question.Shape}}}}}};
	}

	// POST /v1/responses at https://api.openai.com. All read 2026-12-24:
	//   the members              https://developers.openai.com/api/reference/resources/responses/methods/create
	//   "store" false, or the answer is kept for 30 days to be asked for again. It does not switch off the logs against misuse: those
	//   may hold question and answer for up to 30 days, whatever is said here
	//                            https://developers.openai.com/api/docs/guides/your-data
	//   our rules as the first message, no temperature, the effort to begin with
	//                            https://developers.openai.com/api/docs/guides/latest-model?model=gpt-6.2-astra
	//   the room to think; "phase" of an earlier answer
	//                            https://developers.openai.com/api/docs/guides/reasoning
	//   the shape                https://developers.openai.com/api/docs/guides/structured-outputs
	inline FInOrder OpenAiBody(const FQuestion& Question)
	{
		FInOrder Turns = FInOrder::array();
		Turns.push_back(TurnOf("developer", Question.Rules));
		AddTurns(Turns, Question);
		for (FInOrder& Turn : Turns)
		{
			if (Turn["role"] == "assistant")
			{
				Turn["phase"] = "final_answer"; // no other is read as an answer (ReadResponse)
			}
		}
		return {
			{"model", Question.Model},
			{"store", false},
			{"max_output_tokens", Question.LongestAnswer + RoomToThink},
			{"reasoning", {{"effort", "medium"}}},
			{"input", std::move(Turns)},
			{"text", {{"format", {{"type", "json_schema"}, {"name", "answer"}, {"strict", true}, {"schema", Question.Shape}}}}}};
	}

	// POST /responses at https://api.deepseek.com: of its ways in the only one that takes a shape. All read 2026-12-24:
	//   the members, "none" for no thinking, no "strict"
	//                            https://api-docs.deepseek.com/api/create-response/
	//   our rules as "instructions", since one of its models takes a developer's message for a user's; no "store", as it knows none
	//                            https://api-docs.deepseek.com/guides/responses_api/
	//   what is sent does lie on its disks, to be read faster the next time, for some hours to days after it was last used. That is on
	//   for everybody, and the page names no way to switch it off
	//                            https://api-docs.deepseek.com/guides/kv_cache
	// Without thinking the answer alone counts. Half of it more is ours: the page asks for a limit that cuts no JSON
	// (https://api-docs.deepseek.com/guides/json_mode/).
	inline FInOrder DeepSeekBody(const FQuestion& Question)
	{
		FInOrder Turns = FInOrder::array();
		AddTurns(Turns, Question);
		return {
			{"model", Question.Model},
			{"instructions", Question.Rules},
			{"max_output_tokens", Question.LongestAnswer + Question.LongestAnswer / 2},
			{"reasoning", {{"effort", "none"}}},
			{"input", std::move(Turns)},
			{"text", {{"format", {{"type", "json_schema"}, {"name", "answer"}, {"schema", Question.Shape}}}}}};
	}

	// The question as the provider takes it, to be sent with POST. The key goes into one header and nowhere else, the same for all three;
	// one that cannot stand there is refused, in words that do not repeat it. All read 2026-12-24:
	//   Claude, and its newest version   https://platform.claude.com/docs/en/api/overview, https://platform.claude.com/docs/en/api/versioning
	//   OpenAI                           https://developers.openai.com/api/reference/overview
	//   DeepSeek                         https://api-docs.deepseek.com/
	inline FToSend Write(EWay Way, const FQuestion& Question, const std::string& Key)
	{
		if (!CanBeKey(Key))
		{
			throw Strata::FError(NSLOCTEXT("Studio", "NoKey", "This is not a key: one is a single word of plain letters, digits and signs. Copy it again, without anything before or behind it."));
		}
		FToSend Out;
		Out.Headers = {{"Content-Type", "application/json"}, {"Authorization", "Bearer " + Key}};
		FInOrder Body;
		if (Way == EWay::Claude)
		{
			Out.Path = "/v1/messages";
			Out.Headers.emplace_back("anthropic-version", "2026-10-21");
			Body = MessageBody(Question);
		}
		else if (Way == EWay::OpenAi)
		{
			Out.Path = "/v1/responses";
			Body = OpenAiBody(Question);
		}
		else
		{
			Out.Path = "/responses";
			Body = DeepSeekBody(Question);
		}
		// Bytes that are no letter go as U+FFFD: nlohmann would otherwise throw words of the question.
		Out.Body = Body.dump(-1, ' ', false, FInOrder::error_handler_t::replace);
		return Out;
	}

	// ---- the answer ----

	// What one of a provider's words means for us. A word that is not listed is passed over, as providers add new ones.
	struct FEndWord
	{
		std::string_view Word;
		EEnd End;
	};

	// Read 2026-12-24: https://platform.claude.com/docs/en/build-with-claude/handling-stop-reasons. The others belong to tools and to what
	// we never ask for. Where the shape was not kept, what came is thrown away and the same question may well do the next time:
	// https://platform.claude.com/docs/en/build-with-claude/structured-outputs/troubleshooting.
	inline constexpr std::array<FEndWord, 6> ClaudeStops{{
		{"end_turn", EEnd::Answered},
		{"max_tokens", EEnd::CutOff},
		{"model_context_window_exceeded", EEnd::CutOff},
		{"server_timeout", EEnd::CutOff},
		{"refusal", EEnd::WillNot},
		{"schema_enforcement_failed", EEnd::Away},
	}};

	// Codes first, then types. Read 2026-12-24: https://platform.claude.com/docs/en/api/errors, https://platform.claude.com/docs/en/api/rate-limits
	// and, for the codes, https://platform.claude.com/docs/en/api/messages/create. Of those, the ones for what we never send are left out.
	// authorization_check_inconclusive comes with 503, but trying again does not help: the provider has to be asked.
	// invalid_request_error comes with several statuses and says no more than they do, but for one sentence (IsOwnLimit).
	inline constexpr std::array<FEndWord, 15> ClaudeErrors{{
		{"enforced_spend_limit_reached", EEnd::NoMoney},
		{"contract_spend_limit_reached", EEnd::NoMoney},
		{"organization_on_hold", EEnd::WrongKey},
		{"claude_code_key_creator_not_member", EEnd::WrongKey},
		{"authorization_check_inconclusive", EEnd::WrongKey},
		{"authentication_error", EEnd::WrongKey},
		{"permission_error", EEnd::WrongKey},
		{"billing_error", EEnd::NoMoney},
		{"not_found_error", EEnd::NoSuchModel},
		{"request_too_large", EEnd::CutOff},
		{"rate_limit_error", EEnd::TooMany},
		{"conflict_error", EEnd::Away},
		{"api_error", EEnd::Away},
		{"timeout_error", EEnd::Away},
		{"overloaded_error", EEnd::Away},
	}};

	// OpenAI's codes and types. Read 2026-12-24: https://developers.openai.com/api/docs/guides/error-codes, and for bio_policy and
	// data_residency_mismatch, which stand in an answer that failed,
	// https://developers.openai.com/api/reference/resources/responses/methods/create. No page explains the latter. We take it for a key
	// whose project belongs to a region with an address of its own (https://developers.openai.com/api/docs/guides/data-residency.md):
	// it needs another key. Left out are a server's that is out of order, as whatever failed and is not listed is Away already, and those
	// for pictures and files, which we never send. DeepSeek writes its errors in OpenAI's form without saying which words stand there
	// (https://api-docs.deepseek.com/guides/search/), so these are known from it too.
	inline constexpr std::array<FEndWord, 15> ResponseErrors{{
		{"credit_balance_exhausted", EEnd::NoMoney},
		{"organization_spend_limit_exceeded", EEnd::NoMoney},
		{"project_spend_limit_exceeded", EEnd::NoMoney},
		{"api_key_spend_limit_exceeded", EEnd::NoMoney},
		{"organization_usage_limit_exceeded", EEnd::NoMoney},
		{"insufficient_quota", EEnd::NoMoney},
		{"model_not_found", EEnd::NoSuchModel},
		{"context_length_exceeded", EEnd::CutOff},
		{"invalid_prompt", EEnd::WillNot},
		{"misalignment_policy_violation", EEnd::WillNot},
		{"bio_policy", EEnd::WillNot},
		{"data_residency_mismatch", EEnd::WrongKey},
		{"rate_limit_exceeded", EEnd::TooMany},
		{"slow_down", EEnd::TooMany},
		{"rate_limit_error", EEnd::TooMany},
	}};

	inline std::optional<EEnd> EndOfWord(Strata::TListView<const FEndWord> Words, std::string_view Word)
	{
		const auto Found = std::ranges::find(Words, Word, &FEndWord::Word);
		return Found == Words.end() ? std::nullopt : std::optional<EEnd>(Found->End);
	}

	// ---- looking into what came: whatever is missing or of another kind is nothing, and never an error ----

	inline const FDocument* Inside(const FDocument* Outer, const char* Key)
	{
		return Outer != nullptr && Outer->is_object() ? MemberOf(*Outer, Key) : nullptr;
	}
	inline std::string_view WordsIn(const FDocument* Outer, const char* Key)
	{
		const FDocument* Member = Inside(Outer, Key);
		return Member != nullptr && Member->is_string() ? std::string_view(Member->get_ref<const std::string&>()) : std::string_view();
	}
	inline Strata::TListView<const FDocument> ItemsIn(const FDocument* Outer, const char* Key)
	{
		const FDocument* Member = Inside(Outer, Key);
		return Member != nullptr && Member->is_array() ? Strata::TListView<const FDocument>(Member->get_ref<const FDocument::array_t&>()) : Strata::TListView<const FDocument>();
	}
	// A count of units. One below zero, with decimals, or past what anybody could send is none. One past what a whole number of ours
	// holds turns out below zero here.
	inline int64_t CountIn(const FDocument* Outer, const char* Key)
	{
		constexpr int64_t Most = 1000000000000;
		const FDocument* Member = Inside(Outer, Key);
		const int64_t Units = Member != nullptr && Member->is_number_integer() ? Member->get<int64_t>() : 0;
		return Units < 0 || Units > Most ? 0 : Units;
	}

	// The words are kept only of an answer that is whole. A blank one is none: DeepSeek sends spaces now and then, and its page has the
	// same question sent again (read 2026-12-24: https://api-docs.deepseek.com/guides/json_mode/).
	inline FSaid SaidOf(EEnd End, std::string_view Text, int64_t In, int64_t Out)
	{
		const bool bBlank = Trimmed(Text).empty();
		const EEnd Real = End == EEnd::Answered && bBlank ? EEnd::Away : End;
		return {.Text = std::string(Real == EEnd::Answered ? Text : std::string_view()), .UnitsIn = In, .UnitsOut = Out, .End = Real};
	}

	// Claude's answer: blocks, of which those of thinking hold none of it, and the last text is the JSON. All read 2026-12-24:
	// https://platform.claude.com/docs/en/build-with-claude/structured-outputs, https://platform.claude.com/docs/en/api/messages/create,
	// and that the three counts together are what was sent: https://platform.claude.com/docs/en/api/rate-limits.
	inline FSaid ReadMessage(const FDocument& Document)
	{
		std::string_view Text;
		for (const FDocument& Block : ItemsIn(&Document, "content"))
		{
			if (WordsIn(&Block, "type") == "text")
			{
				Text = WordsIn(&Block, "text");
			}
		}
		const FDocument* Usage = Inside(&Document, "usage");
		const int64_t In = CountIn(Usage, "input_tokens") + CountIn(Usage, "cache_creation_input_tokens") + CountIn(Usage, "cache_read_input_tokens");
		return SaidOf(EndOfWord(ClaudeStops, WordsIn(&Document, "stop_reason")).value_or(EEnd::Unreadable), Text, In, CountIn(Usage, "output_tokens"));
	}

	// How an answer of OpenAI or DeepSeek ended. Read 2026-12-24: https://developers.openai.com/api/reference/resources/responses/methods/create
	// and https://api-docs.deepseek.com/api/create-response/.
	inline EEnd EndOfResponse(const FDocument& Document)
	{
		const std::string_view Status = WordsIn(&Document, "status");
		if (Status == "completed")
		{
			return EEnd::Answered;
		}
		if (Status == "incomplete")
		{
			return WordsIn(Inside(&Document, "incomplete_details"), "reason") == "content_filter" ? EEnd::WillNot : EEnd::CutOff;
		}
		return Status == "failed" ? EndOfWord(ResponseErrors, WordsIn(Inside(&Document, "error"), "code")).value_or(EEnd::Away) : EEnd::Unreadable;
	}

	// The answer of OpenAI or DeepSeek: the texts of all its messages one after the other, but for those said on the way
	// ("commentary"). One part that declines makes all of it a refusal, though the status is "completed". Read 2026-12-24:
	// https://developers.openai.com/api/docs/guides/text, https://developers.openai.com/api/docs/guides/reasoning (the phase),
	// https://developers.openai.com/api/docs/guides/structured-outputs and https://api-docs.deepseek.com/api/create-response/.
	inline FSaid ReadResponse(const FDocument& Document)
	{
		std::string Text;
		EEnd End = EndOfResponse(Document);
		for (const FDocument& Item : ItemsIn(&Document, "output"))
		{
			if (WordsIn(&Item, "type") != "message" || WordsIn(&Item, "phase") == "commentary")
			{
				continue;
			}
			for (const FDocument& Part : ItemsIn(&Item, "content"))
			{
				const std::string_view Kind = WordsIn(&Part, "type");
				End = Kind == "refusal" ? EEnd::WillNot : End;
				Text += Kind == "output_text" ? WordsIn(&Part, "text") : std::string_view();
			}
		}
		const FDocument* Usage = Inside(&Document, "usage");
		return SaidOf(End, Text, CountIn(Usage, "input_tokens"), CountIn(Usage, "output_tokens"));
	}

	// What an HTTP status alone says. All read 2026-12-24: https://platform.claude.com/docs/en/api/errors,
	// https://developers.openai.com/api/docs/guides/error-codes, https://api-docs.deepseek.com/quick_start/error_codes/.
	inline EEnd EndOfStatus(int Status)
	{
		switch (Status)
		{
			case 401:
			case 403:
				return EEnd::WrongKey;
			case 402:
				return EEnd::NoMoney;
			case 408:
			case 409:
				return EEnd::Away;
			case 413:
				return EEnd::CutOff;
			case 429:
				return EEnd::TooMany;
			default:
				return Status >= 500 && Status <= 599 ? EEnd::Away : EEnd::Unreadable;
		}
	}

	// Whether Claude says that a limit in money is reached which the administrator set there, for the account or a part of it. No code
	// says so: the page names how the sentence begins as the sign (read 2026-12-24: https://platform.claude.com/docs/en/api/rate-limits).
	inline bool IsOwnLimit(const FDocument* Error)
	{
		const std::string_view Sentence = WordsIn(Error, "message");
		return WordsIn(Error, "type") == "invalid_request_error" && (Sentence.starts_with("You have reached your specified API usage limits") || Sentence.starts_with("You have reached your specified workspace API usage limits"));
	}

	// How a question ended that was not answered: by the code, else the type, else the status. The sentence of an error is looked at only
	// where a page names it as the sign and no code stands there: for a limit of one's own at Claude, and for DeepSeek's filter (read
	// 2026-12-24: https://api-docs.deepseek.com/guides/safety/).
	inline EEnd EndOfError(EWay Way, int Status, const FDocument& Document)
	{
		const FDocument* Error = Inside(&Document, "error");
		if (Way == EWay::DeepSeek && Strata::HasPart(WordsIn(Error, "message"), "Content Exists Risk"))
		{
			return EEnd::WillNot;
		}
		const bool bClaude = Way == EWay::Claude;
		if (bClaude && IsOwnLimit(Error))
		{
			return EEnd::NoMoney;
		}
		const Strata::TListView<const FEndWord> Words = bClaude ? Strata::TListView<const FEndWord>(ClaudeErrors) : Strata::TListView<const FEndWord>(ResponseErrors);
		const std::string_view Code = bClaude ? WordsIn(Inside(Error, "details"), "error_code") : WordsIn(Error, "code");
		const std::optional<EEnd> ByType = EndOfWord(Words, WordsIn(Error, "type"));
		return EndOfWord(Words, Code).value_or(ByType.value_or(EndOfStatus(Status)));
	}

	// What a provider sent back, whatever it is: nothing in it can make this throw, and its words are nowhere but in FSaid::Text.
	inline FSaid Read(EWay Way, int Status, std::string_view Body)
	{
		FDocument Document;
		try
		{
			Document = Received(Body, LongestBody);
		}
		catch (const Strata::FError&)
		{ // too long, too deep or no JSON: the document stays null, which has no members, and the status may still say what it was
		}
		if (Status != 200)
		{
			return {.End = EndOfError(Way, Status, Document)};
		}
		return Way == EWay::Claude ? ReadMessage(Document) : ReadResponse(Document);
	}
} // namespace Studio::Assistant
