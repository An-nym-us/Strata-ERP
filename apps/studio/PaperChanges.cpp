// The changes of a printed document (Changes.h). Paper knows other parts than a screen and prints less of what stands in them, so it
// has a closed list of its own. What only the whole document can tell, as whether a part stands where it is printed, is in Paper.cpp,
// and how words are written in PaperWords.cpp.
#include "ChangeParts.h"
#include "Changes.h"
#include "Conditions.h"
#include "FieldKinds.h"
#include "LabelSheets.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace Studio
{
	namespace
	{
		constexpr std::array<std::string_view, 6> Parts{{"document", "title", "group", "field", "list", "p"}};
		constexpr std::array<std::string_view, 2> Fixed{{"document", "list"}};                // these stay what and where they are
		constexpr std::array<std::string_view, 5> OtherWords{{"h1", "h2", "h3", "ul", "ol"}}; // what words can be beside a paragraph
		constexpr size_t MostColumns = 12;                                                    // of a new table: more could not be read on A4
		constexpr size_t MostOrders = 3;                                                      // fields the lines of a table go by

		// ---- what can be set ----

		bool IsYes(std::string_view Value)
		{
			return Value == "1";
		}
		bool IsAnything(std::string_view /*unused*/)
		{
			return true;
		}
		bool IsWay(std::string_view Value)
		{
			static constexpr std::array<std::string_view, 4> Known{{"monetary", "date", "barcode", "qrcode"}};
			return IsAmong(Known, Value);
		}
		bool IsSize(std::string_view Value)
		{
			return IsLook("size", Value);
		}
		bool IsSide(std::string_view Value)
		{
			return IsLook("align", Value);
		}
		bool IsColor(std::string_view Value)
		{
			return IsLook("color", Value);
		}
		bool IsTotals(std::string_view Value)
		{
			return Value == "totals";
		}
		bool IsLarge(std::string_view Value)
		{
			return Value == "large";
		}
		bool IsUpright(std::string_view Value)
		{
			return Value == "portrait" || Value == "landscape";
		}

		// Whether a text is a whole number from one to another, written in the one way there is.
		bool IsNumberWithin(std::string_view Value, int64_t Least, int64_t Most)
		{
			int64_t Number = 0;
			return Strata::ReadNumber(Value, Number).bWholeText && Number >= Least && Number <= Most && std::to_string(Number) == Value;
		}
		bool IsShare(std::string_view Value)
		{
			return IsNumberWithin(Value, 1, 100);
		}

		bool AreMargins(std::string_view Value)
		{
			return AreSides(Value, 0, 100, 100);
		}

		// A field of the lines themselves.
		bool IsOwnField(std::string_view Value)
		{
			return IsPlainName(Value) && Value.find('.') == std::string_view::npos;
		}
		// What the lines go by: "price desc, name".
		bool IsOrder(std::string_view Value)
		{
			constexpr std::string_view Between = ", ", Backwards = " desc";
			for (size_t Count = 0; Count < MostOrders; ++Count)
			{
				const size_t End = std::min(Value.find(Between), Value.size());
				std::string_view One = Value.substr(0, End);
				One.remove_suffix(One.ends_with(Backwards) ? Backwards.size() : 0);
				if (!IsOwnField(One))
				{
					return false;
				}
				if (End == Value.size())
				{
					return true;
				}
				Value.remove_prefix(End + Between.size());
			}
			return false;
		}

		// An attribute, the parts it can be set on, with a blank between them, and what it can be; an empty value takes it away.
		struct FPaperSetting
		{
			std::string_view Attribute, Of;
			bool (*Fits)(std::string_view Value);
		};
		constexpr std::array<FPaperSetting, 20> Settings{{
			{"string", "document title field", IsAnything},
			{"nolabel", "field", IsYes},
			{"widget", "field", IsWay},
			{"width", "field", IsShare}, // of a column, or how wide a QR code is
			{"hide_empty", "field", IsYes},
			{"sum", "field", IsLabel},
			{"align", "p h1 h2 h3 field", IsSide},
			{"size", "p h1 h2 h3", IsSize},
			{"color", "p h1 h2 h3 hr", IsColor},
			{"ground", "p h1 h2 h3", IsColor},
			{"class", "group", IsTotals},
			{"default_order", "list", IsOrder},
			{"default_group_by", "list", IsOwnField},
			{"paper", "document", IsSheetSize}, // whether a letter or a label has room on it is told by the whole (Paper.cpp), and who has the next three
			{"labels", "document", AreLabels},
			{"copies", "document", IsPlainName},
			{"class", "field", IsLarge},
			{"orientation", "document", IsUpright},
			{"margins", "document", AreMargins},
			{"bare", "document", IsYes},
		}};

		bool CanBeSet(const std::string& Tag, const std::string& Attribute, const std::string& Value)
		{
			return std::ranges::any_of(Settings, [&](const FPaperSetting& Setting)
			{ return Setting.Attribute == Attribute && (" " + std::string(Setting.Of) + " ").find(" " + Tag + " ") != std::string::npos && (Value.empty() || Setting.Fits(Value)); });
		}

		// ---- the changes ----

		bool IsPart(std::string_view Tag)
		{
			return IsAmong(Parts, Tag) || IsAmong(WrittenParts, Tag);
		}

		std::string TagAt(const FDocument& Change, const char* Key)
		{
			return TextOf(PlaceOf(Change, Key), "tag");
		}

		// Refuses a place that is no part of a document, and what only a screen can be told: columns of lines by their table's name, and
		// which of three things is so only at times. Nothing is put into a heading or a list.
		void RequireParts(const FDocument& Change)
		{
			for (const char* Key : {"what", "at"})
			{
				if (MemberOf(Change, Key) && (!IsPart(TagAt(Change, Key)) || MemberOf(PlaceOf(Change, Key), "lines") != nullptr))
				{
					RefuseChange();
				}
			}
			const bool bInto = MemberOf(Change, "at") != nullptr && TextOf(Change, "where") == "inside" && IsAmong(WrittenParts, TagAt(Change, "at"));
			if (bInto || (TextOf(Change, "do") == "when" && MemberOf(Change, "attribute") != nullptr))
			{
				RefuseChange();
			}
		}

		// A new table: the field with its lines, and the columns.
		std::string TableOf(const std::string& Name, const FDocument& Columns)
		{
			if (Columns.empty() || Columns.size() > MostColumns)
			{
				RefuseChange();
			}
			std::string Out;
			for (const FDocument& Column : Columns)
			{
				if (!Column.is_string() || !IsPlainName(Column.get<std::string>()))
				{
					RefuseChange();
				}
				Out += "<field name=\"" + Column.get<std::string>() + "\"/>";
			}
			return "<field name=\"" + Name + "\"><list>" + Out + "</list></field>";
		}

		// A new group. Paper tells two kinds apart: facts side by side, and totals under each other at the right.
		std::string GroupOf(const std::string& Name, const std::string& Kind)
		{
			if (Kind != "facts" && Kind != "totals")
			{
				RefuseChange();
			}
			return "<group name=\"" + Name + "\"" + (Kind == "totals" ? " class=\"totals\"" : "") + "/>";
		}

		// New words: a paragraph, or what else they say they are.
		std::string NewWords(const std::string& Name, const FDocument& New)
		{
			RequireOnly(New, {"tag", "name", "text", "runs", "as"});
			const bool bOther = MemberOf(New, "as") != nullptr;
			const std::string Tag = bOther ? TextOf(New, "as") : "p";
			if (bOther && !IsAmong(OtherWords, Tag))
			{
				RefuseChange();
			}
			return "<" + Tag + " name=\"" + Name + "\">" + WordsIn(New, Tag) + "</" + Tag + ">";
		}

		std::string NewPart(const FDocument& New)
		{
			const std::string Tag = TextOf(New, "tag"), Name = TextOf(New, "name");
			if (!IsPlainName(Name) || (Tag != "field" && !Name.starts_with("studio_")))
			{
				RefuseChange();
			}
			if (Tag == "p")
			{
				return NewWords(Name, New);
			}
			if (Tag == "group")
			{
				RequireOnly(New, {"tag", "name", "kind"});
				return GroupOf(Name, TextOf(New, "kind"));
			}
			if (Tag == "hr" || Tag == "pagebreak")
			{
				RequireOnly(New, {"tag", "name"});
				return "<" + Tag + " name=\"" + Name + "\"/>";
			}
			const FDocument None;
			RequireOnly(New, {"tag", "name", "columns"});
			if (Tag != "field")
			{
				RefuseChange();
			}
			return (MemberOf(New, "columns") != nullptr) ? TableOf(Name, ListOf(New, "columns", None)) : "<field name=\"" + Name + "\"/>";
		}

		// Whom the document is written to, and with it the language it is printed in, which is theirs.
		std::string AddressedTo(const FDocument& Whole, const std::string& Field)
		{
			if (!Field.empty() && !IsPlainName(Field))
			{
				RefuseChange();
			}
			return SettingOf(Whole, "address", Field) + SettingOf(Whole, "lang", Field.empty() ? Field : Field + ".lang");
		}

		std::string SettingOnPaper(const FDocument& Change)
		{
			const FDocument What = PlaceOf(Change, "what");
			const std::string Tag = TextOf(What, "tag"), Attribute = TextOf(Change, "attribute"), Value = TextOf(Change, "value");
			if (Tag == "document" && Attribute == "address")
			{
				return AddressedTo(What, Value);
			}
			if (Tag == "document" && Attribute == "menu" && Value == "0")
			{
				return ""; // the view says nothing of it (IsOffered)
			}
			const bool bNameless = Tag == "document" && Attribute == "string" && !IsLabel(Value); // nobody could find it in the Print menu
			if (bNameless || !CanBeSet(Tag, Attribute, Value))
			{
				RefuseChange();
			}
			return SettingOf(What, Attribute, Value);
		}

		// Other words in place of a paragraph, a heading or a list. The engine keeps them from whom the old ones were kept; how it looks and
		// what it is printed for is said anew, as it goes with the old one.
		std::string SayingOf(const FDocument& Change)
		{
			const FDocument What = PlaceOf(Change, "what");
			const std::string Tag = TextOf(What, "tag");
			if (Tag != "p" && !IsAmong(OtherWords, Tag))
			{
				RefuseChange();
			}
			const FDocument None = FDocument::array(), NoLooks = FDocument::object();
			const std::string Name = TextOf(What, "name");
			const std::string Rules = PrintRulesText(ListOf(Change, "rules", None));
			const FDocument* const Said = MemberOf(Change, "looks");
			const FDocument& Looks = Said != nullptr ? *Said : NoLooks;
			RequireOnly(Looks, {"align", "size", "color", "ground"});
			const std::string Opened = "<" + Tag + (Name.empty() ? "" : " name=\"" + Name + "\"") + LooksIn(Looks, {"align", "size", "color", "ground"}) + (Rules.empty() ? "" : " domain=\"" + Escaped(Rules) + "\"") + ">";
			return Opening(What, "replace") + ">" + Opened + WordsIn(Change, Tag) + "</" + Tag + "></xpath>";
		}
	} // namespace

	bool AreSides(std::string_view Value, int64_t Least, int64_t MostFirst, int64_t MostSecond)
	{
		const size_t Between = Value.find('x');
		return Between != std::string_view::npos && IsNumberWithin(Value.substr(0, Between), Least, MostFirst) && IsNumberWithin(Value.substr(Between + 1), Least, MostSecond);
	}

	std::string PaperChangeOf(const FDocument& Change)
	{
		RequireParts(Change);
		const std::string Doing = TextOf(Change, "do");
		if (Doing == "add")
		{
			return PuttingOf(Change, NewPart(PlaceOf(Change, "new")));
		}
		if (Doing == "say")
		{
			return SayingOf(Change);
		}
		if (Doing == "set")
		{
			return SettingOnPaper(Change);
		}
		const std::string Tag = TagAt(Change, "what");
		if (IsAmong(Fixed, Tag))
		{
			RefuseChange();
		}
		if (Doing == "move")
		{
			return MoveOf(Change);
		}
		if (Doing == "remove")
		{
			return Opening(PlaceOf(Change, "what"), "replace") + "/>";
		}
		if (Doing == "when")
		{
			const FDocument None = FDocument::array();
			return SettingOf(PlaceOf(Change, "what"), "domain", PrintRulesText(ListOf(Change, "rules", None)));
		}
		if (Doing != "roles")
		{
			RefuseChange();
		}
		return RoleSettingOf(Change);
	}
} // namespace Studio
