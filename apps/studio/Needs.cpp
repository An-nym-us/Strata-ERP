// Finding out who needs what is taken from a screen (Needs.h): the screen as the apps ship it is compared with the one these
// changes make, and so is every other screen that is made out of it.
#include "Changes.h"
#include "KeptRoles.h"
#include "Layer.h"
#include "Needs.h"
#include "ScreenFields.h"
#include "ScreenWords.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <optional>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr uint32_t MostScreens = 20; // made out of one, and others of its model, that are looked at

	// What a screen left out of itself, and its XML with the roles.
	struct FScreenState
	{
		std::string Arch;
		Studio::FDocument LeftOut;
	};

	// Nothing where the screen does not open: it is at fault itself, and tells nothing about these changes.
	std::optional<FScreenState> StateOf(const FRecordset& View)
	{
		std::optional<FScreenState> Out;
		try
		{
			View.Env().Atomic([&]
			{
				const FVals Whole = Base::WholeView(View.Env()[std::string(View.Get("model").AsStr())], View.Id(), "");
				Out = {std::string(Whole.Get("arch").AsStr()), Studio::Parsed(Whole.Get("left_out").AsStr())};
			});
		}
		catch (const FError&)
		{
			Out.reset();
		}
		return Out;
	}

	// The screens that are made out of this one, or out of a change of it.
	FRecordset MadeOf(const FRecordset& View)
	{
		FRecordset Out = View.Browse({}), Next = View, Seen = View;
		while (!Next.IsEmpty() && Out.Num() < MostScreens)
		{
			const FRecordset Found = Base::Search(View.Env()["ir.ui.view"], FDomain{{.Field = "inherit_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Next)}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}}.OrderBy("priority, id")) - Seen;
			for (const FRecordset&& One : Found)
			{
				Out = Cast<FIrUiView>(One).IsExtension() || Out.Num() == MostScreens ? Out : Out | One;
			}
			Seen = Seen | Found;
			Next = Found;
		}
		return Out;
	}

	// A screen before and after the changes.
	struct FCompared
	{
		std::vector<std::optional<FScreenState>> Before{}, After{}; // of the screen itself first, then of the others given
		std::string ShownBefore{}, ShownAfter{};                    // the screen itself as whoever asks reads it, in their language
		st_id Layer = 0;                                            // the number Studio's layer had while it was tried
	};

	// Puts the changes on and looks at the screen, and at `Others`, without them and with them. Studio's layer stays the same
	// view throughout: what has the same number as it and was made later comes after it both times.
	FCompared Compare(const FRecordset& View, const Studio::FDocument& Changes, const FRecordset& Others)
	{
		FCompared Out;
		const auto Look = [&](std::vector<std::optional<FScreenState>>& States)
		{
			States.push_back(StateOf(View));
			for (const FRecordset&& Other : Others)
			{
				States.push_back(StateOf(Other));
			}
		};
		Studio::OnlyTry(View.Env(), [&]
		{
			Studio::PutLayer(View, "<data/>");
			Out.Layer = Studio::LayersOn(View).Id();
			Look(Out.Before);
			Out.ShownBefore = Studio::WholeScreen(View);
			Studio::PutLayer(View, Studio::LayerOf(Changes, Studio::TextIn(View, "type")));
			Look(Out.After);
			Out.ShownAfter = Studio::WholeScreen(View);
		});
		return Out;
	}

	// What is in the second and not in the first.
	std::set<std::string> AddedTo(const std::set<std::string>& Was, const std::set<std::string>& Is)
	{
		std::set<std::string> Out;
		std::ranges::set_difference(Is, Was, std::inserter(Out, Out.end()));
		return Out;
	}

	// The roles that are asked for now at every place of a field, and were not asked for at any before: none where somebody who
	// had the field still has it. `bWanted`: which places count.
	Studio::FRoleLists RolesAdded(const Studio::FScreenField& Before, const Studio::FScreenField& After, bool Studio::FFieldPlace::* bWanted)
	{
		std::optional<Studio::FRoleLists> Fewest;
		for (const Studio::FFieldPlace& Was : Before.Places)
		{
			for (const Studio::FFieldPlace& Is : After.Places)
			{
				if (Was.*bWanted && Is.*bWanted)
				{
					const Studio::FRoleLists Added = AddedTo(Was.Roles, Is.Roles);
					Fewest = !Fewest || Added.size() < Fewest->size() ? Added : *Fewest;
				}
			}
		}
		return Fewest.value_or(Studio::FRoleLists());
	}

	// Whether a field that can still be filled in is now hidden or locked for records for which it was not, wherever those with
	// these roles can fill it in (RolesAdded).
	bool IsLessOften(const Studio::FScreenField& Before, const Studio::FScreenField& After, const Studio::FRoleLists& Roles)
	{
		return std::ranges::none_of(Before.Places, [&](const Studio::FFieldPlace& Was)
		{ return std::ranges::any_of(After.Places, [&](const Studio::FFieldPlace& Is)
		  { return Was.bFilled && Is.bFilled && AddedTo(Was.OnlyWhen, Is.OnlyWhen).empty() && AddedTo(Was.Roles, Is.Roles) == Roles; }); });
	}

	// Roles as people know them.
	Studio::FDocument NamesOf(const FEnv& Env, const Studio::FRoleLists& Lists)
	{
		Studio::FDocument Out = Studio::FDocument::array();
		for (const std::string& List : Lists)
		{
			for (size_t At = 0; At < List.size();)
			{
				const size_t End = std::min(List.find(',', At), List.size());
				const FRecordset Role = Env.Ref(List.substr(At, End - At), false);
				if (!Role.IsEmpty() && Role.Model() == "res.groups" && !Role.Exists().IsEmpty())
				{
					Out.push_back(std::string(Role.Get("full_name").AsStr()));
				}
				At = End + 1;
			}
		}
		return Out;
	}

	// The lists without those that hide something from a role, which go to `Hidden` by the role's name. What is closed is for the
	// administrators alone.
	Studio::FRoleLists WithoutHidden(const FEnv& Env, const Studio::FRoleLists& Lists, Studio::FDocument& Hidden)
	{
		Studio::FRoleLists Out;
		for (const std::string& List : Lists)
		{
			const std::optional<Studio::FNotRole> Role = Studio::NotRoleIn(List);
			const std::string Name = Role ? Studio::NameHiddenFrom(Env, *Role) : std::string();
			if (!Name.empty())
			{
				Hidden.push_back(Name);
			}
			else
			{
				Out.insert(Role ? std::string("base.group_system") : List);
			}
		}
		return Out;
	}

	// A field's own name, without that of the lines it is of.
	std::string NameIn(const std::string& Path)
	{
		return Path.substr(Path.rfind('/') + 1);
	}

	bool IsOfLines(const std::string& Path)
	{
		return HasPart(Path, '/');
	}

	bool Has(const Studio::FScreenField& Field, bool Studio::FFieldPlace::* bWanted)
	{
		return std::ranges::any_of(Field.Places, [&](const Studio::FFieldPlace& Place) noexcept
		{ return Place.*bWanted; });
	}

	// The fields of a screen, with the roles `Arch` has for them and the words of `Shown`: the XML with the roles is in no language.
	Studio::FScreenFields FieldsCalled(const FRecordset& Holder, const std::string& Arch, const std::string& Shown)
	{
		Studio::FScreenFields Out = Studio::FieldsOf(Holder, Arch), Read = Studio::FieldsOf(Holder, Shown);
		for (auto& [Path, Field] : Out)
		{
			const std::vector<Studio::FFieldPlace>& Called = Read[Path].Places;
			for (size_t At = 0; At < std::min(Field.Places.size(), Called.size()); ++At)
			{
				Field.Places[At].Label = Called[At].Label;
			}
		}
		return Out;
	}

	// One screen's fields before the changes and after, told apart by what happened to each.
	class FFieldsCompared
	{
	public:
		FFieldsCompared(const FRecordset& InView, const FCompared& States)
			: View(InView)
		{
			const FRecordset Holder = View.Env()[std::string(View.Get("model").AsStr())].Browse({});
			if (States.Before.front() && States.After.front()) // untested (always so): a screen that does not open was refused by PutLayer
			{
				Before = FieldsCalled(Holder, States.Before.front()->Arch, States.ShownBefore);
				After = FieldsCalled(Holder, States.After.front()->Arch, States.ShownAfter);
				MadeBefore = Studio::NewPlacesOf(Holder, States.Before.front()->Arch);
				MadeAfter = Studio::NewPlacesOf(Holder, States.After.front()->Arch);
			}
		}
		FFieldsCompared(const FFieldsCompared&) = delete;
		FFieldsCompared& operator=(const FFieldsCompared&) = delete;
		FFieldsCompared(FFieldsCompared&&) = delete;
		FFieldsCompared& operator=(FFieldsCompared&&) = delete;
		~FFieldsCompared() = default;

		// The fields without which nothing new can be saved, or perhaps not, where only some can fill them in now, or nobody can, or
		// not at all times. One the apps show to some roles alone is none of them: the others save without it already, so it is
		// filled in some other way.
		void AddRequired(Studio::FDocument& Needs) const
		{
			for (const auto& [Path, Was] : Before)
			{
				// Where nothing new is made any more, none is missing anything.
				if (HadByAll(Was) && MadeAfter.contains(LinesOf(Path)))
				{
					AddMissed(Path, Was, Needs);
				}
			}
			for (const auto& [Lines, Of] : MadeAfter)
			{
				if (!MadeBefore.contains(Lines) && (!Lines.empty() || View.Get("type").AsStr() == "list"))
				{
					AddNotInRows(Lines, Of, Needs);
				}
			}
		}

		// The screen's own fields that are called otherwise, with their new names.
		std::map<std::string, std::string> Renamed() const
		{
			std::map<std::string, std::string> Out;
			for (const auto& [Path, Was] : Before)
			{
				for (const Studio::FFieldPlace& Is : NowAt(Path).Places)
				{
					if (!IsOfLines(Path) && std::ranges::find(Was.Places, Is.Label, &Studio::FFieldPlace::Label) == Was.Places.end())
					{
						Out[Path] = Is.Label;
					}
				}
			}
			return Out;
		}

		// What other apps are told (FStudioNeed).
		std::string Asked() const
		{
			Studio::FDocument Gone = Studio::FDocument::array(), Kept = Gone, Called = Gone;
			for (const auto& [Path, Was] : Before)
			{
				const Studio::FScreenField& Is = NowAt(Path);
				if (!IsOfLines(Path) && Has(Was, &Studio::FFieldPlace::bShown))
				{
					if (!Has(Is, &Studio::FFieldPlace::bShown))
					{
						Gone.push_back(Path);
					}
					else if (!RolesAdded(Was, Is, &Studio::FFieldPlace::bShown).empty())
					{
						Kept.push_back(Path);
					}
				}
			}
			for (const auto& [Name, Label] : Renamed())
			{
				Called.push_back(Name);
			}
			return Studio::FDocument{{"view", View.Id()}, {"model", std::string(View.Get("model").AsStr())}, {"gone", Gone}, {"kept", Kept}, {"renamed", Called}}.dump();
		}

	private:
		const FRecordset& View;
		Studio::FScreenFields Before{}, After{};
		std::map<std::string, Studio::FFieldsOwner> MadeBefore{}, MadeAfter{}; // Studio::NewPlacesOf

		static const Studio::FScreenField& FieldIn(const Studio::FScreenFields& Fields, const std::string& Path)
		{
			static const Studio::FScreenField None;
			const auto Found = Fields.find(Path);
			return Found == Fields.end() ? None : Found->second;
		}
		const Studio::FScreenField& NowAt(const std::string& Path) const
		{
			return FieldIn(After, Path);
		}

		// The field whose lines a field is of, by its path; empty for one of the screen's own records.
		static std::string LinesOf(const std::string& Path)
		{
			const size_t Slash = Path.rfind('/');
			return Slash == std::string::npos ? std::string() : Path.substr(0, Slash);
		}

		static bool HadByAll(const Studio::FScreenField& Field)
		{
			return std::ranges::any_of(Field.Places, [](const Studio::FFieldPlace& Place) noexcept
			{ return Place.bFilled && Place.Roles.empty(); });
		}

		// Studio::HasToBeFilled of a field on the screen as it would be.
		bool HasToBeFilled(const Studio::FFieldsOwner& Of, const std::string& Path, bool bStays) const
		{
			const std::string Lines = LinesOf(Path);
			return Studio::HasToBeFilled(Of, NameIn(Path), bStays, [&](const std::string& Beside)
			{ return Has(NowAt(Studio::PathWithin(Lines, Beside)), &Studio::FFieldPlace::bFilled); });
		}

		Studio::FDocument NeedOf(const char* Why, const std::string& Path) const
		{
			const std::vector<Studio::FFieldPlace>& Stood = FieldIn(Before, Path).Places;
			return {{"why", Why}, {"field", Path}, {"label", Stood.empty() ? std::string() : Stood.front().Label}, {"app", Studio::AppOf(View)}, {"stops", false}};
		}

		// What is missed of a field that everybody could fill in before.
		void AddMissed(const std::string& Path, const Studio::FScreenField& Was, Studio::FDocument& Needs) const
		{
			using FPlace = Studio::FFieldPlace;
			const Studio::FScreenField& Is = NowAt(Path);
			const bool bGone = !Has(Is, &FPlace::bFilled);
			const Studio::FRoleLists Roles = RolesAdded(Was, Is, &FPlace::bFilled);
			if (bGone || !Roles.empty())
			{
				const bool bRequired = HasToBeFilled(Was.Of, Path, bGone && !Is.Places.empty());
				if (bRequired || Studio::IsAskedFor(Was, NameIn(Path)))
				{
					Studio::FDocument Need = NeedOf(bRequired ? "required" : "asked_for", Path);
					Studio::FDocument Hidden = Studio::FDocument::array();
					const Studio::FDocument Kept = NamesOf(View.Env(), WithoutHidden(View.Env(), Roles, Hidden));
					Need.update({{"roles", Kept}, {"stops", bRequired && bGone}});
					if (!Hidden.empty())
					{
						Need.update({{"not_roles", Hidden}});
					}
					Needs.push_back(std::move(Need));
				}
			}
			if (!bGone && IsLessOften(Was, Is, Roles) && HasToBeFilled(Was.Of, Path, true))
			{
				Needs.push_back(NeedOf("sometimes", Path));
			}
		}

		// What has to be filled in and cannot be in the rows that are typed in from now on.
		void AddNotInRows(const std::string& Lines, const Studio::FFieldsOwner& Of, Studio::FDocument& Needs) const
		{
			for (const std::string& Name : Of.Holder.FieldsWith("required"))
			{
				const std::string Path = Studio::PathWithin(Lines, Name);
				const Studio::FScreenField& Is = NowAt(Path);
				const bool bTold = HadByAll(FieldIn(Before, Path)); // by AddMissed
				if (!bTold && !Has(Is, &Studio::FFieldPlace::bFilled) && HasToBeFilled(Of, Path, !Is.Places.empty()))
				{
					Needs.push_back(NeedOf("not_a_column", Path));
				}
			}
		}
	};

	// What other apps say, each line with nothing but what a line may hold.
	void AddSaid(const FRecordset& View, const FFieldsCompared& Fields, Studio::FDocument& Needs)
	{
		const std::string Said(Cast<FStudioNeed>(View.Env()["studio.need"]).NeededBy(Fields.Asked()));
		const Studio::FDocument Lines = Studio::Parsed(Said);
		if (!Lines.is_array())
		{
			Studio::RefuseUnreadable();
		}
		for (const Studio::FDocument& Line : Lines)
		{
			const Studio::FDocument* const Stops = Studio::MemberOf(Line, "stops");
			Needs.push_back({{"why", "said"}, {"app", Studio::TextOf(Line, "app")}, {"what", Studio::TextOf(Line, "what")}, {"stops", Stops && *Stops == true}});
		}
	}

	// What other views have lost their place with on a screen, a line for each view. `Layer`: the number of the one whose changes
	// are asked about, which may have no place on another screen and is no other's loss.
	void AddLost(const FRecordset& Views, const FScreenState& Before, const FScreenState& After, st_id Layer, Studio::FDocument& Needs)
	{
		const auto IsSame = [](const Studio::FDocument& One, const Studio::FDocument& Other)
		{ return One["view"] == Other["view"] && One["change"] == Other["change"]; };
		std::map<st_id, size_t> LineOf; // the views told so far
		for (const Studio::FDocument& Lost : After.LeftOut)
		{
			const bool bWasLost = std::ranges::any_of(Before.LeftOut, [&](const Studio::FDocument& One)
			{ return IsSame(One, Lost); });
			if (!bWasLost && Lost["view"] != Layer)
			{
				const FRecordset Of = Views.Browse({Lost["view"].get<st_id>()});
				const auto [Line, bNew] = LineOf.try_emplace(Of.Id(), Needs.size());
				if (bNew)
				{
					Needs.push_back({{"why", "hangs_on"}, {"app", Studio::AppOf(Of)}, {"what", Lost["name"]}, {"fields", Studio::FDocument::array()}, {"stops", false}});
				}
				Studio::FDocument& Fields = Needs[Line->second]["fields"];
				for (const std::string& Field : Studio::FieldsInChange(std::string(Of.Get("arch_db").AsStr()), Lost["change"].get<int64_t>()))
				{
					if (std::ranges::find(Fields, Studio::FDocument(Field)) == Fields.end())
					{
						Fields.push_back(Field);
					}
				}
			}
		}
	}

	// The screen a view belongs to, through every view it changes.
	FRecordset ScreenOf(FRecordset View)
	{
		for (int Step = 0; Step < Studio::MostInherited && Cast<FIrUiView>(View).IsExtension(); ++Step)
		{
			View = View.Related("inherit_id");
		}
		return View;
	}

	// The windows that open a screen, of those that are there for whoever `Env` works for: the name of another is not told.
	FRecordset WindowsOf(const FEnv& Env, const FRecordset& Screen)
	{
		const FRecordset All = Base::Search(Screen.Env()[Studio::WindowModel], (FDomain{{.Field = "view_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Screen.Id())}} || FDomain{{.Field = "search_view_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Screen.Id())}}).OrderBy("id"));
		return All.Filtered([&](const FRecordset& Window)
		{ return Studio::IsWindowFor(Env, Window); });
	}

	// What people know a screen by: its kind, and its own title, else the name of the first window that opens it for whoever `Env`
	// works for, else none. "view" is its technical name, for debug mode.
	Studio::FDocument Known(const FEnv& Env, const FRecordset& Screen, const std::string& Shown)
	{
		std::string Title = Studio::TitleOf(Shown);
		const FRecordset Windows = Title.empty() ? WindowsOf(Env, Screen) : FRecordset();
		if (!Windows.IsEmpty())
		{
			const FRecordset Window = Windows[0];
			const std::string Name(Window.Get("name").AsStr());
			const FRecordset Named = Studio::NamedBy(Window);
			const std::string Key = Named.IsEmpty() ? std::string() : std::string(Named.Get("module").AsStr()) + "." + std::string(Named.Get("name").AsStr());
			Title = FLocText("ir.actions.act_window", Key.c_str(), Name.c_str()).ToString();
		}
		return {{"kind", std::string(Screen.Get("type").AsStr())}, {"title", Title}, {"view", std::string(Screen.Get("name").AsStr())}};
	}

	// Other screens of the same records that still call a renamed field what it was called. Those made out of this one are
	// renamed with it.
	void AddCalled(const FEnv& Env, const FRecordset& View, const std::map<std::string, std::string>& Renamed, Studio::FDocument& Needs)
	{
		FRecordset Screens = View.Browse({});
		const FRecordset Not = View | MadeOf(View);
		for (const auto& [Name, Label] : Renamed)
		{
			for (const FRecordset&& One : Base::Search(View.Env()["ir.ui.view"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = View.Get("model")}, {.Field = "arch_db", .OperatorCode = ST_LIKE, .Value = Name}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}}.OrderBy("priority, id")))
			{
				Screens = Screens.Num() < MostScreens ? Screens | (ScreenOf(One) - Not) : Screens;
			}
		}
		for (const FRecordset&& Screen : Screens)
		{
			const std::string Shown = Studio::ShownOf(Screen); // one that does not open has no fields, and is no better for being named here
			const Studio::FScreenFields Fields = Studio::FieldsOf(View.Env()[std::string(View.Get("model").AsStr())].Browse({}), Shown);
			for (const auto& [Name, Label] : Renamed)
			{
				const auto Found = Fields.find(Name);
				if (Found != Fields.end() && Has(Found->second, &Studio::FFieldPlace::bShown) && Found->second.Places.front().Label != Label)
				{
					Needs.push_back({{"why", "called"}, {"field", Name}, {"screen", Known(Env, Screen, Shown)}, {"label", Found->second.Places.front().Label}, {"app", Studio::AppOf(Screen)}, {"stops", false}});
				}
			}
		}
	}

} // namespace

Studio::FDocument Studio::NeedsOf(const FEnv& Env, const FRecordset& View, const FDocument& Changes)
{
	FDocument Needs = FDocument::array();
	if (Changes.empty())
	{
		return Needs;
	}
	const FRecordset Others = MadeOf(View);
	const FCompared States = Compare(View, Changes, Others);
	const FFieldsCompared Fields(View, States);
	Fields.AddRequired(Needs);
	AddSaid(View, Fields, Needs);
	for (size_t Index = 0; Index < States.Before.size(); ++Index)
	{
		if (States.Before[Index] && States.After[Index])
		{
			FDocument Lost = FDocument::array();
			AddLost(View, *States.Before[Index], *States.After[Index], States.Layer, Lost);
			if (Index > 0 && !Lost.empty()) // untested (without "!Lost.empty()"): only slower, as nothing is there to be told more of
			{
				const FRecordset Other = Others[static_cast<uint32_t>(Index - 1)];
				const FDocument Screen = Known(Env, Other, ShownOf(Other));
				for (FDocument& Need : Lost)
				{
					Need.update({{"why", "made_of"}, {"screen", Screen}});
				}
			}
			Needs.insert(Needs.end(), Lost.begin(), Lost.end());
		}
	}
	AddCalled(Env, View, Fields.Renamed(), Needs);
	return Needs;
}

void Studio::RefuseWhatStops(const FRecordset& View, const FDocument& Changes)
{
	if (Changes.empty())
	{
		return;
	}
	FDocument Needs = FDocument::array();
	const FFieldsCompared Fields(View, Compare(View, Changes, View.Browse({})));
	Fields.AddRequired(Needs);
	AddSaid(View, Fields, Needs);
	for (const FDocument& Need : Needs)
	{
		if (Need["stops"] == true)
		{
			const std::string Label = Need.value("label", "");
			throw FError(Need["why"] == "said" ? Need["what"].get<std::string>()
			                                   : FLocText::Format(LOCTEXT("HasToStay", "Nothing new can be saved on this screen without '{0}', so it has to stay where people can fill it in."), Label.empty() ? WordsOf(Need["field"].get<std::string>()) : Label));
		}
	}
}

#undef LOCTEXT_NAMESPACE
