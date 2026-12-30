// What the models, their fields and methods, and this server are: what a client learns before it asks for records.
#pragma once
#include "server/ServerRequest.h"

#include <cstdint>
#include <vector>

namespace Strata::Server
{
	// The types (ST_SIG codes) of a method's arguments.
	std::vector<uint64_t> ArgCodes(uint64_t MethodSignature);

	// The models that are there for the person asking, each in a line.
	FJson ModelsJson(const FRequest& ClientRequest);

	// What the person asking may do with the model's records besides reading them, by the rights
	// of their roles: a client leaves out the buttons that would be refused. A record rule may
	// still refuse a single record; that is found when it is tried.
	FJson MayJson(const FModelClass* Model);

	// GET /api/models/<model>: what a model is for the signed-in person asking, who is allowed something on it: its name,
	// what they may do (MayJson), the fields they may see, and its methods.
	FJson ModelJson(const FModelClass& Model);

	// This server: its version, the languages there are, and for administrators the apps in use.
	FJson InfoJson(const FRequest& ClientRequest);
} // namespace Strata::Server
