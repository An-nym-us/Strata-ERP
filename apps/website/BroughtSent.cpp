// What a visitor's browser sends for the pieces of other apps (Brought.h): the list it keeps, to have a piece drawn from it, and
// what was filled in, for the app it is meant for. Anybody can send anything here, without logging in.
// review: this is all that stands between a stranger and an app's `_draw` and `_take`.
#include "Brought.h"
#include "Drawn.h"
#include "Languages.h"
#include "Markup.h"
#include "OwnWords.h"
#include "Page.h"
#include "Part.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;
using Studio::FDocument;

namespace
{
	constexpr size_t MostLines = 30, LongestKey = 100; // of a kept list; bytes
	constexpr int64_t MostOfOne = 9999;
	constexpr size_t MostFields = 100, MostOfField = 50, LongestField = 5000; // bytes
	constexpr size_t MostInstead = 5;                                         // numbers of what was sent before
	constexpr size_t LongestSent = 20000;                                     // bytes of all of it, as JSON

	[[noreturn]] void RefuseSent()
	{
		throw FValidationError(LOCTEXT("OddSent", "What was sent cannot be read. Load the page again, please."));
	}

	// Refuses what is no object, or has a member that is not one of these.
	void RequireOnly(const FDocument& Sent, Website::FChoices Keys)
	{
		if (!Sent.is_object() || std::ranges::any_of(Sent.items(), [&](const auto& One)
		{ return !Website::IsAmong(Keys, One.key()); }))
		{
			RefuseSent();
		}
	}

	// A text a person or the script could have sent: no longer than that, and without what no keyboard types.
	bool IsPlainText(const FDocument& Said, size_t Longest)
	{
		const std::string_view Text = Website::TextIn(Said);
		return Said.is_string() && Text.size() <= Longest && std::ranges::none_of(Text, [](char Letter) noexcept
		{ return (NumberCutTo<unsigned char>(Letter) < ' ' && !HasPart("\n\r\t", Letter)) || Letter == '\x7f'; });
	}

	// The list a browser keeps, each line with its two members and no other; empty where it sent none.
	FDocument ListIn(const FDocument& Kept)
	{
		if (Kept.is_null())
		{
			return FDocument::array();
		}
		if (!Kept.is_array() || Kept.size() > MostLines)
		{
			RefuseSent();
		}
		static constexpr auto Keys = std::to_array<std::string_view>({"key", "amount"});
		for (const FDocument& Line : Kept)
		{
			RequireOnly(Line, Keys);
			const FDocument& Key = Website::MemberOf(Line, "key");
			if (!IsPlainText(Key, LongestKey) || Website::TextIn(Key).empty() || Website::NumberWithin(Website::MemberOf(Line, "amount"), 1, MostOfOne, 0) == 0)
			{
				RefuseSent();
			}
		}
		return Kept;
	}

	// What was filled in, by the names of its boxes; a list where several have one name.
	void RequireFields(const FDocument& Fields)
	{
		if (!Fields.is_object() || Fields.size() > MostFields)
		{
			RefuseSent();
		}
		for (const auto& [Name, Value] : Fields.items())
		{
			const bool bList = Value.is_array() && Value.size() <= MostOfField && std::ranges::all_of(Value, [](const FDocument& One)
			{ return IsPlainText(One, LongestField); });
			if (!Website::IsPlainId(Name) || !(bList || IsPlainText(Value, LongestField)))
			{
				RefuseSent();
			}
		}
	}

	// The numbers under which something else was sent before, and never known to be taken; an empty list where none are.
	FDocument NumbersIn(const FDocument& Instead)
	{
		if (Instead.is_null())
		{
			return FDocument::array();
		}
		if (!Instead.is_array() || Instead.size() > MostInstead || !std::ranges::all_of(Instead, [](const FDocument& One)
		{ return Website::IsPlainId(Website::TextIn(One)); }))
		{
			RefuseSent();
		}
		return Instead;
	}

	// What an app answered to what was sent, as a visitor may be told it: one of these numbers, a text, a page of ours.
	Website::FTaken TakenFrom(const FDocument& Answer, const Website::FPlace& Place, const Website::FOwnWords& Own)
	{
		constexpr auto Statuses = std::to_array<int64_t>({200, 404, 409, 422, 429});
		constexpr size_t LongestSaid = 1000; // bytes
		const int64_t Status = Website::NumberWithin(Website::MemberOf(Answer, "status"), 200, 429, 0);
		const std::string_view Said = Website::TextAt(Answer, "said");
		const std::string_view Onward = Website::TextAt(Answer, "onward");
		if (std::ranges::find(Statuses, Status) == Statuses.end() || Said.size() > LongestSaid)
		{
			throw FError("the answer to what was sent is not as Part.h describes it");
		}
		const Website::EOwnWord Usual = Status == 200 ? Website::EOwnWord::Thanks : Website::EOwnWord::NotSent;
		const bool bOnward = Website::IsSafeLink(Onward) && Website::LeadsToPage(Onward);
		return {.Status = NumberAs<int>(Status), .What = Said.empty() ? Own.TextOf(Usual) : std::string(Said), .Onward = bOnward ? Website::LinkInLanguage(Onward, Place.Language) : std::string()};
	}
} // namespace

std::optional<std::string> Website::DrawFromKept(const FEnv& Env, const FDocument& Sent)
{
	static constexpr auto Keys = std::to_array<std::string_view>({"type", "language", "kept"});
	RequireOnly(Sent, Keys);
	const FDocument Kept = ListIn(MemberOf(Sent, "kept"));
	const std::string_view Type = TextAt(Sent, "type");
	const FBroughtKinds Kinds = IsBroughtType(Type) ? KindsBrought(Env) : FBroughtKinds();
	const FBroughtKind* const Kind = Kinds.Find(Type);
	const FDocument Site = PublishedSite(Env);
	const std::string Language = PlaceOf(Site, TextAt(Sent, "language")).Language; // none where it is no language of the website
	if (Kind == nullptr || !Kind->bFromKept)
	{
		return std::nullopt;
	}
	const FDocument Item{{"id", "kept"}, {"type", Type}, {"col", 1}, {"span", Columns}, {"row", 1}, {"rows", 1}};
	const FAsked Asked{.Path = {}, .Query = {}, .Language = Language, .Read = LanguageRead(Site, Language, Env.Lang()), .Kept = &Kept};
	return DrawBrought(Env, {{.Written = &Item, .Read = &Item}}, InLanguage(Site, Language), Kinds, Asked, {}).Html[&Item];
}

Website::FTaken Website::TakeBrought(const FEnv& Env, const FDocument& Sent)
{
	static constexpr auto Keys = std::to_array<std::string_view>({"to", "fields", "kept", "once", "instead", "path", "website"});
	RequireOnly(Sent, Keys);
	const FDocument Site = PublishedSite(Env);
	const FPlace Place = PlaceOf(Site, TextAt(Sent, "path"));
	const std::string Read = LanguageRead(Site, Place.Language, Env.Lang());
	const FOwnWords Own(Site, Read);
	if (Written(Sent).size() > LongestSent)
	{
		throw FValidationError(Own.TextOf(EOwnWord::TooLongTogether));
	}
	const std::string_view What = TextAt(Sent, "to");
	const std::string_view Once = TextAt(Sent, "once");
	const FDocument& Fields = MemberOf(Sent, "fields");
	const FDocument Kept = ListIn(MemberOf(Sent, "kept"));
	const FDocument Instead = NumbersIn(MemberOf(Sent, "instead"));
	RequireFields(Fields);
	if (!IsBroughtType(What) || !IsPlainId(Once) || !IsPagePath(Place.Path))
	{
		RefuseSent();
	}
	const bool bRobot = !TextAt(Sent, "website").empty(); // a field no person sees: a robot filled it in, and is not told
	FTaken Out{.Status = bRobot ? 200 : 500, .What = Own.TextOf(bRobot ? EOwnWord::Thanks : EOwnWord::NotSent), .Onward = {}};
	if (!bRobot)
	{
		Tried(Env, "giving an app what a visitor sent", [&]
		{
			const auto Scope = Env.WithContext({{"lang", FValue(std::string_view(Read))}});
			const std::string Answer = Cast<FWebsitePart>(Env["website.part"]).Take(What, Written({{"fields", Fields}, {"kept", Kept}, {"once", Once}, {"instead", Instead}, {"path", Place.Path}, {"language", Read}}));
			Out = Answer.empty() ? FTaken{.Status = 404, .What = Own.TextOf(EOwnWord::NoForm), .Onward = {}} : TakenFrom(Studio::Received(Answer), Place, Own);
		});
	}
	return Out;
}

#undef LOCTEXT_NAMESPACE
