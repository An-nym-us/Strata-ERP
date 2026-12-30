// Adding pictures to the website, giving them out, and keeping those that are in use (Picture.h).
#include "Picture.h"
#include "Brought.h"
#include "Content.h"
#include "Drawings.h"
#include "Page.h"
#include "Strata/Model.h"
#include "Strata/Sdk.h"

#include <Strata/Base.h>
#include <base/models/ir_attachment.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;

namespace
{
	// What every browser shows and nothing can hide a script in. The server looked at the first bytes to say which it is.
	constexpr auto Shown = std::to_array<std::string_view>({"image/png", "image/jpeg", "image/webp", "image/gif"});

	// review: 128 bits of the system's own chance, by std::random_device (BCryptGenRandom on Windows, getrandom on Linux).
	std::string NewKey()
	{
		std::random_device Chance;
		std::string Key;
		while (Key.size() < Website::PictureKeyLength)
		{
			Key += std::format("{:08x}", Chance());
		}
		return Key;
	}

	// Whether this is a cut as the editor keeps one (editor/src/cutting.js): a frame in thousandths of the picture, which was
	// turned by so many quarters, set straight by so many degrees, and mirrored or not. These seven members, and no other.
	bool IsCut(const Studio::FDocument& Cut)
	{
		constexpr int64_t Whole = 1000;
		constexpr int64_t MostTilt = 15;
		const auto Number = [&](std::string_view Key, int64_t Least, int64_t Most)
		{ return Website::NumberWithin(Website::MemberOf(Cut, Key), Least, Most, Least - 1); };
		const int64_t Left = Number("x", 0, Whole);
		const int64_t Top = Number("y", 0, Whole);
		const int64_t Wide = Number("w", 1, Whole);
		const int64_t High = Number("h", 1, Whole);
		return Cut.size() == 7 && Left >= 0 && Top >= 0 && Wide >= 1 && High >= 1 && Left + Wide <= Whole && Top + High <= Whole && Number("turn", 0, 3) >= 0 && Number("tilt", -MostTilt, MostTilt) >= -MostTilt && Website::MemberOf(Cut, "mirrored").is_boolean();
	}

	// The first record of a model whose content shows the picture of that key, or none.
	FRecordset FirstShowing(const FEnv& Env, std::string_view Model, const FDomain& Among, std::string_view Key)
	{
		const std::string Wanted = std::string(Website::StoredPicture).append(Key);
		const FRecordset All = Env.Sudo()[Model];
		for (const FRecordset&& One : Base::Search(All, Among))
		{
			if (Strata::HasPart(One.Get("content").AsStr(), Wanted))
			{
				return One;
			}
		}
		return All.Browse({});
	}

	// The drafts of those who can still go on with them. What was left by somebody who is gone, or arranges pages no more, is
	// seen by nobody and holds no picture back.
	FDomain LivingDrafts(const FEnv& Env)
	{
		std::vector<st_id> Roles{Env.Ref("website.group_website_editor").Id()}; // and every role that is built on it
		for (size_t At = 0; At < Roles.size(); ++At)
		{
			for (const st_id Above : Env.Sudo()["res.groups"].Browse({Roles.at(At)}).Related("implied_by_ids").Ids())
			{
				// untested (always so): a role is never built on itself, and one met twice would only be asked for twice
				if (std::ranges::find(Roles, Above) == Roles.end())
				{
					Roles.push_back(Above);
				}
			}
		}
		const std::vector<st_id> Editors = Base::Search(Env.Sudo()["res.users"], FDomain{{.Field = "group_ids", .OperatorCode = ST_IN, .Value = FValue::Ids(Roles)}}).Ids();
		return {{.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}, {.Field = "author_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Editors)}};
	}

	// Where a picture is shown, for people to read; empty for nowhere. What visitors see comes before anybody's draft.
	std::string PlaceShowing(const FEnv& Env, std::string_view Key)
	{
		const FDomain Drafts = LivingDrafts(Env);
		if (const FRecordset Page = FirstShowing(Env, "website.page", FDomain(), Key); !Page.IsEmpty())
		{
			return FLocText::Format(LOCTEXT("OnPage", "the page \"{0}\""), Page.Get("name").AsStr());
		}
		const std::string Named = std::string(Website::StoredPicture).append(Key);
		if (const FRecordset Page = Base::Search(Env.Sudo()["website.page"], FDomain{{.Field = "picture", .OperatorCode = ST_EQ, .Value = Named}}.Limit(1)); !Page.IsEmpty())
		{
			return FLocText::Format(LOCTEXT("InLinks", "shared links to the page \"{0}\""), Page.Get("name").AsStr());
		}
		if (!FirstShowing(Env, "website", FDomain(), Key).IsEmpty())
		{
			return LOCTEXT("OnEveryPage", "every page, in the header or footer").ToString();
		}
		if (const FRecordset Draft = FirstShowing(Env, "website.page.version", Drafts, Key); !Draft.IsEmpty())
		{
			return FLocText::Format(LOCTEXT("InDraft", "a draft of the page \"{0}\" by {1}"), Draft.Related("page_id").Get("name").AsStr(), Draft.Related("author_id").Get("name").AsStr());
		}
		if (const FRecordset Kept = FirstShowing(Env, "website.section", FDomain(), Key); !Kept.IsEmpty())
		{
			return FLocText::Format(LOCTEXT("InKeptSection", "the kept section \"{0}\""), Kept.Get("name").AsStr());
		}
		if (const FRecordset Template = FirstShowing(Env, "website.template", FDomain(), Key); !Template.IsEmpty())
		{
			return FLocText::Format(LOCTEXT("InTemplate", "the template \"{0}\""), Template.Get("name").AsStr());
		}
		if (const FRecordset Draft = FirstShowing(Env, "website.version", Drafts, Key); !Draft.IsEmpty())
		{
			return FLocText::Format(LOCTEXT("InSharedDraft", "a draft of the header or footer by {0}"), Draft.Related("author_id").Get("name").AsStr());
		}
		return {};
	}
} // namespace

FRecordset FWebsitePicture::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	Vals.Set("key", NewKey());
	return Super(Vals);
}

bool FWebsitePicture::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (Vals.Has("key") || Vals.Has("picture") || Vals.Has("original_id") || Vals.Has("cut"))
	{
		throw FUserError(LOCTEXT("StaysAsItIs", "A picture stays what it is. Add the new one, and choose it on your pages."));
	}
	return Super(Vals);
}

bool FWebsitePicture::OnUnlink_Implementation(FSuper Super)
{
	Website::HoldWebsite(Env()); // untested (always so): only two requests in the same instant need it
	for (const FRecordset& One : *this)
	{
		// review: whether older versions that can be brought back should count; nobody publishes between this look and the delete (HoldWebsite)
		if (const std::string Place = PlaceShowing(Env(), One.Get("key").AsStr()); !Place.empty())
		{
			throw FUserError(FLocText::Format(LOCTEXT("StillShown", "\"{0}\" is shown on {1}. Choose another picture there first."), One.Get("name").AsStr(), Place));
		}
	}
	return Super();
}

void FWebsitePicture::CheckPicture_Implementation()
{
	for (const FRecordset&& One : Sudo()) // files are read through what they belong to, never by themselves
	{
		const FRecordset File = One.Related("picture");
		// review: notes inside a file (where a photograph was taken, by whom, with what) are neither removed nor refused here. The
		// editor writes every picture but a GIF anew before it sends it (editor/src/pictures.js), which leaves them behind. A GIF, and
		// any file put here through the API, goes out to every visitor with the notes it came with. Taking them out here means
		// reading what a stranger's file says of itself, for four kinds of file, and needs a fuzz target of its own.
		if (std::ranges::find(Shown, File.Get("mimetype").AsStr()) == Shown.end())
		{
			throw FValidationError(LOCTEXT("NoPicture", "A picture on the website is a PNG, JPEG, WebP or GIF file."));
		}
		if (File.Get("file_size").AsInt() > Website::MostPictureBytes)
		{
			throw FValidationError(LOCTEXT("LargePicture", "A picture on the website has 5 MB at the most: a page with larger ones is slow to open."));
		}
	}
}

void FWebsitePicture::CheckCut_Implementation()
{
	for (const FRecordset& One : *this)
	{
		const FRecordset Original = One.Related("original_id");
		const std::string Said(One.Get("cut").AsStr());
		if (Original.IsEmpty() && Said.empty())
		{
			continue;
		}
		if (Original.IsEmpty() || !Original.Related("original_id").IsEmpty())
		{
			throw FValidationError(LOCTEXT("NoOriginal", "A part is cut out of a whole picture of the website, and not out of another part."));
		}
		if (Said.empty() || !IsCut(Studio::Parsed(Said)))
		{
			throw FValidationError(LOCTEXT("OddCut", "This part of the picture cannot be read. Cut it out again."));
		}
	}
}

void Website::RequirePictures(const FEnv& Env, const FNamedPictures& Named, std::string_view Before)
{
	FNamedPictures New;
	std::ranges::copy_if(Named, std::inserter(New, New.end()), [&](const auto& One)
	{ return !HasPart(Before, std::string(StoredPicture).append(One.first)); });
	if (New.empty())
	{
		return; // untested (always so): so that most of what is kept waits for nobody
	}
	HoldWebsite(Env); // untested (always so): as above
	for (const auto& [Key, Place] : New)
	{
		// access: only whether a picture of this key is there, which everybody can ask who has its address
		if (Base::SearchCount(Env.Sudo()["website.picture"], {{.Field = "key", .OperatorCode = ST_EQ, .Value = Key}}) == 0 && PictureBrought(Env, Key).Bytes.empty())
		{
			throw FValidationError(FLocText::Format(LOCTEXT("PictureGone", "{0}: this picture is not there any more. Choose another one."), Place));
		}
	}
}

Website::FPictureFile Website::PictureFile(const FEnv& Env, std::string_view Key)
{
	if (!IsPictureKey(Key)) // so no text that is no key reaches the search
	{
		return {};
	}
	const FRecordset Found = Base::Search(Env.Sudo()["website.picture"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Key}}.Limit(1));
	if (Found.IsEmpty())
	{
		return {};
	}
	const FRecordset File = Found.Related("picture");
	return {.ContentType = std::string(File.Get("mimetype").AsStr()), .Bytes = std::string(Base::BytesOf(File, 0, MostPictureBytes))};
}

#undef LOCTEXT_NAMESPACE
