// JSON-RPC 2.0 (ServerRpc.h).
#include "server/ServerRpc.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/HeldMemory.h"
#include "basics/OutsideText.h"
#include "basics/WorkMeasure.h"
#include "login/Auth.h"
#include "models/ModelClass.h"
#include "server/LongAnswer.h"
#include "server/PublicDemo.h"
#include "server/ServerActions.h"
#include "server/ServerApps.h"
#include "server/ServerDescribe.h"
#include "server/ServerInput.h"
#include "server/ServerOutput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "storage/PostgresConnection.h"
#include "storage/Store.h"

#include <chrono>
#include <cstddef>
#include <exception>
#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{
		// What JSON-RPC calls a refusal that HTTP has a number for.
		constexpr int CodeOfStatus(int Status) noexcept
		{
			if (Status == 404 || Status == 403)
			{
				return -32601;
			}
			return Status == 409 ? -32001 : -32602;
		}
	} // namespace

	bool RpcGuard(const std::function<void()>& Body, FRpcError& ErrorText)
	{
		const auto Broken = [](const std::exception& Exception) // what went wrong is for the log, not for the client
		{
			std::cerr << "strata server: a JSON-RPC call failed: " << Core::ForLog(Exception) << "\n";
			return FRpcError{.Code = -32603, .Message = "the server could not carry out the call"};
		};
		try
		{
			Core::SayingRefusals(Body);
			return true;
		}
		catch (const FProblem& Problem)
		{
			if (Core::IsOtherClasses(Problem.what()))
			{ // no call's error: the whole request is done again with the classes there are now (AnswerOrProblem)
				throw;
			}
			ErrorText = {.Code = CodeOfStatus(Problem.Status()), .Message = Problem.what()};
		}
		catch (const FFault& Exception)
		{ // a bug in an app, or the connection to the database broke, maybe after all was kept: whoever called looks first
			ErrorText = Core::IsConnectionLost(Exception) ? FRpcError{.Code = -32603, .Message = Exception.what()} : Broken(Exception);
		}
		catch (const FError& Exception)
		{ // a model refused
			if (Core::IsOtherClasses(Exception.what()))
			{ // as above
				throw;
			}
			ErrorText = {.Code = -32000, .Message = Exception.what()};
		}
		catch (const FJson::exception&)
		{
			ErrorText = {.Code = -32602, .Message = "the params are not shaped the way this method expects"};
		}
		catch (const std::exception& Exception) // untested (never so): only a bug of the server's own comes here, as an app's comes as an FFault
		{
			ErrorText = Broken(Exception); // untested: as above
		}
		return false;
	}

	FJson RpcReply(const FJson& Id, FJson Result, const FRpcError* ErrorText)
	{
		FJson Json = FJson::object();
		Json["jsonrpc"] = "2.0";
		if (ErrorText != nullptr)
		{
			FJson Item = FJson::object();
			Item["code"] = ErrorText->Code;
			Item["message"] = ErrorText->Message;
			Json["error"] = std::move(Item);
		}
		else
		{
			Json["result"] = std::move(Result);
		}
		Json["id"] = Id;
		return Json;
	}

	namespace
	{

		// The calls without a dot in their name: they describe the server.
		FJson Describe(const FRequest& ClientRequest, const std::string& Method, const FJson& Params)
		{
			if (Method == "info")
			{
				return InfoJson(ClientRequest);
			}
			if (Method == "apps")
			{
				RefuseInPublicDemo(); // as GET /api/apps is, to everybody
			}
			if (Method == "apps" && IsAdministrator())
			{
				return AppsJson();
			}
			if (Method == "models")
			{
				return ModelsJson(ClientRequest);
			}
			if (Method == "model")
			{
				const FJson Name = Params.value("model", FJson());
				if (!Name.is_string())
				{
					RefuseRequest(400, "\"model\" is missing: the name of the model to describe");
				}
				return ModelJson(RequirePointed(FindModel(ClientRequest, Name.get_ref<const std::string&>())));
			}
			RefuseRequest(404, "there is no method '" + NameForMessage(Method) + "'; call '<model>.<action>', or info, models or model");
		}

		// What one call asks for, done within `ClientRequest`.
		FJson RunCall(FRequest& ClientRequest, const std::string& Method, const FJson& Params)
		{
			if (!Params.is_object())
			{
				RefuseRequest(400, R"("params" must be an object, like {"ids": [1]})");
			}
			const size_t DotAt = Method.rfind('.');
			if (DotAt == std::string::npos)
			{
				return Describe(ClientRequest, Method, Params);
			}
			FModelClass* Model = FindModel(ClientRequest, Method.substr(0, DotAt));
			return RunActionInContext(ClientRequest, Model, Method.substr(DotAt + 1), Params);
		}

		FReply RefuseAll(int Code, std::string Message)
		{
			const FRpcError ErrorText{.Code = Code, .Message = std::move(Message)};
			return Reply(RpcReply(nullptr, {}, &ErrorText));
		}

		// One call of a request, and what came of it.
		class FRpcCall
		{
		public:
			FRpcCall(const FJson& InCall, bool bInOneOfMany)
				: Call(&InCall), bOneOfMany(bInOneOfMany)
			{
			}
			FRpcCall(FRpcCall&&) = default; // they stand in a list
			FRpcCall(const FRpcCall&) = delete;
			FRpcCall& operator=(const FRpcCall&) = delete;
			FRpcCall& operator=(FRpcCall&&) = delete;
			~FRpcCall() = default;

			[[nodiscard]] bool IsDone() const noexcept
			{
				return bDone;
			}

			// Checks the call's shape and runs it: within `Shared`, or, without one, in an environment and a transaction of its own.
			void Run(const Core::Auth::FWho& Who, FRequest* Shared)
			{
				if (!IsWellFormed())
				{
					const auto Given = Call->find("id"); // of a call that is no object, none
					if (Given != Call->end() && (Given->is_string() || Given->is_number()))
					{
						Id = *Given;
					}
					SetError({.Code = -32600, .Message = R"(a call looks like {"jsonrpc": "2.0", "id": 1, "method": "res.partner.search", "params": {}})"});
					return;
				}
				bAnswer = Call->contains("id");
				Id = Call->value("id", FJson());
				AnsweredBefore = Core::FWorkMeasure::Answer();
				bDone = RpcGuard([&]
				{
					if (Shared)
					{
						RunWithin(*Shared);
						return;
					}
					const auto& Method = Call->at("method").get_ref<const std::string&>();
					const size_t DotAt = Method.rfind('.');
					const bool bOnlyReads = DotAt != std::string::npos && OnlyReads(Method.substr(DotAt + 1));
					DoAgainOnClash([&]
					{
						WorkInRequest(Who, bOnlyReads, [&](FRequest& ClientRequest)
						{
							RunWithin(ClientRequest);
							ClientRequest.KeepChanges();
						});
					});
				}, ErrorText);
				if (!bDone)
				{
					LetGoOfResult();
				}
			}

			// Whether somebody else changed the same records: then nothing of the transaction it ran in is worth keeping.
			[[nodiscard]] bool HasClashed() const noexcept
			{
				return !bDone && Core::IsClash(ErrorText.Message);
			}

			// What the call did is not kept, or it was never run.
			void SetError(FRpcError Why) noexcept
			{
				bDone = false;
				Result = nullptr;
				ErrorText = std::move(Why);
			}

			// Its reply joins `Out`; what it answers is then there alone, not here as well.
			void AddReply(FJson& Out)
			{
				if (bAnswer)
				{
					Out.push_back(RpcReply(Id, std::move(Result), bDone ? nullptr : &ErrorText));
				}
			}

		private:
			[[nodiscard]] bool IsWellFormed() const
			{
				if (!Call->is_object())
				{
					return false;
				}
				const FJson GivenId = Call->value("id", FJson());
				return Call->value("jsonrpc", FJson()) == "2.0" && Call->value("method", FJson()).is_string() && (GivenId.is_string() || GivenId.is_number() || GivenId.is_null());
			}

			// Nothing of it is answered, and what was counted for it is free for the calls after it.
			void LetGoOfResult() noexcept
			{
				Result = nullptr;
				Core::FWorkMeasure::AnswerIs(AnsweredBefore);
			}

			// The answers of all calls are held until the last is done, so they count together: a thousand calls hold no more
			// than one may.
			void RunWithin(FRequest& ClientRequest)
			{
				const FJson NoParams = FJson::object();
				LetGoOfResult(); // of a try before this one, which a clash ended
				Result = RunCall(ClientRequest, Call->at("method").get_ref<const std::string&>(), Call->contains("params") ? Call->at("params") : NoParams);
				if (bOneOfMany) // untested (always so; never so): the answers of a batch are not all held until its last call is done
				{
					Result = PutBy(std::move(Result));
				}
				Core::FWorkMeasure::AnswerIs(AnsweredBefore); // some of it was counted as it grew; now what is still held of it is, once
				CountAnswer(Result);
			}

			const FJson* Call;
			bool bOneOfMany;
			FJson Id{};          // none: null
			bool bAnswer = true; // false for a notification: a call without "id" gets no reply
			bool bDone = false;
			FJson Result{};
			size_t AnsweredBefore = 0; // what the calls before it had counted
			FRpcError ErrorText{.Code = 0, .Message = ""};
		};

		// Runs the calls one after the other in one transaction, which is kept when all went well; else which one failed. A clash
		// goes on to the caller, as the whole of it is to be done again.
		size_t RunInOne(const Core::Auth::FWho& Who, std::vector<FRpcCall>& Calls)
		{
			Core::FWorkMeasure::AnswerIs(0); // a try before this one is done again from its first call
			size_t Done = 0;
			WorkInRequest(Who, false, [&](FRequest& ClientRequest)
			{
				ClientRequest.Env()->bSavedAsWhole = true;
				for (; Done < Calls.size(); ++Done)
				{
					FRpcCall& Call = Calls.at(Done);
					ClientRequest.Env()->Transaction.AskChangesAgain(); // a batch may take minutes, and the rights of whoever sent it go meanwhile (602)
					Call.Run(Who, &ClientRequest);
					if (Call.HasClashed())
					{
						throw FError(std::string(Core::RefusalWords("40001")));
					}
					if (!Call.IsDone())
					{
						return;
					}
				}
				ClientRequest.KeepChanges();
			});
			return Done;
		}

		// Runs the calls in one environment and one transaction: all of them are kept, or none.
		void RunTogether(const Core::Auth::FWho& Who, std::vector<FRpcCall>& Calls)
		{
			const Core::FWorkMeasure::FSooner Ends(std::chrono::seconds(Core::GBatchSeconds.load()), "limit_time_batch"); // all its tries together
			size_t Failed = Calls.size();
			FRpcError Stopped{.Code = 0, .Message = ""};
			const bool bUp = RpcGuard([&]
			{ DoAgainOnClash([&]
			  { Failed = RunInOne(Who, Calls); }); }, Stopped);
			for (size_t Index = 0; Index < Calls.size(); ++Index)
			{
				if (!bUp)
				{ // the environment could not be opened, or the changes could not be saved, or somebody else changed the same records each time
					Calls.at(Index).SetError(Stopped);
				}
				else if (Failed < Calls.size() && Index != Failed)
				{
					Calls.at(Index).SetError({.Code = -32002, .Message = std::string(Index < Failed ? "not kept" : "not run") + ": call " + std::to_string(Failed + 1) + " of this batch failed, and the batch is all-or-nothing"});
				}
			}
		}

	} // namespace

	FReply AnswerJsonRpc(const Core::Auth::FWho& Who, const std::string& Body, bool bAtomic)
	{
		FReply Answer;
		FJson In;
		try
		{
			In = ReadBody(Body, true);
		}
		catch (const FJson::parse_error& Exception)
		{
			Answer = RefuseAll(-32700, "the request is not valid JSON (the problem is at character " + std::to_string(Exception.byte) + ")");
			return Answer;
		}
		const bool bBatch = In.is_array();
		if (bBatch && In.empty())
		{
			Answer = RefuseAll(-32600, "a batch needs at least one call");
			return Answer;
		}
		constexpr size_t MostCallsInBatch = 1000; // each call keeps its answer until all are done
		if (bBatch && In.size() > MostCallsInBatch)
		{
			Answer = RefuseAll(-32600, "a batch holds at most " + std::to_string(MostCallsInBatch) + " calls; send the rest in another");
			return Answer;
		}
		std::vector<FRpcCall> Calls;
		Calls.reserve((bBatch ? In.size() : 1));
		for (size_t Index = 0; Index < (bBatch ? In.size() : 1); ++Index)
		{
			Calls.emplace_back(bBatch ? In[Index] : In, bBatch);
		}
		if (bAtomic)
		{
			RunTogether(Who, Calls);
		}
		else
		{
			for (FRpcCall& Call : Calls)
			{
				Call.Run(Who, nullptr);
			}
		}
		FJson Out = FJson::array();
		for (FRpcCall& Call : Calls)
		{
			Call.AddReply(Out);
		}
		if (Out.empty())
		{ // only notifications: there is nothing to say
			Answer.Status = 204;
			return Answer;
		}
		Answer = ReplyOfDone(bBatch ? Out : Out[0]);
		return Answer;
	}

} // namespace Strata::Server
