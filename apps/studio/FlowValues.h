// What an automation may touch: the closed list of records it is for, the fields it reads and changes, and what a field becomes.
// Everything is asked as whoever `Env` or the records work for, and what they may not see is told as what is not there.
#pragma once

#include "Documents.h"

#include <algorithm>
#include <array>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Studio
{
	// Whether an automation may ever be about records of this name: nothing that says who may do what, no login, no setting, no
	// letter and no other automation. Here and not in the .cpp, as the tests ask it and link no app.
	inline bool IsOpenToFlows(std::string_view Model)
	{
		static constexpr std::array<std::string_view, 9> Closed{{"ir.", "res.users", "res.groups", "res.config", "res.company", "mail.", "fetchmail.", "studio.", "website.page"}};
		return Model != "website" && std::ranges::none_of(Closed, [&](std::string_view Start) noexcept
		{ return Model.starts_with(Start); });
	}

	// The models an automation can be about for whoever `Env` works for: open to flows, reached by a menu, kept for good, and with
	// records that people change themselves. A table that code alone writes gives no role the right to.
	std::set<std::string> ModelsForFlows(const Strata::FEnv& Env);

	// Whether whoever asks may ask this of the records at all. No record is looked for: that none has the number 0 is known only to
	// the database, and before it is asked, the engine has refused a field that is not there for them and a value it cannot have.
	bool CanBeAsked(const Strata::FRecordset& Records, const Strata::FDomain& Conditions);

	// A field a path leads to (IsFieldPath). `Holder`: none, of the model the field is of.
	struct FReachedField
	{
		Strata::FRecordset Holder;
		std::string Name;
		uint32_t Type = 0;
	};
	// None for a path that leads nowhere, to what whoever asks may not see, to what cannot be searched, or to what is more than one
	// plain value: a list, a file.
	std::optional<FReachedField> ReachedBy(const Strata::FRecordset& Records, std::string_view Path);

	// Whether a field a text of mail's names, "partner_id.country_id.name", can be written out for whoever asks: it is there, and
	// nothing on the way to it is kept from them. Mail's texts go further than a path here, and may name a list, but none
	// goes through more than eight links.
	bool CanBeWrittenOut(const Strata::FRecordset& Records, std::string_view Path);

	// Whether a field of these records links to one record of this model.
	bool LinksTo(const Strata::FRecordset& Records, std::string_view Field, std::string_view Model);

	// The fields of these records a step can change, in the order of their names. What they are is worked out, kept by the database
	// itself, or says whose the record is, is none of them.
	std::vector<std::string> SettableFields(const Strata::FRecordset& Records);
	bool IsSettable(const Strata::FRecordset& Records, std::string_view Field);

	// Whether a field of these records can become this value of a step.
	bool CanBecome(const Strata::FRecordset& Records, const std::string& Field, const FDocument& Value);

	// The value a field of this record becomes, for a step that was checked so.
	Strata::FValue ValueFor(const Strata::FRecordset& Record, const std::string& Field, const FDocument& Value);

	// Whether people write messages on such records, so that somebody can be told and a letter sent from them.
	bool HasMessages(const Strata::FRecordset& Records);

	// Whether a user may read some of such records at all, by their roles. Which of them is asked of each record (AllowedFor).
	bool MayEverRead(const Strata::FRecordset& Records, st_id User);

	// Those of the records that are the company's, one of its branches', or nobody's.
	Strata::FDomain InCompany(const Strata::FRecordset& Records, st_id Company);
} // namespace Studio
