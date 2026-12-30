// Pictures people add to the website, to be shown on its pages. Each has a key nobody can guess, which is its address: whoever
// is shown a page can fetch its pictures, and nobody finds those that are on none. A part cut out of one is a picture of its
// own, made in the browser (editor/src/CutPicture.vue): it knows its original, which stays, and how it was cut.
#pragma once

#include "Content.h"

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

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
	FPictureFile PictureFile(const Strata::FEnv& Env, std::string_view Key);

	// Refuses what is about to be kept where it names a picture that is not there (any more), saying where. One that stands in
	// `Before` already, what was kept until now, is let be: who changes something else is not kept from it. From here to the end
	// of the request nobody deletes a picture.
	void RequirePictures(const Strata::FEnv& Env, const FNamedPictures& Named, std::string_view Before);
} // namespace Website
