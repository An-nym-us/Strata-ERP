// Reading the kinds of pieces other apps bring (BroughtKinds.h).
#include "BroughtKinds.h"
#include "Content.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"
#include "website/Pieces.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using Studio::FDocument;

namespace
{
	using enum Website::EMember;
	using Website::FMember;

	constexpr size_t LongestType = 40; // characters
	constexpr size_t MostMembers = 20, MostChoices = 30, MostGone = 40;
	constexpr int64_t MostRecords = 40;

	// The kinds of members an app may use, a closed list. `Most`: of a Reference, how many records; 0 is one.
	struct FMemberWord
	{
		std::string_view Word;
		Website::EMember Kind;
		int64_t Most = 0;
	};
	constexpr auto MemberWords = std::to_array<FMemberWord>({{.Word = "label", .Kind = Label}, {.Word = "long", .Kind = Long}, {.Word = "link", .Kind = Link}, {.Word = "picture", .Kind = Picture}, {.Word = "icon", .Kind = Icon}, {.Word = "choice", .Kind = Choice}, {.Word = "number", .Kind = Number}, {.Word = "flag", .Kind = Flag}, {.Word = "code", .Kind = Code}, {.Word = "record", .Kind = Reference}, {.Word = "records", .Kind = Reference, .Most = MostRecords}});

	// Keys that mean something else wherever they stand in a page (Languages.cpp goes through it by them).
	constexpr auto KeysOfPages = std::to_array<std::string_view>({"t", "yes", "no", "copyright", "cells", "list", "texts", "own_words", "theme", "items"});

	// [a-z_], and at least one of them.
	bool IsPlainName(std::string_view Text)
	{
		return !Text.empty() && Text.size() <= LongestType && std::ranges::all_of(Text, [](char Letter) noexcept
		{ return Letter == '_' || Strata::Ascii::IsSmallLetter(Letter); });
	}

	[[noreturn]] void RefuseKind(std::string_view What)
	{
		throw std::invalid_argument(std::string(What)); // for the log alone
	}

	// The text under this key, which has to be there.
	std::string_view NeededText(const FDocument& Said, std::string_view Key)
	{
		const std::string_view Text = Website::TextIn(Website::MemberOf(Said, Key));
		if (Text.empty())
		{
			RefuseKind(std::format("\"{}\" is missing", Key));
		}
		return Text;
	}

	// The list under this key; null, which has nothing in it either, where there is none.
	const FDocument& ListUnder(const FDocument& Said, std::string_view Key, size_t Most)
	{
		const FDocument& List = Website::MemberOf(Said, Key);
		if (!List.is_null() && (!List.is_array() || List.size() > Most))
		{
			RefuseKind(std::format("\"{}\" is a list of {} at the most", Key, Most));
		}
		return List;
	}

	// Refuses a key that a page uses otherwise, or that is not translated though people read what stands there, or is though
	// nobody does.
	void RequireKey(std::string_view Key, Website::EMember Kind)
	{
		if (!IsPlainName(Key) || Website::IsMemberOfAll(Key) || std::ranges::find(KeysOfPages, Key) != KeysOfPages.end())
		{
			RefuseKind(std::format("\"{}\" cannot be the key of a member", Key));
		}
		const bool bForWords = Website::IsWordsMember(Key);
		if (bForWords != (Kind == Label || Kind == Long))
		{
			RefuseKind(bForWords ? std::format("what stands under \"{}\" is translated, so it has to be a label or a long text", Key) : std::format("words for visitors cannot stand under \"{}\", which nobody translates", Key));
		}
		if ((Key == "to") != (Kind == Link))
		{
			RefuseKind("a link, and nothing else, stands under \"to\"");
		}
	}
} // namespace

bool Website::IsBroughtType(std::string_view Type)
{
	const size_t Dot = std::min(Type.find('.'), Type.size());
	return Type.size() <= LongestType && IsPlainName(Type.substr(0, Dot)) && Dot < Type.size() && IsPlainName(Type.substr(Dot + 1));
}

std::string_view Website::AppOf(std::string_view Type)
{
	return Type.substr(0, Type.find('.'));
}

Website::FBroughtKinds::FBroughtKinds(FKindsSaid WasSaid)
	: Said(std::move(WasSaid))
{
	for (const auto& [App, Answer] : Said.Answers)
	{
		if (!Said.Titles.contains(App))
		{
			Reasons.push_back(std::format("kinds of pieces are said to be of \"{}\", which is no app that is installed", App));
			continue;
		}
		for (const FDocument& One : Answer)
		{
			try
			{
				Kinds.push_back(ReadKind(App, One));
			}
			catch (const std::invalid_argument& Problem)
			{
				Reasons.push_back(std::format("the kind of pieces \"{}\" of \"{}\" is left out: {}", TextIn(MemberOf(One, "type")), App, Problem.what()));
			}
		}
	}
}

const Website::FBroughtKind* Website::FBroughtKinds::Find(std::string_view Type) const
{
	const auto Found = std::ranges::find(Kinds, Type, &FBroughtKind::Type);
	return Found == Kinds.end() ? nullptr : &*Found;
}

std::string_view Website::FBroughtKinds::TitleOf(std::string_view App) const
{
	const auto Found = Said.Titles.find(App);
	return Found == Said.Titles.end() ? std::string_view() : std::string_view(Found->second);
}

Website::FBroughtKind Website::FBroughtKinds::ReadKind(std::string_view App, const FDocument& One)
{
	FBroughtKind Out{.Type = NeededText(One, "type"), .Allowed = {}, .Said = &One};
	if (!IsBroughtType(Out.Type) || AppOf(Out.Type) != App)
	{
		RefuseKind("it does not begin with the name of the app");
	}
	if (Find(Out.Type) != nullptr)
	{
		RefuseKind("there is one of that name");
	}
	NeededText(One, "label");
	const auto Take = [&Out](const FMember& Member)
	{
		if (std::ranges::find(Out.Allowed, Member.Key, &FMember::Key) != Out.Allowed.end())
		{
			RefuseKind(std::format("it says \"{}\" twice", Member.Key));
		}
		Out.Allowed.push_back(Member);
	};
	for (const FDocument& Member : ListUnder(One, "members", MostMembers))
	{
		Take(ReadMember(Member));
	}
	Out.Has = Out.Allowed.size();
	for (const FDocument& Gone : ListUnder(One, "gone", MostGone))
	{
		const std::string_view Key = TextIn(Gone);
		if (!IsPlainName(Key) || IsMemberOfAll(Key))
		{
			RefuseKind("what is \"gone\" are the keys of members it had");
		}
		Take({.Key = Key, .Kind = Plain});
	}
	Out.bFromKept = MemberOf(One, "from_kept") == FDocument(true);
	return Out;
}

FMember Website::FBroughtKinds::ReadMember(const FDocument& One)
{
	const std::string_view Key = NeededText(One, "key");
	const std::string_view Word = NeededText(One, "kind");
	NeededText(One, "label");
	const auto Found = std::ranges::find(MemberWords, Word, &FMemberWord::Word);
	if (Found == MemberWords.end())
	{
		RefuseKind(std::format("there is no kind of member \"{}\"", Word));
	}
	RequireKey(Key, Found->Kind);
	FMember Out{.Key = Key, .Kind = Found->Kind, .Least = 0, .Most = Found->Most};
	if (Found->Kind == Number)
	{
		constexpr int64_t Widest = std::numeric_limits<int32_t>::max();
		Out.Least = NumberWithin(MemberOf(One, "least"), -Widest, Widest, 0);
		Out.Most = NumberWithin(MemberOf(One, "most"), Out.Least, Widest, Widest);
	}
	if (Found->Kind == Reference)
	{
		NeededText(One, "model");
	}
	if (Found->Kind == Choice)
	{
		std::vector<std::string_view> Values;
		for (const FDocument& Pair : ListUnder(One, "choices", MostChoices))
		{
			const bool bPair = Pair.is_array() && Pair.size() == 2 && Pair[0].is_string() && Pair[1].is_string();
			if (!bPair || (!TextIn(Pair[0]).empty() && !IsPlainId(TextIn(Pair[0]))))
			{
				RefuseKind(std::format("a choice of \"{}\" is a value and its words", Key));
			}
			Values.push_back(TextIn(Pair[0]));
		}
		if (Values.empty())
		{
			RefuseKind(std::format("\"{}\" has nothing to choose from", Key));
		}
		Choices.push_back(std::move(Values));
		Out.Choices = Choices.back();
	}
	return Out;
}
