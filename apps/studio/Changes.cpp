// Turning a person's changes to a screen into an inheriting view (Changes.h). What a change may say is a closed list: the
// view is written here, never by the person.
#include "Changes.h"
#include "Conditions.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace Studio
{
	namespace
	{
		// The elements that can be picked, and the attributes that can be set on them.
		constexpr std::array<std::string_view, 19> Tags{{"field", "group", "page", "button", "notebook", "separator", "sheet", "header", "form", "list", "graph", "pivot", "calendar", "gantt", "kanban", "card", "footer", "search", "filter"}};
		constexpr std::array<std::string_view, 4> Makeable{{"group", "notebook", "page", "separator"}};                                           // new ones, beside fields
		constexpr std::array<std::string_view, 9> Outermost{{"form", "list", "graph", "pivot", "calendar", "gantt", "kanban", "search", "card"}}; // and a board's one card
		constexpr std::array<std::string_view, 4> Closed{{"field", "button", "separator", "filter"}};                                             // nothing is put into these
		constexpr std::array<std::string_view, 4> Words{{"string", "help", "placeholder", "sum"}};                                                // sum: a column with its total under it, called so
		constexpr std::array<std::string_view, 3> Switches{{"invisible", "readonly", "required"}};
		// What a chart, a table or a calendar is drawn from: attributes that name a field, and those of a few values.
		constexpr std::array<std::string_view, 5> FieldNames{{"date_start", "date_stop", "color", "default_group_by", "highlight_color"}};
		constexpr std::array<std::string_view, 6> Choices{{"type", "interval", "mode", "default_scale", "order", "stacked"}};
		constexpr std::array<std::string_view, 6> Parts{{"hour", "day", "week", "month", "quarter", "year"}}; // of the calendar
		constexpr std::array<std::string_view, 15> Chosen{{"bar", "line", "pie", "row", "col", "measure", "hour", "day", "week", "month", "quarter", "year", "asc", "desc", "0"}};

		template <size_t Count>
		bool IsAmong(const std::array<std::string_view, Count>& Known, std::string_view Asked)
		{
			return std::ranges::find(Known, Asked) != Known.end();
		}

		[[noreturn]] void RefuseChange()
		{
			throw FError(LOCTEXT("NoSuchChange", "This is no change Studio can make."));
		}

		// The XPath of a place. `bAnyKind`: also of an element nobody can pick.
		// review: that only names from the closed list or of plain letters ever reach a path, however a change is made up
		std::string PathTo(const FDocument& Place, bool bAnyKind)
		{
			const std::string Tag = TextOf(Place, "tag");
			const std::string Name = TextOf(Place, "name");
			const int64_t Nth = NumberOf(Place, "nth", 1);
			if (!(bAnyKind ? IsPlainName(Tag) : IsAmong(Tags, Tag)) || (!Name.empty() && !IsPlainName(Name)) || Nth < 1 || Nth > 10000)
			{
				RefuseChange();
			}
			return "(//" + Tag + (Name.empty() ? "" : "[@name='" + Name + "']") + ")[" + std::to_string(Nth) + "]";
		}

		std::string Opening(const FDocument& Place, std::string_view Position, bool bAnyKind = false)
		{
			return "<xpath expr=\"" + PathTo(Place, bAnyKind) + "\" position=\"" + std::string(Position) + "\"";
		}

		std::string SettingOf(const FDocument& Place, const std::string& Attribute, const std::string& Value)
		{
			const bool bKeeps = Attribute == "and_groups" || (Attribute == "invisible" && Value == "1");
			return Opening(Place, "attributes", bKeeps && CanBeKept(TextOf(Place, "tag"))) + "><attribute name=\"" + Attribute + "\">" + Escaped(Value) + "</attribute></xpath>";
		}

		// Puts an element where the change says.
		std::string PuttingOf(const FDocument& Change, const std::string& Element)
		{
			const std::string Where = TextOf(Change, "where");
			const FDocument At = PlaceOf(Change, "at");
			// Beside the outermost element, or within one that holds nothing of its own, it would be lost.
			const bool bLost = Where == "inside" ? !CanHold(TextOf(At, "tag")) : IsAmong(Outermost, TextOf(At, "tag"));
			if (!IsAmong(std::array<std::string_view, 3>{{"before", "after", "inside"}}, Where) || bLost)
			{
				RefuseChange();
			}
			return Opening(At, Where) + ">" + Element + "</xpath>";
		}

		std::string MoveOf(const FDocument& Change)
		{
			const FDocument What = PlaceOf(Change, "what");
			if (IsAmong(Outermost, TextOf(What, "tag")))
			{
				RefuseChange();
			}
			return PuttingOf(Change, Opening(What, "move") + "/>");
		}

		// The field a new filter groups by, as "date_order" or "date_order:month"; empty where it holds conditions.
		std::string GroupedBy(const FDocument& New)
		{
			const std::string Asked = TextOf(New, "group_by");
			const size_t Colon = Asked.find(':');
			if (!Asked.empty() && (!IsPlainName(Asked.substr(0, Colon)) || (Colon != std::string::npos && !IsAmong(Parts, Asked.substr(Colon + 1)))))
			{
				RefuseChange();
			}
			return Asked;
		}

		// A new filter of a search: rules, or a field to group by.
		std::string FilterOf(const FDocument& New)
		{
			const std::string Grouped = GroupedBy(New);
			const FDocument None;
			return "<filter name=\"" + TextOf(New, "name") + "\" " +
			       (Grouped.empty() ? "domain=\"" + Escaped(ConditionsText(ListOf(New, "conditions", None))) : "context=\"" + Escaped("{'group_by': '" + Grouped + "'}")) + "\"/>";
		}

		std::string AddOf(const FDocument& Change)
		{
			const FDocument New = PlaceOf(Change, "new");
			const std::string Tag = TextOf(New, "tag");
			const std::string Name = TextOf(New, "name");
			// A field of that name has to be there: the engine refuses the view otherwise.
			const bool bFilter = Tag == "filter";
			const bool bKnown = Tag == "field" || ((bFilter || IsAmong(Makeable, Tag)) && Name.starts_with("studio_"));
			if (!bKnown || !IsPlainName(Name))
			{
				RefuseChange();
			}
			return PuttingOf(Change, bFilter ? FilterOf(New) : "<" + Tag + " name=\"" + Name + "\"/>");
		}

		std::string RemovalOf(const FDocument& Change)
		{
			const FDocument What = PlaceOf(Change, "what");
			if (TextOf(What, "tag") != "field" && TextOf(What, "tag") != "filter")
			{
				RefuseChange();
			}
			return Opening(What, "replace") + "/>";
		}

		// Whether an element of this tag may be given this attribute with this value; an empty one takes the attribute away.
		bool CanBeSet(const std::string& Tag, const std::string& Attribute, const std::string& Value)
		{
			if (IsAmong(Words, Attribute))
			{
				return true;
			}
			if (IsAmong(Switches, Attribute))
			{
				return Value.empty() || Value == "1" || Value == "0";
			}
			// On a button "type" says what it runs: these are for a screen's outermost element and its fields.
			const bool bDrawn = Tag == "field" || IsAmong(Outermost, Tag);
			return bDrawn && ((IsAmong(FieldNames, Attribute) && (Value.empty() || IsPlainName(Value))) || (IsAmong(Choices, Attribute) && (Value.empty() || IsAmong(Chosen, Value))));
		}

		std::string SetOf(const FDocument& Change)
		{
			const std::string Attribute = TextOf(Change, "attribute");
			const std::string Value = TextOf(Change, "value");
			const FDocument What = PlaceOf(Change, "what");
			if (!CanBeSet(TextOf(What, "tag"), Attribute, Value))
			{
				RefuseChange();
			}
			return SettingOf(What, Attribute, Value);
		}

		// Roles are asked for beside those the app shipped, never in their place.
		std::string RolesOf(const FDocument& Change)
		{
			std::string Listed;
			for (const std::string& Role : RolesNamed(Change))
			{
				Listed += (Listed.empty() ? "" : ",") + Role;
			}
			const FDocument What = PlaceOf(Change, "what");
			if (Listed.empty() || !CanBeKept(TextOf(What, "tag")))
			{
				RefuseChange(); // no role would be nobody; and a whole screen has none: they would be passed over
			}
			return SettingOf(What, "and_groups", Listed);
		}
	} // namespace

	std::string LayerOf(const FDocument& Changes)
	{
		if (!Changes.is_array() || Changes.size() > MostChanges)
		{
			RefuseChange();
		}
		std::string Out;
		for (const FDocument& Change : Changes)
		{
			const std::string Doing = TextOf(Change, "do");
			if (Doing == "move")
			{
				Out += MoveOf(Change);
			}
			else if (Doing == "add")
			{
				Out += AddOf(Change);
			}
			else if (Doing == "remove")
			{
				Out += RemovalOf(Change);
			}
			else if (Doing == "set")
			{
				Out += SetOf(Change);
			}
			else if (Doing == "roles")
			{
				Out += RolesOf(Change);
			}
			else
			{
				RefuseChange();
			}
		}
		return Out.empty() ? Out : "<data>" + Out + "</data>";
	}

	FDocument PlaceOf(const FDocument& Change, const char* Key)
	{
		const FDocument* Place = MemberOf(Change, Key);
		if (Place == nullptr)
		{
			RefuseChange();
		}
		return *Place;
	}

	bool CanHold(std::string_view Tag)
	{
		return !IsAmong(Closed, Tag);
	}

	bool CanBeKept(std::string_view Tag)
	{
		return !IsAmong(Outermost, Tag) && Tag != "tree"; // which is a list by its older name
	}

	std::vector<std::string> RolesNamed(const FDocument& Change)
	{
		std::vector<std::string> Roles;
		const FDocument None;
		for (const FDocument& Role : ListOf(Change, "roles", None))
		{
			if (!Role.is_string() || !IsPlainName(Role.get<std::string>()))
			{
				RefuseChange();
			}
			Roles.push_back(Role.get<std::string>());
		}
		return Roles;
	}

	std::vector<std::string> FieldsSearched(const FDocument& Changes)
	{
		std::vector<std::string> Searched;
		for (const FDocument& Change : Changes)
		{
			// Only what is added was looked at by LayerOf: a filter written beside any other change is made nowhere, and may be of any shape.
			const FDocument* New = TextOf(Change, "do") == "add" ? MemberOf(Change, "new") : nullptr;
			if ((New != nullptr) && TextOf(*New, "tag") == "filter")
			{
				const std::string Grouped = GroupedBy(*New);
				const FDocument None;
				const std::vector<std::string> Fields = Grouped.empty() ? FieldsIn(ListOf(*New, "conditions", None)) : std::vector<std::string>{Grouped.substr(0, Grouped.find(':'))};
				Searched.insert(Searched.end(), Fields.begin(), Fields.end());
			}
		}
		return Searched;
	}

	std::string_view NamedField(std::string_view Field)
	{
		if (Field.empty())
		{
			throw Strata::FError("a model built on studio.version says which field links to its thing");
		}
		return Field;
	}
} // namespace Studio

#undef LOCTEXT_NAMESPACE
