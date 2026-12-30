// The buttons an administrator puts on a form (Buttons.h): reading them, asking whether what they open is there, and the windows
// made for those that open linked records.
#include "Buttons.h"
#include "Changes.h"
#include "Conditions.h"
#include "FieldKinds.h"
#include "Layer.h"
#include "ScreenFields.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <algorithm>
#include <tuple>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr size_t MostButtons = 20;      // on one screen
	constexpr size_t LongestQuestion = 300; // characters
	constexpr size_t LongestWords = 60;     // characters on a button

	// What takes back every search a window starts with ({'search_default_mine': 1}): of two entries with one name the last counts.
	std::string NoSearches(const std::string& Context)
	{
		constexpr std::string_view Start = "search_default_";
		std::string Out;
		for (size_t At = Context.find(Start); At != std::string::npos; At = Context.find(Start, At + 1))
		{
			Out += ", '" + Context.substr(At, Context.find_first_of("'\"\\", At) - At) + "': 0";
		}
		return Out;
	}

	// The condition of a window with that of the link beside it, and its starting values with the record on screen as one of
	// them, so that a new record made there belongs to it. All that belongs to the record is shown: a search the window starts
	// with elsewhere ("mine") would leave some of it out without a word.
	std::string LinkedDomain(const FRecordset& Window, const std::string& Field)
	{
		return Studio::WithMore(Studio::TextIn(Window, "domain"), "[]", "('" + Field + "', '=', active_id)");
	}
	std::string LinkedContext(const FRecordset& Window, const std::string& Field)
	{
		const std::string Context = Studio::TextIn(Window, "context");
		return Studio::WithMore(Context, "{}", "'default_" + Field + "': active_id" + NoSearches(Context));
	}

	// ---- what is there, and for whom ----

	// The fields by which the records a window opens link to one record of the model `To`, of those `Env` may see. Who made a
	// record and who changed it last is asked of no index, and would read a large table from one end to the other.
	std::vector<std::string> LinksTo(const FEnv& Env, const FRecordset& Window, const std::string& To)
	{
		const std::string Model = Studio::TextIn(Window, "res_model");
		const FRecordset Records = Env[Model];
		std::vector<std::string> Out = Records.FieldsWith("->" + To);
		std::erase_if(Out, [&](const std::string& Field)
		{ return !(Studio::SlotOf(Records, Field)->flags & ST_FF_STORED) || Field == "create_uid" || Field == "write_uid" || LinkedDomain(Window, Field).empty() || LinkedContext(Window, Field).empty(); });
		return Out;
	}

	bool IsThere(const FEnv& Env, const FRecordset& View, const Studio::FButton& Button)
	{
		const FRecordset Window = Studio::WindowCalled(View.Env(), Button.Action);
		if (!Studio::IsWindowFor(Env, Window) || !Studio::IsOfNoRecord(Window))
		{
			return false;
		}
		const std::vector<std::string> Links = Button.Field.empty() ? std::vector<std::string>() : LinksTo(Env, Window, Studio::TextIn(View, "model"));
		return Button.Field.empty() || std::ranges::find(Links, Button.Field) != Links.end();
	}

	// Whether a version that was published had this button, doing the same.
	bool WasPublished(const FRecordset& View, const Studio::FButton& Button)
	{
		for (const FRecordset&& Version : Studio::PublishedOn(View))
		{
			const std::vector<Studio::FButton> Had = Studio::ButtonsIn(Studio::Parsed(Version.Get("content").AsStr()));
			if (std::ranges::any_of(Had, [&](const Studio::FButton& One)
			{ return std::tie(One.Name, One.Action, One.Field) == std::tie(Button.Name, Button.Action, Button.Field); }))
			{
				return true;
			}
		}
		return false;
	}

	// ---- the windows made for buttons ----

	// The one of these rows a button of that name has, none where it has none.
	FRecordset RowOf(const FRecordset& Rows, const std::string& Name)
	{
		return Rows.Filtered([&](const FRecordset& One)
		{ return One.Get("name").AsStr() == Name; });
	}

	// Writes the window of one button. `Row`: what is kept of it, none for a new one. Its number stays as long as the button does.
	int64_t WriteWindow(const FRecordset& View, const FRecordset& Row, const std::string& Name, const FVals& Wanted)
	{
		const int64_t Kept = Row.IsEmpty() ? 0 : Row.Get("action_id").AsInt();
		const int64_t Number = Studio::KeepWindow(View.Env(), Kept, Wanted);
		if (Row.IsEmpty())
		{
			Base::Create(Row, View.Env().Vals({{"view_id", FValue::Ref(View.Id())}, {"name", Name}, {"action_id", Number}}));
		}
		else if (Number != Kept) // untested (always so): it only spares writing what is there
		{
			Base::Write(Row, View.Env().Vals({{"action_id", Number}}));
		}
		return Number;
	}
} // namespace

Studio::FButton Studio::ButtonIn(const FDocument& New)
{
	const std::string Does = TextOf(New, "does");
	const bool bLinked = Does == "linked";
	for (const auto& Member : New.items())
	{
		const std::string& Key = Member.key();
		if (Key != "tag" && Key != "name" && Key != "does" && Key != "action" && Key != "ask" && Key != (bLinked ? "field" : "main"))
		{
			RefuseChange();
		}
	}
	const FDocument* const Action = MemberOf(New, "action");
	const FDocument* const Main = MemberOf(New, "main");
	FButton Out{TextOf(New, "name"), Action ? *Action : FDocument(), TextOf(New, "field"), TextOf(New, "ask"), MemberOf(New, "ask") != nullptr, Main && *Main == true};
	if ((!bLinked && Does != "open") || !IsReference(Out.Action) || (Main && !Main->is_boolean()) || (bLinked && !IsPlainName(Out.Field)))
	{
		RefuseChange();
	}
	if (!IsOneLine(Out.Ask, LongestQuestion))
	{
		throw FError(FLocText::Format(LOCTEXT("QuestionLong", "The question before a button is one line of at most {0} characters."), LongestQuestion));
	}
	return Out;
}

std::vector<Studio::FButton> Studio::ButtonsIn(const FDocument& Changes)
{
	std::vector<FButton> Out;
	for (const FDocument& Change : Changes)
	{
		const FDocument* const New = TextOf(Change, "do") == "add" ? MemberOf(Change, "new") : nullptr;
		if (New && TextOf(*New, "tag") == "button")
		{
			FButton Button = ButtonIn(*New);
			if (std::ranges::find(Out, Button.Name, &FButton::Name) != Out.end())
			{
				RefuseChange(); // what is said of the one would be said of the other
			}
			Out.push_back(std::move(Button));
		}
	}
	if (Out.size() > MostButtons)
	{
		throw FError(FLocText::Format(LOCTEXT("ButtonsMost", "At most {0} buttons can be added to a screen."), MostButtons));
	}
	return Out;
}

void Studio::RequireButtons(const FEnv& Env, const FRecordset& View, const FDocument& Changes)
{
	const std::vector<FButton> Buttons = ButtonsIn(Changes);
	if (!Buttons.empty() && View.Get("type").AsStr() != "form")
	{
		RefuseChange();
	}
	for (const FButton& Button : Buttons)
	{
		if (!IsThere(View.Env(), View, Button) || (!IsThere(Env, View, Button) && !WasPublished(View, Button)))
		{
			throw FError(LOCTEXT("OpensNothing", "What this button is to open is not there."));
		}
	}
}

void Studio::RequireButtonPlaces(const std::string& Arch, const FDocument& Changes)
{
	for (const FButton& Button : ButtonsIn(Changes))
	{
		if (!IsButtonInPlace(Arch, Button.Name))
		{
			RefuseChange();
		}
	}
}

void Studio::RequireWords(const FDocument& Changes)
{
	for (const FButton& Button : ButtonsIn(Changes))
	{
		std::string Words;
		for (const FDocument& Change : Changes)
		{
			const FDocument* const What = MemberOf(Change, "what");
			if (What && TextOf(Change, "attribute") == "string" && TextOf(*What, "tag") == "button" && TextOf(*What, "name") == Button.Name)
			{
				Words = TextOf(Change, "value");
			}
		}
		if (!IsOneLine(Words, LongestWords) || !HasLetter(Words, IsSeen))
		{
			throw FError(FLocText::Format(LOCTEXT("ButtonWords", "Give the button words of its own, at most {0} characters."), LongestWords));
		}
		if (Button.bAsks && !HasLetter(Button.Ask, IsSeen))
		{
			throw FError(LOCTEXT("NoQuestion", "Write the question a button asks first, or let it ask nothing."));
		}
	}
}

Studio::FDocument Studio::OpenableFrom(const FEnv& Env, const FRecordset& View)
{
	FDocument Out = FDocument::array();
	for (const FOpenable& One : OpenableWindows(Env))
	{
		Out.push_back({{"action", One.Window.Id()}, {"key", One.Key}, {"model", TextIn(One.Window, "res_model")}, {"links", LinksTo(Env, One.Window, TextIn(View, "model"))}});
	}
	return Out;
}

std::map<std::string, int64_t> Studio::WriteActions(const FRecordset& View, const FDocument& Changes)
{
	FRecordset Left = ButtonsOn(View); // rows no button was found for yet
	std::map<std::string, int64_t> Out;
	for (const FButton& Button : ButtonsIn(Changes))
	{
		const FRecordset Window = WindowCalled(View.Env(), Button.Action);
		if (Button.Field.empty())
		{
			Out[Button.Name] = Window.Id();
			continue;
		}
		const FRecordset Row = RowOf(Left, Button.Name);
		Left = Left - Row;
		Out[Button.Name] = WriteWindow(View, Row, Button.Name, WindowLike(Window, TextIn(Window, "name"), LinkedDomain(Window, Button.Field), LinkedContext(Window, Button.Field)));
	}
	DropButtons(Left);
	return Out;
}

std::map<std::string, int64_t> Studio::KnownActions(const FRecordset& View, const FDocument& Changes)
{
	const FRecordset Rows = ButtonsOn(View);
	std::map<std::string, int64_t> Out;
	for (const FButton& Button : ButtonsIn(Changes))
	{
		const FRecordset Window = Button.Field.empty() ? WindowCalled(View.Env(), Button.Action) : CopiesOf(RowOf(Rows, Button.Name));
		if (!Window.IsEmpty())
		{
			Out[Button.Name] = Window.Id();
		}
	}
	return Out;
}

FRecordset Studio::ButtonsOn(const FRecordset& Views)
{
	return Base::Search(Views.Env().Sudo()["studio.button"], FDomain{{.Field = "view_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Views)}});
}

void Studio::DropButtons(const FRecordset& Buttons)
{
	Base::Unlink(CopiesOf(Buttons));
	Base::Unlink(Buttons);
}

#undef LOCTEXT_NAMESPACE
