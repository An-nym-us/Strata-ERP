// Asking other apps for what they bring to the website (Brought.h), and looking at what they answer before it is shown.
#include "Brought.h"
#include "Drawings.h"
#include "Drawn.h"
#include "FormRules.h"
#include "Icons.h"
#include "Languages.h"
#include "Markup.h"
#include "OwnWords.h"
#include "Part.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "Stylesheet.h"
#include "Theme.h"
#include "studio/Documents.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <format>
#include <functional>
#include <iostream>
#include <iterator>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;
using Studio::FDocument;

namespace
{
	constexpr size_t LongestTree = 4 * Website::LongestDrawn; // characters of JSON, which writes more than HTML does
	constexpr size_t LongestLook = 300000;                    // bytes of all stylesheets together
	constexpr size_t LongestTitle = 1000, LongestLabel = 200; // bytes
	constexpr size_t MostSigns = 5;

	// What the log was told lately, each thing in the place its words lead to. Of two with the same place the newer stands there,
	// and the older is said again: a line too many does no harm.
	struct FLastSaid
	{
		size_t About = 0; // the number its words make
		std::chrono::steady_clock::time_point When{};
	};
	constinit std::array<FLastSaid, 200> GLastSaid{};
	constinit std::mutex GLastSaidMutex;

	FWebsitePart PartOf(const FEnv& Env)
	{
		return Cast<FWebsitePart>(Env["website.part"]);
	}

	// The apps that say they bring something (`_apps`), each once; none where asking failed.
	std::optional<std::vector<std::string>> AppsAsked(const FEnv& Env)
	{
		std::vector<std::string> Out;
		const bool bWell = Website::Tried(Env, "asking which apps bring something", [&]
		{
			for (const FDocument& One : Studio::Received(PartOf(Env).Apps()))
			{
				if (const std::string_view App = Website::TextIn(One); !App.empty() && std::ranges::find(Out, App) == Out.end())
				{
					Out.emplace_back(App);
				}
			}
		});
		return bWell ? std::optional(std::move(Out)) : std::nullopt;
	}

	// Has every one of them do this for itself (`Work` is given its name), so that one that fails takes nothing away from the
	// others: what `Work` learned is to be put beside theirs as the last thing it does.
	template <class WorkType>
	void AskEach(const FEnv& Env, std::string_view About, const WorkType& Work)
	{
		for (const std::string& App : AppsAsked(Env).value_or(std::vector<std::string>()))
		{
			Website::Tried(Env, std::format("asking \"{}\" for {}", App, About), [&]
			{ Work(App); });
		}
	}

	// A line for the log: an app may put into its reasons what a stranger sent.
	std::string OneLine(std::string_view Text)
	{
		constexpr size_t Longest = 300;
		std::string Out(Text.substr(0, Longest));
		std::ranges::replace_if(Out, [](char Letter) noexcept
		{ return NumberCutTo<unsigned char>(Letter) < ' ' || Letter == '\x7f'; }, ' ');
		return Out;
	}

	// The text under this key, refused where it is longer; empty where there is none.
	std::string TextUnder(const FDocument& Said, std::string_view Key, size_t Longest)
	{
		const std::string_view Text = Website::TextAt(Said, Key);
		if (Text.size() > Longest || HasPart(Text, '\0'))
		{
			throw FError(std::format("\"{}\" is too long, or no text", Key));
		}
		return std::string(Text);
	}

	// An address of a page of the website, fit to be sent on to as well.
	bool IsOwnPage(std::string_view Link)
	{
		return Website::IsSafeLink(Link) && Website::LeadsToPage(Link) && std::ranges::all_of(Link, [](char Letter) noexcept
		{ return NumberCutTo<unsigned char>(Letter) < 0x80; });
	}

	// What an app is given of a piece: the members its kind has, in the language they are read in. Addresses stay as they were
	// written, since the website leads each to its language once it is drawn.
	FDocument GivenOf(const Website::FBroughtItem& Item, const Website::FBroughtKind& Kind)
	{
		FDocument Out{{"type", Kind.Type}, {"id", Website::MemberOf(*Item.Written, "id")}};
		for (const Website::FMember& Member : Kind.Members())
		{
			const FDocument& Source = Member.Kind == Website::EMember::Link ? *Item.Written : *Item.Read;
			if (Source.contains(Member.Key))
			{
				Out[Member.Key] = Website::MemberOf(Source, Member.Key);
			}
		}
		return Out;
	}

	FDocument WhereOf(const FDocument& Item, const Website::FAsked& Asked)
	{
		FDocument Out{{"path", Asked.Path}, {"query", Asked.Query}, {"language", Asked.Read}, {"editor", Asked.bForEditor || Asked.bForPeople}, {"columns", Website::NumberAt(Item, "span", Website::Columns)}};
		if (Asked.Kept != nullptr)
		{
			Out["kept"] = *Asked.Kept;
		}
		return Out;
	}

	// One piece as HTML, none where its app failed or it does not fit its kind: one that was kept while its app was away was
	// only looked at roughly, and an app is not handed what its kind does not allow.
	std::optional<std::string> DrawOne(const FEnv& Env, const Website::FBroughtItem& Item, const Website::FBroughtKinds& Kinds, const Website::FBroughtKind& Kind, const Website::FAsked& Asked, const Website::FDrawing& On, std::set<std::string, std::less<>>& Ids)
	{
		std::optional<std::string> Out;
		const bool bAskedBefore = On.bAsks;
		const bool bWell = Website::Tried(Env, std::format("drawing {}", Kind.Type), [&]
		{
			Website::RequirePiece(*Item.Written, Kinds);
			std::string Tree;
			{
				const auto Scope = Env.WithContext({{"lang", FValue(std::string_view(Asked.Read))}});
				Tree = PartOf(Env).Draw(Kind.Type, Website::Written(GivenOf(Item, Kind)), Website::Written(WhereOf(*Item.Read, Asked)));
			}
			std::vector<std::string> LeftOut;
			Out = Tree.empty() ? std::string() : Website::WriteTree(Studio::Received(Tree, LongestTree), {.Type = Kind.Type, .Language = Asked.Language, .bFromKept = Kind.bFromKept, .Ids = &Ids}, On, LeftOut);
			if (!LeftOut.empty())
			{
				std::string All;
				for (const std::string& One : LeftOut)
				{
					All += (All.empty() ? "" : "; ") + One;
				}
				Website::Report(std::format("left out of what was drawn of {}", Kind.Type), All);
			}
		});
		if (!bWell)
		{
			On.bAsks = bAskedBefore;
			Out.reset();
		}
		return Out;
	}

	// Why visitors see nothing of a piece, for the editor.
	std::string WhyNothing(std::string_view Type, const Website::FBroughtKinds& Kinds, bool bDrawn, bool bTooMany)
	{
		if (bTooMany)
		{
			return FLocText::Format(LOCTEXT("PieceTooMany", "Only {0} pieces of other apps are shown on a page. Visitors see nothing here."), Website::MostBrought);
		}
		if (bDrawn)
		{
			return LOCTEXT("PieceEmpty", "This piece has nothing to show yet. Visitors see nothing here.").ToString();
		}
		const std::string App(Website::AppOf(Type));
		if (Kinds.Find(Type) != nullptr || Kinds.HasFailed(App))
		{
			return LOCTEXT("PieceFailed", "This piece could not be drawn. Visitors see nothing here.").ToString();
		}
		const std::string Title(Kinds.TitleOf(App));
		if (Title.empty())
		{
			return FLocText::Format(LOCTEXT("PieceOfNone", "This piece came with the app {0}, which is not installed. Visitors see nothing here."), App);
		}
		return FLocText::Format(LOCTEXT("PieceOfOld", "This piece came with the app {0}, which does not bring it any more. Visitors see nothing here."), Title);
	}

	// What the editor reads in the place of such a piece.
	std::string NoteFor(std::string_view Type, const Website::FBroughtKinds& Kinds, bool bDrawn, bool bTooMany)
	{
		return std::format(R"(<p class="brought-note">{}</p>)", Studio::Escaped(WhyNothing(Type, Kinds, bDrawn, bTooMany)));
	}

	// What a picture is by its first bytes, empty for what no page shows: what an app says of it does not count.
	std::string_view PictureKind(std::string_view Bytes)
	{
		using namespace std::string_view_literals;
		constexpr auto Starts = std::to_array<std::pair<std::string_view, std::string_view>>({{"\x89PNG\r\n\x1a\n"sv, "image/png"sv}, {"\xff\xd8\xff"sv, "image/jpeg"sv}, {"GIF8"sv, "image/gif"sv}});
		const auto Found = std::ranges::find_if(Starts, [&](const auto& One) noexcept
		{ return Bytes.starts_with(One.first); });
		if (Found != Starts.end())
		{
			return Found->second;
		}
		return Bytes.starts_with("RIFF"sv) && Bytes.substr(std::min<size_t>(8, Bytes.size())).starts_with("WEBP"sv) ? "image/webp"sv : std::string_view();
	}

	// The members of a new piece of this kind, none where the kind itself could not hold them.
	FDocument FreshOf(const Website::FBroughtKind& Kind, const Website::FBroughtKinds& Kinds)
	{
		const FDocument& Fresh = Website::MemberOf(*Kind.Said, "fresh");
		FDocument Item{{"id", "new"}, {"type", Kind.Type}, {"col", 1}, {"span", 1}, {"row", 1}, {"rows", 1}};
		try
		{
			if (Fresh.is_object())
			{
				Item.update(Fresh);
				Website::RequirePiece(Item, Kinds);
				return Fresh;
			}
		}
		catch (const FValidationError& Problem)
		{
			Website::Report(std::format("a new piece of {}", Kind.Type), Problem.what());
		}
		return FDocument::object();
	}

	// The ready sections of this kind which a page could hold.
	FDocument ReadyOf(const Website::FBroughtKind& Kind, const Website::FBroughtKinds& Kinds)
	{
		FDocument Out = FDocument::array();
		for (const FDocument& One : Website::MemberOf(*Kind.Said, "ready"))
		{
			try
			{
				FDocument Page = FDocument::object();
				Page["sections"] = FDocument::array({Website::MemberOf(One, "section")});
				Website::RequireContent(Page, Kinds);
				Out.push_back({{"label", TextUnder(One, "label", LongestLabel)}, {"section", Website::MemberOf(One, "section")}});
			}
			catch (const FError& Problem)
			{
				Website::Report(std::format("a ready section of {}", Kind.Type), Problem.what());
			}
		}
		return Out;
	}

	// The page one app has at this address, none where it has none; what is no page is refused.
	std::optional<Website::FBroughtPage> PageOfApp(const FEnv& Env, std::string_view App, const Website::FAsked& Asked, Website::FKindsAsked& Kinds)
	{
		std::string Said;
		{
			const auto Scope = Env.WithContext({{"lang", FValue(std::string_view(Asked.Read))}});
			Said = PartOf(Env).Page(App, Asked.Path, Asked.Query, Asked.Read);
		}
		if (Said.empty())
		{
			return std::nullopt;
		}
		const FDocument Page = Studio::Received(Said);
		Website::FBroughtPage Out;
		Out.Onward = Website::TextAt(Page, "onward");
		if (!Out.Onward.empty())
		{
			if (!IsOwnPage(Out.Onward))
			{
				throw FError("it leads on to no page of the website");
			}
			Out.Onward = Website::LinkInLanguage(Out.Onward, Asked.Language);
			if (Out.Onward == Website::AddressOf({.Language = Asked.Language, .Path = Asked.Path}) + (Asked.Query.empty() ? std::string() : "?" + Asked.Query))
			{
				throw FError("it leads on to itself");
			}
			return Out;
		}
		Out.Title = TextUnder(Page, "title", LongestTitle);
		Out.Description = TextUnder(Page, "description", LongestTitle);
		const std::string_view Picture = Website::TextAt(Page, "picture");
		Out.Picture = Website::IsPicture(Picture) ? Picture : std::string_view();
		Out.bUnlisted = Website::FlagAt(Page, "unlisted");
		Out.bPrivate = Website::FlagAt(Page, "private");
		Out.Content = Website::MemberOf(Page, "content");
		Website::RequireContent(Out.Content, Kinds());
		Website::RequireWorkingForms(Out.Content);
		return Out;
	}
} // namespace

void Website::Report(std::string_view About, std::string_view What)
{
	using FClock = std::chrono::steady_clock;
	const size_t Number = std::hash<std::string_view>{}(About);
	const std::scoped_lock<std::mutex> Lock(GLastSaidMutex);
	const FClock::time_point Now = FClock::now();
	FLastSaid& Last = GLastSaid.at(Number % GLastSaid.size());
	if (Last.About == Number && Now - Last.When < std::chrono::minutes(1))
	{
		return;
	}
	Last = {.About = Number, .When = Now};
	std::cerr << "strata: website: " << OneLine(About) << ": " << OneLine(What) << "\n";
}

Website::FBroughtKinds Website::KindsBrought(const FEnv& Env)
{
	FKindsSaid Said;
	const std::optional<std::vector<std::string>> Apps = AppsAsked(Env);
	// access: which apps there are is told to nobody but editors, who are shown the titles of those that bring pieces
	for (const FRecordset&& Module : Base::Search(Env.Sudo()["ir.module.module"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "installed"}, {.Field = "name", .OperatorCode = ST_NE, .Value = "website"}}))
	{
		const std::string_view Name = Module.Get("name").AsStr();
		const std::string_view Title = Module.Get("shortdesc").AsStr();
		Said.Titles.emplace(Name, Title.empty() ? Name : Title);
		if (!Apps)
		{
			Said.Failed.emplace(Name); // it may bring some
		}
	}
	for (const std::string& App : Apps.value_or(std::vector<std::string>()))
	{
		const bool bRead = Tried(Env, std::format("asking \"{}\" for its kinds of pieces", App), [&]
		{
			FDocument Answer = Studio::Received(PartOf(Env).Kinds(App));
			if (!Answer.is_array())
			{
				throw FError("it is no list");
			}
			Said.Answers.emplace(App, std::move(Answer));
		});
		if (!bRead)
		{
			Said.Failed.emplace(App);
		}
	}
	FBroughtKinds Out(std::move(Said));
	for (const std::string& Reason : Out.Refused())
	{
		Report(Reason, "it is not as Part.h describes it");
	}
	return Out;
}

FDocument Website::KitBrought(const FBroughtKinds& Kinds)
{
	FDocument Out = FDocument::array();
	for (const FBroughtKind& Kind : Kinds.All())
	{
		const FDocument& Said = *Kind.Said;
		FDocument Members = FDocument::array();
		for (const FDocument& Member : MemberOf(Said, "members"))
		{
			FDocument One = FDocument::object();
			for (const char* const Key : {"key", "kind", "label", "hint", "choices", "least", "most", "model", "rare"})
			{
				if (Member.contains(Key))
				{
					One[Key] = Member[Key];
				}
			}
			Members.push_back(std::move(One));
		}
		Out.push_back({{"type", Kind.Type}, {"app", Kinds.TitleOf(AppOf(Kind.Type))}, {"label", TextAt(Said, "label")}, {"icon", TextAt(Said, "icon")}, {"span", NumberWithin(MemberOf(Said, "span"), 1, Columns, Columns)}, {"rows", NumberWithin(MemberOf(Said, "rows"), 1, MostRows, 4)}, {"members", std::move(Members)}, {"fresh", FreshOf(Kind, Kinds)}, {"ready", ReadyOf(Kind, Kinds)}});
	}
	return Out;
}

std::vector<const FDocument*> Website::BroughtIn(const FDocument& Sections)
{
	std::vector<const FDocument*> Out;
	for (const FDocument& Section : Sections)
	{
		for (const FDocument& Item : MemberOf(Section, "items"))
		{
			if (IsBroughtType(TextAt(Item, "type")))
			{
				Out.push_back(&Item);
			}
		}
	}
	return Out;
}

Website::FBroughtDrawn Website::DrawBrought(const FEnv& Env, const std::vector<FBroughtItem>& Items, const FDocument& Site, const FBroughtKinds& Kinds, const FAsked& Asked, const FPrivatePictures& Private)
{
	const FOwnWords Own(Site, Asked.Read);
	const std::string Path = PathOf({.Language = Asked.Language, .Path = Asked.Path});
	const FDrawing On{.Theme = ThemeFrom(MemberOf(Site, "theme")), .bForEditor = Asked.bForEditor, .Page = nullptr, .Path = Path, .Languages = {}, .Front = {}, .Own = &Own, .Signs = {}, .Brought = nullptr, .PrivatePictures = &Private};
	FBroughtDrawn Out;
	std::set<std::string, std::less<>> Ids;
	bool bSeen = false;
	for (size_t Nth = 0; Nth < Items.size(); ++Nth)
	{
		const FBroughtItem& Item = Items.at(Nth);
		const std::string_view Type = TextAt(*Item.Written, "type");
		const FBroughtKind* const Kind = Kinds.Find(Type);
		const bool bTooMany = Nth >= MostBrought;
		const std::optional<std::string> Html = Kind != nullptr && !bTooMany ? DrawOne(Env, Item, Kinds, *Kind, Asked, On, Ids) : std::nullopt;
		const bool bShows = Html && !Html->empty();
		bSeen = bSeen || bShows;
		std::string Shown = Html.value_or(std::string());
		if (!bShows && Asked.bForEditor)
		{
			Shown = NoteFor(Type, Kinds, Html.has_value(), bTooMany);
		}
		// untested (always so): the page it stands on counts it once more
		On.Join(Out.Html[Item.Read], Shown);
	}
	const std::string Look = bSeen ? LookBrought(Env) : std::string();
	Out.Look = Look.empty() ? std::string() : VersionOf(Look);
	Out.bAsks = On.bAsks;
	return Out;
}

std::optional<Website::FBroughtPage> Website::PageBrought(const FEnv& Env, const FAsked& Asked, FKindsAsked& Kinds)
{
	std::optional<FBroughtPage> Out;
	if (!IsPagePath(Asked.Path))
	{
		return Out;
	}
	AskEach(Env, "a page", [&](const std::string& App)
	{
		if (!Out)
		{
			Out = PageOfApp(Env, App, Asked, Kinds);
		}
	});
	return Out;
}

std::vector<std::string> Website::AddressesBrought(const FEnv& Env)
{
	std::set<std::string, std::less<>> Known;
	AskEach(Env, "the addresses of its pages", [&](const std::string& App)
	{
		for (const FDocument& One : Studio::Received(PartOf(Env).Addresses(App), LongestTree))
		{
			if (const std::string_view Path = TextIn(One); !Path.empty() && IsPagePath(Path))
			{
				Known.emplace(Path);
			}
		}
	});
	return {Known.begin(), Known.end()};
}

std::vector<Website::FHeadingSign> Website::SignsBrought(const FEnv& Env, const FAsked& Asked)
{
	std::vector<FHeadingSign> Out;
	const auto Scope = Env.WithContext({{"lang", FValue(std::string_view(Asked.Read))}});
	AskEach(Env, "signs beside the menu", [&](const std::string& App)
	{
		std::vector<FHeadingSign> Signs;
		for (const FDocument& One : Studio::Received(PartOf(Env).Heading(App, Asked.Read)))
		{
			const std::string_view Icon = TextAt(One, "icon");
			const std::string_view To = TextAt(One, "to");
			const std::string_view Counts = TextAt(One, "counts");
			const std::string Label = TextUnder(One, "label", LongestLabel);
			if (Out.size() + Signs.size() < MostSigns && IsIcon(Icon) && !Label.empty() && IsOwnPage(To) && (Counts.empty() || IsPlainId(Counts)))
			{
				Signs.push_back({.Icon = std::string(Icon), .Label = Label, .Address = LinkInLanguage(To, Asked.Language), .Counts = std::string(Counts)});
				continue;
			}
			Report(std::format("a sign \"{}\" beside the menu is left out", Icon), "it is not as Part.h describes it, or one too many");
		}
		std::ranges::move(Signs, std::back_inserter(Out));
	});
	return Out;
}

std::string Website::LookBrought(const FEnv& Env)
{
	std::string Out;
	AskEach(Env, "its stylesheet", [&](const std::string& App)
	{
		const std::string Look = PartOf(Env).Look(App);
		if (Out.size() + Look.size() > LongestLook)
		{
			throw FError(std::format("all of them together have {} bytes at the most", LongestLook));
		}
		Out += Look;
	});
	return Out;
}

Website::FPictureFile Website::PictureBrought(const FEnv& Env, std::string_view Key)
{
	FPictureFile Out;
	if (!IsPictureKey(Key)) // so an app is asked for nothing else
	{
		return Out;
	}
	AskEach(Env, "a picture", [&](const std::string& App)
	{
		if (!Out.Bytes.empty()) // another app had it
		{
			return;
		}
		FPictureFile File{.ContentType = {}, .Bytes = PartOf(Env).PictureFile(App, Key)};
		File.ContentType = PictureKind(File.Bytes);
		if (!File.ContentType.empty() && std::cmp_less_equal(File.Bytes.size(), MostPictureBytes))
		{
			Out = std::move(File);
		}
	});
	return Out;
}

#undef LOCTEXT_NAMESPACE
