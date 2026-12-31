// Giving private pages to the people they are for (OpeningRoutes.h).
#include "OpeningRoutes.h"
#include "Answers.h"
#include "Brought.h"
#include "Drawings.h"
#include "Languages.h"
#include "Messages.h"
#include "Opening.h"
#include "Page.h"
#include "PageDrawing.h"
#include "Picture.h"
#include "Render.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <Strata/Base.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;

namespace
{
	// Whether this person is given the picture of that key: as an editor, for the page number "0", or on a page they may open that
	// shows it.
	bool MaySeePicture(const FEnv& Env, std::string_view Page, std::string_view Key)
	{
		if (Page == "0")
		{
			return Website::IsEditor(Env);
		}
		int64_t Id = 0;
		if (!ReadNumber(Page, Id).bWholeText || Id <= 0)
		{
			return false;
		}
		const FRecordset Shown = Env.Sudo()["website.page"].Browse({Id}).Exists(); // access: MayOpen is asked before anything of it is told
		return !Shown.IsEmpty() && Website::MayOpen(Env, Shown) && Website::PicturesOfPage(Shown).contains(std::string(Website::StoredPicture).append(Key));
	}
} // namespace

void Website::AnswerOpenedPage(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
{
	if (!IsOnlyRead(Request, Reply))
	{
		return;
	}
	const auto Scope = Env.WithContext({{"lang", FValue()}}); // none, as a visitor's request has: the language is never the person's own
	const FSentAddress Sent = AddressBehind(Request.Path, OpenedPageRoute);
	const Studio::FDocument Site = PublishedSite(Env);
	const FPlace Place = PlaceOf(Site, Sent.Path.substr(0, Sent.Path.size() - (Sent.Path.ends_with('/') ? 1U : 0U)));
	const FRecordset Page = OpenedAt(Env, Place.Path);
	if (Page.IsEmpty())
	{
		// review: who asks, and nothing of the address: the same for a page they may not open and for none
		const std::string Words = LOCTEXT("NothingToOpen", "There is no page here that you can open.").ToString();
		const std::string Person(Env.User().Get("name").AsStr()); // access: only what whoever asks is called
		AnswerJson(Reply, 404, {{"error", {{"message", Words}}}, {"as", Person}});
		return;
	}
	const Studio::FDocument Content = Studio::Parsed(Page.Get("content").AsStr());
	FAsked Asked = AskedOf(Env, Site, {.Language = Place.Language, .Path = std::string(Page.Get("path").AsStr())}, Sent.Query);
	Asked.bForPeople = true;
	FPageFrame Frame = FrameOf(Page);
	Frame.bForPeople = true;
	Frame.PrivatePictures = {.Address = std::format("{}/{}/", OpenedPictureRoute, Page.Id()), .Keys = PrivateKeysAmong(Env, PicturesOfPage(Page))};
	FKindsAsked Kinds(Env);
	try
	{
		FDrawnPage Drawn = DrawIn(Env, Asked, {.Content = &Content, .Site = &Site, .Kinds = &Kinds}, std::move(Frame));
		Drawn.bAsks = true; // the page came by a request of its script's, and what is sent from it goes the same way
		AnswerPage(Reply, 200, {.Page = std::move(Drawn), .bPrivate = true});
	}
	catch (const FPageTooLong&)
	{
		AnswerTooLong(Reply);
	}
}

void Website::AnswerOpenedPicture(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
{
	if (!IsOnlyRead(Request, Reply))
	{
		return;
	}
	const std::string_view Asked = AddressBehind(Request.Path, OpenedPictureRoute).Path;
	const size_t Slash = std::min(Asked.find('/'), Asked.size());
	const std::string_view Key = Asked.substr(std::min(Slash + 1, Asked.size()));
	FPictureFile File = MaySeePicture(Env, Asked.substr(0, Slash), Key) ? PrivatePictureFile(Env, Key) : FPictureFile();
	if (File.Bytes.empty())
	{
		Refuse(Reply, 404, LOCTEXT("NoPictureToSee", "There is no picture here that you can see.").ToString());
		return;
	}
	AnswerWith(Reply, 200, File.ContentType, Closed, "no-store", std::move(File.Bytes));
}

void Website::AnswerSentByPerson(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
{
	const auto Scope = Env.WithContext({{"lang", FValue()}}); // as the page was drawn
	AnswerTaking(Request, Reply, [&](const Studio::FDocument& Sent)
	{ return TakeMessage(Env, Sent, ESender::Person); });
}

#undef LOCTEXT_NAMESPACE
