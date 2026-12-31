// Checking what the attributes of a view say of how its screen behaves (AttributeChecks.h).
#include "views/AttributeChecks.h"
#include "Strata/Sdk.h"
#include "basics/PythonText.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "views/ViewChecking.h"

#include <pugixml.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		bool IsList(const pugi::xml_node& Node)
		{
			const std::string_view Tag = Node.name();
			return Tag == "list" || Tag == "tree";
		}

		// An attribute as it is written, for the sentence that refuses it.
		std::string Quoted(const pugi::xml_node& Node, const char* Attribute)
		{
			return std::string(Attribute) + "=\"" + Node.attribute(Attribute).value() + "\"";
		}

		void CheckYesOrNo(const FChecking& Of, const pugi::xml_node& Node, const char* Attribute)
		{
			static constexpr auto Known = FixedSet<std::string_view>({"0", "1", "true", "false", "True", "False"});
			const std::string_view Said = Node.attribute(Attribute).value();
			if (!Said.empty() && !Known.contains(Said))
			{
				Of.Fail(Node, Quoted(Node, Attribute) + " is neither yes nor no: write 1 or 0");
			}
		}

		// What an attribute says that is written as names and their values, {'no_open': True}: name, value, name, value.
		std::vector<FPythonValue> ReadPairs(const FChecking& Of, const pugi::xml_node& Node, const char* Attribute)
		{
			const std::string_view Said = Node.attribute(Attribute).value();
			if (Said.empty())
			{
				return {};
			}
			FPythonValue Read;
			try
			{
				Read = ReadPython(Said, {}, Attribute);
			}
			catch (const FError& Problem)
			{
				Of.Fail(Node, Problem.what());
			}
			if (Read.Kind != FPythonValue::Dict)
			{
				Of.Fail(Node, Quoted(Node, Attribute) + " is not written as names and their values, like {'no_open': True}");
			}
			return Read.Items;
		}

		// How a link is searched and opened. Any other option is its widget's own.
		void CheckOptions(const FChecking& Of, const pugi::xml_node& Node)
		{
			static constexpr auto Switches = FixedSet<std::string_view>({"no_create", "no_quick_create", "no_create_edit", "no_open"});
			const std::vector<FPythonValue> Pairs = ReadPairs(Of, Node, "options");
			for (size_t At = 0; At + 1 < Pairs.size(); At += 2)
			{
				const std::string& Name = Pairs.at(At).Text;
				const FPythonValue& Value = Pairs.at(At + 1);
				const bool bWhole = Value.Kind == FPythonValue::Int && Value.Number >= 0;
				if (Switches.contains(Name) && Value.Kind != FPythonValue::Bool && (!bWhole || Value.Number > 1))
				{
					Of.Fail(Node, "'" + Name + "' in the options of '" + Node.attribute("name").value() + "' is True or False");
				}
				if (Name == "search_threshold" && !bWhole)
				{
					Of.Fail(Node, "'search_threshold' in the options of '" + std::string(Node.attribute("name").value()) + "' is a whole number of letters");
				}
				// The screens know how to draw it, but a reader who may not see the field it names would still get its name.
				if (Name == "placeholder_field")
				{
					Of.Fail(Node, "'placeholder_field' in the options of '" + std::string(Node.attribute("name").value()) + "' cannot be used yet: write placeholder=\"...\"");
				}
			}
		}

		// A total under a column: of a list of its own the database adds up, what the table keeps; the lines inside a form are
		// added up from the screen, so any number will do there.
		void CheckColumnTotal(const FChecking& Of, const pugi::xml_node& Node, const FModelClass& Model, const FField& Field)
		{
			const bool bSum = *Node.attribute("sum").value() != 0;
			const bool bAverage = *Node.attribute("avg").value() != 0;
			if (!bSum && !bAverage)
			{
				return;
			}
			const std::string Written = Quoted(Node, bSum ? "sum" : "avg");
			if (bSum && bAverage)
			{
				Of.Fail(Node, Written + " and " + Quoted(Node, "avg") + " stand on one column, which has room for one total");
			}
			if (Field.Type != ST_F_INT && Field.Type != ST_F_FLOAT && Field.Type != ST_F_MONETARY)
			{
				Of.Fail(Node, Written + ": '" + Node.attribute("name").value() + "' is no number");
			}
			FStorePath Through;
			const bool bInField = std::string_view(Node.parent().parent().name()) == "field";
			if (!bInField && !KeptField(&Model, Field, Through).Stored())
			{
				Of.Fail(Node, Written + ": '" + Node.attribute("name").value() + "' is not stored, and only a stored number can be added up");
			}
		}

		void CheckWidth(const FChecking& Of, const pugi::xml_node& Node)
		{
			std::string_view Said = Node.attribute("width").value();
			if (Said.empty())
			{
				return;
			}
			if (Said.ends_with("px"))
			{
				Said.remove_suffix(2);
			}
			if (WholeNumber(Said).value_or(0) <= 0)
			{
				Of.Fail(Node, Quoted(Node, "width") + " is no width: write a whole number of pixels, like 120 or 120px");
			}
		}

		// The first order of a list: fields the database can order by, each up or down.
		void CheckFirstOrder(const FChecking& Of, const pugi::xml_node& List, const FModelClass& Model)
		{
			const std::string Order = List.attribute("default_order").value();
			for (const std::string& One : Split(Order, ','))
			{
				const std::string Name = One.substr(0, One.find(' '));
				if (Name != "id" && Of.FieldNamed(Model, Name, List) == nullptr)
				{
					Of.Lacks(List, Quoted(List, "default_order") + " names no field of '" + Model.NameText + "'");
				}
			}
			try
			{
				std::ignore = ParseOrder(&Model, Order);
			}
			catch (const FError& Problem)
			{
				Of.Fail(List, Quoted(List, "default_order") + ": " + Problem.what());
			}
		}

		// What a list is grouped by at first: fields the database groups by, a date by a part of it ("date:month").
		void CheckFirstGroups(const FChecking& Of, const pugi::xml_node& List, const FModelClass& Model)
		{
			for (const std::string& One : Split(List.attribute("default_group_by").value(), ','))
			{
				const size_t ColonAt = One.find(':');
				const FField* const Field = Of.FieldNamed(Model, One.substr(0, ColonAt), List);
				if (Field == nullptr)
				{
					Of.Lacks(List, Quoted(List, "default_group_by") + " names no field of '" + Model.NameText + "'");
				}
				if (ColonAt != std::string::npos && !IsPartOf(*Field, std::string_view(One).substr(ColonAt + 1)))
				{
					Of.Fail(List, Quoted(List, "default_group_by") + ": a date is grouped by day, week, month, quarter or year, a moment by hour as well");
				}
				FStorePath Through;
				const FField& Kept = KeptField(&Model, *Field, Through);
				if (!Kept.Stored() && (Kept.Type != ST_F_MANY2MANY || Kept.Computed()))
				{
					Of.Fail(List, Quoted(List, "default_group_by") + ": records cannot be grouped by '" + One + "': it is not stored");
				}
			}
		}

		// The steps a bar moves by when it is dragged, for each scale: precision="{'day': 'hour:quarter', 'week': 'day:half'}".
		// "hour:full" is another way to write "hour".
		void CheckPrecision(const FChecking& Of, const pugi::xml_node& Timeline)
		{
			static constexpr auto OfDay = FixedSet<std::string_view>({"hour", "hour:full", "hour:half", "hour:quarter"});
			static constexpr auto OfLonger = FixedSet<std::string_view>({"day", "day:full", "day:half"});
			const std::vector<FPythonValue> Pairs = ReadPairs(Of, Timeline, "precision");
			for (size_t At = 0; At + 1 < Pairs.size(); At += 2)
			{
				const std::string& Scale = Pairs.at(At).Text;
				const std::string& Step = Pairs.at(At + 1).Text;
				if (Scale == "day" ? !OfDay.contains(Step) : ((Scale != "week" && Scale != "month") || !OfLonger.contains(Step)))
				{
					Of.Fail(Timeline, Quoted(Timeline, "precision") + ": 'day' has the steps hour, hour:half and hour:quarter, 'week' and 'month' have day and day:half");
				}
			}
		}
	} // namespace

	bool IsPartOf(const FField& Field, std::string_view Part)
	{
		static constexpr auto Known = FixedSet<std::string_view>({"hour", "day", "week", "month", "quarter", "year"});
		return (Field.Type == ST_F_DATETIME || (Field.Type == ST_F_DATE && Part != "hour")) && Known.contains(Part);
	}

	bool SaysHowScreensBehave(std::string_view Arch)
	{
		static constexpr auto Names = std::to_array<std::string_view>({"default_order", "default_group_by", "duplicate", "can_open", "precision", "options", "sum", "avg", "width"});
		return std::ranges::any_of(Names, [Arch](std::string_view Name)
		{ return HasPart(Arch, Name); });
	}

	void CheckScreenAttributes(const FChecking& Of, const pugi::xml_node& Screen, const FModelClass& Model)
	{
		const std::string_view Tag = Screen.name();
		if (IsList(Screen) && Of.Wrote(Screen, "default_order"))
		{
			CheckFirstOrder(Of, Screen, Model);
		}
		if (IsList(Screen) && Of.Wrote(Screen, "default_group_by"))
		{
			CheckFirstGroups(Of, Screen, Model);
		}
		if ((IsList(Screen) || Tag == "form") && Of.Wrote(Screen, "duplicate"))
		{
			CheckYesOrNo(Of, Screen, "duplicate");
		}
		if (Tag == "kanban" && Of.Wrote(Screen, "can_open"))
		{
			CheckYesOrNo(Of, Screen, "can_open");
		}
		if (Tag == "gantt" && Of.Wrote(Screen, "precision"))
		{
			CheckPrecision(Of, Screen);
		}
	}

	void CheckFieldAttributes(const FChecking& Of, const pugi::xml_node& Node, const FModelClass& Model, const FField& Field)
	{
		if (Of.Wrote(Node, "options"))
		{
			CheckOptions(Of, Node);
		}
		if (IsList(Node.parent()) && (Of.Wrote(Node, "sum") || Of.Wrote(Node, "avg")))
		{
			CheckColumnTotal(Of, Node, Model, Field);
		}
		if (IsList(Node.parent()) && Of.Wrote(Node, "width"))
		{
			CheckWidth(Of, Node);
		}
	}

} // namespace Strata::Core
