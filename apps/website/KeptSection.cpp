// What a kept section may hold (KeptSection.h).
#include "KeptSection.h"
#include "Content.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

using namespace Strata;

void FWebsiteKeptSection::CheckSection_Implementation()
{
	for (const FRecordset& Kept : *this)
	{
		Studio::FDocument Page = Studio::FDocument::object();
		Page["sections"] = Studio::FDocument::array({Studio::Received(Kept.Get("content").AsStr())});
		Website::RequireContent(Page);
	}
}
