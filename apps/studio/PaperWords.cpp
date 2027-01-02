// The words of a printed document as somebody types them (Changes.h): a text, or runs of it that look different, with fields between them.
// They become the few tags the printing knows (docs/DOCUMENTS.md), written here and never by the person.
#include "ChangeParts.h"
#include "Changes.h"
#include "FieldKinds.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Studio
{
	namespace
	{
		constexpr size_t LongestWords = 5000; // characters of one paragraph, or of one list
		constexpr size_t MostRuns = 500, MostPoints = 200;
		constexpr std::string_view Blanks = " \t\r\n";
		constexpr std::string_view LastingBlank = "\xC2\xA0"; // a blank between two tags is lost when a view is read, and this one is not

		// What looks the same from its first letter to its last, or a field: as XML but for its letters.
		struct FRun
		{
			std::string Opened{}, Closed{};
			std::string Text{};
			std::string Field{}; // the whole element, empty for words
		};

		bool IsBlank(const FRun& Run)
		{
			return Run.Field.empty() && Run.Text.find_first_not_of(Blanks) == std::string::npos;
		}

		bool SaysSomething(const FRun& Run)
		{
			return !Run.Field.empty() || HasLetter(Run.Text, IsSeen);
		}

		// The field of a run. Money and a day are all it can be written as: a picture or bars are no part of a sentence.
		std::string FieldIn(const FDocument& Run)
		{
			const std::string Name = TextOf(Run, "field"), Way = TextOf(Run, "widget");
			if (!IsPlainName(Name) || (!Way.empty() && Way != "monetary" && Way != "date"))
			{
				RefuseChange();
			}
			return "<field name=\"" + Name + "\"" + (Way.empty() ? "" : " widget=\"" + Way + "\"") + "/>";
		}

		FRun RunIn(const FDocument& Said)
		{
			FRun Out;
			const bool bField = MemberOf(Said, "field") != nullptr;
			RequireOnly(Said, {bField ? "field" : "text", bField ? "widget" : "text", "bold", "italic", "underlined", "size", "color", "ground"});
			static constexpr std::array<std::pair<const char*, std::string_view>, 3> Marks{{{"bold", "b"}, {"italic", "i"}, {"underlined", "u"}}};
			for (const auto& [Key, Tag] : Marks)
			{
				const FDocument* const Mark = MemberOf(Said, Key);
				if (Mark != nullptr && !(Mark->is_boolean() && Mark->get<bool>()))
				{
					RefuseChange();
				}
				Out.Opened += Mark != nullptr ? "<" + std::string(Tag) + ">" : "";
				Out.Closed.insert(0, Mark != nullptr ? "</" + std::string(Tag) + ">" : "");
			}
			if (const std::string Looks = LooksIn(Said, {"size", "color", "ground"}); !Looks.empty())
			{
				Out.Opened += "<span" + Looks + ">";
				Out.Closed.insert(0, "</span>");
			}
			Out.Field = bField ? FieldIn(Said) : std::string();
			Out.Text = TextOf(Said, "text");
			if (Out.Field.empty() && Out.Text.empty())
			{
				RefuseChange();
			}
			return Out;
		}

		std::vector<FRun> RunsIn(const FDocument& Holder)
		{
			std::vector<FRun> Out;
			if (MemberOf(Holder, "runs") == nullptr)
			{
				Out.push_back({.Opened = {}, .Closed = {}, .Text = TextOf(Holder, "text"), .Field = {}});
			}
			else
			{
				const FDocument None = FDocument::array();
				const FDocument& Runs = ListOf(Holder, "runs", None);
				if (MemberOf(Holder, "text") != nullptr || Runs.size() > MostRuns)
				{
					RefuseChange();
				}
				std::ranges::transform(Runs, std::back_inserter(Out), RunIn);
			}
			std::string All;
			for (const FRun& Run : Out)
			{
				All += Run.Text;
			}
			if (FirstCharacters(All, LongestWords).size() != All.size() || std::ranges::none_of(Out, SaysSomething))
			{
				RefuseChange();
			}
			return Out;
		}

		// The same without runs of blanks alone, which would be lost: each goes to the words beside it, and between two fields it lasts. Ends
		// of lines become tags.
		std::vector<FRun> WithoutBlanks(const std::vector<FRun>& Runs)
		{
			std::vector<FRun> Out;
			std::string Before; // blanks that wait for the words behind them
			for (const FRun& Run : Runs)
			{
				const bool bBlank = IsBlank(Run);
				if (const auto Lines = Strata::NumberAs<size_t>(std::ranges::count(Run.Text, '\n')); bBlank && Lines > 0)
				{
					for (size_t Line = 0; Line < Lines; ++Line)
					{
						Out.push_back({.Opened = {}, .Closed = {}, .Text = {}, .Field = "<br/>"});
					}
				}
				else if (bBlank && !Out.empty() && Out.back().Field.empty())
				{
					Out.back().Text += Run.Text;
				}
				else if (bBlank)
				{
					Before += Run.Text;
				}
				else
				{
					if (!Before.empty() && !Run.Field.empty())
					{
						Out.push_back({.Opened = {}, .Closed = {}, .Text = std::string(LastingBlank), .Field = {}});
					}
					Out.push_back(Run);
					Out.back().Text.insert(0, Run.Field.empty() ? Before : "");
					Before.clear();
				}
			}
			return Out;
		}

		std::string Written(const std::vector<FRun>& Runs)
		{
			std::string Out;
			for (const FRun& Run : Runs)
			{
				const std::string Text = Escaped(Run.Text);
				Out += Run.Opened + (!Run.Field.empty() ? Run.Field : Text == "$0" ? Text + " "
				                                                                   : Text) +
				       Run.Closed; // alone "$0" is the engine's sign for a copy of what is replaced
			}
			return Out;
		}

		// Each line as a point of a list, without the empty ones.
		std::string PointsOf(const std::vector<FRun>& Runs)
		{
			std::vector<std::vector<FRun>> Lines(1);
			for (const FRun& Run : Runs)
			{
				size_t From = 0;
				for (size_t End = Run.Text.find('\n'); End != std::string::npos; End = Run.Text.find('\n', From))
				{
					FRun Part = Run;
					Part.Text = Run.Text.substr(From, End - From);
					Lines.back().push_back(Part);
					Lines.emplace_back();
					From = End + 1;
				}
				FRun Rest = Run;
				Rest.Text.erase(0, From);
				Lines.back().push_back(Rest);
			}
			std::erase_if(Lines, [](const std::vector<FRun>& Line)
			{ return std::ranges::none_of(Line, SaysSomething); });
			if (Lines.size() > MostPoints)
			{
				RefuseChange();
			}
			std::string Out;
			for (std::vector<FRun>& Line : Lines)
			{
				std::erase_if(Line, [](const FRun& Run)
				{ return Run.Field.empty() && Run.Text.empty(); });
				Out += "<li>" + Written(WithoutBlanks(Line)) + "</li>";
			}
			return Out;
		}

		bool IsColor(std::string_view Value)
		{
			return Value.size() == 7 && Value.front() == '#' && Value.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string_view::npos;
		}
	} // namespace

	bool IsLook(std::string_view Attribute, std::string_view Value)
	{
		static constexpr std::array<std::string_view, 5> Sizes{{"small", "normal", "large", "larger", "largest"}};
		static constexpr std::array<std::string_view, 3> Sides{{"left", "middle", "right"}};
		return Attribute == "size" ? IsAmong(Sizes, Value) : Attribute == "align" ? IsAmong(Sides, Value)
		                                                                          : (Attribute == "color" || Attribute == "ground") && IsColor(Value);
	}

	std::string LooksIn(const FDocument& Holder, std::initializer_list<const char*> Known)
	{
		std::string Out;
		for (const char* const Attribute : Known)
		{
			if (MemberOf(Holder, Attribute) == nullptr)
			{
				continue;
			}
			const std::string Value = TextOf(Holder, Attribute);
			if (!IsLook(Attribute, Value))
			{
				RefuseChange();
			}
			Out += " " + std::string(Attribute) + "=\"" + Value + "\"";
		}
		return Out;
	}

	std::string WordsIn(const FDocument& Holder, std::string_view Tag)
	{
		const std::vector<FRun> Runs = RunsIn(Holder);
		return Tag == "ul" || Tag == "ol" ? PointsOf(Runs) : Written(WithoutBlanks(Runs));
	}
} // namespace Studio
