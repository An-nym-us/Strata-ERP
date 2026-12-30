// The website's side of Studio: Studio shows a tab for it, and loads its editor (editor/) from the website's own address.
#pragma once

#include <Strata/Model.h>
#include <Strata/Sdk.h>
#include <studio/Editor.h>
#include <studio/Side.h>

#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	inline constexpr std::string_view EditorPrefix = "/website-editor";
} // namespace Website

struct FWebsiteSide : Strata::TExtend<FWebsiteSide, FStudioSide>
{
	STRATA_MODEL_CLASS(FWebsiteSide)
	STRATA_METHOD("_sides", OnSides)
	std::string OnSides_Implementation(Strata::FSuper Super);
};

// The editor's files, written by the build.
Strata::TListView<const Studio::FPackedFile> WebsiteEditorFiles();
