// What people call a screen and what is on it (ScreenWords.h).
#include "Changes.h"
#include "Layer.h"
#include "ScreenFields.h"
#include "ScreenWords.h"
#include "Windows.h"
#include "studio/Documents.h"

#include <Strata/Base.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr size_t MostNamed = 10;   // things a person is told of by name
	constexpr size_t LongestName = 60; // bytes of what a person is told a thing is

	// What a change is about: the new thing, or the one it changes.
	Studio::FDocument PartOf(const Studio::FDocument& Change)
	{
		return Studio::PlaceOf(Change, Studio::TextOf(Change, "do") == "add" ? "new" : "what");
	}

	// The words a change says for its part; empty where it says none.
	std::string TypedIn(const Studio::FDocument& Change)
	{
		const std::string Doing = Studio::TextOf(Change, "do");
		if (Doing == "say")
		{
			return Studio::TextOf(Change, "text");
		}
		if (Doing == "add")
		{
			return Studio::TextOf(PartOf(Change), "text");
		}
		return Doing == "set" && Studio::TextOf(Change, "attribute") == "string" ? Studio::TextOf(Change, "value") : std::string();
	}

	// The last words somebody typed for what a change is about. By a number alone the others are not asked: it can be another part's there.
	std::string TypedFor(const Studio::FDocument& Changes, const Studio::FDocument& Change)
	{
		std::string Out = TypedIn(Change);
		const Studio::FDocument Part = PartOf(Change);
		const std::string Name = Studio::TextOf(Part, "name");
		for (const Studio::FDocument& Other : Name.empty() ? Studio::FDocument::array() : Changes)
		{
			const Studio::FDocument About = PartOf(Other);
			if (Studio::TextOf(About, "name") == Name && Studio::TextOf(About, "tag") == Studio::TextOf(Part, "tag") && Studio::NumberOf(About, "nth", 1) == Studio::NumberOf(Part, "nth", 1))
			{
				const std::string Typed = TypedIn(Other);
				Out = Typed.empty() ? Out : Typed;
			}
		}
		return Studio::Shortened(std::string(Studio::Trimmed(Out)));
	}

	// What a part is where it has no name for people.
	std::string KindOf(const std::string& Tag)
	{
		if (!Studio::CanBeKept(Tag))
		{
			return LOCTEXT("LostSetting", "a setting").ToString();
		}
		const std::vector<std::pair<std::string_view, FLocText>> Kinds{
			{"group", LOCTEXT("LostGroup", "a group")},
			{"page", LOCTEXT("LostTab", "a tab")},
			{"button", LOCTEXT("LostButton", "a button")},
			{"separator", LOCTEXT("LostHeading", "a heading")},
			{"filter", LOCTEXT("LostFilter", "a filter")},
			{"p", LOCTEXT("LostWords", "a paragraph")},
		};
		const auto Found = std::ranges::find(Kinds, Tag, &std::pair<std::string_view, FLocText>::first);
		return Found == Kinds.end() ? LOCTEXT("LostPart", "a part of the screen").ToString() : Found->second.ToString();
	}

	std::string PartInWords(const Studio::FDocument& Changes, const Studio::FDocument& Change)
	{
		std::string Words = TypedFor(Changes, Change);
		if (Words.empty())
		{
			const Studio::FDocument Part = PartOf(Change);
			const std::string Tag = Studio::TextOf(Part, "tag"), Name = Studio::TextOf(Part, "name");
			// A button is named after what it runs, and what Studio made after nothing.
			Words = Name.empty() || Tag == "button" || Name.starts_with("studio_") ? KindOf(Tag) : Studio::Shortened(Studio::WordsOf(Name));
		}
		return Words;
	}
} // namespace

std::string Studio::WordsOf(std::string_view Name)
{
	std::string Out(Name.substr(Name.rfind('/') + 1));
	Out.resize(Out.size() - (Out.ends_with("_id") ? 3 : 0));
	std::ranges::replace(Out, '_', ' ');
	std::transform(Out.begin(), std::next(Out.begin(), Out.empty() ? 0 : 1), Out.begin(), [](const char Letter)
	{ return NumberCutTo<char>(std::toupper(NumberCutTo<unsigned char>(Letter))); });
	return Out;
}

std::string Studio::Shortened(std::string Words)
{
	size_t End = std::min(Words.size(), LongestName);
	while (End < Words.size() && (NumberCutTo<uint32_t>(NumberCutTo<unsigned char>(Words.at(End))) & 0xC0U) == 0x80U)
	{
		--End;
	}
	Words.resize(End);
	return Words;
}

std::string Studio::Listed(const std::vector<std::string>& Names)
{
	std::string Out;
	for (size_t At = 0; At < std::min(Names.size(), MostNamed + 1); ++At)
	{
		Out += (At == 0 ? "" : ", ") + (At == MostNamed ? std::string("...") : Names.at(At));
	}
	return Out;
}

std::string Studio::ShownOf(const FRecordset& Screen)
{
	try
	{
		return WholeScreen(Screen);
	}
	catch (const FError&)
	{
		return "";
	}
}

std::string Studio::ScreenInWords(const FRecordset& View)
{
	std::string Called = Shortened(TitleOf(ShownOf(View)));
	if (Called.empty())
	{
		const FRecordset Records = Base::Search(View.Env()["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = View.Get("model")}}.Limit(1));
		Called = TextIn(Records.IsEmpty() ? View : Records, "name"); // untested: a screen goes before the records it is of
	}
	const std::vector<std::pair<std::string_view, FLocText>> Kinds{
		{"form", LOCTEXT("CalledForm", "{0} (form)")},
		{"list", LOCTEXT("CalledList", "{0} (list)")},
		{"kanban", LOCTEXT("CalledBoard", "{0} (board)")},
		{"graph", LOCTEXT("CalledChart", "{0} (chart)")},
		{"pivot", LOCTEXT("CalledPivot", "{0} (pivot table)")},
		{"calendar", LOCTEXT("CalledCalendar", "{0} (calendar)")},
		{"gantt", LOCTEXT("CalledTimeline", "{0} (timeline)")},
		{"search", LOCTEXT("CalledSearch", "{0} (search)")},
		{PaperKind, LOCTEXT("CalledPaper", "{0} (printed page)")},
	};
	const auto Found = std::ranges::find(Kinds, TextIn(View, "type"), &std::pair<std::string_view, FLocText>::first);
	return Found == Kinds.end() ? Called : FLocText::Format(Found->second, Called); // untested: there is no other kind that Studio arranges
}

std::vector<std::string> Studio::PartsInWords(const FDocument& Changes, const FDocument& Lost)
{
	std::vector<std::string> Out;
	for (const FDocument& Change : Lost)
	{
		std::string Words = PartInWords(Changes, Change);
		if (std::ranges::find(Out, Words) == Out.end())
		{
			Out.push_back(std::move(Words));
		}
	}
	return Out;
}

#undef LOCTEXT_NAMESPACE
