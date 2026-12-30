// Looking at what was pasted into a page (Pasted.h): at the whole it makes, as keeping it does, and at the pasted thing by itself.
#include "Pasted.h"
#include "Brought.h"
#include "BroughtKinds.h"
#include "Content.h"
#include "Page.h"
#include "Picture.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;
using Studio::FDocument;
using Website::MemberOf;
using Website::TextIn;

namespace
{
	constexpr size_t LongestBeside = 1000; // bytes: what is sent beside the page

	// What was sent, once it is what Pasted.h says and nothing else.
	FDocument ReadPasted(std::string_view Body)
	{
		static constexpr auto Keys = std::to_array<std::string_view>({"content", "shared", "pasted", "piece"});
		FDocument Asked = Studio::Received(Body, Studio::LongestContent + LongestBeside);
		bool bWhole = MemberOf(Asked, "content").is_object() && MemberOf(Asked, "shared").is_boolean() && MemberOf(Asked, "pasted").is_string();
		for (const auto& [Key, Value] : Asked.items())
		{
			bWhole = bWhole && Website::IsAmong(Keys, Key) && (Key != "piece" || Value.is_string());
		}
		if (!bWhole)
		{
			Studio::RefuseUnreadable();
		}
		return Asked;
	}

	// The one with this id, of the sections of a page or the pieces of a section.
	const FDocument& NamedAmong(const FDocument& Things, std::string_view Id)
	{
		const auto Found = std::ranges::find_if(Things, [&](const FDocument& One)
		{ return TextIn(MemberOf(One, "id")) == Id; });
		if (Found == Things.end())
		{
			throw FValidationError(LOCTEXT("NothingPasted", "What was pasted is not on the page."));
		}
		return *Found;
	}

	// The section that was pasted. Of one that a piece was pasted into: a plain one with that piece alone, as the others are not asked about.
	FDocument PastedAlone(const FDocument& Asked)
	{
		const char* const Sections = MemberOf(Asked, "shared").get<bool>() ? "footer" : "sections";
		FDocument Alone = NamedAmong(MemberOf(MemberOf(Asked, "content"), Sections), TextIn(MemberOf(Asked, "pasted")));
		if (Asked.contains("piece"))
		{
			const FDocument Piece = NamedAmong(MemberOf(Alone, "items"), TextIn(MemberOf(Asked, "piece")));
			Alone["items"] = FDocument::array({Piece});
			Alone["background"] = Website::Backgrounds.front();
		}
		return Alone;
	}

	// Refuses a piece that no app here brings: it would stay on the page and show nothing.
	void RequireApps(const FDocument& Section, const Website::FBroughtKinds& Kinds)
	{
		for (const FDocument& Item : MemberOf(Section, "items"))
		{
			const std::string_view Type = TextIn(MemberOf(Item, "type"));
			if (!Website::IsBroughtType(Type) || Kinds.Find(Type) != nullptr)
			{
				continue;
			}
			const std::string_view App = Website::AppOf(Type);
			const std::string_view Title = Kinds.TitleOf(App);
			throw FValidationError(FLocText::Format(LOCTEXT("PastedNeedsApp", "This needs something of the app \"{0}\" that is not here."), Title.empty() ? App : Title));
		}
	}

	// Refuses a picture that is not there, as one that was copied from another website.
	void RequirePicturesOf(const FEnv& Env, const FDocument& Section, const Website::FBroughtKinds& Kinds)
	{
		FDocument Page = FDocument::object();
		Page["sections"].push_back(Section);
		const Website::FNamedPictures Named = Website::RequireContent(Page, Kinds);
		try
		{
			Website::RequirePictures(Env, Named, {});
		}
		catch (const FValidationError&) // it names a place on a page that is only made here
		{
			throw FValidationError(LOCTEXT("PastedPicture", "This shows a picture that is not among those of this website. Take it out where you copied this, and copy it again."));
		}
	}
} // namespace

// review: nothing in a section may be worse on another page than on the one it came from. The records that pieces of other apps name are
// drawn with the rights of whoever looks at the page.
void Website::RequirePasted(const FEnv& Env, std::string_view Body)
{
	RequireEditorRole(Env); // before anything is read
	const FDocument Asked = ReadPasted(Body);
	const FDocument& Content = MemberOf(Asked, "content");
	if (Content.dump().size() > Studio::LongestContent)
	{
		throw FValidationError(LOCTEXT("PastedTooMuch", "There is no room for more on this page."));
	}
	const FBroughtKinds Kinds = KindsBrought(Env);
	if (MemberOf(Asked, "shared").get<bool>())
	{
		RequireSite(Content, Kinds);
	}
	else
	{
		RequireContent(Content, Kinds);
	}
	const FDocument Alone = PastedAlone(Asked);
	RequireApps(Alone, Kinds);
	RequirePicturesOf(Env, Alone, Kinds);
}

#undef LOCTEXT_NAMESPACE
