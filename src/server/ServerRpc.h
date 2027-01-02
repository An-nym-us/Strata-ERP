// JSON-RPC 2.0: one call or a batch of them in one request. An AI agent's calls (ServerMcp.cpp) are of the same shape.
#pragma once
#include "login/Auth.h"
#include "server/ServerReply.h"

#include <functional>
#include <string>

namespace Strata::Server
{
	// What stopped a call of JSON-RPC 2.0.
	struct FRpcError
	{
		int Code;
		std::string Message;
	};

	// Runs `Body`, turning whatever stops it into a JSON-RPC error. False if it was stopped. That the classes are not the
	// database's any more goes on as it is: the whole request is done again then.
	bool RpcGuard(const std::function<void()>& Body, FRpcError& ErrorText);

	FJson RpcReply(const FJson& Id, FJson Result, const FRpcError* ErrorText);

	// POST /api/rpc takes one call or a list of them (a batch):
	//   {"jsonrpc": "2.0", "id": 1, "method": "res.partner.search", "params": {"domain": [["name", "like", "A%"]]}}
	// "method" is "<model>.<action>", where the action is search, read, create,
	// write, unlink or a method of the model; "params" is what the plain route for
	// that action takes as its body. "info", "apps", "models" and "model" (with
	// {"model": ...}) describe the server.
	//
	// The calls of a batch run in the order given. On /api/rpc each is its own
	// transaction, so one can fail while the others are kept. On /api/rpc/atomic
	// the whole batch is one transaction: if a call fails, nothing is kept,
	// and it may last GBatchSeconds, as the rows it changed are kept from everybody else until its end.

	FReply AnswerJsonRpc(const Core::Auth::FWho& Who, const std::string& Body, bool bAtomic);
} // namespace Strata::Server
