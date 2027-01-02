// How a request is answered (ServerReply.h).
#include "server/ServerReply.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/LongText.h"
#include "basics/MemoryLimits.h"
#include "basics/OutsideText.h"
#include "basics/WorkMeasure.h"
#include "records/Connections.h"
#include "records/CurrentClasses.h"
#include "records/SavedWork.h"
#include "server/LongAnswer.h"
#include "server/ServerJobs.h"
#include "storage/Clashes.h"
#include "storage/PostgresConnection.h"
#include "storage/Store.h"

#include <cctype>
#include <exception>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Server
{

	const char* FProblem::what() const noexcept
	{
		try
		{
			return std::runtime_error::what();
		}
		catch (...) // the library of Visual Studio does not promise that it throws nothing
		{
			return "";
		}
	}

	[[noreturn]] void RefuseRequest(int Status, const std::string& Message)
	{
		throw FProblem(Status, Message);
	}

	std::string JsonText(const FJson& Json)
	{
		return Json.dump(-1, ' ', false, FJson::error_handler_t::replace); // text that is not UTF-8 never fails the reply
	}

	FReply Reply(const FJson& Json, int Status)
	{
		FReply Reply;
		Reply.Body = JsonText(Json);
		if (FLongAnswer* const Long = FLongAnswer::Current(); (Long != nullptr) && Long->HoldsParts(Reply.Body))
		{
			Reply = Long->ReplyWith(Reply.Body);
		}
		Reply.Status = Status;
		return Reply;
	}

	FReply ComeAgain(const std::string& Why)
	{
		FReply Out = Problem(503, Why, "busy");
		Out.Headers.emplace_back("Retry-After", "5");
		return Out;
	}

	FReply DatabaseAway()
	{
		return ComeAgain("the database cannot be reached at the moment: try again in a moment");
	}

	FReply DatabaseLost()
	{
		return Problem(500, Core::ConnectionLost, "connection_lost");
	}

	FReply NotCarriedOut()
	{
		return Problem(500, "the server could not carry out the request");
	}

	namespace
	{
		constexpr const char* NoRoomButKept = "the server has no room at this moment for an answer this long. What was changed is kept: do not send it again. To read what this would have said, ask for that in a moment, or for less at once";
	}

	FReply NoRoomForAnswer()
	{
		return Problem(507, NoRoomButKept);
	}

	std::string TextOfDone(const FJson& Json)
	{
		try
		{
			return Json.dump();
		}
		catch (const Core::FMemoryRefused&) // untested: it takes a server whose memory is used up between the work and its answer
		{
			return NoRoomButKept;
		}
	}

	FReply ReplyOfDone(const FJson& Json)
	{
		try
		{
			return Reply(Json);
		}
		catch (const Core::FMemoryRefused&) // untested: as above
		{
			return NoRoomForAnswer();
		}
	}

	FReply Problem(int Status, const std::string& Message, std::string_view Kind, const FJson& Details)
	{
		FJson Error = FJson::object();
		Error["message"] = Message;
		if (!Details.is_null())
		{
			Error["details"] = Details;
		}
		if (!Kind.empty())
		{
			Error["name"] = Kind;
		}
		FJson Json = FJson::object();
		Json["error"] = std::move(Error);
		return Reply(Json, Status);
	}

	std::string NameForMessage(std::string_view Text)
	{
		return Text.size() > 80 ? std::string(Text.substr(0, 80)) + "..." : std::string(Text);
	}

	std::string NoSuchPath(const std::string& Name)
	{
		return "there is no '" + NameForMessage(Name) + "' under /api; there are /api/models, /api/menus and /api/actions/<id>";
	}

	std::string WithoutNumbers(std::string_view Text)
	{
		std::string Out;
		for (const char Letter : Text)
		{
			const bool bDigit = std::isdigit(NumberCutTo<unsigned char>(Letter)) != 0;
			if (!bDigit)
			{
				Out += Letter;
			}
			else if (Out.empty() || Out.back() != '#')
			{
				Out += '#';
			}
		}
		return Out;
	}

	void DoAgainOnClash(const std::function<void()>& Body)
	{
		const auto Work = [&Body]
		{
			try
			{
				Body();
			}
			catch (const FProblem& Refusal)
			{ // a clash is found when the changes are kept, too (FRequest::KeepChanges)
				if (Core::IsClash(Refusal.what()))
				{
					throw FError(Refusal.what());
				}
				throw;
			}
		};
		try
		{
			Core::DoAgainOnClash(Work);
		}
		catch (const FError& Refusal)
		{
			if (Core::IsClash(Refusal.what()))
			{
				throw FProblem(409, Refusal.what(), "Clash");
			}
			throw;
		}
	}

	namespace
	{
		// What went wrong is for the log and the operator, not for the client. What was asked was a client's to write, too.
		FReply Broken(const std::string& What, const std::exception& Exception)
		{
			const std::string Asked = Core::PlainText(What, Core::EReader::Log);
			std::cerr << "strata server: " << Asked << " failed: " << Core::ForLog(Exception) << "\n";
			Host::NoteForOperator("server", WithoutNumbers(Asked), Asked + " failed: " + Core::PlainText(Exception.what(), Core::EReader::Page));
			return NotCarriedOut();
		}

		// A model refused: a missing value, a delete rule, an app's own check. Or nothing is wrong with what was asked, and the same
		// may do a moment later.
		FReply Refused(const FError& Exception)
		{
			const std::string_view Words = Exception.what();
			if (Words == Core::NoTurnCame || Words == Core::NoMemoryNow || Core::IsOtherClasses(Words)) // nothing of it was done
			{
				return ComeAgain(Exception.what());
			}
			if (Words == Core::SavedInPart)
			{ // without Retry-After: nobody is to send it again as it is
				return Problem(409, Core::SavedInPart, "SavedInPart");
			}
			if (Core::IsNoConnection(Exception))
			{ // it restarts, or another computer takes over. No notice: there is nowhere to write it, and the log has said why
				return DatabaseAway();
			}
			if (Words == Core::NoRoomForText)
			{ // while the work is under way only what reads writes a long text (ListInPieces); all else was kept before its answer
				return NoRoomForAnswer();
			}
			return Problem(422, Exception.what(), "UserError");
		}
	} // namespace

	FReply AnswerOrProblem(const std::string& What, const std::function<FReply()>& Body)
	{
		try
		{
			constexpr int TriesWithClasses = 3; // each after another change of the apps
			FReply Out;
			Core::DoWithCurrentClasses([&]
			{ DoAgainOnClash([&]
			  { Out = Body(); }); }, TakeUpClasses, TriesWithClasses);
			return Out;
		}
		catch (const FProblem& Refusal)
		{
			return Refusal.Kind() == "busy" ? ComeAgain(Refusal.what()) : Problem(Refusal.Status(), Refusal.what(), Refusal.Kind(), Refusal.Details());
		}
		catch (const FAccessError& Exception)
		{ // Odoo's AccessError: the user may not do this
			return Problem(403, Exception.what(), "AccessError");
		}
		catch (const FMissingError& Exception)
		{
			return Problem(404, Exception.what(), "MissingError");
		}
		catch (const FValidationError& Exception)
		{
			return Problem(422, Exception.what(), "ValidationError");
		}
		catch (const Core::FTooLargeToRead& Exception)
		{
			return Problem(413, Exception.what());
		}
		catch (const FFault& Exception)
		{ // a bug in an app, or the connection to the database broke: no notice, as there is nowhere to write it, and the log has said why
			return Core::IsConnectionLost(Exception) ? DatabaseLost() : Broken(What, Exception);
		}
		catch (const FError& Exception)
		{
			return Refused(Exception);
		}
		catch (const FJson::exception&)
		{
			return Problem(400, "the request is not shaped the way this action expects");
		}
		catch (const std::exception& Exception)
		{
			return Broken(What, Exception);
		}
		catch (...)
		{
			Host::NoteForOperator("server", WithoutNumbers(What), What + " failed"); // untested: nothing in Strata throws what is no exception
			return NotCarriedOut();
		}
	}

} // namespace Strata::Server
