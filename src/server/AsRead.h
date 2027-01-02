// A request that changes records may say which version of them it is about: "stamps", beside "ids", as a read with {"stamps": true}
// gave them. The first time it is carried out, each of these records gets a new stamp (FEnv::AskedOn). So the same request sent
// again, by whomever, is out of date and does nothing.
#pragma once
#include "server/ServerRequest.h"

#include <cstdint>
#include <vector>

namespace Strata::Server
{
	// The stamp each of these records has now; 0: it is not there.
	std::vector<int64_t> StampsOf(const FRequest& ClientRequest, const FModelClass& Model, const std::vector<st_id>& Ids);

	// Keeps the records of "ids" to this request, each only if it is still the version that "stamps" says, before anything else is
	// done. Else the request is refused: 409, "OutOfDate", with what those records that changed are now (`records`: [{"id",
	// "stamp", "write_uid", "write_date"}]), as far as the person may see them; one that is gone is not among them.
	void RequireAsRead(FRequest& ClientRequest, FModelClass* Model, const FJson& In);
} // namespace Strata::Server
