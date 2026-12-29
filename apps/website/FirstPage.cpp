// The arrangements the website brings (FirstPage.h).
#include "FirstPage.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <string_view>

#define LOCTEXT_NAMESPACE "Website"

std::string_view Website::FirstPage() noexcept
{
	static constexpr std::string_view Text = R"json({"sections": [
{"id": "hello", "name": "Opening", "background": "art:hills", "room": "large", "edge": "wave", "items": [
	{"id": "hello-title", "type": "title", "col": 1, "span": 7, "row": 1, "rows": 3, "hide_on": "", "size": "big", "align": "left", "text": [{"t": "Ride out on something made to last"}]},
	{"id": "hello-words", "type": "words", "col": 1, "span": 6, "row": 4, "rows": 1, "hide_on": "", "align": "left", "text": [{"t": "New bikes, honest repairs and coffee, right by the old mill."}]},
	{"id": "hello-bikes", "type": "button", "col": 1, "span": 3, "row": 5, "rows": 1, "hide_on": "", "label": "See the bikes", "to": "#bikes", "style": "full"},
	{"id": "hello-repair", "type": "button", "col": 4, "span": 3, "row": 5, "rows": 1, "hide_on": "", "label": "Book a repair", "to": "#contact", "style": "line"}]},
{"id": "bikes", "background": "ground", "room": "normal", "items": [
	{"id": "bikes-title", "type": "title", "col": 1, "span": 12, "row": 1, "rows": 1, "hide_on": "", "size": "mid", "align": "left", "text": [{"t": "Bikes for every day"}]},
	{"id": "bikes-words", "type": "words", "col": 1, "span": 8, "row": 2, "rows": 1, "hide_on": "", "align": "left", "text": [{"t": "Built here, fitted to you, and looked after for as long as you ride them."}]},
	{"id": "bikes-city", "type": "card", "col": 1, "span": 4, "row": 3, "rows": 6, "hide_on": "", "title": "City", "text": [{"t": "Light and quiet."}], "art": "bike", "to": "#contact", "fill": "plain"},
	{"id": "bikes-cargo", "type": "card", "col": 5, "span": 4, "row": 3, "rows": 6, "hide_on": "", "title": "Cargo", "text": [{"t": "Children, crates, a sofa."}], "art": "cargo", "to": "#contact", "fill": "plain"},
	{"id": "bikes-children", "type": "card", "col": 9, "span": 4, "row": 3, "rows": 6, "hide_on": "", "title": "Children", "text": [{"t": "Grows with them."}], "art": "kids", "to": "#contact", "fill": "plain"}]},
{"id": "workshop", "background": "soft", "room": "normal", "items": [
	{"id": "workshop-picture", "type": "picture", "col": 1, "span": 6, "row": 1, "rows": 7, "hide_on": "", "art": "workshop", "alt": "A bicycle on a stand before a wall of tools", "shape": "rounded"},
	{"id": "workshop-title", "type": "title", "col": 7, "span": 6, "row": 2, "rows": 1, "hide_on": "", "size": "mid", "align": "left", "text": [{"t": "Behind the counter"}]},
	{"id": "workshop-words", "type": "words", "col": 7, "span": 6, "row": 3, "rows": 3, "hide_on": "", "align": "left", "text": [{"t": "Every frame is measured, brazed and painted in our back room. "}, {"t": "You hear the price first", "b": true}, {"t": ", and most repairs take two days.\nWe collect your bike within ten kilometres."}]}]},
{"id": "promises", "background": "ground", "room": "normal", "items": [
	{"id": "promises-years", "type": "card", "col": 1, "span": 5, "row": 1, "rows": 4, "hide_on": "", "title": "Ten years on every frame", "text": [{"t": "If it breaks, we mend it. No small print."}], "art": "", "to": "", "fill": "main"},
	{"id": "promises-days", "type": "card", "col": 6, "span": 4, "row": 1, "rows": 4, "hide_on": "", "title": "Two days", "text": [{"t": "That is how long most repairs take."}], "art": "", "to": "", "fill": "spark"},
	{"id": "promises-ride", "type": "card", "col": 10, "span": 3, "row": 1, "rows": 4, "hide_on": "", "title": "Sunday rides", "text": [{"t": "At ten, from the shop. Everybody is welcome."}], "art": "", "to": "", "fill": "soft"}]},
{"id": "contact", "background": "main", "room": "normal", "items": [
	{"id": "contact-title", "type": "title", "col": 1, "span": 8, "row": 1, "rows": 1, "hide_on": "", "size": "mid", "align": "left", "text": [{"t": "Not sure which one fits?"}]},
	{"id": "contact-words", "type": "words", "col": 1, "span": 8, "row": 2, "rows": 1, "hide_on": "", "align": "left", "text": [{"t": "Come for a test ride. We answer on the same day, unless it is Sunday."}]},
	{"id": "contact-write", "type": "button", "col": 10, "span": 3, "row": 1, "rows": 1, "hide_on": "", "label": "Write to us", "to": "mailto:hello@example.com", "style": "full"}]}
]})json";
	return Text;
}

std::string_view Website::FirstSite() noexcept
{
	static constexpr std::string_view Text = R"json({"theme": {"look": "fernhill", "main": "#1f5c4a", "second": "#8fb996", "spark": "#f2b441", "ground": "#fbf7ee", "ink": "#1b2a26", "heading": "georgia", "text": "segoe", "corner": 14, "room": 48},
"header": {"arrangement": "side", "sticky": true, "name": "Fernhill Cycles", "art": "bike", "label": "Book a repair", "to": "/site#contact"},
"notice": {"title": "", "to": ""},
"menu": [{"id": "menu-bikes", "title": "Bikes", "to": "/site#bikes"}, {"id": "menu-workshop", "title": "Workshop", "to": "/site#workshop"}, {"id": "menu-contact", "title": "Contact", "to": "/site#contact"}],
"footer": [{"id": "foot", "name": "Footer", "background": "dark", "room": "small", "items": [
	{"id": "foot-name", "type": "words", "col": 1, "span": 6, "row": 1, "rows": 1, "hide_on": "", "align": "left", "text": [{"t": "Fernhill Cycles", "b": true}, {"t": "\nBy the old mill"}]},
	{"id": "foot-hours", "type": "words", "col": 7, "span": 6, "row": 1, "rows": 1, "hide_on": "", "align": "right", "text": [{"t": "Tuesday to Friday, 9 to 18\nSaturday, 9 to 14"}]}]}],
"copyright": ""})json";
	return Text;
}

Studio::FDocument Website::NoPage()
{
	const auto Item = [](const char* Type, int Row, int Rows, const Studio::FDocument& More)
	{
		Studio::FDocument Out{{"type", Type}, {"col", 1}, {"span", 9}, {"row", Row}, {"rows", Rows}};
		Out.update(More);
		return Out;
	};
	const auto Runs = [](const Strata::FLocText& Text)
	{ return Studio::FDocument::array({{{"t", Text.ToString()}}}); };
	Studio::FDocument Section{{"background", "art:hills"}, {"room", "large"}};
	Section["items"] = Studio::FDocument::array({Item("title", 1, 2, {{"size", "big"}, {"text", Runs(LOCTEXT("NoPage", "There is no page here"))}}),
	                                             Item("words", 3, 1, {{"text", Runs(LOCTEXT("NoPageWords", "It may have moved, or the address was not written as it should be."))}}),
	                                             Item("button", 4, 1, {{"label", LOCTEXT("ToFrontPage", "To the front page").ToString()}, {"to", "/site"}})});
	Studio::FDocument Page = Studio::FDocument::object();
	Page["sections"] = Studio::FDocument::array({Section});
	return Page;
}

#undef LOCTEXT_NAMESPACE
