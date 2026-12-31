// Fields as a printed layout names them, along links too ("product_id.list_price"): where a path leads, whether whoever prints may
// see all of it, and the conditions written with such paths. Every way a layout has of naming a field goes through here.
#pragma once

#include "Strata/Sdk.h"
#include "models/Field.h"
#include "models/ModelClass.h"

#include <pugixml.hpp>

#include <optional>
#include <set>
#include <string_view>
#include <tuple>

namespace Strata::Documents
{

	const Core::FField* FieldOf(const Core::FModelClass* Model, std::string_view Name);

	// Whether whoever prints may see every field a dotted path goes through, and read the models it leads to. One that is not there is
	// let through: the search then says the layout is wrong. No name at all is one they may not see, which the view was cleaned of, and
	// a secret is for nobody.
	bool SeesPath(const FRecordset& Record, std::string_view Path);

	// The field a dotted path ends at ("product_id.barcode") and the model that has it; none where it leads nowhere.
	struct FPathEnd
	{
		const Core::FModelClass* Model = nullptr;
		const Core::FField* Field = nullptr;
	};
	FPathEnd EndOf(const Core::FModelClass* Model, std::string_view Path);

	// The record at the end of a path from one record, and its field: what a value is read from. No field where whoever prints may not
	// see one on the way or a record it leads through, and where the path leads nowhere; no record where a link on the way is empty.
	struct FPlace
	{
		FRecordset Record;
		const Core::FField* Field = nullptr;

		[[nodiscard]] FValue Value() const;
	};
	// The records whoever prints is known to see, each asked for once: in a long table that is a good part of the work. For one
	// document alone, as what they may see can change until the next.
	class FSeenRecords
	{
	public:
		// Whether they see all of `Records`.
		bool Sees(const FRecordset& Records);
		// These were asked for already (FRecordset::Seen), in the environment they are of.
		void Know(const FRecordset& Seen);

	private:
		// What the system sees says nothing of anybody else. untested: a document is filled in one environment, so far
		std::set<std::tuple<const st_env*, const Core::FModelClass*, st_id>> Known{};
	};
	FPlace FollowPath(const FRecordset& Of, std::string_view Path, FSeenRecords& Seen);

	// The conditions an element has, all of them: [('state', '=', 'draft')], asked of records like these. Nothing where one is on what
	// whoever prints may not see: it is not met, or whether something is printed would tell its value (S23).
	std::optional<FDomain> ConditionOf(const FRecordset& Records, const char* Written);
	bool Meets(const FRecordset& Record, const pugi::xml_node& Node);

} // namespace Strata::Documents
