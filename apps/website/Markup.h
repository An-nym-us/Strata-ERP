// Writing a page of the website as HTML: what its pieces (PieceParts.h), what stands behind them (RenderGround.cpp), its
// sections and footer (RenderFrame.cpp), its header (RenderHeader.cpp) and the page around them (Render.cpp) share. Nothing
// given is trusted: every text is escaped, and an odd value is as a missing one.
#pragma once

#include "Content.h"
#include "Drawings.h"
#include "Languages.h"
#include "OwnWords.h"
#include "Render.h"
#include "Theme.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	// What everything on one page is drawn with.
	struct FDrawing
	{
		FTheme Theme;
		bool bForEditor = false;                          // whether sections, pieces and words are marked for the editor to find them
		bool bForPeople = false;                          // whether it is a private page, whose forms are sent by the person who logged in
		bool bFromTheRight = false;                       // whether the language of the page is written so
		const Studio::FDocument* Page;                    // the content of the page
		std::string_view Path;                            // where the page stands
		Strata::TListView<const FPageLanguage> Languages; // it is to be had in
		std::string_view Front;                           // the address of the front page, in the language of this one
		const FOwnWords* Own;                             // the website's own words, in the language of the page
		Strata::TListView<const FHeadingSign> Signs;      // of other apps, for the header
		const FBroughtDrawn* Brought;                     // the pieces of other apps, or null
		const FPrivatePictures* PrivatePictures;          // on the page, which are not at the address of all others
		mutable int Counted = 0;                          // gives names to what needs one of its own on the page
		mutable bool bAsks = false;                       // whether something on the page sends or fetches something later on
		size_t Longest = LongestShown;                    // bytes the page may have
		mutable size_t Length = 0;                        // bytes written of the page so far

		// Joins the next bit of a part on. FPageTooLong, before it is, where the page gets too long by it.
		void Join(std::string& Out, std::string_view Bit) const
		{
			SetLength(Length + Bit.size());
			Out += Bit;
		}
		// Gives back a part that is written, and counts it in the place of the bits joined for it. `Before`: the length of the page
		// when the part was begun.
		std::string Done(std::string Part, size_t Before) const
		{
			SetLength(Before + Part.size());
			return Part;
		}
		void SetLength(size_t Now) const
		{
			Length = Now;
			if (Length > Longest)
			{
				throw FPageTooLong();
			}
		}

		// Words that are written as `Html`. On a page read from the right those that nobody translated yet keep a direction of their
		// own: their full stop would stand before them.
		[[nodiscard]] std::string InOwnDirection(std::string Html, std::string_view Words) const
		{
			return bFromTheRight && IsAllFromTheLeft(Words) ? "<bdi dir=\"ltr\">" + Html + "</bdi>" : Html;
		}
		// A text that people read on the page.
		[[nodiscard]] std::string Words(std::string_view Text) const
		{
			return InOwnDirection(Studio::Escaped(Text), Text);
		}

		// Where a browser finds a picture that stands on the page, by its name.
		[[nodiscard]] std::string AddressOfPicture(std::string_view Name) const
		{
			return PictureAddress(Name, Theme, *PrivatePictures);
		}

		// One of the website's own words as HTML writes it.
		std::string Say(EOwnWord Word) const
		{
			return Studio::Escaped(Own->TextOf(Word));
		}
	};

	inline std::string_view TextAt(const Studio::FDocument& Object, std::string_view Key)
	{
		return TextIn(MemberOf(Object, Key));
	}
	inline bool FlagAt(const Studio::FDocument& Object, std::string_view Key)
	{
		return MemberOf(Object, Key) == Studio::FDocument(true);
	}
	// One of a few words, the first of them where the page says none that is known.
	inline std::string_view ChoiceAt(const Studio::FDocument& Object, std::string_view Key, FChoices Choices)
	{
		const std::string_view Word = TextAt(Object, Key);
		return IsAmong(Choices, Word) ? Word : Choices.at(0);
	}
	inline int64_t NumberAt(const Studio::FDocument& Object, std::string_view Key, int64_t Most)
	{
		const Studio::FDocument& Member = MemberOf(Object, Key);
		return std::clamp<int64_t>(Member.is_number_integer() ? Member.get<int64_t>() : 1, 1, Most);
	}

	// ` name="value"`, or nothing for a value that is empty.
	inline std::string Attribute(std::string_view Name, std::string_view Value)
	{
		return Value.empty() ? std::string() : std::format(" {}=\"{}\"", Name, Studio::Escaped(Value));
	}
	inline std::string LinkTo(std::string_view Address)
	{
		return Attribute("href", IsSafeLink(Address) ? Address : std::string_view());
	}
	// Whether a link leads to a page. One to a part of the page, to an e-mail or to a telephone opens no tab of its own.
	bool OpensPage(std::string_view Address);
	// Films, maps and the links an editor says it of open in a tab of their own: a page may show no other site within it. That site
	// knows of a visit only once somebody asks to see it.
	inline constexpr std::string_view InNewTab = R"( target="_blank" rel="noopener")";
	// The attributes of a link that an object says under "to", and, where it says "new_tab", those for a tab of its own.
	std::string LinkOf(const Studio::FDocument& Object);
	// What is read out behind the words of a link that opens a tab of its own, nothing for others.
	std::string NewTabNote(const Studio::FDocument& Object, const FDrawing& On);
	// The mark the editor finds a part of the page by.
	inline std::string MarkOf(const FDrawing& On, std::string_view Name, const Studio::FDocument& Object)
	{
		const std::string_view Id = TextAt(Object, "id");
		return On.bForEditor && IsPlainId(Id) ? Attribute(Name, Id) : std::string();
	}
	// A mark by which the editor finds what is typed or changed on the page (`Path`: "title", "list.2.text"); visitors get none.
	inline std::string EditMark(const FDrawing& On, std::string_view Name, std::string_view Path)
	{
		return On.bForEditor ? Attribute(Name, Path) : std::string();
	}
	// The path of a member of a line: "list.2.title".
	std::string InLine(size_t Nth, std::string_view Key);
	// The mark of the element a line of a list is drawn in.
	std::string LineMark(const FDrawing& On, size_t Nth);
	// Words that share their element with something else, a star or a percent sign. For the editor they get an element of their own, which
	// no style names; for visitors they are the words alone. `Text` is escaped here.
	std::string MarkedWords(const FDrawing& On, std::string_view Name, std::string_view Path, std::string_view Text);

	// What stands in a form that the script sends: a box for robots, which nobody sees and who fills it in is none; words for who
	// has no script; and where a refusal is shown.
	std::string RobotsBox();
	std::string ScriptNote(const FDrawing& On);
	inline constexpr std::string_view ProblemLine = R"(<p class="problem" role="alert" hidden></p>)";

	// `<tag class="...">text</tag>` for a text there is, nothing for an empty one. `Marks`: written behind the class (EditMark).
	std::string TagAround(std::string_view Tag, std::string_view Text, const FDrawing& On, std::string_view Class = {}, std::string_view Marks = {});

	std::string TextWithBreaks(std::string_view Text, const FDrawing& On);
	// The runs of a text: their looks (MembersOfRuns), and links.
	std::string DrawRuns(const Studio::FDocument& Runs, const FDrawing& On);
	// The text of the runs alone.
	std::string TextOfRuns(const Studio::FDocument& Runs);
	// The words of a piece: as DrawRuns writes them in one element `Tag`. Where some of them are lists, that is to be a block of
	// paragraphs and lists. `Class` and `Marks` are of the outer element.
	std::string DrawSaid(std::string_view Tag, std::string_view Class, std::string_view Marks, const Studio::FDocument& Runs, const FDrawing& On);

	// A picture in a frame it fills, whatever its own shape; nothing for a name that is none. `Class`: of the frame. With a
	// link it leads there, in a tab of its own where `bNewTab` says so; `bLarge`: a click shows it large (Script.cpp). `Mark`: the
	// path of the picture, for the editor (EditMark).
	struct FFramed
	{
		std::string_view Name, Alt = {}, Class = {}, Link = {};
		bool bLarge = false, bNewTab = false;
		std::string_view Mark = {};
	};
	std::string DrawFramed(const FFramed& Picture, const FDrawing& On);

	// The inside of one piece, empty for a kind there is none of.
	std::string DrawPiece(const Studio::FDocument& Item, const FDrawing& On);

	// What the tree of another app's piece (Drawn.h) is written for.
	struct FTreeOf
	{
		std::string_view Type;                   // "shop.products"
		std::string_view Language;               // the one in the address of the page, none for the first
		bool bFromKept = false;                  // whether its kind says that a browser may ask for it
		std::set<std::string, std::less<>>* Ids; // that stand on the page already
	};
	// Writes a tree with the closed lists of Drawn.cpp. What is on none of them is left out, and said in `LeftOut` for the log;
	// a tree past the limits is refused (FError).
	std::string WriteTree(const Studio::FDocument& Tree, const FTreeOf& Of, const FDrawing& On, std::vector<std::string>& LeftOut);

	// What a section stands on, as the classes call it: one of the colours, or "art" for a picture.
	std::string_view GroundOf(const Studio::FDocument& Section);
	// What is behind the words of a section: classes of the section, each with a blank before it, and what is drawn first in it.
	struct FGround
	{
		std::string Classes, Html;
	};
	FGround DrawGround(const Studio::FDocument& Section, const FDrawing& On);

	// Sections below each other. `After`: the background of what follows the last of them, for its lower edge.
	std::string DrawSections(const Studio::FDocument& Sections, std::string_view After, const FDrawing& On);

	// The notice, name, menu and button above every page, and what stands under it.
	std::string DrawHeader(const Studio::FDocument& Site, const FDrawing& On);
	std::string DrawFooter(const Studio::FDocument& Site, const FDrawing& On);
} // namespace Website
