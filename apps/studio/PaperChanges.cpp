// The changes of a printed document (Changes.h). Paper knows other parts than a screen and prints less of what stands in them, so it
// has a closed list of its own. What only the whole document can tell, as whether a part stands where it is printed, is in Paper.cpp.
#include "ChangeParts.h"
#include "Changes.h"
#include "Conditions.h"
#include "FieldKinds.h"

namespace Studio
{
	namespace
	{
		constexpr std::array<std::string_view, 6> Parts{{"document", "title", "group", "field", "list", "p"}};
		constexpr std::array<std::string_view, 2> Fixed{{"document", "list"}};           // these stay what and where they are
		constexpr std::array<std::string_view, 3> Named{{"document", "title", "field"}}; // what has a heading or a name that is printed
		constexpr std::array<std::string_view, 3> WrittenAs{{"", "monetary", "date"}};   // the ways paper has to write a value
		constexpr size_t LongestWords = 5000;                                            // characters of one paragraph
		constexpr size_t MostColumns = 12;                                               // of a new table: more could not be read on A4

		std::string TagAt(const FDocument& Change, const char* Key)
		{
			return TextOf(PlaceOf(Change, Key), "tag");
		}

		// Refuses a place that is no part of a document, and what only a screen can be told: columns of lines by their table's name, and
		// which of three things is so only at times.
		void RequireParts(const FDocument& Change)
		{
			for (const char* Key : {"what", "at"})
			{
				if (MemberOf(Change, Key) && (!IsAmong(Parts, TagAt(Change, Key)) || MemberOf(PlaceOf(Change, Key), "lines") != nullptr))
				{
					RefuseChange();
				}
			}
			if (TextOf(Change, "do") == "when" && MemberOf(Change, "attribute") != nullptr)
			{
				RefuseChange();
			}
		}

		// The words of a paragraph, as they stand between its tags.
		std::string WordsIn(const FDocument& Holder)
		{
			const std::string Text = TextOf(Holder, "text");
			if (FirstCharacters(Text, LongestWords).size() != Text.size() || !HasLetter(Text, IsSeen))
			{
				RefuseChange();
			}
			const std::string Written = Escaped(Text);
			return Written == "$0" ? Written + " " : Written; // alone it is the engine's sign for a copy of what is replaced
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

		std::string NewPart(const FDocument& New)
		{
			const std::string Tag = TextOf(New, "tag"), Name = TextOf(New, "name");
			if (!IsPlainName(Name) || (Tag != "field" && !Name.starts_with("studio_")))
			{
				RefuseChange();
			}
			if (Tag == "p")
			{
				RequireOnly(New, {"tag", "name", "text"});
				return "<p name=\"" + Name + "\">" + WordsIn(New) + "</p>";
			}
			if (Tag == "group")
			{
				RequireOnly(New, {"tag", "name", "kind"});
				return GroupOf(Name, TextOf(New, "kind"));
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
			const bool bNameless = Tag == "document" && !IsLabel(Value); // nobody could find it in the Print menu
			const bool bHeading = Attribute == "string" && IsAmong(Named, Tag) && !bNameless;
			const bool bBare = Tag == "field" && Attribute == "nolabel" && (Value.empty() || Value == "1");
			const bool bWritten = Tag == "field" && Attribute == "widget" && IsAmong(WrittenAs, Value);
			if (!bHeading && !bBare && !bWritten)
			{
				RefuseChange();
			}
			return SettingOf(What, Attribute, Value);
		}

		// Other words in place of a paragraph. The engine keeps them from whom the old ones were kept; what it is printed for is said
		// anew, as it goes with the old one.
		std::string SayingOf(const FDocument& Change)
		{
			const FDocument What = PlaceOf(Change, "what");
			if (TextOf(What, "tag") != "p")
			{
				RefuseChange();
			}
			const FDocument None = FDocument::array();
			const std::string Name = TextOf(What, "name");
			const std::string Rules = PrintRulesText(ListOf(Change, "rules", None));
			const std::string Opened = "<p" + (Name.empty() ? "" : " name=\"" + Name + "\"") + (Rules.empty() ? "" : " domain=\"" + Escaped(Rules) + "\"") + ">";
			return Opening(What, "replace") + ">" + Opened + WordsIn(Change) + "</p></xpath>";
		}
	} // namespace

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
