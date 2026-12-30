// What another app brings to the website: kinds of pieces, pages of its own, signs for the header, pictures, and something to
// send. Two apps cannot share an address, and an app that extends this is a library of its own: so the website keeps every
// address under /site, asks here, and everything passed is a text (JSON). An app never gives HTML, only a tree (Drawn.h) that
// the website writes.
//
// All apps extend this one model, so each says its name once (`_apps`), and the website asks each by that name. What is asked
// of another one is given to Super before anything else is done, so that no app stands in the way of the rest:
//
//   std::string Kinds_Implementation(FSuper Super, std::string_view App)
//   {
//       return App == "shop" ? KindsOfTheShop() : Super(App);
//   }
//
// Each is asked for itself, with the rights of whoever asks: for a visitor those of the public user. What it throws, or answers
// and cannot be read, is undone and logged, and the page goes on without it, but with all that the other apps bring. No request
// can call one of these methods by its name.
#pragma once

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <string>
#include <string_view>

struct FWebsitePart : Strata::TModel<FWebsitePart>
{
	STRATA_MODEL_CLASS(FWebsitePart)
	static constexpr auto _name = "website.part";
	static constexpr auto _description = "What an app brings to the website";
	static constexpr bool _abstract = true;

	// The technical names of the apps that bring something, a JSON list: each puts its own behind what Super gives
	// (Website::Joined in Drawn.h) and does nothing else here. What fails here is asked of nobody.
	STRATA_METHOD("_apps", Apps)
	std::string Apps_Implementation() // here, not in a .cpp: an app that extends this is a library of its own
	{
		return "[]";
	}

	// The kinds of pieces of this app, a JSON list with an object for each, in the language of whoever arranges pages:
	//   "type"       "shop.products": the technical name of the app, a dot, a name; [a-z_] in both, 40 characters together. A
	//                kind that begins with another name is left out
	//   "label"      what it is called, "icon" its sign (one of Studio's), "span" and "rows" how large a new one is
	//   "members"    what is asked for, 20 at the most: {"key", "kind", "label"}, and where wanted "hint" and "rare" (true: asked
	//                for under "More"). "kind" is one of label, long, link, picture, icon, choice ("choices": [["value",
	//                "words"], ...], 30 at the most, the first counts where nothing is said), number ("least", "most"), flag,
	//                code, record and records (ids of the "model"; 40 at the most). A "label" or "long" is translated with the
	//                page, so it stands under a key whose words are: "title", "heading", "label", "text", "below", "hint" ...
	//                (IsWordsMember in Pieces.h), and nothing else does; a "link" stands under "to".
	//   "gone"       keys it had once: kept in a page, never asked for and never drawn
	//   "fresh"      the members of a new one, so that it shows something from the start
	//   "ready"      ready sections with it: [{"label", "section"}], a section as pages have them
	//   "from_kept"  true: a browser may have it drawn anew from the list it keeps ("kept" of `Where`)
	// A kind that says something else is left out, and logged.
	STRATA_METHOD("_kinds", Kinds)
	std::string Kinds_Implementation(std::string_view /*unused*/)
	{
		return "[]";
	}

	// The tree (Drawn.h) of a piece of this type, which begins with the name of its app; empty for nothing. `Item`: {"type", "id"} and the members its kind has, each
	// of the kind it is said to be; one that is missing was not said. `Where`:
	//   "path", "query"  the address of the page behind "/site/", in the language the pages are written in, and what stands after
	//                    the "?", as the browser sent it: anybody can write anything there. "assets" is the page that says there
	//                    is none, and no other
	//   "language"       what the page is read in ("fr", "pt_BR"), which is the language of the work as well (LOCTEXT)
	//   "editor"         true: somebody arranges the page. They are drawn it with rights of their own, which may show them what no
	//                    visitor sees: so an app leaves out what is not published for whoever asks, and does not lean on rights
	//   "columns"        how many of the twelve columns it is wide
	//   "kept"           only where a browser asks: the list it keeps, [{"key", "amount"}]; anybody can write anything there too
	// Addresses in the tree are those of the first language: the website leads each to the one the page is read in.
	STRATA_METHOD("_draw", Draw)
	std::string Draw_Implementation(std::string_view /*unused*/, std::string_view /*unused*/, std::string_view /*unused*/) noexcept(false)
	{
		return {};
	}

	// The page of this app at an address where the website has none of its own, empty where there is none either; the first app
	// that has one gives it. Made of pieces as every page is, the app's own or the website's: {"title", "description", "picture":
	// as pages name one, "unlisted": true to be left out by search engines, "private": true to be kept by no browser, "content":
	// {"sections": [...]}}. Or {"onward": "/site/..."} for what stands elsewhere now. After the app come `Path`, `Query` and
	// `Language`, as in `Where`. When a visitor sends a form of the website's that stands on it, the page is asked for once more:
	// the form is looked for in what it holds then, and what was sent is kept as any other message to the website.
	STRATA_METHOD("_page", Page)
	std::string Page_Implementation(std::string_view /*unused*/, std::string_view /*unused*/, std::string_view /*unused*/, std::string_view /*unused*/) noexcept(false)
	{
		return {};
	}

	// The addresses of those pages that search engines are told of, a JSON list of what stands behind "/site/".
	STRATA_METHOD("_addresses", Addresses)
	std::string Addresses_Implementation(std::string_view /*unused*/)
	{
		return "[]";
	}

	// Something a visitor sent with a form of a tree that says `data-to` (Drawn.h), `What` being what it says: "shop.order".
	// `Sent`: {"fields": {name: a text, or a list of them}, "kept": the list, where the form sends it along, "once": a number of
	// chance that stays the same when the same is sent again, "instead": the numbers under which this browser sent something else
	// with the form before and never learned that it was taken, the last 5, "path", "language"}. Of all that only the shape was
	// checked. Gives {"status": 200, 404, 409, 422 or 429, "said": what the visitor reads, "onward": "/site/..." to go on to};
	// empty for what is not known. Whatever it did is undone unless the status is 200.
	// The answer to something that was taken can be lost on its way. So an app that must not do a thing twice gives the same
	// answer to the same number, and before all else looks whether it took something under one of "instead": then it says so with
	// 409. After a 409 those numbers are sent no more, so that who sends again gets it a second time.
	STRATA_METHOD("_take", Take)
	std::string Take_Implementation(std::string_view /*unused*/, std::string_view /*unused*/) noexcept(false)
	{
		return {};
	}

	// The signs of this app beside the menu of every page, a JSON list, 5 of all apps together: {"icon": one of the website's
	// (Icons.h), "label": what it is, in the language that comes after the app, "to": "/site/...", "counts": the name of a kept
	// list whose number it shows, or missing}.
	STRATA_METHOD("_heading", Heading)
	std::string Heading_Implementation(std::string_view /*unused*/, std::string_view /*unused*/)
	{
		return "[]";
	}

	// The stylesheet of this app's pieces. Every class in it begins with the name of the app; the names a theme has for its
	// colours, letters and corners are to be used (Stylesheet.cpp: --main, --ink, --soft, --round).
	STRATA_METHOD("_look", Look)
	std::string Look_Implementation(std::string_view /*unused*/) noexcept(false)
	{
		return {};
	}

	// The bytes of this app's picture at "/site/assets/picture/<key>", empty for a key that is none of its own. Browsers keep it
	// for good, so another picture has another key: 32 digits of [0-9a-f] by chance, as whoever knows it is given the picture.
	STRATA_METHOD("_picture_file", PictureFile)
	std::string PictureFile_Implementation(std::string_view /*unused*/, std::string_view /*unused*/) noexcept(false)
	{
		return {};
	}
};
