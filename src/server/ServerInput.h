// What a client sent, turned into values: every name looked up, every value converted to its field's type.
#pragma once
#include "server/ServerRequest.h"

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

namespace Strata::Server
{
	// The one reader of a request's body as JSON: what reading makes of it is counted before anything is made (CountAsked), and no
	// deeper is read than DeepestJson. `bThrow`: what is no JSON throws an FJson::parse_error, instead of giving a discarded value.
	FJson ReadBody(const std::string& Body, bool bThrow = false);
	// A request's body as a JSON object; an empty body is an empty one.
	FJson ParseBody(const std::string& Body);

	void RefuseUnknownKeys(const FJson& In, std::initializer_list<const char*> Known, const char* Action);

	// The whole number under a key, from 0 to `Most`; nothing when the request does not give it. `Expected`: what anything
	// else is refused with.
	std::optional<int64_t> NumberUnder(const FJson& In, const char* Key, int64_t Most, const char* Expected);

	// A value of one type, or a refusal that says what `What` expects.
	st_value BooleanFrom(const FJson& Json, const std::string& What);
	st_value WholeNumberFrom(const FJson& Json, const std::string& What);
	st_value NumberFrom(const FJson& Json, const std::string& What);
	// `Expected`: what the text has to be, like "a date".
	st_value TextFrom(const FJson& Json, const std::string& What, const char* Expected = "text");
	// A value whose type the request itself decides (search values, "any value" arguments).
	st_value ValueOfAnyType(FRequest& ClientRequest, const FJson& Json, const std::string& What);

	// Refuses a value for a read-only field: those are an app's own code's to set.
	void RequireSettable(const FRequest& ClientRequest, const FModelClass* Model, const Core::FField& Field);
	FVals ValsFrom(FRequest& ClientRequest, const FModelClass* Model, const FJson& Json, const std::string& What);

	// Search conditions as Odoo writes them; null for none.
	FDomain& DomainFrom(FRequest& ClientRequest, const FModelClass* Model, const FJson& Json, uint32_t Limit);
	// The records a request is about: its "domain", or all of them, and the archived ones too with {"active_test": false}.
	FDomain& DomainUnder(FRequest& ClientRequest, const FModelClass* Model, const FJson& In, uint32_t Limit);
	// The text of the "order" a request gives, of a few fields at the most; `Like`: what one looks like.
	const std::string& OrderText(const FJson& In, const char* Like);
	// The "order" of a search, when it gives one.
	void OrderFrom(FDomain& Domain, const FJson& In);

	// The record ids under "ids"; none when the request gives none, which `bRequired` refuses.
	std::vector<st_id> IdsFrom(const FJson& In, bool bRequired);
	FRecordset RecordsFrom(const FRequest& ClientRequest, FModelClass* Model, const FJson& In, bool bRequired);
} // namespace Strata::Server
