// Fuzz target: what an app says of a window (src/server/ServerMenuLooks.cpp), and after a line of "====" the context the window
// was shipped with. The context that comes of it is read again as what was meant, or is the shipped one.
#include "Fuzz.h"
#include "server/ServerMenuLooks.h"

#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

STRATA_FUZZ_TARGET(WindowLook)
{
	const std::vector<std::string_view> Parts = Fuzz::Parts(Input, 2);
	const Server::FWindowLook Look = Server::ReadWindowLook(Parts.empty() ? std::string_view() : Parts.front());
	Fuzz::Expect(Look.FiltersOn.size() <= Server::MostFilters && Look.FiltersOff.size() <= Server::MostFilters, "more filters than there may be");
	for (const auto& [Kind, View] : Look.Added)
	{
		Fuzz::Expect(!Kind.empty() && Kind != "form" && Kind != "search" && View >= 0, "a kind that cannot be added");
	}
	const std::string Shipped(Parts.size() > 1 ? Parts.back() : std::string_view("{'search_default_mine': 1}"));
	const std::string Said = Server::ContextSaid(Look, Shipped);
	if (Said == Shipped)
	{
		return;
	}
	const Server::FJson Read = Server::WrittenJson(Said, Server::FJson::object());
	Fuzz::Expect(Read.is_object(), "a context nobody can read any more");
	for (const std::string& Name : Look.FiltersOff)
	{
		Fuzz::Expect(!Read.contains("search_default_" + Name), "a filter that was taken off is on");
	}
}
