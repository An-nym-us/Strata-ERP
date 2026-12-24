// JSON-RPC 2.0 (ServerRpc.h).
#include "server/ServerRpc.h"
#include "basics/OutsideJson.h"
#include "server/ServerActions.h"
#include "server/ServerApps.h"
#include "server/ServerDescribe.h"
#include "server/ServerRequest.h"
#include "storage/Store.h"

#include <iostream>
#include <vector>

namespace Strata::Server
{

	bool RpcGuard(const std::function<void()>& Body, FRpcError& ErrorText)
	{
		const auto Broken = [](const std::exception& Exception) // what went wrong is for the log, not for the client
		{
			std::cerr << "strata server: a JSON-RPC call failed: " << Exception.what() << "\n";
			return FRpcError{-32603, "the server could not carry out the call"};
		};
		try
		{
			Body();
			return true;
		}
		catch (const FProblem& Problem)
		{
			ErrorText = {Problem.Status == 404 || Problem.Status == 403 ? -32601 : Problem.Status == 409 ? -32001
			                                                                                             : -32602,
			             Problem.Message};
		}
		catch (const FFault& Exception)
		{ // a bug in an app
			ErrorText = Broken(Exception);
		}
		catch (const FError& Exception)
		{ // a model refused
			ErrorText = {-32000, Exception.what()};
		}
		catch (const FJson::exception&)
		{
			ErrorText = {-32602, "the params are not shaped the way this method expects"};
		}
		catch (const std::exception& Exception) // untested (never so): only a bug of the server's own comes here, as an app's comes as an FFault
		{
			ErrorText = Broken(Exception); // untested: as above
		}
		return false;
	}

	FJson RpcReply(const FJson& Id, const FJson* Result, const FRpcError* ErrorText)
	{
		FJson Json = FJson::object();
		Json["jsonrpc"] = "2.0";
		if (ErrorText)
		{
			FJson Item = FJson::object();
			Item["code"] = ErrorText->Code;
			Item["message"] = ErrorText->Message;
			Json["error"] = std::move(Item);
		}
		else
		{
			Json["result"] = *Result;
		}
		Json["id"] = Id;
		return Json;
	}

	namespace
	{

		// The calls without a dot in their name: they describe the server.
		FJson Describe(FRequest& ClientRequest, const std::string& Method, const FJson& Params)
		{
			if (Method == "info")
			{
				return InfoJson(ClientRequest);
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
				return ModelJson(FindModel(ClientRequest, Name.get_ref<const std::string&>()));
			}
			RefuseRequest(404, "there is no method '" + NameForMessage(Method) + "'; call '<model>.<action>', or info, models or model");
		}

		// What one call asks for, done within `ClientRequest`.
		FJson RunCall(FRequest& ClientRequest, const std::string& Method, const FJson& Params)
		{
			if (!Params.is_object())
			{
				RefuseRequest(400, "\"params\" must be an object, like {\"ids\": [1]}");
			}
			const size_t DotAt = Method.rfind('.');
			if (DotAt == std::string::npos)
			{
				return Describe(ClientRequest, Method, Params);
			}
			FModelClass* Model = FindModel(ClientRequest, Method.substr(0, DotAt));
			return RunActionInContext(ClientRequest, Model, Method.substr(DotAt + 1), Params);
		}

		const FJson NoId = nullptr;

		FReply RefuseAll(int Code, std::string Message)
		{
			const FRpcError ErrorText{Code, std::move(Message)};
			return Reply(RpcReply(NoId, nullptr, &ErrorText));
		}

		// One call of a request, and what came of it.
		class FRpcCall
		{
		public:
			explicit FRpcCall(const FJson& InCall)
				: Call(InCall)
			{
			}

			bool IsDone() const
			{
				return bDone;
			}

			// Checks the call's shape and runs it: within `Shared`, or, without one, in an environment and a transaction of its own.
			void Run(const Core::Auth::FWho& Who, FRequest* Shared)
			{
				if (!IsWellFormed())
				{
					const auto Given = Call.find("id"); // of a call that is no object, none
					if (Given != Call.end() && (Given->is_string() || Given->is_number()))
					{
						Id = *Given;
					}
					SetError({-32600, "a call looks like {\"jsonrpc\": \"2.0\", \"id\": 1, \"method\": \"res.partner.search\", \"params\": {}}"});
					return;
				}
				bAnswer = Call.contains("id");
				Id = Call.value("id", FJson());
				bDone = RpcGuard([&]
				{
					if (Shared)
					{
						RunWithin(*Shared);
						return;
					}
					DoAgainOnClash([&]
					{
						FRequest ClientRequest(Who);
						RunWithin(ClientRequest);
						ClientRequest.KeepChanges();
					});
				}, ErrorText);
			}

			// Whether somebody else changed the same records: then nothing of the transaction it ran in is worth keeping.
			bool HasClashed() const
			{
				return !bDone && Core::IsClash(ErrorText.Message);
			}

			// What the call did is not kept, or it was never run.
			void SetError(FRpcError Why)
			{
				bDone = false;
				ErrorText = std::move(Why);
			}

			void AddReply(FJson& Out) const
			{
				if (bAnswer)
				{
					Out.push_back(RpcReply(Id, &Result, bDone ? nullptr : &ErrorText));
				}
			}

		private:
			bool IsWellFormed() const
			{
				if (!Call.is_object())
				{
					return false;
				}
				const FJson GivenId = Call.value("id", FJson());
				return Call.value("jsonrpc", FJson()) == "2.0" && Call.value("method", FJson()).is_string() && (GivenId.is_string() || GivenId.is_number() || GivenId.is_null());
			}

			void RunWithin(FRequest& ClientRequest)
			{
				static const FJson NoParams = FJson::object();
				Result = RunCall(ClientRequest, Call["method"].get_ref<const std::string&>(), Call.contains("params") ? Call["params"] : NoParams);
			}

			const FJson& Call;
			FJson Id;            // none: null
			bool bAnswer = true; // false for a notification: a call without "id" gets no reply
			bool bDone = false;
			FJson Result;
			FRpcError ErrorText{0, ""};
		};

		// Runs the calls one after the other in one transaction, which is kept when all went well; else which one failed. A clash
		// goes on to the caller, as the whole of it is to be done again.
		size_t RunInOne(const Core::Auth::FWho& Who, std::vector<FRpcCall>& Calls)
		{
			FRequest ClientRequest(Who);
			for (size_t Index = 0; Index < Calls.size(); ++Index)
			{
				Calls[Index].Run(Who, &ClientRequest);
				if (Calls[Index].HasClashed())
				{
					throw FError(std::string(Core::RefusalWords("40001")));
				}
				if (!Calls[Index].IsDone())
				{
					return Index;
				}
			}
			ClientRequest.KeepChanges();
			return Calls.size();
		}

		// Runs the calls in one environment and one transaction: all of them are kept, or none.
		void RunTogether(const Core::Auth::FWho& Who, std::vector<FRpcCall>& Calls)
		{
			size_t Failed = Calls.size();
			FRpcError Stopped{0, ""};
			const bool bUp = RpcGuard([&]
			{ DoAgainOnClash([&]
			  { Failed = RunInOne(Who, Calls); }); }, Stopped);
			for (size_t Index = 0; Index < Calls.size(); ++Index)
			{
				if (!bUp)
				{ // the environment could not be opened, or the changes could not be saved, or somebody else changed the same records each time
					Calls[Index].SetError(Stopped);
				}
				else if (Failed < Calls.size() && Index != Failed)
				{
					Calls[Index].SetError({-32002, std::string(Index < Failed ? "not kept" : "not run") + ": call " + std::to_string(Failed + 1) +
					                                   " of this batch failed, and the batch is all-or-nothing"});
				}
			}
		}

	} // namespace

	FReply AnswerJsonRpc(const Core::Auth::FWho& Who, const std::string& Body, bool bAtomic)
	{
		FJson In;
		try
		{
			In = Core::ReadOutsideJson(Body, true);
		}
		catch (const FJson::parse_error& Exception)
		{
			return RefuseAll(-32700, "the request is not valid JSON (the problem is at character " + std::to_string(Exception.byte) + ")");
		}
		const bool bBatch = In.is_array();
		if (bBatch && In.empty())
		{
			return RefuseAll(-32600, "a batch needs at least one call");
		}
		constexpr size_t MostCallsInBatch = 1000; // each call keeps its answer until all are done
		if (bBatch && In.size() > MostCallsInBatch)
		{
			return RefuseAll(-32600, "a batch holds at most " + std::to_string(MostCallsInBatch) + " calls; send the rest in another");
		}
		std::vector<FRpcCall> Calls;
		for (size_t Index = 0; Index < (bBatch ? In.size() : 1); ++Index)
		{
			Calls.emplace_back(bBatch ? In[Index] : In);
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
		for (const FRpcCall& Call : Calls)
		{
			Call.AddReply(Out);
		}
		if (Out.empty())
		{ // only notifications: there is nothing to say
			FReply None;
			None.Status = 204;
			return None;
		}
		return Reply(bBatch ? Out : Out[0]);
	}

} // namespace Strata::Server
