// Fuzz target: what an app says of the menus (src/server/ServerMenuLooks.cpp), put on twelve menus one under another and three
// beside them. Whatever it says, each entry that came to the top as shipped still does, and one that did not still does not matter.
#include "Fuzz.h"
#include "server/ServerMenuLooks.h"

#include <map>
#include <string_view>

using namespace Strata;

STRATA_FUZZ_TARGET(MenuLooks)
{
	const Server::FMenuPlaces Shipped = {{1, 0}, {2, 1}, {3, 2}, {4, 3}, {5, 4}, {6, 5}, {7, 6}, {8, 7}, {9, 8}, {10, 9}, {11, 10}, {12, 11}, {13, 0}, {14, 13}, {15, 13}};
	const std::map<st_id, Server::FMenuLook> Looks = Server::ReadMenuLooks(Input);
	const Server::FMenuPlaces Places = Server::PlacesSaid(Shipped, Looks);
	Fuzz::Expect(Places.size() == Shipped.size(), "an entry came or went");
	for (const auto& [Menu, Above] : Shipped)
	{
		Fuzz::Expect(!Server::ReachesTop(Shipped, Menu) || Server::ReachesTop(Places, Menu), "an entry no longer comes to the top");
	}
	for (const auto& [Menu, Look] : Looks)
	{
		Fuzz::Expect(Look.Color.empty() || Host::IsPictureColor(Look.Color), "a colour that is none");
		for (const st_id Role : Look.Roles)
		{
			Fuzz::Expect(Role > 0, "a role that is no record");
		}
	}
}
