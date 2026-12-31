// How an app has menus and windows shown otherwise than the apps that shipped them wrote them: what it says of them
// (FIrUiMenu::MenuLooks, FIrActionsActWindow::WindowLooks), read and put in place. It is JSON of an app's making: whatever of it
// is not as it has to be is left out, piece by piece, and never keeps a person from logging in. It can only take away: who may be
// sent a menu or a window as shipped is asked first, by whoever calls this.
#pragma once
#include "server/ServerRequest.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{
	// How deep entries may stand under one another and still be shown.
	// review: 10: the apps here and Odoo's use four at the most, and each level is a list within a list of the answer
	inline constexpr size_t MostMenuLevels = 10;

	inline constexpr size_t MostLooksBytes = size_t{1} << 20U;        // of what is said; longer, none of it counts
	inline constexpr size_t MostPictureBytes = size_t{64} << 10U;     // of one uploaded picture
	inline constexpr size_t MostPicturesTogether = size_t{1} << 20U;  // of all uploaded pictures in one answer
	inline constexpr size_t MostFilters = 10, LongestFilterName = 64; // of the filters put on, and of those taken off

	// What is said of one menu entry; what is not said, or not as it has to be, is as shipped.
	struct FMenuLook
	{
		std::string Name{};                // as somebody typed it, in no other language; empty: the shipped one
		std::string Color{};               // of the shipped picture, "#1d7a5f"; empty: its own
		std::vector<st_id> Roles{};        // one of them has to be held, beside what the entry asks for itself; none: nothing more
		std::optional<st_id> Parent{};     // 0: at the top
		std::optional<int64_t> Sequence{}; // the lowest stands first
		st_id Picture = 0;                 // an ir.attachment of the entry's own; 0: none
		bool bHidden = false;              // also where whom it is hidden from is said and cannot be read: in doubt less is shown
	};
	// By the menu's number. Nothing for a text that is no JSON, or is longer than MostLooksBytes; one with a number too large for
	// the computer (1e999) is no JSON either.
	std::map<st_id, FMenuLook> ReadMenuLooks(std::string_view Text);

	// Which entry each entry stands under, by their numbers; 0: at the top.
	using FMenuPlaces = std::map<st_id, st_id>;
	// Whether the way up from an entry comes to the top within MostMenuLevels.
	bool ReachesTop(const FMenuPlaces& Places, st_id Menu);
	// The shipped places with those said in place of them. A move that leads round in a circle, under an entry that is not there or
	// too deep, itself or what stands under it, is left out: that entry stays where it was shipped.
	FMenuPlaces PlacesSaid(const FMenuPlaces& Shipped, const std::map<st_id, FMenuLook>& Looks);

	// The uploaded pictures of one answer, up to MostPicturesTogether.
	class FUploadedPictures
	{
	public:
		// `System`: reads the files, which are nobody's to read by themselves.
		FUploadedPictures(const Strata::FEnv& System, const std::map<st_id, FMenuLook>& Looks);

		// The file said to be the picture of `Menu`, as a data: address. Empty when it is none of that menu's own, no PNG, JPEG or
		// WebP by its first bytes, or too large; and for every one from the first on that has no room or cannot be read.
		std::string Take(st_id Menu, st_id File);

	private:
		std::map<st_id, FRecordset> Files{}; // those that belong to a menu, by their number
		size_t Room = MostPicturesTogether;
	};

	// The kind of view of this name as clients know it, "list" for "tree", what Odoo called it until version 17; empty for none
	// there is.
	std::string KindOfView(std::string_view Written);

	// What is said of one window.
	struct FWindowLook
	{
		std::vector<std::pair<std::string, st_id>> Added{}; // a kind and the id of its view, 0: the model's own; the first of a kind that can be shown counts
		std::vector<std::string> Removed{};
		std::string First{};
		std::vector<std::string> FiltersOn{};
		std::vector<std::string> FiltersOff{};
	};
	FWindowLook ReadWindowLook(std::string_view Text);

	// Adds and takes out kinds of view of a window on `Model` ready for a client, whose "view_mode" and "views" are as shipped.
	// Each view stays with its kind, whichever comes first; the form comes first only where it did, or is said to.
	void PutKindsSaid(const Strata::FEnv& System, const FModelClass* Model, const FWindowLook& Look, FJson& Window);
	// The context of a window, as it is written, with the filters it starts with put on and taken off. As it was where nothing
	// changes, and where it is more than plain values.
	std::string ContextSaid(const FWindowLook& Look, const std::string& Written);
	// The domain or the context of an action as JSON, `Empty` when none is written; null for what cannot be read without the
	// client, which then has the text alone.
	FJson WrittenJson(const std::string& Written, FJson Empty);
} // namespace Strata::Server
