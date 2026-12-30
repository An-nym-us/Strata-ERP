// Arranging the ERP's screens (Screen.h): checking changes, showing them before they are published, and the layer they make.
#include "Changes.h"
#include "KeptRoles.h"
#include "KeptThings.h"
#include "Screen.h"
#include "Strata/Model.h"
#include "studio/Documents.h"

#include <Strata/Base.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	// What a layer is found by. Layers come after every app's changes, by their number: an app that changes what was arranged
	// writes a layer of its own with a higher one.
	constexpr std::string_view LayerKey = "studio.layer";
	constexpr int64_t LayerPriority = 1000000;
	constexpr size_t MostTriesAsked = 200; // of a screen, for one request
	constexpr size_t MostNamed = 10;       // things a person is told of by name
	constexpr const char* NoticeKind = "studio";
	constexpr std::string_view ScreensTurn = "arranging studio.screen"; // kept by whoever arranges a screen or fits them (FEnv::LockKey)

	FRecordset LayersOn(const FRecordset& Views)
	{
		return Base::Search(Views.Env().Sudo()["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = LayerKey}, {.Field = "inherit_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Views)}}.WithArchived());
	}

	// Refuses the first change of its layer that has no place on the view (under Sudo): the engine leaves such a one out and says
	// nothing to whoever wrote it.
	void RequirePlaced(const FRecordset& View)
	{
		const FRecordset Layer = LayersOn(View);
		const FVals Whole = Base::WholeView(View.Env()[std::string(View.Get("model").AsStr())], View.Id(), "");
		for (const Studio::FDocument& Change : Studio::Parsed(Whole.Get("left_out").AsStr()))
		{
			if (Change["view"] == Layer.Id())
			{
				throw FError(Change["why"].get<std::string>());
			}
		}
	}

	// Puts the layer with this XML on the view (under Sudo), or takes it off when it is empty. As a layer (ir.ui.view, layer) it
	// may keep a part of the screen from more people than the app does, and shows it to nobody the app hides it from.
	void PutLayer(const FRecordset& View, const std::string& Arch)
	{
		const FRecordset Layer = LayersOn(View);
		const FEnv Env = View.Env();
		if (Arch.empty())
		{
			Base::Unlink(Layer);
			return;
		}
		if (Layer.IsEmpty())
		{
			Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "Studio: " + std::string(View.Get("name").AsStr())},
			                                          {"model", View.Get("model")},
			                                          {"type", View.Get("type")},
			                                          {"key", LayerKey},
			                                          {"mode", "extension"},
			                                          {"layer", true},
			                                          {"priority", LayerPriority},
			                                          {"inherit_id", FValue::Ref(View.Id())},
			                                          {"arch_db", Arch}}));
		}
		else
		{
			Base::Write(Layer, Env.Vals({{"arch_db", Arch}, {"active", true}, {"layer", true}}));
		}
		RequirePlaced(View);
	}

	// Screens are everybody's, and are arranged by those who look after the settings.
	void RequireSettings(const FEnv& Env)
	{
		if (!Env.HasGroup("base.group_system"))
		{
			throw FAccessError(LOCTEXT("OnlySettings", "Only a Settings administrator arranges screens."));
		}
	}

	// Refuses the first field new filters ask for that the records cannot be searched by: whoever pressed such a filter would
	// see an error in place of the list. `View`: under Sudo.
	void RequireSearchable(const FRecordset& View, const Studio::FDocument& Changes)
	{
		for (const std::string& Field : Studio::FieldsSearched(Changes))
		{
			try
			{
				Base::Search(View.Env()[std::string(View.Get("model").AsStr())], FDomain{{.Field = Field, .OperatorCode = ST_NE, .Value = FValue()}}.Limit(1));
			}
			catch (const FError&)
			{
				throw FError(FLocText::Format(LOCTEXT("NotSearched", "Nothing can be searched by '{0}'."), Field));
			}
		}
	}

	// Thrown to undo what was only tried, with what was to be seen.
	struct FOnlyTried : std::exception
	{
		std::string Arch;

		explicit FOnlyTried(std::string InArch) noexcept
			: Arch(std::move(InArch))
		{
		}
	};

	// A screen's XML as whoever arranges it is shown it: in their language, with every part of it, whoever each is for. Throws
	// where the screen does not open. `View`: under Sudo, which is what makes it whole.
	std::string WholeScreen(const FRecordset& View)
	{
		return std::string(Base::GetView(View.Env()[std::string(View.Get("model").AsStr())], View.Id(), "").Get("arch").AsStr());
	}

	// The same as it is written, with the roles its parts ask for.
	std::string WholeWithRoles(const FRecordset& View)
	{
		return std::string(Base::WholeView(View.Env()[std::string(View.Get("model").AsStr())], View.Id(), "").Get("arch").AsStr());
	}

	// The XML of a view, for every role together, as it would be with this layer; nothing of it stays. `View`: under Sudo.
	std::string TriedLook(const FRecordset& View, const std::string& Layer, std::string (*Read)(const FRecordset&) = WholeScreen)
	{
		std::string Arch;
		try
		{
			View.Env().Atomic([&]
			{
				PutLayer(View, Layer);
				throw FOnlyTried(Read(View));
			});
		}
		catch (const FOnlyTried& Tried)
		{
			Arch = Tried.Arch;
		}
		return Arch;
	}

	// Whether the screen can be shown with these changes. Without any it is tried with a layer that changes nothing: only
	// putting one on makes the engine look the whole screen over.
	// review: any error counts as "does not fit": whether a clash in the database or one that passes is told apart
	bool Fits(const FRecordset& View, const Studio::FDocument& Changes)
	{
		try
		{
			RequireSearchable(View, Changes);
			TriedLook(View, Changes.empty() ? "<data/>" : Studio::LayerOf(Changes));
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

	// The engine refuses views that inherit from each other in a circle after as many steps; until it has looked, they are there.
	constexpr int MostInherited = 50;

	// The view an extension changes, through every one between; the view itself where it is none. Empty for a layer and in a circle.
	FRecordset ChangedBy(FRecordset View)
	{
		for (int Step = 0; Step < MostInherited && View.Get("key").AsStr() != LayerKey; ++Step)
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
		for (int Step = 0; Step < MostInherited && !View.IsEmpty(); ++Step)
		{
			if ((View - Views).IsEmpty())
			{
				return true;
			}
			View = View.Related("inherit_id");
		}
		return false;
	}

	// How many views this one is made out of.
	int StepsBelow(FRecordset View)
	{
		int Out = 0;
		for (View = View.Related("inherit_id"); Out < MostInherited && !View.IsEmpty(); View = View.Related("inherit_id"))
		{
			++Out;
		}
		return Out;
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
		std::ranges::stable_sort(Out, {}, StepsBelow);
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

	// What is to be made of the changes of a screen while not all of them have a place: those that have one, and the roles of
	// what is gone on all that it kept from people. `MostTries`: as FFitting's, each of the two times.
	Studio::FDocument FittedChanges(const FRecordset& View, const Studio::FDocument& Changes, size_t MostTries = std::numeric_limits<size_t>::max())
	{
		const FFitting First(View, Changes, std::min(MostTries, 2 * Changes.size()));
		Studio::FDocument Fitted = Studio::WithRolesOfLost(Changes, First.HavePlace());
		if (Fitted == First.Kept())
		{
			return Fitted;
		}
		const FFitting Second(View, Fitted, std::min(MostTries, 2 * Fitted.size()));
		if (Second.IsUndecided())
		{
			throw FError(LOCTEXT("TooMuchLost", "So much of what was arranged has no place on this screen any more that Studio cannot tell whether all that is kept to a role would stay hidden. Nothing was changed."));
		}
		Fitted = Second.Kept();
		return Fitted;
	}

	// What a version of a screen comes to on the screen as it is now: those of its changes that have a place, with all that was kept
	// from people kept from them. `View`: under Sudo. `MostTries`: as FittedChanges'.
	Studio::FDocument StandingOn(const FRecordset& View, const FRecordset& Version, size_t MostTries = std::numeric_limits<size_t>::max())
	{
		const Studio::FDocument Changes = Studio::Parsed(Version.Get("content").AsStr());
		const Studio::FDocument Things = Version.Get("things").IsNull() ? Studio::FDocument() : Studio::Parsed(Version.Get("things").AsStr());
		const Studio::FDocument Fitting = FittedChanges(View, Changes, MostTries);
		const Studio::FSafeChanges Safe = Studio::WithThingsKept([&](const Studio::FDocument& Tried)
		{ return TriedLook(View, Studio::LayerOf(Tried), WholeWithRoles); },
		                                                         Fitting, Things, Fitting == Changes);
		std::string Named;
		for (size_t At = 0; At < std::min(Safe.Unsure.size(), MostNamed + 1); ++At)
		{
			Named += (At == 0 ? "" : ", ") + (At == MostNamed ? std::string("...") : Safe.Unsure.at(At));
		}
		std::string Words;
		if (!Named.empty())
		{
			Words = FLocText::Format(LOCTEXT("KeptToBeSafe", "An app changed this screen after something on it was kept to some roles, and Studio cannot tell for sure what that is now. To be safe, whoever does not have those roles does not see this either: {0}. Look whether that is right, and publish the screen again."), Named);
		}
		else if (Fitting != Changes || Safe.bWordsLost)
		{
			Words = LOCTEXT("SomeLost", "An app changed this screen, and some of what was arranged has no place on it any more. It comes back with what it was about, unless you publish the screen before.").ToString();
		}
		return {{"content", Safe.Changes}, {"unsure", Words}, {"told", !Named.empty()}};
	}

	// Tells the operator what is to be looked at on a screen, once; nothing where `Words` is empty, and what was told is taken back.
	void TellOfScreen(const FRecordset& View, const std::string& Words)
	{
		const FRecordset Notices = View.Env()["ir.notice"];
		const std::string Key = "ir.ui.view," + std::to_string(View.Id());
		const std::string Text = std::string(View.Get("name").AsStr()) + ": " + Words;
		const FRecordset Known = Base::Search(Notices, {{.Field = "kind", .OperatorCode = ST_EQ, .Value = NoticeKind}, {.Field = "key", .OperatorCode = ST_EQ, .Value = Key}});
		if (Words.empty())
		{
			Base::Unlink(Known);
		}
		else if (Known.IsEmpty() || Known.Get("name").AsStr() != Text) // the same is not told again, whether or not somebody saw to it
		{
			Base::Unlink(Known);
			Cast<FIrNotice>(Base::Create(Notices, View.Env().Vals({{"kind", NoticeKind}, {"key", Key}, {"name", Text}}))).TellOperator();
		}
	}

	void FitVersion(const FRecordset& View, const FRecordset& Version)
	{
		Studio::FDocument Now = StandingOn(View, Version);
		const bool bTold = Now["told"].get<bool>();
		Now.erase("told");
		const std::string Unsure = Now["unsure"].get<std::string>();
		const std::string Wanted = Studio::LayerOf(Now["content"]);
		const std::string Text = Now.dump();
		const bool bAsItWas = Unsure.empty() && Now["content"] == Studio::Parsed(Version.Get("content").AsStr());
		if (bAsItWas ? !Version.Get("stands_now").IsNull() : Version.Get("stands_now").IsNull() || Studio::Parsed(Version.Get("stands_now").AsStr()) != Now)
		{
			Base::Write(Version, View.Env().Vals({{"stands_now", bAsItWas ? FValue() : FValue(Text)}}));
		}
		if (Version.Get("state").AsStr() == "published")
		{
			const FRecordset Layer = LayersOn(View);
			if (Layer.IsEmpty() ? !Wanted.empty() : Wanted != Layer.Get("arch_db").AsStr() || !Layer.Get("layer").AsBool())
			{
				PutLayer(View, Wanted);
			}
			TellOfScreen(View, bTold ? Unsure : std::string());
		}
	}

	// Reads each of these screens' drafts and what is published anew, in the transaction of the app's change, and writes the layer
	// where it is not what that comes to: less when an app went or changed, and all of it again when that app is back. What was
	// remembered when a version was kept stays, so that it can be asked again. A screen that is itself at fault keeps all until it
	// is not.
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
				for (const FRecordset&& Version : Base::Search(View.Env()["studio.screen"], {{.Field = "view_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(View.Id())}, {.Field = "state", .OperatorCode = ST_NE, .Value = "past"}}))
				{
					FitVersion(View, Version);
				}
			}
		}
	}
} // namespace

std::string_view FStudioScreen::ThingField_Implementation() noexcept(false)
{
	return "view_id";
}

void FStudioScreen::RequireEditor_Implementation(int64_t View)
{
	RequireSettings(Env());
	const FRecordset Found = Env().Sudo()["ir.ui.view"].Browse({View}).Exists();
	if (Found.IsEmpty() || Cast<FIrUiView>(Found).IsExtension())
	{
		throw FMissingError(LOCTEXT("NoScreen", "This screen is not there."));
	}
	Env()["ir.ui.view"].Browse({View}).CheckAccess(EPerm::Write);
}

void FStudioScreen::CheckContent_Implementation(int64_t View, std::string_view Changes)
{
	const Studio::FDocument Read = Studio::Parsed(Changes);
	const FRecordset Screen = Env().Sudo()["ir.ui.view"].Browse({View});
	Studio::LayerOf(Read);
	if (const std::string Missing = Studio::MissingRole(Screen, Read); !Missing.empty())
	{
		throw FError(FLocText::Format(LOCTEXT("NoRole", "There is no role '{0}'."), Missing));
	}
	RequireSearchable(Screen, Read);
}

void FStudioScreen::PutInPlace_Implementation(int64_t View, std::string_view Changes)
{
	const FRecordset Screen = Env().Sudo()["ir.ui.view"].Browse({View});
	PutLayer(Screen, Studio::LayerOf(Studio::Parsed(Changes)));
	TellOfScreen(Screen, "");               // whoever publishes has looked
	FitLayers(ArrangedOf(Screen) - Screen); // a screen made out of this one may have been arranged with what is gone now
}

// One for all screens: whoever changes an app's view cannot know yet which of them somebody is about to begin a draft for.
std::string FStudioScreen::TurnName_Implementation(int64_t /*unused*/)
{
	return std::string(ScreensTurn);
}

void FStudioScreen::FitAnew_Implementation(int64_t View, int64_t Version)
{
	const FRecordset Screen = Env().Sudo()["ir.ui.view"].Browse({View});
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
	const FRecordset Screen = Env().Sudo()["ir.ui.view"].Browse({View});
	try
	{
		return Sha256Hex(TriedLook(Screen, "", WholeWithRoles));
	}
	catch (const FError&)
	{
		return "none"; // it does not open
	}
}

void FStudioScreen::RememberState_Implementation(int64_t View, int64_t Version)
{
	const FRecordset Screen = Env().Sudo()["ir.ui.view"].Browse({View});
	const FRecordset Kept = Env().Sudo()["studio.screen"].Browse({Version});
	const FRecordset Before = Base::Search(Kept, FDomain{{.Field = "view_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(View)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}, {.Field = "id", .OperatorCode = ST_NE, .Value = Version}}.OrderBy("number desc").Limit(1));
	const Studio::FDocument Changes = Studio::Parsed(Kept.Get("content").AsStr());
	const bool bKnown = !Before.IsEmpty() && !Before.Get("things").IsNull();
	Studio::FDocument Known;
	try
	{
		Known = Studio::ThingsOn([&](const Studio::FDocument& Tried)
		{ return TriedLook(Screen, Studio::LayerOf(Tried), WholeWithRoles); },
		                         Changes, bKnown ? Studio::Parsed(Before.Get("things").AsStr()) : Studio::FDocument());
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
		return StandingOn(Env().Sudo()["ir.ui.view"].Browse({View}), Kept, MostTriesAsked).dump();
	}
	return Studio::Standing(Kept).dump(); // FitLayers keeps it up to date
}

Studio::FDocument Studio::Standing(const FRecordset& Version)
{
	return Version.Get("stands_now").IsNull() ? FDocument{{"content", Parsed(Version.Get("content").AsStr())}, {"unsure", ""}} : Parsed(Version.Get("stands_now").AsStr());
}

void Studio::DropNotices(const FEnv& Env)
{
	Base::Unlink(Base::Search(Env.Sudo()["ir.notice"], {{.Field = "kind", .OperatorCode = ST_EQ, .Value = NoticeKind}}));
}

std::string FStudioScreen::Look_Implementation(int64_t View, std::string_view Changes)
{
	RequireEditor(View);
	const Studio::FDocument Read = Studio::Received(Changes);
	CheckContent(View, Changes);
	return TriedLook(Env().Sudo()["ir.ui.view"].Browse({View}), Studio::LayerOf(Read));
}

std::string FStudioScreen::Fitting_Implementation(int64_t View, std::string_view Changes)
{
	RequireEditor(View);
	const Studio::FDocument Read = Studio::Received(Changes);
	Studio::LayerOf(Read); // refuses what is no list of changes at all
	const FRecordset Screen = Env().Sudo()["ir.ui.view"].Browse({View});
	return Studio::WithRolesThere(Screen, FittedChanges(Screen, Read, MostTriesAsked)).dump();
}

std::string FStudioScreen::Roles_Implementation()
{
	RequireSettings(Env());
	const FEnv System = Env().Sudo();
	Studio::FDocument Out = Studio::FDocument::array();
	for (const FRecordset&& Named : Base::Search(System["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "res.groups"}}.OrderBy("module, name")))
	{
		const FRecordset Role = System["res.groups"].Browse({Named.Get("res_id").AsInt()}).Exists();
		if (!Role.IsEmpty())
		{
			Out.push_back({{"key", std::string(Named.Get("module").AsStr()) + "." + std::string(Named.Get("name").AsStr())}, {"name", std::string(Role.Get("full_name").AsStr())}});
		}
	}
	return Out.dump();
}

bool FStudioView::OnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink); // first: what follows is done as the system
	const FRecordset Arranged = ArrangedOf(*this) - *this;
	const FRecordset Layers = LayersOn(*this) - *this; // what is taken away along with its screen is not taken away twice
	if (!Layers.IsEmpty())
	{
		Base::Unlink(Layers);
	}
	for (const FRecordset&& Going : Sudo())
	{
		TellOfScreen(Going, "");
	}
	const bool bGone = Super();
	FitLayers(Arranged);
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
	FitLayers(ArrangedOf(*this));
	Super();
}

bool FStudioModule::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bDone = Super(Vals);
	if (Vals.Has("state"))
	{
		FRecordset Arranged = Env().Sudo()["ir.ui.view"];
		for (const FRecordset& Screen : AllArranged(Arranged.Env()))
		{
			Arranged = Arranged | Screen;
		}
		FitLayers(Arranged);
	}
	return bDone;
}

#undef LOCTEXT_NAMESPACE
