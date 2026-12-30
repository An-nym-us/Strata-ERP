// What leads to pages that are to go, and taking them out of the menu (Removal.h).
#include "Removal.h"

#include "Brought.h"
#include "Content.h"
#include "Languages.h"
#include "Page.h"
#include "PageDrawing.h"
#include "Strata/Model.h"

#include <Strata/Base.h>
#include <studio/Documents.h>
#include <studio/FieldKinds.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;
using Studio::FDocument;
using Website::MemberOf;
using Website::TextIn;

namespace
{
	constexpr size_t MostPlaces = 30;     // lines that say what leads there
	constexpr size_t LongestInNote = 200; // characters of the names in the history

	constexpr TMethod<std::string_view(int64_t)> TurnName{"_turn_name"}, WorkOn{"work_on"};
	constexpr TMethod<std::string_view(int64_t, std::string_view, int64_t, std::string_view)> KeepDraft{"keep_draft"};
	constexpr TMethod<int64_t(int64_t, std::string_view, int64_t)> Publish{"publish"};

	// Pages that are to go, by every address that leads to them: where they stand and where they once stood, in each language.
	// Where an app has a page of its own, that one answers once they are gone, and the address goes on leading somewhere.
	class FGoing
	{
	public:
		explicit FGoing(const FRecordset& Pages)
		{
			std::vector<std::string> Paths;
			for (const FRecordset& Page : Pages)
			{
				Paths.emplace_back(Page.Get("path").AsStr());
			}
			for (const FRecordset&& Old : Base::Search(Pages.Env()["website.forward"], FDomain{{.Field = "page_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Pages)}}))
			{
				Paths.emplace_back(Old.Get("path").AsStr());
			}
			const FDocument Site = Website::PublishedSite(Pages.Env());
			std::vector<Website::FLanguage> Languages = Website::LanguagesOf(Site);
			Languages.emplace_back(); // addresses of the first one say none
			Website::FKindsAsked Kinds(Pages.Env());
			for (const std::string& Path : Paths)
			{
				// speed: asks every app once for each address
				if (Website::PageBrought(Pages.Env(), Website::AskedOf(Pages.Env(), Site, {.Language = {}, .Path = Path}, {}), Kinds))
				{
					continue;
				}
				for (const Website::FLanguage& One : Languages)
				{
					Addresses.insert(Website::AddressOf({.Language = One.Code, .Path = Path}));
				}
			}
		}

		// Whether a link leads to one of them, whatever part of it is meant.
		[[nodiscard]] bool AreLedToBy(std::string_view Link) const
		{
			Link = Link.substr(0, Link.find_first_of("?#"));
			Link.remove_suffix(Link.ends_with('/') ? 1U : 0U);
			return Addresses.contains(Link);
		}
		// Whether something in a page, or in a part of it, does.
		[[nodiscard]] bool AreLedToFrom(const FDocument& Document) const
		{
			return std::ranges::any_of(Website::LinksOf(Document), [&](const std::string& Link)
			{ return AreLedToBy(Link); });
		}

	private:
		std::set<std::string, std::less<>> Addresses{};
	};

	// The menu without the entries that lead to pages that go, and what those are called. An entry that opens to others leads
	// nowhere itself, and goes once none of them is left.
	struct FMenuLeft
	{
		FDocument Menu = FDocument::array();
		std::vector<std::string> Gone{};
	};
	FMenuLeft MenuWithout(const FDocument& Menu, const FGoing& Going)
	{
		FMenuLeft Out;
		const auto Goes = [&](const FDocument& One)
		{
			const bool bGoes = Going.AreLedToBy(TextIn(MemberOf(One, "to")));
			if (bGoes)
			{
				Out.Gone.emplace_back(TextIn(MemberOf(One, "title")));
			}
			return bGoes;
		};
		for (FDocument Entry : Menu)
		{
			if (MemberOf(Entry, "list").empty())
			{
				if (!Goes(Entry))
				{
					Out.Menu.push_back(std::move(Entry));
				}
				continue;
			}
			FDocument Left = FDocument::array();
			for (const FDocument& One : Entry["list"])
			{
				if (!Goes(One))
				{
					Left.push_back(One);
				}
			}
			if (!Left.empty())
			{
				Entry["list"] = std::move(Left);
				Out.Menu.push_back(std::move(Entry));
			}
		}
		return Out;
	}
	FDocument WithoutEntries(FDocument Site, const FGoing& Going)
	{
		Site["menu"] = MenuWithout(MemberOf(Site, "menu"), Going).Menu;
		return Site;
	}

	// The caller's own drafts of a model of versions.
	FRecordset OwnDrafts(const FEnv& Env, std::string_view Versions)
	{
		return Base::Search(Env[Versions], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}, {.Field = "author_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Env.Uid())}});
	}

	// What leads to pages that go, in words for people, each once.
	struct FPlaces
	{
		std::vector<std::string> Said{};
		bool bInMenu = false;

		void Add(std::string Place)
		{
			if (std::ranges::find(Said, Place) == Said.end())
			{
				Said.push_back(std::move(Place));
			}
		}
		// What every page shares.
		void AddShared(const FDocument& Site, const FGoing& Going)
		{
			for (const std::string& Title : MenuWithout(MemberOf(Site, "menu"), Going).Gone)
			{
				Add(FLocText::Format(LOCTEXT("LedFromMenu", "\"{0}\" in the menu"), Title));
				bInMenu = true;
			}
			const FDocument& Header = MemberOf(Site, "header");
			const std::string_view Button = TextIn(MemberOf(Header, "label"));
			if (!Button.empty() && Going.AreLedToBy(TextIn(MemberOf(Header, "to"))))
			{
				Add(FLocText::Format(LOCTEXT("LedFromButton", "The button \"{0}\" beside the menu"), Button));
			}
			const FDocument& Notice = MemberOf(Site, "notice");
			if (!TextIn(MemberOf(Notice, "title")).empty() && Going.AreLedToBy(TextIn(MemberOf(Notice, "to"))))
			{
				Add(LOCTEXT("LedFromNotice", "The notice above every page").ToString());
			}
			if (Going.AreLedToFrom(MemberOf(Site, "footer")))
			{
				Add(LOCTEXT("LedFromFooter", "The footer of every page").ToString());
			}
		}
		// A page that holds this, or a draft of it does.
		void AddPage(const FRecordset& Page, std::string_view Content, const FGoing& Going)
		{
			if (Going.AreLedToFrom(Studio::Parsed(Content)))
			{
				Add(FLocText::Format(LOCTEXT("LedFromPage", "The page \"{0}\""), Page.Get("name").AsStr()));
			}
		}
		// Each in a line of its own.
		[[nodiscard]] std::string InLines() const
		{
			std::string Out;
			for (size_t Nth = 0; Nth < std::min(Said.size(), MostPlaces); ++Nth)
			{
				Out += (Nth == 0 ? "" : "\n") + Said.at(Nth);
			}
			return Said.size() > MostPlaces ? Out + "\n" + FLocText::Format(LOCTEXT("LedFromMore", "And {0} more"), Said.size() - MostPlaces) : Out;
		}
	};

	// As visitors find it, and in what the caller works on.
	FPlaces PlacesThatLeadTo(const FRecordset& Pages)
	{
		const FEnv Env = Pages.Env();
		const FGoing Going(Pages);
		FPlaces Out;
		if (Going.AreLedToBy(Website::AddressOf({})))
		{
			Out.Add(LOCTEXT("LedFromFront", "The address of the website itself, and the name at the top of every page: this is the front page. Until another page is made the front page, visitors find none there.").ToString());
		}
		Out.AddShared(Website::PublishedSite(Env), Going);
		for (const FRecordset&& Draft : OwnDrafts(Env, "website.version"))
		{
			Out.AddShared(Studio::Parsed(Draft.Get("content").AsStr()), Going);
		}
		// speed: reads every page there is, once for each question
		for (const FRecordset&& Page : Base::Search(Env["website.page"], FDomain{{.Field = "id", .OperatorCode = ST_NOT_IN, .Value = FValue::Ids(Pages)}}))
		{
			Out.AddPage(Page, Page.Get("content").AsStr(), Going);
		}
		const std::vector<st_id> Leaving = Pages.Ids();
		for (const FRecordset&& Draft : OwnDrafts(Env, "website.page.version"))
		{
			const FRecordset Page = Draft.Related("page_id");
			if (std::ranges::find(Leaving, Page.Id()) == Leaving.end())
			{
				Out.AddPage(Page, Draft.Get("content").AsStr(), Going);
			}
		}
		return Out;
	}

	// Takes the entries that lead to these pages out of the menu everybody sees, as publishing it does, so that the history
	// tells it; and out of the caller's own draft, which stays a draft.
	void TakeOutOfMenu(const FRecordset& Pages, std::string_view Names)
	{
		const FEnv Env = Pages.Env();
		const FGoing Going(Pages);
		const FRecordset Versions = Env["website.version"];
		const int64_t Site = Base::Search(Env["website"], FDomain().OrderBy("id").Limit(1)).Id();
		Env.LockKey(Versions.Call(TurnName, Site)); // before the draft is read, as keeping it does
		const FDocument Work = Studio::Parsed(Versions.Call(WorkOn, Site));
		const int64_t Before = Work.at("published").get<int64_t>();
		const FDocument& Content = Work.at("content");
		const FDocument& Draft = Work.at("draft");
		std::string Mark(TextIn(Draft.is_null() ? Work.at("state") : Draft.at("mark")));
		const auto Keep = [&](const FDocument& Kept, int64_t Based)
		{
			// untested (always so): nobody else changes the draft while the lock is held; were it so, it must not be lost
			if (Versions.Call(KeepDraft, Site, Kept.dump(), Based, Mark).empty())
			{
				throw FError(LOCTEXT("DraftChanged", "What all pages share was changed just now. Try again."));
			}
		};
		int64_t Now = Before;
		if (const FDocument Left = WithoutEntries(Content, Going); Left != Content)
		{
			Keep(Left, Before);
			const std::string Note = FLocText::Format(LOCTEXT("MenuNote", "Taken out of the menu, as the page was deleted: {0}"), Studio::FirstCharacters(Names, LongestInNote));
			Now = Versions.Call(Publish, Site, Note, Before);
			Mark = TextIn(Work.at("state")); // what was the draft is published
		}
		if (Draft.is_null())
		{
			return;
		}
		if (const FDocument Left = WithoutEntries(Draft.at("content"), Going); Now != Before || Left != Draft.at("content"))
		{
			const int64_t Based = Draft.at("based_on").get<int64_t>();
			Keep(Left, Based == Before ? Now : Based);
		}
	}

	// "Rides, Our people"
	std::string NamesOf(const FRecordset& Pages)
	{
		std::string Out;
		for (const FRecordset& Page : Pages)
		{
			Out.append(Out.empty() ? "" : ", ").append(Page.Get("name").AsStr());
		}
		return Out;
	}
} // namespace

FVals FWebsitePage::AskRemoval_Implementation()
{
	Website::RequireEditorRole(Env());
	CheckAccess(EPerm::Unlink);
	const FPlaces Places = PlacesThatLeadTo(*this);
	const FEnv System = Env().Sudo();
	// access: made as the system, as only the server says what is asked; it holds what an editor of the website reads
	const st_id Asked = Base::Create(System["website.removal"], System.Vals({{"page_ids", FValue::Ids(*this)}, {"led_from", Places.InLines()}, {"is_in_menu", Places.bInMenu}})).Id();
	const std::string Title = Ids().size() == 1 ? FLocText::Format(LOCTEXT("DeletePage", "Delete \"{0}\"?"), Get("name").AsStr()) : FLocText::Format(LOCTEXT("DeletePages", "Delete {0} pages?"), Ids().size());
	return Env().Vals({{"type", "ir.actions.act_window"}, {"name", Env().Hold(Title)}, {"res_model", "website.removal"}, {"view_mode", "form"}, {"target", "new"}, {"res_id", Asked}});
}

std::string FWebsiteRemoval::DeletePages_Implementation()
{
	Website::RequireEditorRole(Env());
	const FRecordset Pages = Related("page_ids").Exists();
	if (Pages.IsEmpty())
	{
		return LOCTEXT("PagesGone", "Nothing was deleted: somebody else had done it already.").ToString();
	}
	const std::string Names = NamesOf(Pages);
	if (Get("leaves_menu").AsBool())
	{
		TakeOutOfMenu(Pages, Names);
	}
	Base::Unlink(Pages);
	return FLocText::Format(LOCTEXT("PagesDeleted", "Deleted: {0}"), Names);
}

#undef LOCTEXT_NAMESPACE
