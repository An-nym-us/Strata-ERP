// Following the fields a printed layout names, as whoever prints may see them (FieldPaths.h).
#include "documents/FieldPaths.h"
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "basics/PythonText.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Environment.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace Strata::Documents
{

	namespace
	{

		using Core::ClassOf;

		// A value of a condition, as the search takes it. The texts stay where `Said` has them.
		FValue ValueSaid(const Core::FPythonValue& Said)
		{
			using FPythonValue = Core::FPythonValue;
			if (Said.Kind == FPythonValue::Str)
			{
				return std::string_view(Said.Text);
			}
			if (Said.Kind == FPythonValue::Int)
			{
				return Said.Number;
			}
			if (Said.Kind == FPythonValue::Float)
			{
				return Said.Real;
			}
			return Said.Kind == FPythonValue::Bool && (Said.Number != 0) ? FValue(true) : FValue();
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
			if (!Core::FieldShownThrough(Record.Env().Raw(), Model, *Field))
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

	FPlace FollowPath(const FRecordset& Of, std::string_view Path)
	{
		FRecordset Record = Of;
		for (std::string_view Rest = Path;;)
		{
			const size_t DotAt = std::min(Rest.find('.'), Rest.size());
			const Core::FModelClass* const Model = ClassOf(Record);
			const Core::FField* const Field = FieldOf(Model, Rest.substr(0, DotAt));
			const bool bShown = Field != nullptr && !HasFlag(Field->Flags, ST_FF_SECRET) && Core::FieldShownThrough(Record.Env().Raw(), Model, *Field);
			if (!bShown || Record.Seen().Num() != Record.Num() || (DotAt < Rest.size() && (Field->Type != ST_F_MANY2ONE || !MayFollow(Record, *Field))))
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
			if (Found == Ways.end())
			{
				throw FError(std::string("a document's domain is a list of conditions like ('state', '=', 'draft'), which '") + Written + "' is not");
			}
			if (!SeesPath(Records, One.Items.at(0).Text))
			{
				return std::nullopt;
			}
			Domain = Domain && FDomain{{.Field = One.Items.at(0).Text, .OperatorCode = Found->second, .Value = ValueSaid(One.Items.at(2))}};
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
