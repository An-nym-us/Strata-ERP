// What a kept section and a template may hold (KeptSection.h).
#include "KeptSection.h"
#include "Brought.h"
#include "Content.h"
#include "Picture.h"
#include "Strata/Model.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <cstddef>
#include <string>
#include <vector>

using namespace Strata;

namespace
{
	// Looks at what a record holds, and gives the pictures it names.
	using FLookAt = Website::FNamedPictures (*)(const FRecordset&);

	Website::FNamedPictures RequireSection(const FRecordset& Kept)
	{
		Studio::FDocument Page = Studio::FDocument::object();
		Page["sections"] = Studio::FDocument::array({Studio::Received(Kept.Get("content").AsStr())});
		return Website::RequireContent(Page, Website::KindsBrought(Kept.Env()));
	}

	Website::FNamedPictures RequireTemplate(const FRecordset& Template)
	{
		// Twice what a page may take: the database writes the same with more spaces.
		return Website::RequireContent(Studio::Received(Template.Get("content").AsStr(), 2 * Studio::LongestContent), Website::KindsBrought(Template.Env()));
	}

	FRecordset Pictured(const FRecordset& Made, FLookAt Look)
	{
		for (const FRecordset&& One : Made)
		{
			Website::RequirePictures(One.Env(), Look(One), {});
		}
		return Made;
	}

	bool WritePictured(const FRecordset& Kept, FSuper& Super, const FVals& Vals, FLookAt Look)
	{
		if (!Vals.Has("content"))
		{
			return Super(Vals);
		}
		std::vector<std::string> Before;
		for (const FRecordset&& One : Kept)
		{
			Before.emplace_back(One.Get("content").AsStr());
		}
		const bool bWritten = Super(Vals);
		size_t Nth = 0;
		for (const FRecordset&& One : Kept)
		{
			Website::RequirePictures(One.Env(), Look(One), Before.at(Nth));
			++Nth;
		}
		return bWritten;
	}
} // namespace

FRecordset FWebsiteKeptSection::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	return Pictured(Super(Vals), RequireSection);
}

bool FWebsiteKeptSection::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	return WritePictured(*this, Super, Vals, RequireSection);
}

void FWebsiteKeptSection::CheckSection_Implementation()
{
	for (const FRecordset& Kept : *this)
	{
		RequireSection(Kept);
	}
}

FRecordset FWebsiteTemplate::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	return Pictured(Super(Vals), RequireTemplate);
}

bool FWebsiteTemplate::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	return WritePictured(*this, Super, Vals, RequireTemplate);
}

void FWebsiteTemplate::CheckTemplate_Implementation()
{
	for (const FRecordset& Template : *this)
	{
		RequireTemplate(Template);
	}
}
