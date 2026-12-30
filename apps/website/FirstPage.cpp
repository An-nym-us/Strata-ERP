// The arrangements the website brings (FirstPage.h).
#include "FirstPage.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <string_view>

std::string_view Website::FirstPage() noexcept
{
	static constexpr std::string_view Text = R"json({"sections": [
{"id": "hello", "name": "Opening", "background": "art:fields", "room": "large", "edge": "wave", "items": [
	{"id": "hello-title", "type": "title", "col": 1, "span": 7, "row": 1, "rows": 3, "hide_on": "", "size": "big", "align": "left", "text": [{"t": "Say what you do, in one line"}]},
	{"id": "hello-words", "type": "words", "col": 1, "span": 6, "row": 4, "rows": 1, "hide_on": "", "align": "left", "text": [{"t": "And one sentence for the people you do it for."}]},
	{"id": "hello-offer", "type": "button", "col": 1, "span": 3, "row": 5, "rows": 1, "hide_on": "", "label": "What we do", "to": "#offer", "style": "full"},
	{"id": "hello-contact", "type": "button", "col": 4, "span": 3, "row": 5, "rows": 1, "hide_on": "", "label": "Write to us", "to": "#contact", "style": "line"}]},
{"id": "offer", "name": "What we do", "background": "ground", "room": "normal", "items": [
	{"id": "offer-title", "type": "title", "col": 1, "span": 12, "row": 1, "rows": 1, "hide_on": "", "size": "mid", "align": "left", "text": [{"t": "What we do"}]},
	{"id": "offer-first", "type": "card", "col": 1, "span": 4, "row": 2, "rows": 4, "hide_on": "", "title": "[First thing]", "text": [{"t": "One line about it."}], "art": "", "icon": "star", "to": "", "fill": "plain"},
	{"id": "offer-second", "type": "card", "col": 5, "span": 4, "row": 2, "rows": 4, "hide_on": "", "title": "[Second thing]", "text": [{"t": "One line about it."}], "art": "", "icon": "heart", "to": "", "fill": "plain"},
	{"id": "offer-third", "type": "card", "col": 9, "span": 4, "row": 2, "rows": 4, "hide_on": "", "title": "[Third thing]", "text": [{"t": "One line about it."}], "art": "", "icon": "tick", "to": "", "fill": "plain"}]},
{"id": "story", "name": "Who we are", "background": "soft", "room": "normal", "items": [
	{"id": "story-picture", "type": "picture", "col": 1, "span": 6, "row": 1, "rows": 7, "hide_on": "", "art": "gathering", "alt": "People at a long table under paper lanterns", "shape": "rounded"},
	{"id": "story-title", "type": "title", "col": 8, "span": 5, "row": 2, "rows": 1, "hide_on": "", "size": "mid", "align": "left", "text": [{"t": "Who we are"}]},
	{"id": "story-words", "type": "words", "col": 8, "span": 5, "row": 3, "rows": 3, "hide_on": "", "align": "left", "text": [{"t": "Tell the story of the place, the people, or how a thing is made."}]}]},
{"id": "contact", "name": "Contact", "background": "ground", "room": "normal", "items": [
	{"id": "contact-title", "type": "title", "col": 1, "span": 5, "row": 1, "rows": 1, "hide_on": "", "size": "mid", "align": "left", "text": [{"t": "How can we help?"}]},
	{"id": "contact-words", "type": "words", "col": 1, "span": 5, "row": 2, "rows": 2, "hide_on": "", "align": "left", "text": [{"t": "Tell us what you need. We write back to you."}]},
	{"id": "contact-form", "type": "form", "col": 7, "span": 6, "row": 1, "rows": 9, "hide_on": "", "name": "Contact", "label": "Send", "thanks": "Thank you. We will write to you soon.", "list": [
		{"title": "Your name", "kind": "name", "needed": true}, {"title": "Your e-mail address", "kind": "email", "needed": true}, {"title": "How can we help?", "kind": "long", "needed": true}]}]}
]})json";
	return Text;
}

std::string_view Website::FirstSite() noexcept
{
	static constexpr std::string_view Text = R"json({"theme": {"look": "fernhill", "main": "#1f5c4a", "second": "#8fb996", "spark": "#f2b441", "ground": "#fbf7ee", "ink": "#1b2a26", "heading": "georgia", "text": "segoe", "corner": 14, "room": 48},
"header": {"arrangement": "side", "sticky": true, "name": "Your name", "art": "", "label": "Write to us", "to": "/site#contact"},
"notice": {"title": "", "to": ""},
"menu": [{"id": "menu-offer", "title": "What we do", "to": "/site#offer"}, {"id": "menu-contact", "title": "Contact", "to": "/site#contact"}],
"footer": [{"id": "foot", "name": "Footer", "background": "dark", "room": "small", "items": [
	{"id": "foot-name", "type": "words", "col": 1, "span": 6, "row": 1, "rows": 1, "hide_on": "", "align": "left", "text": [{"t": "Your name", "b": true}, {"t": "\nYour street 1, Your town"}]}]}],
"copyright": ""})json";
	return Text;
}

Studio::FDocument Website::NoPage(const FOwnWords& Own, bool bHasFront)
{
	const auto Item = [](const char* Type, int Row, int Rows, const Studio::FDocument& More)
	{
		Studio::FDocument Out{{"type", Type}, {"col", 1}, {"span", 9}, {"row", Row}, {"rows", Rows}};
		Out.update(More);
		return Out;
	};
	const auto Runs = [&](EOwnWord Word)
	{ return Studio::FDocument::array({{{"t", Own.TextOf(Word)}}}); };
	Studio::FDocument Section{{"background", "art:hills"}, {"room", "large"}};
	Section["items"] = Studio::FDocument::array({Item("title", 1, 2, {{"size", "big"}, {"text", Runs(EOwnWord::NoPage)}}),
	                                             Item("words", 3, 1, {{"text", Runs(EOwnWord::NoPageWords)}})});
	if (bHasFront)
	{
		Section["items"].push_back(Item("button", 4, 1, {{"label", Own.TextOf(EOwnWord::ToFrontPage)}, {"to", "/site"}}));
	}
	Studio::FDocument Page = Studio::FDocument::object();
	Page["sections"] = Studio::FDocument::array({Section});
	return Page;
}
