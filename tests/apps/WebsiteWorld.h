// What the tests of the website share: its editors and a reader, asking as each of them, and pages to begin from, one of which
// holds a piece of every kind.
#pragma once

#include "worlds/LoginWorld.h"

#include <string>

namespace WebsiteTests
{
	// What everybody visits, as somebody asks for it who has not signed in.
	inline Strata::Server::FReply Visit(const std::string& Path, const Strata::Server::FHeaders& Who = {})
	{
		return Strata::Server::Handle("GET", Path, "", Who);
	}

	// A method of the versions of a page, or of what all pages share, called as a browser does.
	inline FRemote Ask(const Strata::Server::FHeaders& Who, const std::string& Method, const FJsonDoc& Args)
	{
		return On(Who, "website.page.version", "call/" + Method, {{"args", Args}});
	}
	inline FRemote AskShared(const Strata::Server::FHeaders& Who, const std::string& Method, const FJsonDoc& Args)
	{
		return On(Who, "website.version", "call/" + Method, {{"args", Args}});
	}
	// The mark of the draft this person has, "" for none.
	inline std::string MarkIn(const FRemote& Work)
	{
		const FJsonDoc Draft = Work.Status == 200 ? FJsonDoc::parse(Work.Body["result"].get<std::string>()).at("draft") : FJsonDoc();
		return Draft.is_null() ? std::string() : Draft["mark"].get<std::string>();
	}
	// Throws the draft of a page away.
	inline FRemote Drop(const Strata::Server::FHeaders& Who, st_id Page)
	{
		return Ask(Who, "drop_draft", FJsonDoc::array({Page, MarkIn(Ask(Who, "work_on", FJsonDoc::array({Page})))}));
	}
	// Keeps a draft on top of the one there is, of a page and of what all pages share.
	inline FRemote Keep(const Strata::Server::FHeaders& Who, st_id Page, const FJsonDoc& Content, int Based = 0)
	{
		return Ask(Who, "keep_draft", FJsonDoc::array({Page, Content.dump(), Based, MarkIn(Ask(Who, "work_on", FJsonDoc::array({Page})))}));
	}
	inline FRemote KeepShared(const Strata::Server::FHeaders& Who, st_id Site, const FJsonDoc& Shared, int Based = 0)
	{
		return AskShared(Who, "keep_draft", FJsonDoc::array({Site, Shared.dump(), Based, MarkIn(AskShared(Who, "work_on", FJsonDoc::array({Site})))}));
	}
	inline FRemote Publish(const Strata::Server::FHeaders& Who, st_id Page, const char* Note, int Based)
	{
		return Ask(Who, "publish", FJsonDoc::array({Page, Note, Based}));
	}
	inline FJsonDoc WorkOn(const Strata::Server::FHeaders& Who, st_id Page)
	{
		return FJsonDoc::parse(Ask(Who, "work_on", FJsonDoc::array({Page})).Body.at("result").get<std::string>());
	}
	// A page drawn for the editor, with what all pages share as published, or as `Shared` says.
	inline FRemote Draw(const Strata::Server::FHeaders& Who, const FJsonDoc& Page, const FJsonDoc& Content, const FJsonDoc& Shared = nullptr)
	{
		return AskAs(Who, "POST", "/api/website/draw", {{"page", Page}, {"content", Content}, {"site", Shared}});
	}

	// Two users with the editor's role on top of their own, and one who is a user and no more.
	struct FWebsiteWorld : FLoginWorld
	{
		st_id Home = 0, Site = 0; // the first page, and what all pages share
		Strata::Server::FHeaders Writer{}, Second{}, Reader{};

		FWebsiteWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "thide", "website"})
		{
			AsSystem([&](Strata::FEnv& Env)
			{
				const st_id Editor = Env.Ref("website.group_website_editor").Id();
				const st_id User = Env.Ref("base.group_user").Id();
				Strata::Base::Write(Env["res.users"].Browse({Sal, Eva}), Env.Vals({{"group_ids", Strata::FValue::Ids(&Editor, 1, ST_IDS_ADD)}}));
				Strata::Base::Write(Env["res.users"].Browse({Nia}), Env.Vals({{"group_ids", Strata::FValue::Ids(&User, 1, ST_IDS_ADD)}}));
				Home = Strata::Base::Search(Env["website.page"], Strata::FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Home"}}).Id();
				Site = Strata::Base::Search(Env["website"], Strata::FDomain()).Id();
				Env.Commit();
			});
			Writer = MustLogIn("sal", SalPw);
			Second = MustLogIn("eva", EvaPw);
			Reader = MustLogIn("nia", NiaPw);
		}
		FWebsiteWorld(const FWebsiteWorld&) = delete;
		FWebsiteWorld& operator=(const FWebsiteWorld&) = delete;
		FWebsiteWorld(FWebsiteWorld&&) = delete;
		FWebsiteWorld& operator=(FWebsiteWorld&&) = delete;
		~FWebsiteWorld() = default;

		// Publishes this content for the page as the writer, on top of version `Based`.
		void Release(st_id Page, const FJsonDoc& Content, int Based) const
		{
			CHECK_EQ(Keep(Writer, Page, Content, Based).Status, 200);
			CHECK_EQ(Publish(Writer, Page, "", Based).Status, 200);
		}
		// The same for what all pages share.
		void Share(const FJsonDoc& Shared, int Based) const
		{
			CHECK_EQ(KeepShared(Writer, Site, Shared, Based).Error(), std::string());
			CHECK_EQ(AskShared(Writer, "publish", FJsonDoc::array({Site, "", Based})).Status, 200);
		}
		// What all pages share, as an editor finds it.
		[[nodiscard]] FJsonDoc Shared() const
		{
			return FJsonDoc::parse(AskShared(Writer, "work_on", FJsonDoc::array({Site})).Body.at("result").get<std::string>()).at("content");
		}
		// The page as the editor is drawn it.
		std::string Drawn(const FJsonDoc& Content, const FJsonDoc& With = nullptr) const
		{
			const FRemote Answer = Draw(Writer, Home, Content, With);
			CHECK_EQ(Answer.Error(), std::string());
			return Answer.Status == 200 ? Answer.Body["html"].get<std::string>() : std::string();
		}
	};

	// A page with a few items, which the tests change at one place.
	inline FJsonDoc GoodContent()
	{
		return ParseJson(R"({"sections": [{"id": "s1", "background": "art:hills", "room": "large", "items": [
			{"id": "i1", "type": "title", "col": 1, "span": 12, "row": 2, "rows": 1, "hide_on": "", "text": [{"t": "Good morning"}], "size": "big", "align": "left"},
			{"id": "i2", "type": "words", "col": 1, "span": 6, "row": 3, "rows": 2, "hide_on": "phone", "text": [{"t": "one\ntwo", "b": true, "i": false, "to": "/site/more"}], "align": "middle"},
			{"id": "i3", "type": "button", "col": 7, "span": 2, "row": 1, "rows": 1, "hide_on": "", "label": "Go on", "to": "#s1", "style": "line"},
			{"id": "i4", "type": "picture", "col": 5, "span": 2, "row": 1, "rows": 4, "hide_on": "", "art": "bike", "alt": "A bicycle", "shape": "round"},
			{"id": "i5", "type": "card", "col": 9, "span": 4, "row": 1, "rows": 6, "hide_on": "", "title": "Cargo", "text": [], "art": "", "to": "", "fill": "main"}]}]})");
	}
	// The same with something else at one place.
	inline FJsonDoc Changed(const std::string& Place, const FJsonDoc& Value)
	{
		FJsonDoc Out = GoodContent();
		Out[FJsonDoc::json_pointer(Place)] = Value;
		return Out;
	}

	// A page of these pieces, one below the other, each as wide as the page; what a piece says of its place counts.
	inline FJsonDoc PageOf(const FJsonDoc& Pieces, const FJsonDoc& Section = FJsonDoc::object())
	{
		FJsonDoc Out{{"id", "s1"}, {"background", "ground"}, {"items", FJsonDoc::array()}};
		Out.update(Section);
		for (const FJsonDoc& Piece : Pieces)
		{
			const size_t Nth = Out["items"].size() + 1;
			FJsonDoc Item{{"id", "p" + std::to_string(Nth)}, {"col", 1}, {"span", 12}, {"row", Nth}, {"rows", 1}};
			Item.update(Piece);
			Out["items"].push_back(Item);
		}
		FJsonDoc Page = FJsonDoc::object();
		Page["sections"] = FJsonDoc::array({Out});
		return Page;
	}
	// A page whose one item is a title of these runs.
	inline FJsonDoc Saying(const FJsonDoc& Runs)
	{
		return PageOf(FJsonDoc::array({{{"type", "title"}, {"text", Runs}}}));
	}

	// A piece of every kind, each saying all it can.
	inline FJsonDoc EveryPiece()
	{
		return ParseJson(R"([
			{"type": "title", "text": [{"t": "Our workshop"}], "size": "mid", "align": "middle"},
			{"type": "words", "text": [{"t": "Plain, "}, {"t": "bold", "b": true}, {"t": " and "}, {"t": "both", "b": true, "i": true, "to": "https://example.com/"}], "align": "right"},
			{"type": "button", "label": "Go", "to": "/site/more", "style": "spark", "align": "middle"},
			{"type": "picture", "art": "bike", "alt": "A bicycle", "shape": "arch", "hover": "tilt", "to": "", "below": "Built here", "large": true},
			{"type": "card", "title": "Cargo", "text": [{"t": "Carries a sofa."}], "art": "cargo", "icon": "heart", "mark": "1", "to": "/site/cargo", "fill": "soft"},
			{"type": "ticks", "list": [{"title": "Light"}, {"title": "Quiet"}], "icon": "star"},
			{"type": "number", "value": 1200, "before": "over ", "after": "+", "title": "bikes mended", "align": "middle"},
			{"type": "bars", "list": [{"title": "Repairs", "share": 70}]},
			{"type": "quote", "text": [{"t": "Rides like new."}], "who": "A rider", "art": "kids"},
			{"type": "price", "title": "Yearly care", "price": "90", "per": "a year", "list": [{"title": "Two services"}], "best": true, "label": "Choose", "to": "#s1"},
			{"type": "pairs", "heading": "Opening hours", "list": [{"title": "Tuesday", "value": "9 to 18"}]},
			{"type": "table", "list": [{"cells": ["Bike", "Lights"]}, {"cells": ["City", "+"]}, {"cells": ["Child", "-"]}]},
			{"type": "questions", "list": [{"title": "How long?", "text": "Two days.\nOften one."}]},
			{"type": "years", "list": [{"title": "1987", "text": "The first frame."}]},
			{"type": "tabs", "list": [{"title": "Rent", "text": "By the day."}, {"title": "Buy", "text": "For good."}]},
			{"type": "slides", "list": [{"art": "hills", "alt": "Hills", "title": "Out there", "to": "/site/rides"}], "moves": true},
			{"type": "wall", "list": [{"art": "parts", "alt": "Parts", "title": "Spares", "to": ""}], "large": true},
			{"type": "compare", "art": "bike", "art2": "cargo", "alt": "Before and after"},
			{"type": "film", "from": "youtube", "film": "abc_DEF-123", "title": "How a frame is made", "art": "workshop"},
			{"type": "map", "place": "Mill Lane 1, Fernhill", "art": ""},
			{"type": "countdown", "until": "2027-02-28 18:00", "over": "It has begun."},
			{"type": "line", "style": "wave"},
			{"type": "social", "list": [{"site": "Mastodon", "to": "https://example.com/@bikes"}], "align": "right"},
			{"type": "share", "list": [{"way": "email"}]},
			{"type": "badge", "title": "New", "fill": "spark", "align": "middle"},
			{"type": "running", "title": "Open on Sundays in May"},
			{"type": "contents", "heading": "On this page"},
			{"type": "form", "name": "Repairs", "label": "Send it", "thanks": "Soon.", "to": "", "list": [
				{"title": "Bike", "kind": "line", "hint": "Its make"}, {"title": "Story", "kind": "long"}, {"title": "Name", "kind": "name"}, {"title": "Mail", "kind": "email"},
				{"title": "Phone", "kind": "phone"}, {"title": "Gears", "kind": "number"}, {"title": "Day", "kind": "date"}, {"title": "Size", "kind": "one", "choices": "Small"},
				{"title": "Extras", "kind": "many", "choices": "Bell", "hint": "Any"}, {"title": "Agreed", "kind": "yes", "hint": "Please"}]}])");
	}
	// The piece of that kind.
	inline FJsonDoc PieceOf(const char* Type)
	{
		for (const FJsonDoc& Piece : EveryPiece())
		{
			if (Piece["type"] == Type)
			{
				return Piece;
			}
		}
		return {};
	}
} // namespace WebsiteTests
