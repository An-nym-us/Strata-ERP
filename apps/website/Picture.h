// Pictures people add to the website, to be shown on its pages. Each has a key nobody can guess, which is its address: whoever
// is shown a page can fetch its pictures, and nobody finds those that are on none. One that stands only on pages for some people
// (Opening.h) is not there at that address, and is given to them by a route of its own (OpeningRoutes.h). A part cut out of one is a picture of its
// own, made in the browser (editor/src/CutPicture.vue): it knows its original, which stays, and how it was cut.
#pragma once

#include "Content.h"

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <functional>
#include <set>
#include <string>
#include <string_view>

struct FWebsitePicture : Strata::TModel<FWebsitePicture>
{
	STRATA_MODEL_CLASS(FWebsitePicture)
	static constexpr auto _name = "website.picture";
	static constexpr auto _description = "Website picture";
	static constexpr auto _order = "id desc";

	Strata::FChar Name = Char("name").Required();
	Strata::FMany2one Picture = Image("picture").String("Picture").Required();
	Strata::FChar Key = Char("key").Required().Copy(false).Help("What a page calls the picture by, and its address.");
	// Only for the editor to open the original again as it was cut: nothing is drawn from it.
	Strata::TMany2one<FWebsitePicture> OriginalId = Many2one("original_id", "website.picture").String("Cut out of").Index().Copy(false);
	Strata::FJson Cut = Json("cut").Copy(false).Help("Which part of the original this is, and how that was turned for it.");
	// Written by SortPictures alone.
	Strata::FBoolean IsPrivate = Boolean("is_private").String("For some people alone").Default(false).Readonly().Copy(false).Help("It is, or was, on a page that is not for everybody, and on none that is.");

	Strata::FConstraint KeyUnique = Unique("key_uniq", {"key"}, "Two pictures cannot have the same key.");

	// A new picture gets its key here, whatever was asked for.
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// It stays what it is, since browsers keep what stood at its address; its name can change.
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Not while a page, the header or footer, or somebody's draft shows it.
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super);
	STRATA_CONSTRAINS("_check_picture", CheckPicture, "picture")
	void CheckPicture_Implementation();
	// A part says how it was cut, and out of which whole picture.
	STRATA_CONSTRAINS("_check_cut", CheckCut, "original_id", "cut")
	void CheckCut_Implementation();
};

namespace Website
{
	inline constexpr int64_t MostPictureBytes = int64_t{5} * 1024 * 1024; // the editor sends them smaller (editor/src/pictures.js)

	// What stands at the address of a picture; no bytes where there is none.
	struct FPictureFile
	{
		std::string ContentType{}, Bytes{};
	};
	// As everybody is given it: one that is for some people alone is not there.
	FPictureFile PictureFile(const Strata::FEnv& Env, std::string_view Key);
	// Whichever it is, for whoever was found to be allowed to see it.
	FPictureFile PrivatePictureFile(const Strata::FEnv& Env, std::string_view Key);

	// The names of the added pictures that stand somewhere in this, whatever says them.
	std::set<std::string, std::less<>> PicturesOn(const Studio::FDocument& Document);
	// The names of those a page shows, the one for shared links among them.
	std::set<std::string, std::less<>> PicturesOfPage(const Strata::FRecordset& Page);
	// Of these names, the keys of the pictures that are for some people alone.
	std::set<std::string, std::less<>> PrivateKeysAmong(const Strata::FEnv& Env, const std::set<std::string, std::less<>>& Names);

	// Marks the pictures that are for some people alone, and those no more that something public shows now. To be called after what a
	// page holds, its picture, whom it is for or whether it is published was written, after a page was deleted, and after what all
	// pages share was written.
	void SortPictures(const Strata::FEnv& Env);

	// Refuses what is about to be kept where it names a picture that is not there (any more), saying where. One that stands in
	// `Before` already, what was kept until now, is let be: who changes something else is not kept from it. From here to the end
	// of the request nobody deletes a picture.
	void RequirePictures(const Strata::FEnv& Env, const FNamedPictures& Named, std::string_view Before);
} // namespace Website
