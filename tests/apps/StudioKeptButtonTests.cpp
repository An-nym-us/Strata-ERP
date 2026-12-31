// Studio: a button that is kept from people, or has words of its own, is the same one whatever an app's update makes of its words, its
// picture, its conditions and its place; and where several run the same, it is known which is which, or all of them are kept.
#include "Harness.h"
#include "Strata/Base.h"
#include "StudioCard.h"
#include "StudioWorld.h"

#include <pugixml.hpp>

#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StudioTests;

namespace
{
	const char* const Runs = "action_new_order";
	const char* const City = R"(<field name="city"/>)";

	std::string ButtonOf(const std::string& Words, const std::string& More = "")
	{
		return "<button name=\"" + std::string(Runs) + R"(" type="object" string=")" + Words + "\"" + (More.empty() ? "" : " ") + More + "/>";
	}
	std::string Called(const std::string& Words)
	{
		return "//button[@string='" + Words + "']";
	}
	// What an app's view writes on an element: attributes and their values.
	std::string Writing(const std::string& Place, std::initializer_list<std::pair<const char*, const char*>> Values)
	{
		std::string Out;
		for (const auto& [Name, Value] : Values)
		{
			Out += R"(<attribute name=")" + std::string(Name) + "\">" + Value + "</attribute>";
		}
		return AtPlace(Place, "attributes", Out);
	}
	std::string Bringing(const std::string& Place, const char* Where, const std::string& Moved)
	{
		return AtPlace(Place, Where, AtPlace(Moved, "move", ""));
	}
	FJsonDoc ButtonAt(int Nth)
	{
		return ElementAt("button", Runs, Nth);
	}

	// Every button and new field the server sends somebody, those in the lines of a form too, whether or not the client would hide it.
	std::string SentTo(const Server::FHeaders& Who)
	{
		const std::string Arch = FStudioWorld::ScreenOf(Who);
		pugi::xml_document Document;
		CHECK(Document.load_buffer(Arch.data(), Arch.size()));
		std::string Out;
		for (const pugi::xpath_node& One : Document.select_nodes("//*[(self::button and @string and not(@made)) or (self::field and @name='city')]"))
		{
			const std::string Words = One.node().attribute("string").value();
			Out += (Out.empty() ? "" : " ") + (Words.empty() ? std::string("city") : Words);
		}
		return Out;
	}

	// The same with the number of a window where one is meant: it is only known once there is a world.
	const char* const AnyWindow = "the window";
	std::string WithWindow(std::string Arch)
	{
		if (const size_t At = Arch.find(AnyWindow); At != std::string::npos)
		{
			Arch.replace(At, std::string_view(AnyWindow).size(), std::to_string(FStudioWorld::ViewCalled(Partners)));
		}
		return Arch;
	}

	// What an app's update makes of the screen, what the server sends then, and what the administrator is told is hidden to be safe.
	struct FUpdate
	{
		const char* Name;
		std::string Arch, Sellers, Ours, Unsure;
	};
	// Each of them on a screen that was arranged so, and the screen as it was once the update is gone again.
	void CheckEach(const std::string& Sheet, const FJsonDoc& Changes, const std::vector<FUpdate>& Updates)
	{
		const FCardWorld World(Sheet);
		World.Arrange(Changes);
		const std::string Sellers = SentTo(World.Seller), Ours = SentTo(World.Ada);
		for (const FUpdate& Update : Updates)
		{
			const std::string Said = std::string(Update.Name) + ": ";
			const st_id Theirs = FCardWorld::AddView(World.Screen, WithWindow(Update.Arch));
			CHECK_EQ(Said + SentTo(World.Seller), Said + Update.Sellers);
			CHECK_EQ(Said + SentTo(World.Ada), Said + Update.Ours);
			CHECK_EQ(Said + NamedIn(Notices()), Said + Update.Unsure);
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(Said + SentTo(World.Seller) + " / " + SentTo(World.Ada), Said + Sellers + " / " + Ours);
			CHECK_EQ(Said + Notices(), Said);
		}
	}

	std::string OneButton()
	{
		return R"(<group name="top"><field name="name"/></group><group name="more"><field name="vat"/>)" + ButtonOf("Call", R"(icon="phone" invisible="not id")") + "</group>";
	}
	// Two that do the same: "Call" in the first group, "Ring" in the second, and a group with none.
	std::string TwoButtons()
	{
		return R"(<group name="top"><field name="name"/>)" + ButtonOf("Call") + R"(</group><group name="more"><field name="vat"/>)" + ButtonOf("Ring") + R"(</group><group name="low"><field name="lang"/></group>)";
	}
	FJsonDoc KeptButton(int Nth)
	{
		return FJsonDoc::array({KeepTo(ButtonAt(Nth), SystemRole())});
	}

	void OneButtonTests()
	{
		Run("studio: a kept button stays the same one whatever an app writes on it and wherever it puts it, and what is new beside it is there", []
		{
			const std::string New = AtPlace("//field[@name='name']", "after", City), Call = Called("Call");
			const std::string Another = "<button name=\"" + std::string(AnyWindow) + R"(" type="action" string="Call"/>)";
			const std::vector<FUpdate> Updates{
				{.Name = "other words", .Arch = Together(New, Writing(Call, {{"string", "Phone"}, {"help", "Rings them"}, {"confirm", "Sure?"}})), .Sellers = "city", .Ours = "city Phone", .Unsure = ""},
				{.Name = "another picture and colour", .Arch = Together(New, Writing(Call, {{"icon", "mail"}, {"class", "btn-primary"}})), .Sellers = "city", .Ours = "city Call", .Unsure = ""},
				{.Name = "other conditions", .Arch = Together(New, Writing(Call, {{"invisible", "not vat"}})), .Sellers = "city", .Ours = "city Call", .Unsure = ""},
				{.Name = "something else given along", .Arch = Together(New, Writing(Call, {{"context", "{'default_note': 'x'}"}})), .Sellers = "city", .Ours = "city Call", .Unsure = ""},
				{.Name = "another place", .Arch = Together(New, Bringing("//field[@name='name']", "before", Call)), .Sellers = "city", .Ours = "Call city", .Unsure = ""},
				{.Name = "all of it", .Arch = Together(New, AtPlace(Call, "replace", "") + AtPlace("//group[@name='top']", "before", ButtonOf("Phone", R"(class="btn-primary" invisible="not vat")"))), .Sellers = "city", .Ours = "Phone city", .Unsure = ""},
				{.Name = "another button that runs something else", .Arch = Together(New, AtPlace(Call, "before", Another)), .Sellers = "city Call", .Ours = "city Call Call", .Unsure = ""},
				{.Name = "one that runs something else in its place", .Arch = Together(New, AtPlace(Call, "replace", Another)), .Sellers = "", .Ours = "city Call", .Unsure = "city, Call"},
			};
			CheckEach(OneButton(), KeptButton(1), Updates);
		});

		Run("studio: of a kept button and one an app puts before or after it, that do the same, the kept one is known, or both are kept", []
		{
			const std::string Call = Called("Call");
			const std::string Same = ButtonOf("Call", R"(icon="phone" invisible="not id")");
			const std::vector<FUpdate> Updates{
				{.Name = "before it", .Arch = AtPlace(Call, "before", ButtonOf("Buzz")), .Sellers = "Buzz", .Ours = "Buzz Call", .Unsure = ""},
				{.Name = "after it", .Arch = AtPlace(Call, "after", ButtonOf("Buzz")), .Sellers = "Buzz", .Ours = "Call Buzz", .Unsure = ""},
				{.Name = "in another part, called the same", .Arch = AtPlace("//field[@name='name']", "after", Same), .Sellers = "Call", .Ours = "Call Call", .Unsure = ""},
				{.Name = "just the same before it", .Arch = AtPlace(Call, "before", Same), .Sellers = "", .Ours = "Call Call", .Unsure = "Call, Call"},
				{.Name = "just the same after it", .Arch = AtPlace(Call, "after", Same), .Sellers = "", .Ours = "Call Call", .Unsure = "Call, Call"},
				{.Name = "one with its words where another takes its place", .Arch = Together(Writing(Call, {{"string", "Buzz"}}), AtPlace("//field[@name='name']", "after", ButtonOf("Call"))), .Sellers = "", .Ours = "Call Buzz", .Unsure = "Call, Buzz"},
			};
			CheckEach(OneButton(), KeptButton(1), Updates);
		});

		Run("studio: a kept button in the lines of a form is the same one with other words, and another of its kind on the form is not", []
		{
			const std::string Lines = R"(<field name="name"/>)" + ButtonOf("Call") + R"(<field name="child_ids"><list><field name="email"/>)" + ButtonOf("Ring") + "</list></field>";
			const std::vector<FUpdate> Updates{
				{.Name = "other words", .Arch = Together(Writing(Called("Ring"), {{"string", "Phone"}}), AtPlace("//field[@name='name']", "after", City)), .Sellers = "city Call", .Ours = "city Call Phone", .Unsure = ""},
				{.Name = "one more on the form, before it", .Arch = AtPlace("//field[@name='name']", "before", ButtonOf("Buzz")), .Sellers = "Buzz Call", .Ours = "Buzz Call Ring", .Unsure = ""},
				{.Name = "one more in the lines, before it", .Arch = AtPlace("//field[@name='email']", "before", ButtonOf("Buzz")), .Sellers = "Call Buzz", .Ours = "Call Buzz Ring", .Unsure = ""},
				{.Name = "it and the one on the form changing words", .Arch = Together(Writing(Called("Ring"), {{"string", "Phone"}}), Writing(Called("Call"), {{"string", "Ring"}})), .Sellers = "Ring", .Ours = "Ring Phone", .Unsure = ""},
			};
			CheckEach(Lines, KeptButton(2), Updates);
		});
	}

	void SeveralButtonTests()
	{
		Run("studio: of two buttons that do the same, the kept one is told by its part, what it gives along, its words or its conditions", []
		{
			const std::string Call = Called("Call"), Ring = Called("Ring");
			const std::string InLow = AtPlace("//field[@name='lang']", "after", ButtonOf("Dial"));
			const std::vector<FUpdate> Updates{
				{.Name = "both called otherwise", .Arch = Together(Writing(Call, {{"string", "One"}}), Writing(Ring, {{"string", "Two"}})), .Sellers = "One", .Ours = "One Two", .Unsure = ""},
				{.Name = "both in one part", .Arch = Bringing("//field[@name='name']", "before", Ring), .Sellers = "Call", .Ours = "Ring Call", .Unsure = ""},
				{.Name = "the open one gone", .Arch = AtPlace(Call, "replace", City), .Sellers = "city", .Ours = "city Ring", .Unsure = ""},
				{.Name = "the kept one gone", .Arch = AtPlace(Ring, "replace", ""), .Sellers = "Call", .Ours = "Call", .Unsure = ""},
				{.Name = "a third one before both", .Arch = AtPlace(Call, "before", ButtonOf("Buzz")), .Sellers = "Buzz Call", .Ours = "Buzz Call Ring", .Unsure = ""},
				{.Name = "a third one just like the kept one", .Arch = AtPlace(Ring, "before", ButtonOf("Ring")), .Sellers = "Call", .Ours = "Call Ring Ring", .Unsure = "Ring, Ring"},
				{.Name = "a third one just like the open one", .Arch = AtPlace(Call, "before", ButtonOf("Call")), .Sellers = "Call Call", .Ours = "Call Call Ring", .Unsure = ""},
				{.Name = "one left that may be either", .Arch = Together(AtPlace(Call, "replace", "") + AtPlace(Ring, "replace", ""), InLow), .Sellers = "", .Ours = "Dial", .Unsure = "Dial"},
				{.Name = "each in the place of the other", .Arch = Together(Bringing("//field[@name='name']", "after", Ring), Bringing("//field[@name='vat']", "after", Call)), .Sellers = "", .Ours = "Ring Call", .Unsure = "Ring, Call"},
			};
			CheckEach(TwoButtons(), KeptButton(2), Updates);
		});

		Run("studio: of two buttons that do the same and are called the same, the kept one is told by what else an app writes on them", []
		{
			const auto Pair = [](const std::string& One, const std::string& Other)
			{ return R"(<field name="name"/>)" + ButtonOf("Call", One) + ButtonOf("Call", Other); };
			const FUpdate Swapped{.Name = "the second one first, and called otherwise", .Arch = Together(Bringing("//field[@name='name']", "before", "(//button)[2]"), Writing("//button", {{"string", "Kept"}})), .Sellers = "Call", .Ours = "Kept Call", .Unsure = ""};
			CheckEach(Pair(R"(context="{'default_note': 'a'}")", R"(context="{'default_note': 'b'}")"), KeptButton(2), {Swapped});
			CheckEach(Pair(R"(invisible="not vat")", R"(invisible="not email")"), KeptButton(2), {Swapped});
			const std::string NamesSwapped = Writing("(//button)[2]", {{"id", "one"}, {"string", "First"}}) + Writing("(//button)[1]", {{"id", "two"}, {"help", "A"}});
			CheckEach(Pair(R"(id="one")", R"(id="two" help="A")"), KeptButton(1), {{.Name = "a name that lasts, whatever else says", .Arch = "<data>" + NamesSwapped + "</data>", .Sellers = "Call", .Ours = "Call First", .Unsure = ""}});
		});

		Run("studio: two buttons just alike go by their order while there are two, and once one is gone the other is kept", []
		{
			const std::vector<FUpdate> Updates{
				{.Name = "something before both", .Arch = AtPlace("//field[@name='name']", "after", City), .Sellers = "city Call", .Ours = "city Call Call", .Unsure = ""},
				{.Name = "the first of them gone", .Arch = AtPlace("(//button)[1]", "replace", ""), .Sellers = "", .Ours = "Call", .Unsure = "Call"},
				{.Name = "the second of them gone", .Arch = AtPlace("(//button)[2]", "replace", ""), .Sellers = "", .Ours = "Call", .Unsure = "Call"},
			};
			for (const int Nth : {1, 2})
			{
				CheckEach(R"(<field name="name"/>)" + ButtonOf("Call") + ButtonOf("Call"), KeptButton(Nth), Updates);
			}
		});
	}

	void MovedButtonTests()
	{
		const std::string New = AtPlace("//field[@name='name']", "after", City); // what stands before it is before all that was there

		Run("studio: a button an administrator moved is the one that is moved, whatever button that does the same an app puts beside it", [New]
		{
			const std::string Call = Called("Call");
			const std::vector<FUpdate> Updates{
				{.Name = "nothing but a field", .Arch = New, .Sellers = "Call city", .Ours = "Call city", .Unsure = ""},
				{.Name = "one before it", .Arch = Together(New, AtPlace(Call, "before", ButtonOf("Buzz"))), .Sellers = "Call city Buzz", .Ours = "Call city Buzz", .Unsure = ""},
				{.Name = "one after it", .Arch = Together(New, AtPlace(Call, "after", ButtonOf("Buzz"))), .Sellers = "Call city Buzz", .Ours = "Call city Buzz", .Unsure = ""},
				{.Name = "one before it, and other words on it", .Arch = Together(New, AtPlace(Call, "before", ButtonOf("Buzz")) + Writing(Call, {{"string", "Phone"}})), .Sellers = "Phone city Buzz", .Ours = "Phone city Buzz", .Unsure = ""},
			};
			CheckEach(OneButton(), FJsonDoc::array({MoveTo(ButtonAt(1), "before", FieldAt("name"))}), Updates);
		});

		Run("studio: of two buttons moved one after the other, each goes where it was put when an app puts a third before both", [New]
		{
			const FJsonDoc Changes = FJsonDoc::array({MoveTo(ButtonAt(2), "before", FieldAt("name")), MoveTo(ButtonAt(2), "after", FieldAt("vat")), KeepTo(ButtonAt(1), SystemRole())});
			const FUpdate Third{.Name = "a third one", .Arch = Together(New, AtPlace(Called("Call"), "before", ButtonOf("Buzz"))), .Sellers = "city Buzz Call", .Ours = "Ring city Buzz Call", .Unsure = ""};
			CheckEach(TwoButtons(), Changes, {Third});
		});

		Run("studio: of the same move said twice, each is of the button it was made for", [New]
		{
			const FJsonDoc Second = MoveTo(ButtonAt(2), "before", FieldAt("name")); // the first of them is the second then
			const FUpdate Third{.Name = "a third one", .Arch = Together(New, AtPlace(Called("Call"), "before", ButtonOf("Buzz"))), .Sellers = "Ring Call city Buzz", .Ours = "Ring Call city Buzz", .Unsure = ""};
			CheckEach(TwoButtons(), FJsonDoc::array({Second, Second}), {Third});
		});

		Run("studio: of two buttons just alike the one that was moved stays moved until an app puts a third beside them, and that is told", [New]
		{
			const std::string Same = ButtonOf("Call");
			const FCardWorld World(R"(<group name="top"><field name="name"/>)" + Same + R"(</group><group name="more"><field name="vat"/>)" + Same + "</group>");
			World.Arrange(FJsonDoc::array({MoveTo(ButtonAt(2), "before", FieldAt("name"))}));
			const st_id Theirs = FCardWorld::AddView(World.Screen, New);
			CHECK_EQ(SentTo(World.Seller) + " / " + Notices(), std::string("Call city Call / "));
			FCardWorld::Rewrite(Theirs, Together(New, AtPlace(Called("Call"), "before", ButtonOf("Buzz"))));
			CHECK_EQ(SentTo(World.Seller) + " / " + LostIn(Notices()), std::string("city Buzz Call Call / a button"));
			FCardWorld::Rewrite(Theirs, New);
			CHECK_EQ(SentTo(World.Seller) + " / " + Notices(), std::string("Call city Call / "));
		});

		Run("studio: a moved button that is gone, or may be one of two just alike, moves none of them, and that is told", [New]
		{
			const FCardWorld World(OneButton());
			World.Arrange(FJsonDoc::array({MoveTo(ButtonAt(1), "before", FieldAt("name"))}));
			const std::string Call = Called("Call");
			const st_id Theirs = FCardWorld::AddView(World.Screen, Together(New, AtPlace(Call, "before", ButtonOf("Call", R"(icon="phone" invisible="not id")"))));
			CHECK_EQ(SentTo(World.Seller) + " / " + LostIn(Notices()), std::string("city Call Call / a button"));
			FCardWorld::Rewrite(Theirs, Together(New, AtPlace(Call, "replace", "")));
			CHECK_EQ(SentTo(World.Seller) + " / " + LostIn(Notices()), std::string("city / a button"));
			FCardWorld::Rewrite(Theirs, New);
			CHECK_EQ(SentTo(World.Seller) + " / " + Notices(), std::string("Call city / "));
		});

		Run("studio: a kept button an administrator moved, and one just alike an app puts before it, are both kept, and neither is moved", []
		{
			const FUpdate Same{.Name = "just the same before it", .Arch = AtPlace(Called("Call"), "before", ButtonOf("Call", R"(icon="phone" invisible="not id")")), .Sellers = "", .Ours = "Call Call", .Unsure = "Call, Call"};
			CheckEach(OneButton(), FJsonDoc::array({MoveTo(ButtonAt(1), "before", FieldAt("name")), KeepTo(ButtonAt(1), SystemRole())}), {Same});
		});
	}

	void ButtonWordsTests()
	{
		Run("studio: words typed for a button stay on it when an app puts another one that does the same before it", []
		{
			for (const bool bKept : {false, true})
			{
				const FCardWorld World(OneButton());
				FJsonDoc Changes = FJsonDoc::array({SetAttribute(ButtonAt(1), "string", "Our words")});
				if (bKept)
				{
					Changes.push_back(KeepTo(ButtonAt(1), SystemRole()));
				}
				World.Arrange(Changes);
				CHECK_EQ(SentTo(World.Ada), std::string("Our words"));
				const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace(Called("Call"), "before", ButtonOf("Buzz")));
				CHECK_EQ(SentTo(World.Ada), std::string("Buzz Our words"));
				CHECK_EQ(SentTo(World.Seller), std::string(bKept ? "Buzz" : "Buzz Our words"));
				CHECK_EQ(Notices(), std::string());
				// Of two just alike nobody can say whose they are.
				FCardWorld::Rewrite(Theirs, AtPlace(Called("Call"), "before", ButtonOf("Call", R"(icon="phone" invisible="not id")")));
				CHECK_EQ(SentTo(World.Ada), std::string("Call Call"));
				CHECK(!Has(World.ScreenOf(World.Seller), "Our words"));
				CHECK(Has(Notices(), "has no place on it any more"));
				FCardWorld::TakeAway("ir.ui.view", Theirs);
				CHECK_EQ(SentTo(World.Ada), std::string("Our words"));
				CHECK_EQ(Notices(), std::string());
			}
		});
	}

	void ButtonVersionTests()
	{
		Run("studio: a kept button that was gone when the screen was published again is kept when it comes back, and so is what may be it", []
		{
			const FCardWorld World(TwoButtons());
			World.Arrange(KeptButton(2));
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace(Called("Ring"), "replace", ""));
			World.Arrange(FJsonDoc::array({SetAttribute(FieldAt("vat"), "string", "Number")}), 1);
			CHECK_EQ(SentTo(World.Seller), std::string("Call"));
			FCardWorld::Rewrite(Theirs, Writing(Called("Ring"), {{"string", "Phone"}}));
			CHECK_EQ(SentTo(World.Seller) + " / " + SentTo(World.Ada), std::string("Call / Call Phone"));
			CHECK_EQ(Notices(), std::string());
			FCardWorld::Rewrite(Theirs, Together(AtPlace(Called("Ring"), "replace", ""), AtPlace("//field[@name='lang']", "after", ButtonOf("Dial"))));
			CHECK_EQ(SentTo(World.Seller) + " / " + SentTo(World.Ada), std::string("Call / Call Dial"));
			CHECK_EQ(NamedIn(Notices()), std::string("Dial"));
		});

		Run("studio: once an administrator says whom each of several buttons is for, that counts, whatever was in doubt before", []
		{
			const FCardWorld World(OneButton());
			World.Arrange(KeptButton(1));
			const std::string Same = ButtonOf("Call", R"(icon="phone" invisible="not id")");
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace(Called("Call"), "before", Same));
			CHECK_EQ(SentTo(World.Seller) + " / " + SentTo(World.Ada), std::string(" / Call Call"));
			World.Arrange(KeptButton(2), 1);
			CHECK_EQ(SentTo(World.Seller) + " / " + SentTo(World.Ada), std::string("Call / Call Call"));
			CHECK_EQ(Notices(), std::string());
			FCardWorld::AddView(World.Screen, AtPlace("//field[@name='name']", "after", City));
			CHECK_EQ(SentTo(World.Seller) + " / " + SentTo(World.Ada), std::string("city Call / city Call Call"));
			CHECK_EQ(Notices(), std::string());
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(SentTo(World.Seller) + " / " + SentTo(World.Ada), std::string(" / city Call")); // the one left may be either, and what is new may be the other
		});

		Run("studio: a button an app puts into a kept part stays kept wherever it goes then, called otherwise too", []
		{
			const FCardWorld World(OneButton());
			World.Arrange(FJsonDoc::array({KeepTo(ElementAt("group", "top"), SystemRole())}));
			CHECK_EQ(SentTo(World.Seller), std::string("Call"));
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace("//field[@name='name']", "after", ButtonOf("Buzz")));
			CHECK_EQ(SentTo(World.Seller) + " / " + SentTo(World.Ada), std::string("Call / Buzz Call"));
			FCardWorld::Rewrite(Theirs, AtPlace("//group[@name='top']", "before", ButtonOf("Hum")));
			CHECK_EQ(SentTo(World.Seller) + " / " + SentTo(World.Ada), std::string("Call / Hum Call"));
		});

		Run("studio: of a version that remembers its buttons in another way all that is new is kept, and told", []
		{
			const FCardWorld World(OneButton());
			World.Arrange(KeptButton(1));
			AsSystem([](FEnv& Env)
			{
				const FRecordset Version = Base::Search(Env["studio.screen"], {{.Field = "state", .OperatorCode = ST_EQ, .Value = "published"}});
				const FJsonDoc Kept{{"|button|action_new_order#0123", FJsonDoc::array({SystemRole()})}};
				const std::string Things = FJsonDoc{{"open", FJsonDoc::object()}, {"kept", Kept}}.dump();
				Base::Write(Version, Env.Vals({{"things", Things}}));
				Env.Commit();
			});
			FCardWorld::AddView(World.Screen, AtPlace("//field[@name='name']", "after", City));
			CHECK_EQ(SentTo(World.Seller) + " / " + SentTo(World.Ada), std::string(" / city Call"));
			CHECK(Has(NamedIn(Notices()), "city"));
		});
	}

	void AppsStudioKeptButtonTestsEach()
	{
		OneButtonTests();
		SeveralButtonTests();
		MovedButtonTests();
		ButtonWordsTests();
		ButtonVersionTests();
	}
} // namespace

extern const FArea AppsStudioKeptButtonTests;
constinit const FArea AppsStudioKeptButtonTests("studio kept buttons", {}, AppsStudioKeptButtonTestsEach);
