// What comes after Studio's changes on a screen, one view after the other, and how the screen is written: both only to look at.
#include "Buttons.h"
#include "Changes.h"
#include "Layer.h"
#include "Screen.h"
#include "ScreenFields.h"
#include "Windows.h"

#include <Strata/Base.h>

using namespace Strata;

namespace
{
	constexpr uint32_t MostToldApart = 10; // views that come later; each is a whole screen sent

	// The roles the parts of a screen ask for as it is now: a screen's XML as people are given it does not say them.
	Studio::FDocument RolesOn(const FRecordset& Screen)
	{
		return Studio::RolesByElement(Studio::WholeWithRoles(Screen));
	}
} // namespace

std::string FStudioScreen::After_Implementation(int64_t View, std::string_view Changes)
{
	const Studio::FDocument Read = ReadChanges(View, Changes);
	const FRecordset Screen = ScreenCalled(View);
	const FRecordset Later = Studio::LaterViews(Screen);
	Studio::FDocument Out{{"roles", Studio::FDocument::object()}, {"views", Studio::FDocument::array()}};
	if (Later.IsEmpty()) // untested (always so): it only spares trying the changes for nothing
	{
		return Out.dump();
	}
	Studio::OnlyTry(Screen.Env(), [&]
	{
		Studio::PutAside(Later);
		Studio::PutLayer(Screen, Studio::LayerOf(Read, Studio::TextIn(Screen, "type")));
		Out["roles"] = RolesOn(Screen);
		for (uint32_t Index = 0; Index < Later.Num(); ++Index)
		{
			const FRecordset One = Later[Index];
			const bool bApart = Index < MostToldApart;
			Base::Write(One, One.Env().Vals({{"active", true}}));
			if (bApart || Index + 1 == Later.Num())
			{
				Out["views"].push_back({{"app", bApart ? Studio::AppOf(One) : std::string()}, {"name", bApart ? std::string(One.Get("name").AsStr()) : std::string()}, {"arch", Studio::WholeScreen(Screen)}, {"roles", RolesOn(Screen)}});
			}
		}
	});
	return Out.dump();
}

std::string FStudioScreen::Written_Implementation(int64_t View, std::string_view Changes)
{
	const Studio::FDocument Read = ReadChanges(View, Changes);
	const FRecordset Screen = ScreenCalled(View);
	const std::map<std::string, int64_t> Opens = Studio::KnownActions(Screen, Read);
	const std::string Layer = Studio::LayerOf(Read, Studio::TextIn(Screen, "type"), Opens);
	Studio::FDocument Out;
	Studio::OnlyTry(Screen.Env(), [&]
	{
		Studio::WriteLayer(Screen, Layer); // not PutLayer: what has no place is said here, and refused where it is published
		const FVals Whole = Base::WholeView(Screen.Env()[std::string(Screen.Get("model").AsStr())], Screen.Id(), "");
		Studio::FDocument LeftOut = Studio::FDocument::array();
		for (const Studio::FDocument& One : Studio::Parsed(Whole.Get("left_out").AsStr()))
		{
			LeftOut.push_back({{"app", Studio::AppOf(Screen.Browse({One["view"].get<st_id>()}))}, {"name", One["name"]}, {"at", One["at"]}, {"why", One["why"]}});
		}
		Out = {{"whole", std::string(Whole.Get("arch").AsStr())}, {"studio", Layer}, {"left_out", std::move(LeftOut)}, {"numbered", Opens.size() == Studio::ButtonsIn(Read).size()}};
	});
	return Out.dump();
}
