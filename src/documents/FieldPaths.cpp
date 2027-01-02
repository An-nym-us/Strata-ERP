// Following the fields a printed layout names, as whoever prints may see them (FieldPaths.h).
#include "documents/FieldPaths.h"
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "basics/PythonText.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Environment.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Documents
{

	namespace
	{

		using Core::ClassOf;

		// A value of a condition, as the search takes it: False and None are nothing. The texts stay where `Said` has them. None at all for
		// what is no single value, as a list.
		std::optional<FValue> ValueSaid(const Core::FPythonValue& Said)
		{
			using FPythonValue = Core::FPythonValue;
			if (Said.Kind == FPythonValue::Str)
			{
				return FValue(std::string_view(Said.Text));
			}
			if (Said.Kind == FPythonValue::Int)
			{
				return FValue(Said.Number);
			}
			if (Said.Kind == FPythonValue::Float)
			{
				return FValue(Said.Real);
			}
			if (Said.Kind == FPythonValue::Bool)
			{
				return Said.Number != 0 ? FValue(true) : FValue();
			}
			return Said.Kind == FPythonValue::None ? std::optional(FValue()) : std::nullopt;
		}

		// Whether anything of a field may be said or asked: no secret is, and what is not for whoever prints.
		bool IsShown(const FRecordset& Record, const Core::FModelClass* Model, const Core::FField& Field)
		{
			return !HasFlag(Field.Flags, ST_FF_SECRET) && Core::FieldShownThrough(Record.Env().Raw(), Model, Field);
		}

		// Whether whoever prints may read any record a link leads to: of a model they have no right to, not even the names of its
		// fields are theirs to see.
		bool MayFollow(const FRecordset& Record, const Core::FField& Link)
		{
			const Core::FEntry Env = Core::Enter(Record.Env().Raw());
			return Link.LinkedModel == nullptr || Core::MayReadLinked(Env, Link);
		}

	} // namespace

	const Core::FField* FieldOf(const Core::FModelClass* Model, std::string_view Name)
	{
		return RequirePointed(Model).FieldNamed(Core::FindPermanentName(Name));
	}

	bool SeesPath(const FRecordset& Record, std::string_view Path)
	{
		const Core::FModelClass* Model = ClassOf(Record);
		for (std::string_view Rest = Path; Model != nullptr && !Path.empty();)
		{
			const size_t DotAt = std::min(Rest.find('.'), Rest.size());
			const Core::FField* const Field = FieldOf(Model, Rest.substr(0, DotAt));
			if (Field == nullptr)
			{
				return true;
			}
			if (!IsShown(Record, Model, *Field))
			{
				return false;
			}
			if (DotAt == Rest.size())
			{
				return true;
			}
			if (!MayFollow(Record, *Field))
			{
				return false;
			}
			Model = Field->LinkedModel;
			Rest.remove_prefix(DotAt + 1);
		}
		return !Path.empty();
	}

	FPathEnd EndOf(const Core::FModelClass* Model, std::string_view Path)
	{
		for (std::string_view Rest = Path;;)
		{
			const size_t DotAt = std::min(Rest.find('.'), Rest.size());
			const Core::FField* const Field = FieldOf(Model, Rest.substr(0, DotAt));
			if (Field == nullptr || DotAt == Rest.size())
			{
				return {.Model = Model, .Field = Field};
			}
			if (Field->Type != ST_F_MANY2ONE)
			{
				return {};
			}
			Model = Field->LinkedModel;
			Rest.remove_prefix(DotAt + 1);
		}
	}

	FValue FPlace::Value() const
	{
		return Field == nullptr || Record.IsEmpty() ? FValue() : Record.Get(Core::NameToText(Field->Name));
	}

	bool FSeenRecords::Sees(const FRecordset& Records)
	{
		const std::vector<st_id> Ids = Records.Ids();
		if (std::ranges::all_of(Ids, [&](st_id Id)
		{ return Known.contains({Records.Env().Raw(), ClassOf(Records), Id}); }))
		{
			return true;
		}
		const bool bAll = Records.Seen().Num() == Records.Num();
		if (bAll)
		{
			Know(Records); // untested: only spares asking again
		}
		return bAll;
	}

	void FSeenRecords::Know(const FRecordset& Seen)
	{
		Core::FWorkMeasure::CountAnswer(static_cast<size_t>(Seen.Num()) * 64); // the place of each in the list
		for (const st_id Id : Seen.Ids())
		{
			Known.emplace(Seen.Env().Raw(), ClassOf(Seen), Id);
		}
	}

	// review: `Seen` spares asking the rules again for a record, never the check of a field or of the right to its model
	FPlace FollowPath(const FRecordset& Of, std::string_view Path, FSeenRecords& Seen)
	{
		FRecordset Record = Of;
		for (std::string_view Rest = Path;;)
		{
			const size_t DotAt = std::min(Rest.find('.'), Rest.size());
			const Core::FModelClass* const Model = ClassOf(Record);
			const Core::FField* const Field = FieldOf(Model, Rest.substr(0, DotAt));
			const bool bShown = Field != nullptr && IsShown(Record, Model, *Field);
			if (!bShown || !Seen.Sees(Record) || (DotAt < Rest.size() && (Field->Type != ST_F_MANY2ONE || !MayFollow(Record, *Field))))
			{
				return {.Record = Record, .Field = nullptr};
			}
			if (DotAt == Rest.size())
			{
				return {.Record = Record, .Field = Field};
			}
			Record = Record.Related(Core::NameToText(Field->Name));
			Rest.remove_prefix(DotAt + 1);
		}
	}

	std::optional<FDomain> ConditionOf(const FRecordset& Records, const char* Written)
	{
		const Core::FPythonValue Said = Core::ReadPython(Written);
		FDomain Domain;
		for (const Core::FPythonValue& One : Said.Items)
		{
			const std::string Way = One.Items.size() == 3 ? One.Items.at(1).Text : std::string();
			static constexpr auto Ways = FixedMap<std::string_view, st_op>({{"=", ST_EQ}, {"!=", ST_NE}, {">", ST_GT}, {"<", ST_LT}, {">=", ST_GE}, {"<=", ST_LE}});
			const auto Found = Ways.find(Way);
			const std::optional<FValue> Value = One.Items.size() == 3 ? ValueSaid(One.Items.at(2)) : std::nullopt;
			if (Found == Ways.end() || !Value)
			{
				throw FError(std::string("a document's domain is a list of conditions like ('state', '=', 'draft'), which '") + Written + "' is not");
			}
			if (!SeesPath(Records, One.Items.at(0).Text))
			{
				return std::nullopt;
			}
			Domain = Domain && FDomain{{.Field = One.Items.at(0).Text, .OperatorCode = Found->second, .Value = *Value}};
		}
		return Domain;
	}

	bool Meets(const FRecordset& Record, const pugi::xml_node& Node)
	{
		const pugi::xml_attribute Written = Node.attribute("domain");
		if (!Written)
		{
			return true;
		}
		const std::optional<FDomain> Condition = ConditionOf(Record, Written.value());
		return Condition && Base::SearchCount(Record, (FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Record.Id()}} && *Condition).WithArchived()) > 0;
	}

} // namespace Strata::Documents
