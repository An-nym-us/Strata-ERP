// Old addresses of pages, and the files search engines ask for (Addresses.h).
#include "Addresses.h"
#include "Brought.h"
#include "Opening.h"
#include "Page.h"
#include "Strata/Model.h"
#include "website/Content.h"
#include "website/Languages.h"

#include <Strata/Base.h>
#include <base/models/ir_config_parameter.h>
#include <studio/Documents.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

namespace
{
	constexpr int64_t MostListed = 50000 / static_cast<int64_t>(Website::MostLanguages); // one sitemap may name 50000 addresses

	FRecordset ForwardAt(const FEnv& Env, std::string_view Path)
	{
		return Base::Search(Env.Sudo()["website.forward"], FDomain{{.Field = "path", .OperatorCode = ST_EQ, .Value = Path}}.Limit(1));
	}

	std::string AddressOfPage(const FRecordset& Page, const std::string& Language)
	{
		return Website::AddressOf({.Language = Language, .Path = std::string(Page.Get("path").AsStr())});
	}
} // namespace

std::string Website::OwnAddress(const FEnv& Env)
{
	constexpr size_t LongestOwn = 300; // letters: a name of the web has 253 at the most; the address stands before every page's in the sitemap
	std::string Address = Cast<FIrConfigParameter>(Env.Sudo()["ir.config_parameter"]).GetParam("web.base.url", "");
	if (Address.size() > LongestOwn || !(Address.starts_with("http://") || Address.starts_with("https://")) || !IsSafeLink(Address))
	{
		Address.clear();
	}
	while (Address.ends_with('/'))
	{
		Address.pop_back();
	}
	return Address;
}

void Website::ForgetForward(const FEnv& Env, std::string_view Path)
{
	Base::Unlink(ForwardAt(Env, Path));
}

void Website::ForwardTo(const FRecordset& Page, std::string_view Path)
{
	ForgetForward(Page.Env(), Path);
	Base::Create(Page.Env().Sudo()["website.forward"], Page.Env().Vals({{"path", Path}, {"page_id", FValue::Ref(Page.Id())}}));
}

FRecordset Website::PageMovedFrom(const FEnv& Env, std::string_view Path)
{
	return ForwardAt(Env, Path).Related("page_id");
}

std::string Website::ForwardedFrom(const FEnv& Env, const FPlace& Place)
{
	const FRecordset Moved = PageMovedFrom(Env, Place.Path);
	const FRecordset Page = Base::Search(Env.Sudo()["website.page"], (PagesForEverybody() && FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Moved)}}).Limit(1));
	return Page.IsEmpty() ? std::string() : AddressOfPage(Page, Place.Language);
}

std::string Website::Sitemap(const FEnv& Env)
{
	const std::string Own = OwnAddress(Env);
	if (Own.empty())
	{
		return "";
	}
	std::string Out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<urlset xmlns=\"http://www.sitemaps.org/schemas/sitemap/0.9\">\n";
	std::vector<std::string> Languages = {""};
	const std::vector<FLanguage> All = LanguagesOf(PublishedSite(Env));
	for (size_t Nth = 1; Nth < All.size(); ++Nth)
	{
		Languages.push_back(All.at(Nth).Code);
	}
	std::vector<std::string> Paths;
	for (const FRecordset&& Page : Base::Search(Env["website.page"], (PagesForEverybody() && FDomain{{.Field = "is_unlisted", .OperatorCode = ST_EQ, .Value = false}}).OrderBy("path").Limit(MostListed)))
	{
		Paths.emplace_back(Page.Get("path").AsStr());
	}
	if (std::vector<std::string> Brought = AddressesBrought(Env); !Brought.empty())
	{
		// access: also the pages hidden from search engines, only to leave out the address of an app that one of them covers
		std::set<std::string, std::less<>> Covered;
		for (const FRecordset&& Page : Base::Search(Env.Sudo()["website.page"], PagesForEverybody()))
		{
			Covered.emplace(Page.Get("path").AsStr());
		}
		std::ranges::copy_if(Brought, std::back_inserter(Paths), [&](const std::string& Path)
		{ return !Covered.contains(Path); });
		Paths.resize(std::min(Paths.size(), NumberAs<size_t>(MostListed))); // untested: it takes that many pages
	}
	for (const std::string& Path : Paths)
	{
		for (const std::string& Language : Languages)
		{
			Out += std::format("<url><loc>{}</loc></url>\n", Studio::Escaped(Own + AddressOf({.Language = Language, .Path = Path})));
		}
	}
	return Out + "</urlset>\n";
}

std::string Website::Robots(const FEnv& Env)
{
	const std::string Own = OwnAddress(Env);
	const FEnv System = Env.Sudo();
	const FValue Front = System.Setting("front_page_id");
	const bool bInFront = !Front.IsNull() && System["ir.module.module"].Browse({Front.AsInt()}).Exists().Get("name").AsStr() == "website";
	return std::format("User-agent: *\nAllow: /site\n{}Disallow: /\n", bInFront ? "Allow: /$\n" : "") + (Own.empty() ? std::string() : std::format("Sitemap: {}/site/sitemap.xml\n", Own));
}
