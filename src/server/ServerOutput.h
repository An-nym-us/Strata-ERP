// Values on their way out to a client, as JSON.
#pragma once
#include "server/ServerRequest.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace Strata::Server
{
	// Counts a part of an answer as it is added: what it takes as JSON and once more as the text that is sent. Refused when the
	// answer is past what one request may hold (Core::FWorkMeasure).
	void CountAnswer(const FJson& Part);

	FJson IdArray(TListView<const st_id> Ids);
	FJson IdsJson(const FRecordset& Records);

	FJson ValueToJson(const st_value& Value);

	// What a reference field holds, as the client reads it: {"model", "id", "name"}, or null when the record is gone.
	FJson ReferredJson(FRequest& ClientRequest, const st_value& Value);

	// Which fields a request asks for by name; with null, every field that is there for the person asking.
	std::vector<uint32_t> SlotsFrom(const FModelClass* Model, const FJson* Fields);

	// Gives these fields of the records, one record after another, until `Take` wants no more. How many it took.
	uint32_t WriteRecords(FRequest& ClientRequest, const st_rs& RawRecords, const std::vector<uint32_t>& Slots, const std::function<bool(FJson One)>& Take);
} // namespace Strata::Server
