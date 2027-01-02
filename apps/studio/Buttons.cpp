// The buttons an administrator puts on a form (Buttons.h): reading them, asking whether what they open is there, and the windows
// made for those that open linked records.
#include "Buttons.h"
#include "Changes.h"
#include "Conditions.h"
#include "FieldKinds.h"
#include "Layer.h"
#include "Paper.h"
#include "ScreenFields.h"
#include "ScreenWords.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <algorithm>
#include <array>
#include <functional>
#include <tuple>
#include <utility>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr size_t MostButtons = 20;  // on one screen
	constexpr size_t MostLinked = 100;  // of the engine's smart buttons, arranged on one screen
	constexpr size_t MostChoices = 200; // of what a button can print, and of what it can write

	// What a button can do, with the member that says where it leads and another one it may say, beside those every button may.
	struct FWork
	{
		std::string_view Does;
		const char* Lead = "";
		std::string_view More;
		bool bInBar = false; // the bar at the top is its only place
	};
	constexpr std::array<FWork, 4> Works{{
		{.Does = "open", .Lead = "action", .More = "main", .bInBar = false},
		{.Does = "linked", .Lead = "action", .More = "field", .bInBar = false},
		{.Does = "prints", .Lead = "document", .More = "main", .bInBar = true},
		{.Does = "letter", .Lead = "text", .More = "main", .bInBar = true},
	}};

	constexpr const char* ViewModel = "ir.ui.view";
	// Mail's: Studio does not need that app, so it is asked first whether it is there.
	constexpr const char* TextModel = "mail.template";

	constexpr size_t LongestQuestion = 300; // characters
	constexpr size_t LongestWords = 60;     // characters on a button
	constexpr size_t LongestLink = 128;     // letters of a model, a point and a field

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

	// Whether a field keeps links to other records, as the engine asks it for a button that counts (views/LinkedButtons.cpp): in its own
	// column, or in a table of pairs.
	bool KeepsLinks(const st_field_slot& Field) noexcept
	{
		return (Field.type == ST_F_MANY2ONE && (Field.flags & ST_FF_STORED) != 0) || (Field.type == ST_F_MANY2MANY && (Field.flags & ST_FF_COMPUTED) == 0);
	}

	// The fields of a model that link to records of the model `To`, of those `Env` may see. Who made a record and who changed it last
	// is asked of no index, and would read a large table from one end to the other.
	std::vector<std::string> LinksOf(const FEnv& Env, const std::string& Model, const std::string& To)
	{
		const FRecordset Records = Env[Model];
		std::vector<std::string> Out = Records.FieldsWith("->" + To);
		std::erase_if(Out, [&](const std::string& Field)
		{ return !KeepsLinks(*Studio::SlotOf(Records, Field)) || Field == "create_uid" || Field == "write_uid"; });
		return Out;
	}

	// Those by which the records a window opens link to one record alone, where its condition and its starting values can say so.
	std::vector<std::string> LinksTo(const FEnv& Env, const FRecordset& Window, const std::string& To)
	{
		const std::string Model = Studio::TextIn(Window, "res_model");
		const FRecordset Records = Env[Model];
		std::vector<std::string> Out = LinksOf(Env, Model, To);
		std::erase_if(Out, [&](const std::string& Field)
		{ return (Studio::SlotOf(Records, Field)->flags & ST_FF_STORED) == 0 || LinkedDomain(Window, Field).empty() || LinkedContext(Window, Field).empty(); });
		return Out;
	}

	// The model and the field of a link, "sale.order.partner_id"; both empty where there is no point.
	std::pair<std::string, std::string> PartsOfLink(const std::string& Name)
	{
		const size_t Point = Name.rfind('.');
		return Point == std::string::npos ? std::pair<std::string, std::string>() : std::pair(Name.substr(0, Point), Name.substr(Point + 1));
	}

	[[noreturn]] void RefuseSecond()
	{
		throw FError(LOCTEXT("ThereAlready", "This button is on the screen already."));
	}

	// The document a button prints or sends along, none where it is gone or none is said.
	FRecordset DocumentIn(const FEnv& System, const Studio::FButton& Button)
	{
		return Button.Document.is_null() ? System[ViewModel] : Studio::RecordCalled(System, ViewModel, Button.Document);
	}

	// The window, the document or the text a button leads to, none where it is gone.
	FRecordset NamedIn(const FEnv& System, const Studio::FButton& Button)
	{
		if (Button.Does == "letter")
		{
			return System.HasModel(TextModel) ? Studio::RecordCalled(System, TextModel, Button.Text) : System[ViewModel];
		}
		return Button.Does == "prints" ? DocumentIn(System, Button) : Studio::WindowCalled(System, Button.Action);
	}

	// Whether a view is a document of the records a screen shows that people can print, for whoever `Env` works for. One that is not in the
	// Print menu any more is there: the button is the way to it.
	bool IsDocumentFor(const FEnv& Env, const FRecordset& View, const FRecordset& Document)
	{
		return !Document.IsEmpty() && Studio::IsPaper(Document) && Document.Related("inherit_id").IsEmpty() && Studio::HasBeenPublished(Document) &&
		       Studio::TextIn(Document, "model") == Studio::TextIn(View, "model") && Studio::MayRead(Env, Studio::TextIn(View, "model"));
	}

	// The ready-made texts for the records a screen shows that whoever `Env` works for may read; none where they may not read the records.
	FRecordset TextsOf(const FEnv& Env, const FRecordset& View)
	{
		const std::string Model = Studio::TextIn(View, "model");
		if (!Env.HasModel(TextModel) || !Studio::MayRead(Env, TextModel) || !Studio::MayRead(Env, Model))
		{
			return Env[ViewModel].Browse({});
		}
		return Base::Search(Env[TextModel], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}}.OrderBy("name, id"));
	}

	bool IsThere(const FEnv& Env, const FRecordset& View, const Studio::FButton& Button)
	{
		const FRecordset Window = NamedIn(View.Env(), Button);
		if (Button.Does == "prints")
		{
			return IsDocumentFor(Env, View, Window);
		}
		if (Button.Does == "letter")
		{
			const std::vector<st_id> Texts = TextsOf(Env, View).Ids();
			return !Window.IsEmpty() && std::ranges::find(Texts, Window.Id()) != Texts.end() && (Button.Document.is_null() || IsDocumentFor(Env, View, DocumentIn(View.Env(), Button)));
		}
		if (!Studio::IsWindowFor(Env, Window) || !Studio::IsOfNoRecord(Window))
		{
			return false;
		}
		const std::vector<std::string> Links = Button.Field.empty() ? std::vector<std::string>() : LinksTo(Env, Window, Studio::TextIn(View, "model"));
		return Button.Field.empty() || std::ranges::find(Links, Button.Field) != Links.end();
	}

	// `Named`: what NamedIn or the window made for the button gives.
	Studio::FLead LeadTo(const Studio::FButton& Button, const FRecordset& Named)
	{
		if (Button.Does == "letter")
		{
			const FRecordset Along = DocumentIn(Named.Env(), Button);
			return {.Type = "email", .Number = Named.Id(), .Document = Along.IsEmpty() ? 0 : Along.Id()};
		}
		return {.Type = Button.Does == "prints" ? "print" : "action", .Number = Named.Id(), .Document = 0};
	}

	// Whether a version that was published had this button, doing the same.
	bool WasPublished(const FRecordset& View, const Studio::FButton& Button)
	{
		for (const FRecordset&& Version : Studio::PublishedOn(View))
		{
			const std::vector<Studio::FButton> Had = Studio::ButtonsIn(Studio::Parsed(Version.Get("content").AsStr()));
			if (std::ranges::any_of(Had, [&](const Studio::FButton& One)
			{ return std::tie(One.Name, One.Does, One.Action, One.Document, One.Text, One.Field) == std::tie(Button.Name, Button.Does, Button.Action, Button.Document, Button.Text, Button.Field); }))
			{
				return true;
			}
		}
		return false;
	}

	// The same of one of the engine's smart buttons, by its link.
	bool WasLinked(const FRecordset& View, const std::string& Name)
	{
		for (const FRecordset&& Version : Studio::PublishedOn(View))
		{
			const std::vector<std::string> Had = Studio::LinkedNames(Studio::Parsed(Version.Get("content").AsStr()));
			if (std::ranges::find(Had, Name) != Had.end())
			{
				return true;
			}
		}
		return false;
	}

	// The first of these records as somebody can choose among them: by the name an app gave each, or its number, and what people know it by.
	Studio::FDocument ChoicesOf(const FEnv& System, const FRecordset& Records, const std::function<std::string(const FRecordset&)>& Called)
	{
		std::map<st_id, std::string> Keys = Studio::KeysOf(System, Records.Model());
		Studio::FDocument Out = Studio::FDocument::array();
		for (const FRecordset&& One : Records)
		{
			if (Out.size() < MostChoices)
			{
				const std::string& Key = Keys[One.Id()];
				Out.push_back({{"key", Key.empty() ? Studio::FDocument(One.Id()) : Studio::FDocument(Key)}, {"name", Called(One)}});
			}
		}
		return Out;
	}

	// ---- where a button has to stand ----

	// What a button stands in, as a step of an XPath, that is said to be the main one or given a picture; empty for any other change.
	std::string PlaceNeeded(const Studio::FDocument& Change)
	{
		const std::string Attribute = Studio::TextOf(Change, "do") == "set" ? Studio::TextOf(Change, "attribute") : std::string();
		if (Attribute == "main")
		{
			return "header";
		}
		return Attribute == "icon" ? "div[@name='button_box']" : "";
	}

	// The role that shows on a screen where the button of such a change ends up.
	std::string MarkOfLook(size_t At)
	{
		return "studio.looks." + std::to_string(At) + ".";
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
	const auto Work = std::ranges::find(Works, Does, &FWork::Does);
	if (Work == Works.end())
	{
		RefuseChange();
	}
	for (const auto& Member : New.items())
	{
		const std::string& Key = Member.key();
		if (Key != "tag" && Key != "name" && Key != "does" && Key != "ask" && Key != Work->Lead && Key != Work->More && !(Key == "document" && Does == "letter"))
		{
			RefuseChange();
		}
	}
	const auto Said = [&](const char* const Key)
	{
		const FDocument* const Found = MemberOf(New, Key);
		return Found ? *Found : FDocument();
	};
	const FDocument* const Main = MemberOf(New, "main");
	const FDocument* const Along = MemberOf(New, "document");
	FButton Out{.Name = TextOf(New, "name"), .Does = Does, .Action = Said("action"), .Document = Said("document"), .Text = Said("text"), .Field = TextOf(New, "field"), .Ask = TextOf(New, "ask"), .bAsks = MemberOf(New, "ask") != nullptr, .bMain = Main && *Main == true};
	if (!IsReference(Said(Work->Lead)) || (Along && !IsReference(*Along)) || (Main && !Main->is_boolean()) || (Does == "linked" && !IsPlainName(Out.Field)))
	{
		RefuseChange();
	}
	if (!IsOneLine(Out.Ask, LongestQuestion))
	{
		throw FError(FLocText::Format(LOCTEXT("QuestionLong", "The question before a button is one line of at most {0} characters."), LongestQuestion));
	}
	return Out;
}

bool Studio::IsCounting(const FDocument& Change)
{
	const FDocument* const New = TextOf(Change, "do") == "add" ? MemberOf(Change, "new") : nullptr;
	return New && TextOf(*New, "tag") == "button" && TextOf(*New, "does") == "counts";
}

std::string Studio::LinkedNameIn(const FDocument& New)
{
	RequireOnly(New, {"tag", "name", "does"});
	const std::string Name = TextOf(New, "name");
	const auto [Model, Field] = PartsOfLink(Name);
	if (Model.empty() || Field.empty() || Name.size() > LongestLink || !IsPlainName(Name) || Name.starts_with("studio_"))
	{
		RefuseChange();
	}
	return Name;
}

std::vector<std::string> Studio::LinkedNames(const FDocument& Changes)
{
	std::vector<std::string> Out;
	for (const FDocument& Change : Changes)
	{
		if (IsCounting(Change))
		{
			const std::string Name = LinkedNameIn(PlaceOf(Change, "new"));
			if (std::ranges::find(Out, Name) != Out.end())
			{
				RefuseSecond();
			}
			Out.push_back(Name);
		}
	}
	if (Out.size() > MostLinked)
	{
		RefuseChange();
	}
	return Out;
}

std::vector<Studio::FButton> Studio::ButtonsIn(const FDocument& Changes)
{
	std::vector<FButton> Out;
	for (const FDocument& Change : Changes)
	{
		const FDocument* const New = TextOf(Change, "do") == "add" && !IsCounting(Change) ? MemberOf(Change, "new") : nullptr;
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
	const std::vector<std::string> Linked = LinkedNames(Changes);
	if (!(Buttons.empty() && Linked.empty()) && View.Get("type").AsStr() != "form")
	{
		RefuseChange();
	}
	const bool bAllThere = std::ranges::all_of(Buttons, [&](const FButton& Button)
	{ return IsThere(View.Env(), View, Button) && (IsThere(Env, View, Button) || WasPublished(View, Button)); });
	const bool bAllLinked = std::ranges::all_of(Linked, [&](const std::string& Name)
	{ return IsLinkThere(View.Env(), View, Name) && (IsLinkThere(Env, View, Name) || WasLinked(View, Name)); });
	if (!bAllThere || !bAllLinked)
	{
		throw FError(LOCTEXT("OpensNothing", "What this button is to open or print is not there."));
	}
}

bool Studio::IsLinkThere(const FEnv& Env, const FRecordset& View, const std::string& Name)
{
	const auto [Model, Field] = PartsOfLink(Name);
	if (!Env.HasModel(Model) || !MayRead(Env, Model))
	{
		return false;
	}
	const std::vector<std::string> Links = LinksOf(Env, Model, TextIn(View, "model"));
	return std::ranges::find(Links, Field) != Links.end();
}

bool Studio::PrintsOneOf(const FDocument& Changes, const FRecordset& Documents)
{
	return std::ranges::any_of(ButtonsIn(Changes), [&](const FButton& Button)
	{ return !(DocumentIn(Documents.Env(), Button) & Documents).IsEmpty(); });
}

std::vector<std::string> Studio::LeadingNowhere(const FRecordset& View, const FDocument& Changes, std::string_view Does)
{
	std::vector<std::string> Out;
	for (const FButton& Button : ButtonsIn(Changes))
	{
		if (Button.Does == Does && !IsThere(View.Env(), View, Button))
		{
			Out.push_back(Button.Name);
		}
	}
	return Out;
}

void Studio::RequireButtonPlaces(const std::string& Arch, const FDocument& Changes)
{
	for (const FButton& Button : ButtonsIn(Changes))
	{
		if (!IsButtonInPlace(Arch, Button.Name, std::ranges::find(Works, Button.Does, &FWork::Does)->bInBar))
		{
			RefuseChange();
		}
		if (Button.Does == "letter" && !HasMessages(Arch))
		{
			throw FError(LOCTEXT("LetterNeeds", "A letter needs the messages on this form."));
		}
	}
	const std::vector<FLinkedButton> OnIt = LinkedButtonsOn(Arch); // in a box all of them: the engine refuses any other
	for (const std::string& Name : LinkedNames(Changes))
	{
		if (std::ranges::count(OnIt, Name, &FLinkedButton::Name) > 1)
		{
			RefuseSecond(); // an app names it on this screen itself
		}
	}
}

bool Studio::SayLooks(const FDocument& Changes)
{
	return std::ranges::any_of(Changes, [](const FDocument& Change)
	{ return !PlaceNeeded(Change).empty(); });
}

Studio::FDocument Studio::LooksOutOfPlace(const FLook& Look, const FDocument& Changes)
{
	FDocument Out = FDocument::array();
	if (!SayLooks(Changes)) // untested (always so): it only spares one more look at the screen
	{
		return Out;
	}
	FDocument Marked = Changes; // a button may be moved after that was said of it: so each asks for a role
	for (size_t At = 0; At < Changes.size(); ++At)
	{
		if (!PlaceNeeded(Changes[At]).empty())
		{
			FDocument& Asking = Marked.at(At);
			Asking = Marking(Changes[At], MarkOfLook(At));
		}
	}
	const std::string Arch = Look(Marked);
	for (size_t At = 0; At < Changes.size(); ++At)
	{
		if (const std::string Needed = PlaceNeeded(Changes[At]); !Needed.empty() && !AreAllIn(Arch, MarkOfLook(At), Needed))
		{
			Out.push_back(Changes[At]);
		}
	}
	return Out;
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

// review: this and TextsFor: what somebody is told here of a screen whose records they may not read; IsDocumentFor asks that of every
// document, TextsOf of all texts together, which it reads with the rights of whoever asks
Studio::FDocument Studio::PrintableFrom(const FEnv& Env, const FRecordset& View)
{
	const FDomain OfScreen{{.Field = "model", .OperatorCode = ST_EQ, .Value = View.Get("model")}, {.Field = "type", .OperatorCode = ST_EQ, .Value = PaperKind}, {.Field = "inherit_id", .OperatorCode = ST_EQ, .Value = FValue()}};
	const FRecordset Documents = Base::Search(View.Env()[ViewModel], FDomain(OfScreen).OrderBy("priority, id").WithArchived()).Filtered([&](const FRecordset& Document)
	{ return IsDocumentFor(Env, View, Document); });
	return ChoicesOf(View.Env(), Documents, TitleOfDocument);
}

Studio::FDocument Studio::TextsFor(const FEnv& Env, const FRecordset& View)
{
	return ChoicesOf(View.Env(), TextsOf(Env, View), [](const FRecordset& Text)
	{ return TextIn(Text, "name"); });
}

// review: that only links are told of whose records the caller may read: `Shipped` was read as the system, which is given every button
Studio::FDocument Studio::LinkedFrom(const FEnv& Env, const FRecordset& View, const std::string& Shipped)
{
	std::map<st_id, std::string> Keys = KeysOf(View.Env(), WindowModel);
	FDocument Out = FDocument::array();
	for (const FLinkedButton& One : LinkedButtonsOn(Shipped))
	{
		if (One.bMade && IsLinkThere(Env, View, One.Name))
		{
			const std::string& Key = Keys[One.Window];
			Out.push_back({{"name", One.Name}, {"action", Key.empty() ? FDocument(One.Window) : FDocument(Key)}});
		}
	}
	return Out;
}

std::string Studio::WhyNoLetter(const FRecordset& View, const std::string& Drafted)
{
	if (!View.Env().HasModel(TextModel))
	{
		return "mail";
	}
	return HasMessages(ShownOf(View)) || HasMessages(Drafted) ? "" : "messages";
}

Studio::FLeads Studio::WriteActions(const FRecordset& View, const FDocument& Changes)
{
	FRecordset Left = ButtonsOn(View); // rows no button was found for yet
	FLeads Out;
	for (const FButton& Button : ButtonsIn(Changes))
	{
		const FRecordset Named = NamedIn(View.Env(), Button);
		if (Button.Does != "linked")
		{
			Out.emplace(Button.Name, LeadTo(Button, Named));
			continue;
		}
		const FRecordset Row = RowOf(Left, Button.Name);
		Left = Left - Row;
		const int64_t Number = WriteWindow(View, Row, Button.Name, WindowLike(Named, TextIn(Named, "name"), LinkedDomain(Named, Button.Field), LinkedContext(Named, Button.Field)));
		Out.emplace(Button.Name, FLead{.Type = "action", .Number = Number});
	}
	DropButtons(Left);
	return Out;
}

Studio::FLeads Studio::KnownActions(const FRecordset& View, const FDocument& Changes)
{
	const FRecordset Rows = ButtonsOn(View);
	FLeads Out;
	for (const FButton& Button : ButtonsIn(Changes))
	{
		const FRecordset Named = Button.Does == "linked" ? CopiesOf(RowOf(Rows, Button.Name)) : NamedIn(View.Env(), Button);
		if (!Named.IsEmpty())
		{
			Out.emplace(Button.Name, LeadTo(Button, Named));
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
