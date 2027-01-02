// Arranging the ERP's screens (Screen.h): checking changes, showing them before they are published, and keeping what was published
// fitting while apps come and go. The layer itself is in Layer.h, what comes after it in After.cpp, what needs a thing in Needs.h.
#include "Apps.h"
#include "Buttons.h"
#include "Changes.h"
#include "Checks.h"
#include "CopiedDocuments.h"
#include "Dashboard.h"
#include "Filters.h"
#include "KeptRoles.h"
#include "KeptThings.h"
#include "Layer.h"
#include "Needs.h"
#include "OwnActions.h"
#include "Paper.h"
#include "Screen.h"
#include "ScreenFields.h"
#include "ScreenRules.h"
#include "ScreenWords.h"
#include "Strata/Model.h"
#include "WhoMay.h"
#include "Windows.h"
#include "studio/Documents.h"

#include <Strata/Base.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr size_t MostTriesAsked = 200; // of a screen, for one request
	constexpr const char* NoticeKind = "studio";
	constexpr const char* TellingAction = "studio.ir_cron_tell_of_screens"; // the scheduled action that tells (data/ir_cron_data.xml)
	constexpr std::string_view ScreensTurn = "arranging studio.screen";     // kept by whoever arranges a screen or fits them (FEnv::LockKey)

	// The XML of a view, for every role together, as it would be with this layer; nothing of it stays. What comes after Studio's
	// changes is put aside: the places they name are counted without it. `View`: under Sudo.
	std::string TriedLayer(const FRecordset& View, const std::string& Layer, std::string (*Read)(const FRecordset&))
	{
		std::string Arch;
		Studio::OnlyTry(View.Env(), [&]
		{
			Studio::PutAside(Studio::LaterViews(View));
			Studio::PutLayer(View, Layer);
			Arch = Read(View);
		});
		return Arch;
	}

	// Refuses the first field filters ask for that the records cannot be searched by, and the first condition of a part of a document
	// or of a screen they cannot be asked. `Env`: whoever arranges, or the system, for what hangs on whose rights they are
	// (RequireLimits). `View`: under Sudo.
	void RequireConditions(const FEnv& Env, const FRecordset& View, const Studio::FDocument& Changes)
	{
		const std::string Model = Studio::TextIn(View, "model");
		const FRecordset Records = View.Env()[Model];
		if (Studio::IsPaper(View))
		{
			Studio::RequirePrintRules(Records, Changes);
			return;
		}
		Studio::RequireSearches(Records, Changes, [&]
		{ return TriedLayer(View, "", Studio::WholeScreen); });
		Studio::RequireScreenRules(Records, Changes);
		Studio::RequireLimits(Env, Records, Changes);
	}

	// How a screen is written with other changes, for KeptThings.h and Buttons.h.
	Studio::FLook LookOf(const FRecordset& View)
	{
		return [View](const Studio::FDocument& Tried)
		{ return TriedLayer(View, Studio::LayerOf(Tried, Studio::TextIn(View, "type")), Studio::WholeWithRoles); };
	}

	// The same as Studio's changes leave it, refused where a button or a part of a document stands in the wrong place. `ForNone`: the
	// layer where there are no changes.
	std::string TriedLook(const FRecordset& View, const Studio::FDocument& Changes, const std::string& ForNone = "")
	{
		std::string Arch = TriedLayer(View, Changes.empty() ? ForNone : Studio::LayerOf(Changes, Studio::TextIn(View, "type")), Studio::WholeScreen);
		if (Studio::IsPaper(View))
		{
			const std::string Model = Studio::TextIn(View, "model");
			const std::string Shipped = TriedLayer(View, "", Studio::WholeScreen);
			Studio::RequirePrinted(View.Env()[Model], Shipped, Arch);
		}
		Studio::RequireButtonPlaces(Arch, Changes);
		if (!Studio::LooksOutOfPlace(LookOf(View), Changes).empty())
		{
			Studio::RefuseChange();
		}
		return Arch;
	}

	// The XML of a document as people have it now, empty where it does not open.
	std::string PaperNow(const FRecordset& View)
	{
		try
		{
			return Studio::WholeScreen(View);
		}
		catch (const FError&)
		{
			return "";
		}
	}

	// Refuses a printed document that whoever arranges may not have so: what only the whole of it tells. `Env`: theirs. `View`: under Sudo.
	void RequirePaper(const FEnv& Env, const FRecordset& View, const Studio::FDocument& Changes)
	{
		if (!Studio::IsOffered(Changes) && View.Get("key").AsStr() != Studio::DocumentKey)
		{
			Studio::RefuseChange(); // an app's always stands in the Print menu
		}
		const std::string Model = Studio::TextIn(View, "model");
		const std::string Layer = Studio::LayerOf(Changes, Studio::TextIn(View, "type"));
		const auto Look = [&]
		{ return TriedLayer(View, Layer, Studio::WholeScreen); };
		const std::string Arch = Studio::WithLinkedFields(Look, Layer);
		// What people have already was put there by somebody who may see it, and is let be for who may not: each reader gets their own.
		// access: asked as whoever arranges, never as the system
		Studio::RequireLinkedFields(Env[Model], {TriedLayer(View, "", Studio::WholeScreen), PaperNow(View)}, Arch);
		// Whether each part stands where it is printed: after the fields, as what it says names them.
		TriedLook(View, Changes);
		if (std::ranges::any_of(Changes, Studio::SaysWords)) // untested (always so): it only spares writing the document once more
		{
			Studio::RequireRolesInWords(LookOf(View), Changes);
		}
	}

	// Whether the screen can be shown with these changes. Without any it is tried with a layer that changes nothing: only
	// putting one on makes the engine look the whole screen over.
	// review: any error counts as "does not fit": whether a clash in the database or one that passes is told apart
	bool Fits(const FRecordset& View, const Studio::FDocument& Changes)
	{
		try
		{
			RequireConditions(View.Env(), View, Changes);
			Studio::RequireButtons(View.Env(), View, Changes); // whether all is there, never whose rights
			TriedLook(View, Changes, "<data/>");
			return true;
		}
		catch (const FError&)
		{
			return false;
		}
	}

	// Whether the buttons among these changes are ones whoever `Env` works for may make.
	bool AreButtonsAllowed(const FEnv& Env, const FRecordset& View, const Studio::FDocument& Changes)
	{
		try
		{
			Studio::RequireButtons(Env, View, Changes);
			return true;
		}
		catch (const FError&)
		{
			return false;
		}
	}

	// Finds those of a list of changes that have a place on a screen.
	class FFitting
	{
	public:
		// `MostTries`: how often the screen may be tried; what is undecided after that is left out.
		FFitting(const FRecordset& InView, const Studio::FDocument& InChanges, size_t MostTries)
			: View(InView), Changes(InChanges), TriesLeft(MostTries), Fitted(InChanges.size())
		{
			Add(0, Changes.size());
		}
		FFitting(const FFitting&) = delete;
		FFitting& operator=(const FFitting&) = delete;
		FFitting(FFitting&&) = delete;
		FFitting& operator=(FFitting&&) = delete;
		~FFitting() = default;
		[[nodiscard]] const Studio::FDocument& Kept() const noexcept
		{
			return Fitting;
		}
		// Which of the changes those are.
		[[nodiscard]] const std::vector<bool>& HavePlace() const noexcept
		{
			return Fitted;
		}
		[[nodiscard]] bool IsUndecided() const noexcept
		{
			return bUndecided;
		}
		// How often the screen might still have been tried.
		[[nodiscard]] size_t StillAllowed() const noexcept
		{
			return TriesLeft;
		}

	private:
		const FRecordset& View;
		const Studio::FDocument& Changes;
		size_t TriesLeft;
		bool bUndecided = false; // there were not tries enough for all
		Studio::FDocument Fitting = Studio::FDocument::array();
		std::vector<bool> Fitted;

		// Those from `First` up to `End` that fit after the ones kept so far: all at once where they do, else half by half.
		void Add(size_t First, size_t End)
		{
			if (TriesLeft == 0)
			{
				bUndecided = bUndecided || End > First;
				return;
			}
			--TriesLeft;
			Studio::FDocument Together = Fitting;
			Together.insert(Together.end(), Changes.begin() + NumberAs<std::ptrdiff_t>(First), Changes.begin() + NumberAs<std::ptrdiff_t>(End));
			if (Fits(View, Together))
			{
				Fitting = std::move(Together);
				std::fill(Fitted.begin() + NumberAs<std::ptrdiff_t>(First), Fitted.begin() + NumberAs<std::ptrdiff_t>(End), true);
			}
			else if (End - First > 1)
			{
				Together = nullptr; // untested: what differs is how much is held, once for each half within a half, while they are tried
				const size_t Middle = First + ((End - First) / 2);
				Add(First, Middle);
				Add(Middle, End);
			}
		}
	};

	// The view an extension changes, through every one between; the view itself where it is none. Empty for a layer and in a circle.
	FRecordset ChangedBy(FRecordset View)
	{
		for (int Step = 0; Step < Studio::MostInherited && View.Get("key").AsStr() != Studio::LayerKey; ++Step)
		{
			const FRecordset Above = View.Related("inherit_id");
			if (Above.IsEmpty() || !Cast<FIrUiView>(View).IsExtension())
			{
				return View;
			}
			View = Above;
		}
		return View.Browse({});
	}

	// Whether the view is one of these, or is made out of one, however many are between.
	bool IsMadeOf(FRecordset View, const FRecordset& Views)
	{
		for (int Step = 0; Step < Studio::MostInherited && !View.IsEmpty(); ++Step)
		{
			if ((View - Views).IsEmpty())
			{
				return true;
			}
			View = View.Related("inherit_id");
		}
		return false;
	}

	// All screens somebody has arranged, or has a draft for, each after those it is made out of: it is drawn with their layers. It is
	// asked to fit them: until that is saved nobody keeps a draft or publishes, who would not know of the app's change yet.
	std::vector<FRecordset> AllArranged(const FEnv& System)
	{
		System.LockKey(ScreensTurn);
		FRecordset Views = System["ir.ui.view"];
		for (const FRecordset&& Version : Base::Search(System["studio.screen"], {{.Field = "state", .OperatorCode = ST_NE, .Value = "past"}}))
		{
			Views = Views | Version.Related("view_id");
		}
		std::vector<FRecordset> Out;
		for (const FRecordset&& View : Views)
		{
			Out.push_back(View);
		}
		std::ranges::stable_sort(Out, {}, Studio::StepsBelow);
		return Out;
	}

	// The arranged screens that change with these views.
	FRecordset ArrangedOf(const FRecordset& Views)
	{
		const FEnv System = Views.Env().Sudo();
		FRecordset Changed = System["ir.ui.view"];
		FRecordset Arranged = System["ir.ui.view"];
		for (const FRecordset&& View : Views.Sudo())
		{
			Changed = Changed | ChangedBy(View);
		}
		if (!Changed.IsEmpty()) // untested (always so): no screen is made of none; it only spares the search
		{
			for (const FRecordset& Screen : AllArranged(System))
			{
				Arranged = IsMadeOf(Screen, Changed) ? Arranged | Screen : Arranged;
			}
		}
		return Arranged;
	}

	// What the changes of a screen come to while not all of them have a place.
	struct FFittedChanges
	{
		Studio::FDocument Changes = Studio::FDocument::array(); // those that have one, and the roles of what is gone on all that it kept from people
		Studio::FDocument Lost = Studio::FDocument::array();    // those that have none
	};

	// `MostTries`: as FFitting's, each of the two times.
	FFittedChanges FittedChanges(const FRecordset& View, const Studio::FDocument& Changes, size_t MostTries = std::numeric_limits<size_t>::max())
	{
		const FFitting First(View, Changes, std::min(MostTries, 2 * Changes.size()));
		FFittedChanges Out;
		for (size_t At = 0; At < Changes.size(); ++At)
		{
			if (!First.HavePlace().at(At))
			{
				Out.Lost.push_back(Changes.at(At));
			}
		}
		Out.Changes = Studio::WithRolesOfLost(Changes, First.HavePlace());
		if (Out.Changes == First.Kept())
		{
			return Out;
		}
		const FFitting Second(View, Out.Changes, std::min(MostTries, 2 * Out.Changes.size()));
		if (Second.IsUndecided())
		{
			throw FError(LOCTEXT("TooMuchLost", "So much of what was arranged has no place on this screen any more that Studio cannot tell whether all that is kept to a role would stay hidden. Nothing was changed."));
		}
		Out.Changes = Second.Kept();
		return Out;
	}

	// Whether a change names a smart button of the engine's, or hides one of these (by their links) from everybody.
	bool IsCountingOrHidden(const Studio::FDocument& Change, const std::vector<std::string>& Linked)
	{
		if (Studio::TextOf(Change, "do") != "set" || Studio::TextOf(Change, "attribute") != "invisible" || Studio::TextOf(Change, "value") != "1")
		{
			return Studio::IsCounting(Change);
		}
		const Studio::FDocument What = Studio::PlaceOf(Change, "what");
		return Studio::TextOf(What, "tag") == "button" && std::ranges::find(Linked, Studio::TextOf(What, "name")) != Linked.end();
	}

	// What a person is to look at, in words, empty for nothing: what is kept because it is new, and what of the changes has no place.
	// What keeps something by a number alone is not counted among that: it is remembered, and kept wherever it stands (KeptThings.h).
	// A button whose document is gone is told by itself. `View`: under Sudo.
	// review: nothing is told of a smart button of the engine's that was hidden and went with its records: it is hidden again with them
	std::string ToLookAt(const FRecordset& View, const Studio::FDocument& Changes, const std::vector<std::string>& Unsure, Studio::FDocument Lost)
	{
		const std::vector<std::string> Linked = Studio::LinkedNames(Changes);
		std::erase_if(Lost.get_ref<Studio::FDocument::array_t&>(), [&](const Studio::FDocument& Change)
		{ return Studio::AnyKeptByNumber(Studio::FDocument::array({Change})) || IsCountingOrHidden(Change, Linked); });
		std::string Words;
		if (!Unsure.empty())
		{
			Words = FLocText::Format(LOCTEXT("KeptToBeSafe", "An app changed this screen after something on it was kept to some roles, and Studio cannot tell for sure what that is now. To be safe, whoever does not have those roles does not see this either: {0}. Look whether that is right, and publish the screen again."), Studio::Listed(Unsure));
		}
		const std::array<std::pair<std::string_view, FLocText>, 2> Nowhere{{
			{"prints", LOCTEXT("PrintsNothing", "{0}: what it prints is not there.")},
			{"letter", LOCTEXT("WritesNothing", "{0}: the text or the document of its letter is not there.")},
		}};
		for (const auto& [Does, Told] : Nowhere)
		{
			std::vector<std::string> Named;
			for (const std::string& Name : Studio::LeadingNowhere(View, Lost, Does))
			{
				Named.push_back(Studio::TakeLostButton(Changes, Name, Lost));
			}
			Words += Named.empty() ? "" : (Words.empty() ? "" : " ") + FLocText::Format(Told, Studio::Listed(Named));
		}
		if (!Lost.empty())
		{
			Words += (Words.empty() ? "" : " ") + FLocText::Format(LOCTEXT("SomeLost", "This screen has changed since it was arranged in Studio, for example because an app was updated or removed. What was arranged there of this has no place on it any more: {0}. If that was meant to be, there is nothing to do. It comes back by itself with what it was about, unless somebody publishes the screen before. If something is missing now, arrange it in Studio again and publish the screen."), Studio::Listed(Studio::PartsInWords(Changes, Lost)));
		}
		return Words;
	}

	// What a person is told of things that are closed, as the role they were hidden from is not that one any more; empty for none.
	std::string ClosedInWords(const FEnv& System, const Studio::FDocument& Changes)
	{
		const Studio::FDocument Closed = Studio::ClosedIn(System, Changes);
		return Closed.empty() ? std::string() : FLocText::Format(LOCTEXT("HiddenClosed", "To be safe only administrators see this now: {0}. It was hidden from a role that is not there any more, or that is there again as a new one. Look in Studio, under Who sees it, whom it is to be hidden from, and publish the screen again."), Studio::Listed(Studio::PartsInWords(Changes, Closed)));
	}

	// What is remembered of what stood on the screen when a version was kept (KeptThings.h); null for nothing.
	Studio::FDocument ThingsOf(const FRecordset& Version)
	{
		return Version.Get("things").IsNull() ? Studio::FDocument() : Studio::Parsed(Version.Get("things").AsStr());
	}

	// What a version comes to, as Studio::Standing gives it, and what is to be remembered of its screen from now on.
	struct FStands
	{
		Studio::FDocument Now;
		Studio::FDocument Things;
	};

	// What a version of a screen comes to on the screen as it is now: those of its changes that have a place, with all that was kept
	// from people kept from them. `View`: under Sudo. `MostTries`: as FittedChanges'. `bSettled`: as FStanding's.
	FStands StandingOn(const FRecordset& View, const FRecordset& Version, size_t MostTries = std::numeric_limits<size_t>::max(), bool bSettled = false)
	{
		const Studio::FDocument Changes = Studio::Parsed(Version.Get("content").AsStr());
		size_t TriesLeft = MostTries; // for all moves together
		const Studio::FFoundMoves Found = Studio::WithMovesFound(LookOf(View), Changes, ThingsOf(Version), [&](const Studio::FDocument& Some)
		{
			const size_t Most = std::min(TriesLeft, 2 * Some.size());
			const FFitting Fitting(View, Some, Most);
			TriesLeft -= Most - Fitting.StillAllowed();
			return Fitting.IsUndecided() ? Studio::FDocument() : Fitting.Kept();
		});
		FFittedChanges Fitted = FittedChanges(View, Found.Changes, MostTries);
		Fitted.Lost.insert(Fitted.Lost.end(), Found.Lost.begin(), Found.Lost.end());
		const std::string Kind = Studio::TextIn(View, "type");
		const bool bAll = Fitted.Changes == Found.Changes && Found.Lost.empty();
		Studio::FSafeChanges Safe = Studio::WithThingsKept(LookOf(View), {.Kind = Kind, .Changes = std::move(Fitted.Changes), .Lost = std::move(Fitted.Lost), .Things = ThingsOf(Version), .bAll = bAll, .bSettled = bSettled});
		// What was said of a button is on that one again, which an app may have put elsewhere.
		const Studio::FDocument Elsewhere = Studio::LooksOutOfPlace(LookOf(View), Safe.Changes);
		std::erase_if(Safe.Changes.get_ref<Studio::FDocument::array_t&>(), [&](const Studio::FDocument& Change)
		{ return std::ranges::find(Elsewhere, Change) != Elsewhere.end(); });
		Safe.Lost.insert(Safe.Lost.end(), Elsewhere.begin(), Elsewhere.end());
		std::string Unsure = ToLookAt(View, Changes, Safe.Unsure, std::move(Safe.Lost));
		const std::string Closed = ClosedInWords(View.Env(), Safe.Changes);
		Unsure += (Unsure.empty() || Closed.empty() ? "" : " ") + Closed;
		return {.Now = {{"content", Safe.Changes}, {"unsure", Unsure}}, .Things = std::move(Safe.Things)};
	}

	// By what a notice about a screen is known.
	std::string NoticeKey(const FRecordset& View)
	{
		return "ir.ui.view," + std::to_string(View.Id());
	}
	// What was told of a screen; none, or one.
	FRecordset NoticesOf(const FRecordset& View)
	{
		return Base::Search(View.Env()["ir.notice"], {{.Field = "kind", .OperatorCode = ST_EQ, .Value = NoticeKind}, {.Field = "key", .OperatorCode = ST_EQ, .Value = NoticeKey(View)}});
	}

	// Tells the operator what is to be looked at on a screen, once; nothing where `Words` is empty, and what was told is taken back.
	void TellOfScreen(const FRecordset& View, const std::string& Words)
	{
		const FRecordset Known = NoticesOf(View);
		const std::string Text = Words.empty() ? Words : Studio::ScreenInWords(View) + ": " + Words;
		if (Words.empty())
		{
			Base::Unlink(Known);
		}
		else if (Known.IsEmpty() || Known.Get("name").AsStr() != Text) // the same is not told again, whether or not somebody saw to it
		{
			Base::Unlink(Known);
			Cast<FIrNotice>(Base::Create(Known.Browse({}), View.Env().Vals({{"kind", NoticeKind}, {"key", NoticeKey(View)}, {"name", Text}}))).TellOperator();
		}
	}

	// Has what is told of the screens looked at once all that is being done now is saved. While apps are updated a part can be
	// without a place for a moment, until the next view is written: nobody is to hear of that.
	void TellAfterwards(const FEnv& System)
	{
		const FRecordset Action = System.Ref(TellingAction, false);
		if (!Action.IsEmpty() && Base::Search(System["ir.cron.trigger"], {{.Field = "cron_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Action.Id())}}).IsEmpty()) // untested (without the search): it only runs once for all who ask
		{
			Base::RunAt(Action, Now());
		}
	}

	// Writes the layer of a screen where it is not what these changes come to, and what its buttons open: an app may have changed
	// its window also where the layer stays.
	void FitLayer(const FRecordset& View, const Studio::FDocument& Changes)
	{
		const std::string Wanted = Studio::WithRolesNow(View.Env(), Studio::LayerOf(Changes, Studio::TextIn(View, "type"), Studio::WriteActions(View, Changes)));
		const FRecordset Layer = Studio::LayersOn(View);
		if (Layer.IsEmpty() ? !Wanted.empty() : Wanted != Layer.Get("arch_db").AsStr() || !Layer.Get("layer").AsBool())
		{
			Studio::PutLayer(View, Wanted);
		}
	}

	// Whether an app put something into a kept part after this version was kept, which is forgotten when it goes (KeptThings.h).
	bool HasMoreSince(const Studio::FDocument& Things)
	{
		return Things.contains("since");
	}

	// Whether a version is what people have, with a button that gets a letter ready: its text may be deleted where Studio is not asked.
	bool IsOutWithLetters(const FRecordset& Version)
	{
		return Version.Get("state").AsStr() == "published" && std::ranges::any_of(Studio::ButtonsIn(Studio::Parsed(Version.Get("content").AsStr())), [](const Studio::FButton& Button)
		{ return Button.Does == "letter"; });
	}

	// Brings what is known of a version, and the layer of one that is published, up to the screen as it is now. `bSettled`: by the
	// scheduled action, once all is saved.
	void FitVersion(const FRecordset& View, const FRecordset& Version, bool bSettled = false)
	{
		const FStands Stands = StandingOn(View, Version, std::numeric_limits<size_t>::max(), bSettled);
		const Studio::FDocument& Now = Stands.Now;
		const std::string Unsure = Now["unsure"].get<std::string>();
		const std::string Text = Now.dump();
		const bool bAsItWas = Unsure.empty() && Now["content"] == Studio::Parsed(Version.Get("content").AsStr());
		if (bAsItWas ? !Version.Get("stands_now").IsNull() : Version.Get("stands_now").IsNull() || Studio::Parsed(Version.Get("stands_now").AsStr()) != Now)
		{
			Base::Write(Version, View.Env().Vals({{"stands_now", bAsItWas ? FValue() : FValue(Text)}}));
		}
		if (Stands.Things != ThingsOf(Version))
		{
			const std::string Things = Stands.Things.dump();
			Base::Write(Version, View.Env().Vals({{"things", Things}}));
		}
		const bool bPublished = Version.Get("state").AsStr() == "published";
		if (bPublished)
		{
			FitLayer(View, Now["content"]);
		}
		if (!bSettled && (HasMoreSince(Stands.Things) || (bPublished && (!Unsure.empty() || !NoticesOf(View).IsEmpty()))))
		{
			TellAfterwards(View.Env());
		}
	}

	// The drafts of a screen and what is published of it.
	FRecordset VersionsInUse(const FRecordset& View)
	{
		return Base::Search(View.Env()["studio.screen"], {{.Field = "view_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(View.Id())}, {.Field = "state", .OperatorCode = ST_NE, .Value = "past"}});
	}

	// The XML of a screen with the draft somebody has of it; empty where they have none, or where it does not open with that.
	std::string DraftedBy(const FRecordset& View, st_id Author)
	{
		const FRecordset Draft = VersionsInUse(View).Filtered([&](const FRecordset& Version)
		{ return Version.Get("state").AsStr() == "draft" && Version.Related("author_id").Ids() == std::vector<st_id>{Author}; });
		try
		{
			return Draft.IsEmpty() ? std::string() : LookOf(View)(Studio::Parsed(Draft[0].Get("content").AsStr()));
		}
		catch (const FError&)
		{
			return "";
		}
	}

	// The screens with a button that prints one of these views, in what is published or in somebody's draft.
	FRecordset PrintingOneOf(const FRecordset& Views)
	{
		const FRecordset Papers = Views.Sudo().Filtered(Studio::IsPaper); // access: OnUnlink asked for the right to delete them; nothing of the screens is told
		FRecordset Out = Papers.Browse({});
		if (Papers.IsEmpty()) // untested (always so): no button prints none; it only spares the search
		{
			return Out;
		}
		for (const FRecordset& Screen : AllArranged(Papers.Env()))
		{
			for (const FRecordset&& Version : VersionsInUse(Screen))
			{
				Out = Studio::PrintsOneOf(Studio::Parsed(Version.Get("content").AsStr()), Papers) ? Out | Screen : Out;
			}
		}
		return Out;
	}

	// Reads each of these screens' drafts and what is published anew, in the transaction of the app's change, and writes the layer
	// where it is not what that comes to: less when an app went or changed, and all of it again when that app is back. What was
	// remembered when a version was kept stays, so that it can be asked again; what came into a kept part since is added. A screen that
	// is itself at fault keeps all until it is not.
	void FitLayers(const FRecordset& Screens)
	{
		if (Screens.IsEmpty()) // untested (always so): it only spares reading what is arranged
		{
			return;
		}
		for (const FRecordset& View : AllArranged(Screens.Env().Sudo()))
		{
			if ((View - Screens).IsEmpty() && !View.Exists().IsEmpty() && Fits(View, Studio::FDocument::array()))
			{
				for (const FRecordset&& Version : VersionsInUse(View))
				{
					FitVersion(View, Version);
				}
			}
		}
	}

	// The roles that names which somebody gave say: an export makes such a name ("__export__"). Those of the apps change only while an app
	// does, after which every screen is fitted (FStudioModule). `Names`: under Sudo.
	std::set<int64_t> RolesSaid(const FRecordset& Names)
	{
		std::set<int64_t> Out;
		for (const FRecordset&& Named : Names.Exists())
		{
			if (Studio::TextIn(Named, "model") == "res.groups" && Studio::TextIn(Named, "module").starts_with("__"))
			{
				Out.insert(Named.Get("res_id").AsInt());
			}
		}
		return Out;
	}
} // namespace

std::string_view FStudioScreen::ThingField_Implementation() noexcept(false)
{
	return "view_id";
}

void FStudioScreen::RequireEditor_Implementation(int64_t View)
{
	Studio::RequireSettings(Env());
	const FRecordset Found = ScreenCalled(View).Exists();
	if (Found.IsEmpty() || Cast<FIrUiView>(Found).IsExtension())
	{
		throw FMissingError(LOCTEXT("NoScreen", "This screen is not there."));
	}
	Env()["ir.ui.view"].Browse({View}).CheckAccess(EPerm::Write);
}

void FStudioScreen::CheckContent_Implementation(int64_t View, std::string_view Changes)
{
	const Studio::FDocument Read = Studio::Parsed(Changes);
	const FRecordset Screen = ScreenCalled(View);
	Studio::LayerOf(Read, Studio::TextIn(Screen, "type"));
	if (const std::string Missing = Studio::MissingRole(Screen, LookOf(Screen), Read); !Missing.empty())
	{
		Studio::RequireRoles(Env(), {Missing});
	}
	Studio::RequireHideable(Screen, Read);
	RequireConditions(Env(), Screen, Read);
	Studio::RequireButtons(Env(), Screen, Read);
	if (Studio::IsPaper(Screen))
	{
		RequirePaper(Env(), Screen, Read);
	}
}

void FStudioScreen::PutInPlace_Implementation(int64_t View, std::string_view Changes)
{
	const FRecordset Screen = ScreenCalled(View);
	const Studio::FDocument Read = Studio::Parsed(Changes);
	Studio::RequireWords(Read);
	if (!Studio::ButtonsIn(Read).empty() || !Studio::LinkedNames(Read).empty() || Studio::SayLooks(Read)) // untested (always so): it only spares trying the screen once more
	{
		TriedLook(Screen, Read); // refuses a button in the wrong place; not after the layer is on, as a later view may move it
	}
	Studio::RefuseWhatStops(Screen, Read);
	if (const bool bOffered = Studio::IsOffered(Read); Screen.Get("key").AsStr() == Studio::DocumentKey && Screen.Get("active").AsBool() != bOffered)
	{ // before the layer is on: a view that is written is fitted to the version before this one
		Base::Write(Screen, Screen.Env().Vals({{"active", bOffered}}));
	}
	Studio::PutLayer(Screen, Studio::WithRolesNow(Screen.Env(), Studio::LayerOf(Read, Studio::TextIn(Screen, "type"), Studio::WriteActions(Screen, Read))));
	if (Studio::ClosedIn(Screen.Env(), Read).empty()) // what stays closed is not told twice
	{
		TellOfScreen(Screen, ""); // whoever publishes has looked
	}
	FitLayers(ArrangedOf(Screen) - Screen); // a screen made out of this one may have been arranged with what is gone now
}

bool FStudioScreen::Ships_Implementation(int64_t /*unused*/) noexcept(false)
{
	return true;
}

// One for all screens: whoever changes an app's view cannot know yet which of them somebody is about to begin a draft for.
std::string FStudioScreen::TurnName_Implementation(int64_t /*unused*/)
{
	return std::string(ScreensTurn);
}

void FStudioScreen::FitAnew_Implementation(int64_t View, int64_t Version)
{
	const FRecordset Screen = ScreenCalled(View);
	const FRecordset Kept = Env().Sudo()["studio.screen"].Browse({Version});
	// A screen that is at fault itself refuses what is published, and so does one where a change of this draft has no place: whoever
	// publishes is told, and the draft stays whole. Not where the draft remembers what it keeps from people: all of it had a place when
	// it was kept, so an app took that since, and what was kept is found again only here.
	if (Fits(Screen, Studio::FDocument::array()) && (!Kept.Get("things").IsNull() || Fits(Screen, Studio::Standing(Kept)["content"])))
	{
		FitVersion(Screen, Kept);
	}
}

std::string FStudioScreen::StateOfThing_Implementation(int64_t View)
{
	try
	{
		return Sha256Hex(LookOf(ScreenCalled(View))(Studio::FDocument::array()));
	}
	catch (const FError&)
	{
		return "none"; // it does not open
	}
}

void FStudioScreen::RememberState_Implementation(int64_t View, int64_t Version)
{
	const FRecordset Screen = ScreenCalled(View);
	const FRecordset Kept = Env().Sudo()["studio.screen"].Browse({Version});
	const FRecordset Before = Base::Search(Kept, FDomain{{.Field = "view_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(View)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}, {.Field = "id", .OperatorCode = ST_NE, .Value = Version}}.OrderBy("number desc").Limit(1));
	const Studio::FDocument Changes = Studio::Parsed(Kept.Get("content").AsStr());
	Studio::FDocument Known;
	try
	{
		Known = Studio::ThingsOn(LookOf(Screen), Changes, Before.IsEmpty() ? Studio::FDocument() : ThingsOf(Before));
		// Where nothing is kept from anybody, a change that has no place already is no app's doing: publishing it is refused (FitAnew).
		if (!Known.is_null() && Known["kept"].empty() && Known["gone"].empty() && !Fits(Screen, Changes))
		{
			Known = nullptr;
		}
	}
	catch (const FError&)
	{
		if (Studio::AnyKeptByNumber(Changes))
		{
			throw; // nobody could tell later what that was
		}
	}
	const std::string Text = Known.dump();
	Base::Write(Kept, Env().Vals({{"things", Known.is_null() ? FValue() : FValue(Text)}, {"stands_now", FValue()}}));
}

std::string FStudioScreen::AsItStands_Implementation(int64_t View, int64_t Version)
{
	const FRecordset Kept = Env().Sudo()["studio.screen"].Browse({Version});
	if (Kept.Get("state").AsStr() == "past")
	{
		return StandingOn(ScreenCalled(View), Kept, MostTriesAsked).Now.dump();
	}
	return Studio::Standing(Kept).dump(); // FitLayers keeps it up to date
}

Studio::FDocument Studio::Standing(const FRecordset& Version)
{
	return Version.Get("stands_now").IsNull() ? FDocument{{"content", Parsed(Version.Get("content").AsStr())}, {"unsure", ""}} : Parsed(Version.Get("stands_now").AsStr());
}

// It runs without anybody's language, so the same is always said in the same words, whoever changed the screen. One that is at
// fault itself keeps what was told of it, as it keeps its layer.
void FStudioScreen::TellOfScreens_Implementation()
{
	for (const FRecordset& View : AllArranged(Env()))
	{
		if (!Fits(View, Studio::FDocument::array()))
		{
			continue;
		}
		for (const FRecordset&& Version : VersionsInUse(View))
		{
			// No other: a draft with a change that had no place when it was kept stays whole.
			if (HasMoreSince(ThingsOf(Version)) || IsOutWithLetters(Version))
			{
				FitVersion(View, Version, true);
			}
			if (Version.Get("state").AsStr() == "published")
			{
				const bool bAny = !Studio::Standing(Version)["unsure"].get<std::string>().empty();
				TellOfScreen(View, bAny ? StandingOn(View, Version).Now["unsure"].get<std::string>() : std::string());
			}
		}
	}
}

void Studio::TakeScreensTurn(const FEnv& System)
{
	System.LockKey(ScreensTurn);
}

// Strictly, unlike FitLayers: nothing that goes wrong here is passed over, and the role or its name stays with it. Also a screen that is at
// fault itself is written, as it stood: it would show the thing once it is mended.
void Studio::FitHidden(const FEnv& System, const std::set<int64_t>& Roles)
{
	for (const FRecordset& View : AllArranged(System))
	{
		for (const FRecordset&& Version : VersionsInUse(View))
		{
			const FDocument Stands = Standing(Version)["content"];
			if (!IsHiddenFrom(Stands, Roles))
			{
				continue;
			}
			if (Fits(View, FDocument::array()))
			{
				FitVersion(View, Version);
			}
			else if (TextIn(Version, "state") == "published")
			{
				FitLayer(View, Stands);
			}
		}
	}
}

void Studio::DropNotices(const FEnv& Env)
{
	Base::Unlink(Base::Search(Env.Sudo()["ir.notice"], {{.Field = "kind", .OperatorCode = ST_EQ, .Value = NoticeKind}}));
}

Studio::FDocument FStudioScreen::ReadChanges(int64_t View, std::string_view Changes)
{
	RequireEditor(View);
	Studio::FDocument Read = Studio::Received(Changes);
	CheckContent(View, Changes);
	return Read;
}

FRecordset FStudioScreen::ScreenCalled(int64_t View)
{
	return Env().Sudo()["ir.ui.view"].Browse({View});
}

std::string FStudioScreen::Look_Implementation(int64_t View, std::string_view Changes)
{
	const Studio::FDocument Read = ReadChanges(View, Changes);
	return TriedLook(ScreenCalled(View), Read);
}

std::string FStudioScreen::Openable_Implementation(int64_t View)
{
	RequireEditor(View);
	return Studio::OpenableFrom(Env(), ScreenCalled(View)).dump();
}

std::string FStudioScreen::ButtonChoices_Implementation(int64_t View)
{
	RequireEditor(View);
	const FRecordset Screen = ScreenCalled(View);
	const bool bForm = Studio::TextIn(Screen, "type") == "form";
	const Studio::FDocument Linked = bForm ? Studio::LinkedFrom(Env(), Screen, TriedLayer(Screen, "", Studio::WholeScreen)) : Studio::FDocument::array();
	const bool bBox = bForm && Studio::HasBox(LookOf(Screen)(Studio::FDocument::array()));
	const std::string WhyNot = Studio::WhyNoLetter(Screen, DraftedBy(Screen, Env().Uid()));
	const Studio::FDocument Choices{{"documents", Studio::PrintableFrom(Env(), Screen)}, {"texts", Studio::TextsFor(Env(), Screen)}, {"letters", WhyNot}, {"linked", Linked}, {"box", bBox}};
	return Choices.dump();
}

std::string FStudioScreen::FiltersAtStart_Implementation(int64_t View)
{
	RequireEditor(View);
	const FRecordset Screen = ScreenCalled(View);
	return (Studio::TextIn(Screen, "type") == "search" ? Studio::StartingFilters(Env(), Screen) : Studio::FDocument::array()).dump();
}

std::string FStudioScreen::NeededBy_Implementation(int64_t View, std::string_view Changes)
{
	const Studio::FDocument Read = ReadChanges(View, Changes);
	return Studio::NeedsOf(Env(), ScreenCalled(View), Read).dump();
}

std::string FStudioScreen::WhoMay_Implementation(int64_t View)
{
	RequireEditor(View);
	return Studio::RightsOn(Env().Sudo(), Studio::TextIn(ScreenCalled(View), "model")).dump(); // access: RequireEditor, just above: only administrators of the settings, who see the same of every role there
}

std::string FStudioScreen::Fitting_Implementation(int64_t View, std::string_view Changes)
{
	RequireEditor(View);
	const Studio::FDocument Read = Studio::Received(Changes);
	const FRecordset Screen = ScreenCalled(View);
	Studio::LayerOf(Read, Studio::TextIn(Screen, "type")); // refuses what is no list of changes at all
	Studio::FDocument Allowed = Studio::FDocument::array();
	std::ranges::copy_if(Read, std::back_inserter(Allowed), [&](const Studio::FDocument& Change)
	{ return AreButtonsAllowed(Env(), Screen, Studio::FDocument::array({Change})); });
	return Studio::WithRolesThere(Screen, LookOf(Screen), FittedChanges(Screen, Allowed, MostTriesAsked).Changes).dump();
}

std::string FStudioScreen::Roles_Implementation()
{
	Studio::RequireSettings(Env());
	const FEnv System = Env().Sudo();
	const std::map<st_id, std::string> Never = Studio::NotToHideFrom(System);
	Studio::FDocument Out = Studio::FDocument::array();
	for (const FRecordset&& Named : Base::Search(System["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "res.groups"}}.OrderBy("module, name")))
	{
		const FRecordset Role = System["res.groups"].Browse({Named.Get("res_id").AsInt()}).Exists();
		if (!Role.IsEmpty())
		{
			const auto Found = Never.find(Role.Id());
			const std::string Why = Found == Never.end() ? std::string() : Found->second;
			Out.push_back({{"key", std::string(Named.Get("module").AsStr()) + "." + std::string(Named.Get("name").AsStr())}, {"name", std::string(Role.Get("full_name").AsStr())}, {"id", Role.Id()}, {"never", Why}});
		}
	}
	return Out.dump();
}

bool FStudioView::OnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink); // first: what follows is done as the system
	const FRecordset Arranged = (ArrangedOf(*this) | PrintingOneOf(*this)) - *this;
	const FRecordset Layers = Studio::LayersOn(*this) - *this; // what is taken away along with its screen is not taken away twice
	if (!Layers.IsEmpty())
	{
		Base::Unlink(Layers);
	}
	Studio::DropButtons(Studio::ButtonsOn(*this));
	for (const FRecordset&& Going : Sudo())
	{
		TellOfScreen(Going, "");
	}
	const bool bGone = Super();
	FitLayers(Arranged); // asked for before: what is gone is found by no name
	return bGone;
}

bool FStudioView::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	CheckAccess(EPerm::Write); // first: what follows is done as the system
	const bool bMayLeave = Vals.Has("inherit_id") || Vals.Has("mode");
	const FRecordset Left = bMayLeave ? ArrangedOf(*this) : Env().Sudo()["ir.ui.view"].Browse({}); // the screens it changes until now
	const bool bDone = Super(Vals);
	FitLayers(Left);
	return bDone;
}

void FStudioView::OnCheckXml_Implementation(FSuper Super)
{
	if (!Studio::IsOnlyTrying())
	{
		FitLayers(ArrangedOf(*this));
	}
	Super();
}

bool FStudioModule::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bDone = Super(Vals);
	if (Vals.Has("state"))
	{
		const FEnv System = Env().Sudo();
		Studio::FitCopies(System); // before the layers on them, which are tried on what the copies are now
		FRecordset Arranged = System["ir.ui.view"];
		for (const FRecordset& Screen : AllArranged(System))
		{
			Arranged = Arranged | Screen;
		}
		FitLayers(Arranged);
		Studio::FitApps(Base::Search(System["studio.app"], FDomain()));
		Studio::FitDashboards(Base::Search(System["studio.dashboard"], FDomain()));
		Studio::FitActions(System);
	}
	return bDone;
}

bool FStudioRoleName::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	CheckAccess(EPerm::Write); // first: what follows is done as the system
	const FEnv System = Env().Sudo();
	std::set<int64_t> Roles = RolesSaid(Sudo());
	if (!Roles.empty())
	{
		Studio::TakeScreensTurn(System);
	}
	const bool bDone = Super(Vals);
	Roles.merge(RolesSaid(Sudo()));
	if (!Roles.empty())
	{
		Studio::FitCopies(System, true);
		Studio::FitHidden(System, Roles);
	}
	return bDone;
}

// review: "!name" shows the thing to everybody once that name says nothing: the turn is taken before it goes, and what is hidden is closed
// before anybody can read it, in the same transaction
bool FStudioRoleName::OnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink); // first: what follows is done as the system
	const std::set<int64_t> Roles = RolesSaid(Sudo());
	if (Roles.empty())
	{
		return Super();
	}
	const FEnv System = Env().Sudo();
	Studio::TakeScreensTurn(System);
	const bool bGone = Super();
	Studio::FitCopies(System, true);
	Studio::FitHidden(System, Roles);
	return bGone;
}

#undef LOCTEXT_NAMESPACE
