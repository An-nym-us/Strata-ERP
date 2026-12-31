// Where the pages of the website are found: old addresses that lead on to where a page stands now, and what search engines
// are told of the website.
#pragma once

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include "Languages.h"

#include <string>
#include <string_view>

struct FWebsitePage;

// An address a published page had once. Links to it, in letters or on other websites, go on working.
struct FWebsiteForward : Strata::TModel<FWebsiteForward>
{
	STRATA_MODEL_CLASS(FWebsiteForward)
	static constexpr auto _name = "website.forward";
	static constexpr auto _description = "Old address of a page";
	static constexpr auto _order = "path, id";
	static constexpr auto _rec_name = "path";

	Strata::FChar Path = Char("path").String("Old address").Help("Empty for the front of the website.");
	Strata::TMany2one<FWebsitePage> PageId = Many2one("page_id", "website.page").String("Page").Required().OnDelete(Strata::Cascade).Index();

	Strata::FConstraint PathUnique = Unique("path_uniq", {"path"}, "This address leads to a page already.");
};

namespace Website
{
	// The website's own address as people type it ("https://example.com"), empty until somebody logged in by a name of it.
	std::string OwnAddress(const Strata::FEnv& Env);

	// From now on `Path` leads to this page, whatever it led to before.
	void ForwardTo(const Strata::FRecordset& Page, std::string_view Path);
	// A page stands at `Path` now, so it leads nowhere else.
	void ForgetForward(const Strata::FEnv& Env, std::string_view Path);
	// The page that stood at this address once, read as the system; none where none did.
	Strata::FRecordset PageMovedFrom(const Strata::FEnv& Env, std::string_view Path);
	// Where to go on from an old address, in the same language; empty when it is none, or its page is not one everybody may read.
	std::string ForwardedFrom(const Strata::FEnv& Env, const FPlace& Place);

	// The list of published pages search engines read, without the hidden ones; empty while the own address is not known.
	std::string Sitemap(const Strata::FEnv& Env);
	// What search engines may look at: the website, and nothing else of this server.
	std::string Robots(const Strata::FEnv& Env);
} // namespace Website
