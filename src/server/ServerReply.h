// How a request is answered: as JSON, as a refusal with the status that goes with it, or as what went wrong.
#pragma once
#include "Strata/Server.h"

#include <json.hpp>

#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Server
{
	using FJson = nlohmann::ordered_json; // keeps fields in the order they were declared

	// A request that cannot be carried out, with the status to answer with. It is an std::exception, so that a thread that takes
	// up what goes wrong takes this up too: let through, it would end the thread, and the server with it.
	class FProblem : public std::runtime_error
	{
	public:
		FProblem(int InStatus, const std::string& Message, const char* InKind = "", FJson InDetails = {})
			: std::runtime_error(Message), AnswerStatus(InStatus), KindOfIt(InKind), DetailsOfIt(std::make_shared<const FJson>(std::move(InDetails)))
		{
		}
		FProblem(const FProblem&) = default;
		FProblem& operator=(const FProblem&) = default;
		FProblem(FProblem&&) = default;
		FProblem& operator=(FProblem&&) = default;
		~FProblem() override = default;
		[[nodiscard]] const char* what() const noexcept override;
		[[nodiscard]] int Status() const noexcept
		{
			return AnswerStatus;
		}
		// What the client is to do about it, when it can do more than show it ("LosesOwnAccess").
		[[nodiscard]] std::string_view Kind() const noexcept
		{
			return KindOfIt;
		}
		// What the client needs to do it, answered as the error's "details"; null: none.
		[[nodiscard]] const FJson& Details() const noexcept
		{
			return *DetailsOfIt;
		}

	private:
		int AnswerStatus;
		const char* KindOfIt;
		std::shared_ptr<const FJson> DetailsOfIt; // shared, as copying what is thrown may not go wrong
	};

	[[noreturn]] void RefuseRequest(int Status, const std::string& Message);

	// JSON as it is sent.
	std::string JsonText(const FJson& Json);
	FReply Reply(const FJson& Json, int Status = 200);

	// `Kind` is the name Odoo gives the refusal ("ValidationError"), for a program that reads the answer.
	FReply Problem(int Status, const std::string& Message, std::string_view Kind = "", const FJson& Details = {});
	// What somebody is told who should ask again in a moment: nothing of what they asked was done.
	FReply ComeAgain(const std::string& Why);
	// The same while the database cannot be reached, which is all that is said: why is in the log.
	FReply DatabaseAway();
	// What somebody is told where the connection to the database broke: nobody knows whether what they asked was done.
	FReply DatabaseLost();
	// What somebody is told where something went wrong that is not theirs to know: the log says what.
	FReply NotCarriedOut();
	// What somebody is told whose answer there is no room for. Not "come again": what was asked is done by then, and a
	// program that sent it again would do it twice.
	FReply NoRoomForAnswer();
	// The answer to what is done and kept by now: where there is no room for it, that is said.
	FReply ReplyOfDone(const FJson& Json);
	std::string TextOfDone(const FJson& Json);
	// The same text with each run of digits as one "#": requests for different records are one notice for the operator.
	std::string WithoutNumbers(std::string_view Text);

	// Does `Body`, the whole work of a request or of one call of several, again when it clashed with somebody else's, whether
	// that was found by the work or when its changes were kept. After the last try it is a refusal: 409, "Clash".
	void DoAgainOnClash(const std::function<void()>& Body);

	// Runs `Body`; what stops it becomes the answer that says so. `What` names the request in the server's log.
	FReply AnswerOrProblem(const std::string& What, const std::function<FReply()>& Body);

	// A name the client sent, as shown back in a message.
	std::string NameForMessage(std::string_view Text);

	// What a path under /api that leads nowhere is answered with. The list of apps is not named:
	// it is the administrators', and for anyone else it is one of these paths.
	std::string NoSuchPath(const std::string& Name);
} // namespace Strata::Server
