// Checking what the attributes of a view say of how its screen behaves (AttributeChecks.h).
#include "views/AttributeChecks.h"
#include "Strata/Sdk.h"
#include "basics/PythonText.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "views/ViewChecking.h"
#include "views/ViewForUser.h"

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
		// Only in `options` do `true` and `false` count as well.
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
				Read = std::string_view(Attribute) == "options" ? ReadViewOptions(Said) : ReadPython(Said, {}, Attribute);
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

		bool IsWholeUpTo(const FPythonValue& Value, int64_t Most) noexcept
		{
			return Value.Kind == FPythonValue::Int && Value.Number >= 0 && Value.Number <= Most;
		}

		bool IsSwitch(const FPythonValue& Value) noexcept
		{
			return Value.Kind == FPythonValue::Bool || IsWholeUpTo(Value, 1);
		}

		bool IsLetterCount(const FPythonValue& Value) noexcept
		{
			return IsWholeUpTo(Value, INT64_MAX);
		}

		// Minutes that fill a day evenly, so that every day begins on one of their steps; 0 for none.
		bool IsMinuteStep(const FPythonValue& Value) noexcept
		{
			return IsWholeUpTo(Value, 60) && (Value.Number == 0 || 24 * 60 % Value.Number == 0);
		}

		// A whole number or one with a fraction: whatever is neither has nothing in `Real`.
		bool IsAboveZero(const FPythonValue& Value) noexcept
		{
			return Value.Real > 0;
		}

		bool IsDayOrToday(const FPythonValue& Value)
		{
			FDateValue Parsed;
			return Value.Kind == FPythonValue::Str && (Value.Text == "today" || FDateValue::Parse(Value.Text, Parsed));
		}

		// How exactly a day is chosen, from the finest to the coarsest.
		constexpr auto Precisions = std::to_array<std::string_view>({"days", "months", "years"});

		bool IsPrecision(const FPythonValue& Value)
		{
			return Value.Kind == FPythonValue::Str && std::ranges::find(Precisions, Value.Text) != Precisions.end();
		}

		// How far out a calendar zooms: as far as years, or Odoo's default, decades, which asks for no more than years do.
		bool IsCoarsestPrecision(const FPythonValue& Value)
		{
			return IsPrecision(Value) || (Value.Kind == FPythonValue::Str && Value.Text == "decades");
		}

		// For an option that names a field: a reader who may not see that field would still get its name.
		bool IsNeverTaken(const FPythonValue& /*Value*/) noexcept
		{
			return false;
		}

		// Width and height of a picture; one of them may be 0, which leaves it to the picture.
		bool IsSize(const FPythonValue& Value)
		{
			const auto IsLength = [](const FPythonValue& One) noexcept
			{ return IsWholeUpTo(One, 4000); };
			const auto IsNothing = [](const FPythonValue& One) noexcept
			{ return One.Number == 0; };
			return Value.Kind == FPythonValue::List && Value.Items.size() == 2 && std::ranges::all_of(Value.Items, IsLength) && !std::ranges::all_of(Value.Items, IsNothing);
		}

		// What an option may say, and the end of the sentence that refuses anything else.
		struct FOptionRule
		{
			bool (*Fits)(const FPythonValue& Value);
			std::string_view Wanted;
		};

		constexpr FOptionRule SwitchRule{.Fits = IsSwitch, .Wanted = "is True or False"};
		constexpr FOptionRule DayRule{.Fits = IsDayOrToday, .Wanted = "is 'today' or a day like 2026-12-31"};
		constexpr FOptionRule PrecisionRule{.Fits = IsPrecision, .Wanted = "is 'days', 'months' or 'years'"};
		constexpr FOptionRule CoarsestPrecisionRule{.Fits = IsCoarsestPrecision, .Wanted = "is 'days', 'months', 'years' or 'decades'"};
		constexpr FOptionRule OtherDayRule{.Fits = IsNeverTaken, .Wanted = "cannot be used yet: show the other day in a <field> of its own"};

		// The options the screens know. Any other is its widget's own.
		constexpr auto OptionRules = FixedMap<std::string_view, FOptionRule>({
			{"no_create", SwitchRule},
			{"no_quick_create", SwitchRule},
			{"no_create_edit", SwitchRule},
			{"no_open", SwitchRule},
			{"horizontal", SwitchRule},
			{"editable", SwitchRule},
			{"warn_future", SwitchRule},
			{"show_time", SwitchRule},
			{"show_date", SwitchRule},
			{"show_seconds", SwitchRule},
			{"numeric", SwitchRule},
			{"always_range", SwitchRule},
			{"min_date", DayRule},
			{"max_date", DayRule},
			{"min_precision", PrecisionRule},
			{"max_precision", CoarsestPrecisionRule},
			{"start_date_field", OtherDayRule},
			{"end_date_field", OtherDayRule},
			{"placeholder_field", {.Fits = IsNeverTaken, .Wanted = "cannot be used yet: write placeholder=\"...\""}},
			{"search_threshold", {.Fits = IsLetterCount, .Wanted = "is a whole number of letters"}},
			{"rounding", {.Fits = IsMinuteStep, .Wanted = "is 0 or a number of minutes up to 60 that fills a day evenly, like 5, 15 or 30"}},
			{"max_value", {.Fits = IsAboveZero, .Wanted = "is a number above 0; it cannot name a field yet"}},
			{"size", {.Fits = IsSize, .Wanted = "is a width and a height, like [0, 90]: whole numbers up to 4000, not both 0"}},
		});

		// What an option says, the last time it is written, as the screens read it; None where it is not.
		FPythonValue OptionNamed(const std::vector<FPythonValue>& Pairs, std::string_view Name)
		{
			FPythonValue Said;
			for (size_t At = 0; At + 1 < Pairs.size(); At += 2)
			{
				if (Pairs.at(At).Text == Name)
				{
					Said = Pairs.at(At + 1);
				}
			}
			return Said;
		}

		// Options that are each right and contradict each other.
		void CheckOptionPairs(const FChecking& Of, const pugi::xml_node& Node, const std::vector<FPythonValue>& Pairs)
		{
			const std::string Where = " in the options of '" + std::string(Node.attribute("name").value()) + "' ";
			const auto IsOff = [&Pairs](std::string_view Name)
			{
				const FPythonValue Said = OptionNamed(Pairs, Name);
				return Said.Kind != FPythonValue::None && Said.Number == 0;
			};
			if (IsOff("show_date") && IsOff("show_time"))
			{
				Of.Fail(Node, "'show_date' and 'show_time'" + Where + "are both off, and nothing would be shown");
			}
			FDateValue First;
			FDateValue Last;
			if (FDateValue::Parse(OptionNamed(Pairs, "min_date").Text, First) && FDateValue::Parse(OptionNamed(Pairs, "max_date").Text, Last) && First > Last)
			{
				Of.Fail(Node, "'min_date'" + Where + "is after 'max_date'");
			}
			// Decades, and no word at all, stand past the last of them: nothing is coarser.
			const auto Finest = std::ranges::find(Precisions, OptionNamed(Pairs, "min_precision").Text);
			const auto Coarsest = std::ranges::find(Precisions, OptionNamed(Pairs, "max_precision").Text);
			if (Finest != Precisions.end() && Finest > Coarsest)
			{
				Of.Fail(Node, "'min_precision'" + Where + "is coarser than 'max_precision'");
			}
		}

		// How a link is searched and opened, a day chosen and shown, a number or a picture drawn.
		void CheckOptions(const FChecking& Of, const pugi::xml_node& Node)
		{
			const std::vector<FPythonValue> Pairs = ReadPairs(Of, Node, "options");
			for (size_t At = 0; At + 1 < Pairs.size(); At += 2)
			{
				const std::string& Name = Pairs.at(At).Text;
				const auto Rule = OptionRules.find(Name);
				if (Rule != OptionRules.end() && !Rule->second.Fits(Pairs.at(At + 1)))
				{
					Of.Fail(Node, "'" + Name + "' in the options of '" + Node.attribute("name").value() + "' " + std::string(Rule->second.Wanted));
				}
			}
			CheckOptionPairs(Of, Node, Pairs);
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

		// The pixels an attribute says, written 120 or 120px; 0 where it says nothing or no whole number.
		int64_t PixelsOf(const pugi::xml_node& Node, const char* Attribute) noexcept
		{
			std::string_view Said = Node.attribute(Attribute).value();
			if (Said.ends_with("px"))
			{
				Said.remove_suffix(2);
			}
			return WholeNumber(Said).value_or(0);
		}

		void CheckWidth(const FChecking& Of, const pugi::xml_node& Node)
		{
			if (*Node.attribute("width").value() != 0 && PixelsOf(Node, "width") <= 0)
			{
				Of.Fail(Node, Quoted(Node, "width") + " is no width: write a whole number of pixels, like 120 or 120px");
			}
		}

		// The least or the greatest width a column is kept to.
		void CheckWidthLimit(const FChecking& Of, const pugi::xml_node& Node, const char* Attribute)
		{
			const int64_t Pixels = PixelsOf(Node, Attribute);
			if (*Node.attribute(Attribute).value() != 0 && (Pixels < 40 || Pixels > 800))
			{
				Of.Fail(Node, Quoted(Node, Attribute) + " is no width to keep a column to: write whole pixels from 40 to 800, like 120 or 120px");
			}
		}

		// That the first of two widths of a column, where it says both, is not more than the second.
		void CheckWidthOrder(const FChecking& Of, const pugi::xml_node& Node, const char* Less, const char* More)
		{
			const int64_t Least = PixelsOf(Node, Less);
			const int64_t Most = PixelsOf(Node, More);
			if (Least > 0 && Most > 0 && Least > Most)
			{
				Of.Fail(Node, Quoted(Node, Less) + " is more than " + Quoted(Node, More));
			}
		}

		// How wide a column is, and the least and the greatest it is kept to. Whoever wrote one of the three answers for that one, and
		// for how the three stand to each other.
		void CheckWidths(const FChecking& Of, const pugi::xml_node& Node)
		{
			const bool bWidth = Of.Wrote(Node, "width");
			const bool bLeast = Of.Wrote(Node, "min_width");
			const bool bMost = Of.Wrote(Node, "max_width");
			if (bWidth)
			{
				CheckWidth(Of, Node);
			}
			if (bLeast)
			{
				CheckWidthLimit(Of, Node, "min_width");
			}
			if (bMost)
			{
				CheckWidthLimit(Of, Node, "max_width");
			}
			if (bWidth || bLeast || bMost)
			{
				CheckWidthOrder(Of, Node, "min_width", "max_width");
				CheckWidthOrder(Of, Node, "min_width", "width");
				CheckWidthOrder(Of, Node, "width", "max_width");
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

		// The colour of a ribbon, by the four names Odoo has for it: text-bg-danger, or bg-danger as older views write it.
		void CheckRibbonColour(const FChecking& Of, const pugi::xml_node& Ribbon)
		{
			static constexpr auto Known = FixedSet<std::string_view>({"bg-danger", "bg-warning", "bg-success", "bg-info"});
			std::string_view Said = Ribbon.attribute("bg_color").value();
			if (Said.starts_with("text-"))
			{
				Said.remove_prefix(5);
			}
			if (!Said.empty() && !Known.contains(Said))
			{
				Of.Fail(Ribbon, Quoted(Ribbon, "bg_color") + " is no colour of a ribbon: write text-bg-danger, text-bg-warning, text-bg-success or text-bg-info, each also without \"text-\"");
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
		// "width" stands for min_width and max_width too, which have it in them.
		static constexpr auto Names = std::to_array<std::string_view>({"default_order", "default_group_by", "duplicate", "can_open", "precision", "options", "sum", "avg", "width", "web_ribbon", "bg_color"});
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
		if (IsList(Node.parent()))
		{
			CheckWidths(Of, Node);
		}
	}

	void CheckRibbon(const FChecking& Of, const pugi::xml_node& Node)
	{
		if (std::string_view(Node.name()) != "widget" || std::string_view(Node.attribute("name").value()) != "web_ribbon")
		{
			return;
		}
		if (Of.Wrote(Node, "name"))
		{
			pugi::xml_node Screen = Node.parent();
			while (!Screen.empty() && !IsSubview(Screen.name())) // untested (without "!Screen.empty()"): the outermost element of every kind of view there is is one
			{
				Screen = Screen.parent();
			}
			if (std::string_view(Screen.name()) != "form")
			{
				Of.Fail(Node, "<widget name=\"web_ribbon\"> stands on a form only");
			}
			if (Trimmed(Node.attribute("title").value()).empty())
			{
				Of.Fail(Node, "<widget name=\"web_ribbon\"> says nothing: write title=\"...\"");
			}
		}
		if (Of.Wrote(Node, "bg_color"))
		{
			CheckRibbonColour(Of, Node);
		}
	}

} // namespace Strata::Core
