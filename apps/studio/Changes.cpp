// Turning a person's changes to a screen into an inheriting view (Changes.h). What a change may say is a closed list: the
// view is written here, never by the person.
#include "Buttons.h"
#include "ChangeParts.h"
#include "Changes.h"
#include "Conditions.h"
#include "FieldKinds.h"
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
		constexpr std::array<std::string_view, 23> Tags{{"box", "field", "group", "page", "button", "notebook", "separator", "sheet", "header", "form", "list", "graph", "pivot", "calendar", "gantt", "kanban", "card", "footer", "search", "filter", "document", "title", "p"}};
		constexpr std::array<std::string_view, 4> Makeable{{"group", "notebook", "page", "separator"}};                                                        // new ones, beside fields
		constexpr std::array<std::string_view, 10> Outermost{{"form", "list", "graph", "pivot", "calendar", "gantt", "kanban", "search", "card", "document"}}; // and a board's one card
		constexpr std::array<std::string_view, 5> Closed{{"field", "button", "separator", "filter", "p"}};                                                     // nothing is put into these
		constexpr std::array<std::string_view, 4> Words{{"string", "help", "placeholder", "sum"}};                                                             // sum: a column with its total under it, called so
		constexpr std::array<std::string_view, 3> Switches{{"invisible", "readonly", "required"}};
		// What a chart, a table or a calendar is drawn from: attributes that name a field, and those of a few values.
		constexpr std::array<std::string_view, 5> FieldNames{{"date_start", "date_stop", "color", "default_group_by", "highlight_color"}};
		constexpr std::array<std::string_view, 6> Choices{{"type", "interval", "mode", "default_scale", "order", "stacked"}};
		constexpr std::array<std::string_view, 6> Parts{{"hour", "day", "week", "month", "quarter", "year"}}; // of the calendar
		constexpr std::array<std::string_view, 15> Chosen{{"bar", "line", "pie", "row", "col", "measure", "hour", "day", "week", "month", "quarter", "year", "asc", "desc", "0"}};

		// What else can be set: an attribute, the tags it is for and the values it takes, with a blank between them. No values: the name of a field.
		// The pictures are those StatIcon.vue draws; `main` is no attribute of its own (SettingMain).
		struct FSetting
		{
			std::string_view Attribute, Tags, Values;
		};
		constexpr std::string_view Screens = "form list kanban calendar gantt";
		constexpr std::array<FSetting, 14> Settings{{
			{"editable", "list", "bottom top"},
			{"create", Screens, "0"},
			{"edit", Screens, "0"},
			{"delete", Screens, "0"},
			{"quick_create", "kanban calendar", "0"},
			{"all_day", "calendar", ""},
			{"date_delay", "calendar", ""},
			{"progress", "gantt", ""},
			{"optional", "field", "show hide"},
			{"column_invisible", "field", "0"}, // to show a column of lines the app hides
			{"widget", "field", "radio priority state_selection badge statusbar percentpie float_time color_picker many2one_avatar_user many2many_avatar_user remaining_days avatar"},
			{"precision", "field", "minute hour day"},
			{"icon", "button", "calendar chart clock cube file link list money moves pencil people plus return tasks ticket trash truck"},
			{"main", "button", "0 1"},
		}};
		constexpr size_t LongestHelp = 200; // characters, of a button

		constexpr std::array<std::string_view, 3> OnPaper{{"document", "title", "p"}}; // the parts only a printed document has

		// The path of a column of lines, of a button in them or at the top of their list, or of that list.
		std::string PathInLines(const std::string& Lines, const std::string& Tag, const std::string& Name)
		{
			const bool bColumn = Tag == "field" && !Name.empty(), bList = Tag == "list" && Name.empty(), bButton = Tag == "button" && !Name.empty();
			if ((!bColumn && !bList && !bButton) || !IsPlainName(Lines) || Lines.find('.') != std::string::npos)
			{
				RefuseChange();
			}
			const std::string List = "//field[@name='" + Lines + "']/list", Button = "/button[@name='" + Name + "']";
			if (bButton)
			{
				return "(" + List + Button + " | " + List + "/header" + Button + ")"; // counted as they are written, whichever of the two it is
			}
			return "(" + List + (bColumn ? "/field[@name='" + Name + "']" : "") + ")";
		}

		// The XPath of a place. `bAnyKind`: also of an element nobody can pick.
		// review: that only names from the closed list or of plain letters ever reach a path, however a change is made up
		std::string PathTo(const FDocument& Place, bool bAnyKind = false)
		{
			const std::string Tag = TextOf(Place, "tag");
			const std::string Name = TextOf(Place, "name");
			const int64_t Nth = NumberOf(Place, "nth", 1);
			if (!(bAnyKind ? IsPlainName(Tag) : IsAmong(Tags, Tag)) || (!Name.empty() && !IsPlainName(Name)) || Nth < 1 || Nth > 10000)
			{
				RefuseChange();
			}
			if (MemberOf(Place, "lines") != nullptr)
			{
				return PathInLines(TextOf(Place, "lines"), Tag, Name) + "[" + std::to_string(Nth) + "]";
			}
			if (Tag == "box")
			{
				return "(//div[@name='button_box'])[" + std::to_string(Nth) + "]";
			}
			// On a screen that is made out of the one a button of Studio's is on, its name is a number, which changes; its id lasts.
			const std::string Lasting = Tag == "button" && Name.starts_with("studio_") ? " or @id='" + Name + "'" : "";
			return "(//" + Tag + (Name.empty() ? "" : "[@name='" + Name + "'" + Lasting + "]") + ")[" + std::to_string(Nth) + "]";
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

		// A new bar at the top of a form, or a new box of smart buttons.
		std::string PuttingButtonsPlace(const FDocument& Change, const std::string& Tag, const std::string& Name)
		{
			const FDocument& At = PlaceOf(Change, "at");
			const std::string Where = TextOf(Change, "where"), Holder = TextOf(At, "tag");
			const bool bBox = Tag == "box";
			if ((bBox ? !Name.empty() : !Name.starts_with("studio_") || !IsPlainName(Name)) || (Holder != "form" && !(bBox && Holder == "sheet")) || (Where != "first" && Where != "inside"))
			{
				RefuseChange();
			}
			const std::string Element = bBox ? R"(<div name="button_box" class="oe_button_box"/>)" : "<header name=\"" + Name + "\"/>";
			// Before whatever comes first, which may be an app's own HTML and no place by itself.
			return Where == "first" ? "<xpath expr=\"" + PathTo(At) + "/*[1]\" position=\"before\">" + Element + "</xpath>" : PuttingOf(Change, Element);
		}

		// The `id` stays when the name has become a number, so that another view can still find the button.
		std::string ButtonOf(const FDocument& New)
		{
			const FButton Button = ButtonIn(New);
			const std::string Look = Button.Does == "linked" ? " class=\"oe_stat_button\"" : Button.bMain ? " class=\"btn-primary\""
			                                                                                              : "";
			return "<button id=\"" + Button.Name + "\" name=\"" + Button.Name + "\" type=\"action\"" + Look + (Button.Ask.empty() ? "" : " confirm=\"" + Escaped(Button.Ask) + "\"") + "/>";
		}

		// One of the engine's smart buttons, as a view names it.
		std::string CountingOf(const FDocument& New)
		{
			return "<button type=\"linked\" name=\"" + LinkedNameIn(New) + "\" class=\"oe_stat_button\"/>";
		}

		// Has a new button lead somewhere, all of it in one change: a view in which it says its kind and no number yet is refused. The kind
		// is written where it is another one than ButtonOf gives.
		std::string LeadingOf(const std::string& Name, const FLead& Lead)
		{
			const FDocument Place{{"tag", "button"}, {"name", Name}};
			const std::string Kind = Lead.Type == "action" ? "" : "<attribute name=\"type\">" + Lead.Type + "</attribute>";
			const std::string Along = Lead.Document == 0 ? "" : "<attribute name=\"document\">" + std::to_string(Lead.Document) + "</attribute>";
			return Opening(Place, "attributes") + ">" + Kind + "<attribute name=\"name\">" + std::to_string(Lead.Number) + "</attribute>" + Along + "</xpath>";
		}

		std::string AddOf(const FDocument& Change)
		{
			const FDocument New = PlaceOf(Change, "new");
			const std::string Tag = TextOf(New, "tag");
			const std::string Name = TextOf(New, "name");
			if (Tag == "header" || Tag == "box")
			{
				return PuttingButtonsPlace(Change, Tag, Name);
			}
			if (IsCounting(Change))
			{
				return PuttingOf(Change, CountingOf(New));
			}
			// A field of that name has to be there: the engine refuses the view otherwise.
			const bool bFilter = Tag == "filter", bButton = Tag == "button";
			const bool bKnown = Tag == "field" || ((bFilter || bButton || IsAmong(Makeable, Tag)) && Name.starts_with("studio_"));
			if (!bKnown || !IsPlainName(Name))
			{
				RefuseChange();
			}
			return PuttingOf(Change, bFilter ? FilterOf(New) : bButton ? ButtonOf(New)
			                                                           : "<" + Tag + " name=\"" + Name + "\"/>");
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

		// Whether a word stands in a list of them with a blank between each two.
		bool IsOneOf(std::string_view Listed, const std::string& Word)
		{
			return IsPlainName(Word) && (" " + std::string(Listed) + " ").find(" " + Word + " ") != std::string::npos;
		}

		// Whether an element of this tag may be given this attribute with this value; an empty one takes the attribute away.
		bool CanBeSet(const std::string& Tag, const std::string& Attribute, const std::string& Value)
		{
			for (const FSetting& Setting : Settings)
			{
				if (Setting.Attribute == Attribute)
				{
					return IsOneOf(Setting.Tags, Tag) && (Value.empty() || (Setting.Values.empty() ? IsPlainName(Value) : IsOneOf(Setting.Values, Value)));
				}
			}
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

		// Makes a button the main one, or one like the others: by the classes a client knows it by. The others an app wrote stay.
		std::string SettingMain(const FDocument& Place, const std::string& Value)
		{
			if (Value.empty())
			{
				RefuseChange();
			}
			return Opening(Place, "attributes") + "><attribute name=\"class\" " + (Value == "1" ? "add=\"btn-primary\"" : "remove=\"btn-primary oe_highlight\"") + " separator=\" \"/></xpath>";
		}

		std::string SetOf(const FDocument& Change)
		{
			const std::string Attribute = TextOf(Change, "attribute");
			const std::string Value = TextOf(Change, "value");
			const FDocument What = PlaceOf(Change, "what");
			const std::string Tag = TextOf(What, "tag");
			if (!CanBeSet(Tag, Attribute, Value) || (Attribute == "column_invisible" && TextOf(What, "lines").empty()))
			{
				RefuseChange();
			}
			if (Tag == "button" && Attribute == "help" && !IsOneLine(Value, LongestHelp))
			{
				throw FError(FLocText::Format(LOCTEXT("HelpLong", "The help of a button is one line of at most {0} characters."), LongestHelp));
			}
			return Attribute == "main" ? SettingMain(What, Value) : SettingOf(What, Attribute, Value);
		}

		// Refuses what only a printed document has (PaperChanges.cpp). The text of a button is the one its letter begins with (ButtonIn).
		void RefusePaper(const FDocument& Change)
		{
			for (const char* Key : {"what", "at"})
			{
				const FDocument* const Place = MemberOf(Change, Key);
				if ((Place != nullptr) && IsAmong(OnPaper, TextOf(*Place, "tag")))
				{
					RefuseChange();
				}
			}
			const FDocument* const New = MemberOf(Change, "new");
			if ((New != nullptr) && ((MemberOf(*New, "text") != nullptr && TextOf(*New, "tag") != "button") || (MemberOf(*New, "kind") != nullptr) || (MemberOf(*New, "columns") != nullptr)))
			{
				RefuseChange();
			}
		}

		// A column stays in the table it is in, and nothing but a field can become one.
		void RequireSameTable(const FDocument& Change, bool bNew)
		{
			const FDocument Put = PlaceOf(Change, bNew ? "new" : "what");
			const std::string Lines = TextOf(PlaceOf(Change, "at"), "lines");
			if (bNew ? !Lines.empty() && TextOf(Put, "tag") != "field" : Lines != TextOf(Put, "lines"))
			{
				RefuseChange();
			}
		}

		// One change of any other screen as a piece of the view.
		std::string ScreenChangeOf(const FDocument& Change)
		{
			RefusePaper(Change);
			const std::string Doing = TextOf(Change, "do");
			if (Doing == "add")
			{
				RequireSameTable(Change, true);
				return AddOf(Change);
			}
			if (Doing == "remove")
			{
				return RemovalOf(Change);
			}
			if (Doing == "set")
			{
				return SetOf(Change);
			}
			if (Doing == "roles")
			{
				return RoleSettingOf(Change);
			}
			if (Doing == "when")
			{
				return WhenOf(Change);
			}
			if (Doing == "bar")
			{
				return BarOf(Change);
			}
			if (Doing != "move")
			{
				RefuseChange();
			}
			RequireSameTable(Change, false);
			return MoveOf(Change);
		}
	} // namespace

	void RefuseChange()
	{
		throw FError(LOCTEXT("NoSuchChange", "This is no change Studio can make."));
	}

	void RequireOnly(const FDocument& Document, std::initializer_list<std::string_view> Known)
	{
		MemberOf(Document, ""); // refuses what has no members
		for (const auto& Member : Document.items())
		{
			if (std::ranges::find(Known, Member.key()) == Known.end())
			{
				RefuseChange();
			}
		}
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
		return !IsAmong(Outermost, Tag) && Tag != "title" && Tag != "tree"; // the last is a list by its older name
	}

	std::string Opening(const FDocument& Place, std::string_view Position, bool bAnyKind)
	{
		return "<xpath expr=\"" + PathTo(Place, bAnyKind) + "\" position=\"" + std::string(Position) + "\"";
	}

	std::string SettingOf(const FDocument& Place, const std::string& Attribute, const std::string& Value)
	{
		const bool bKeeps = Attribute == "and_groups" || (Attribute == "invisible" && Value == "1");
		return Opening(Place, "attributes", bKeeps && CanBeKept(TextOf(Place, "tag"))) + "><attribute name=\"" + Attribute + "\">" + Escaped(Value) + "</attribute></xpath>";
	}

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

	// Roles are asked for beside those the app shipped, never in their place.
	std::string RoleSettingOf(const FDocument& Change)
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

	std::string LayerOf(const FDocument& Changes, std::string_view Kind, const FLeads& Leads)
	{
		// What says where a button leads is one change more, also while it is only a draft: one that is kept can be published.
		if (!Changes.is_array() || Changes.size() + ButtonsIn(Changes).size() > MostChanges)
		{
			RefuseChange();
		}
		LinkedNames(Changes); // refuses one that is named twice, or too many
		std::string Out;
		for (const FDocument& Change : Changes)
		{
			Out += Kind == PaperKind ? PaperChangeOf(Change) : ScreenChangeOf(Change);
		}
		for (const auto& [Name, Lead] : Leads)
		{
			Out += LeadingOf(Name, Lead);
		}
		return Out.empty() ? Out : "<data>" + Out + "</data>";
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
