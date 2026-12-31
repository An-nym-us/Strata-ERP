// Studio: a field that stands twice on a form. Each of the two is named by its number, is arranged by itself, and is remembered as what
// it was kept to while apps change the screen.
#include "Harness.h"
#include "Strata/Server.h"
#include "StudioCard.h"
#include "StudioWorld.h"

#include <pugixml.hpp>

#include <initializer_list>
#include <string>

using namespace Strata;
using namespace StudioTests;

namespace
{
	const char* const City = R"(<field name="city"/>)";

	// A form that shows the address for mail twice, the second time called otherwise.
	std::string TwiceOnCard()
	{
		return R"(<group name="top"><field name="email"/><field name="name"/></group><group name="more"><field name="email" string="Second"/><field name="vat"/></group>)";
	}
	FJsonDoc MailAt(int Nth)
	{
		return ElementAt("field", "email", Nth);
	}

	// Each of the fields for the address that somebody is sent: what it is called, what it says of itself and when it is hidden.
	std::string MailsOf(const Server::FHeaders& Who)
	{
		const std::string Arch = FStudioWorld::ScreenOf(Who);
		pugi::xml_document Document;
		CHECK(Document.load_buffer(Arch.data(), Arch.size()));
		std::string Out;
		for (const pugi::xpath_node& One : Document.select_nodes("//field[@name='email']"))
		{
			const pugi::xml_node Node = One.node();
			Out += (Out.empty() ? "" : ", ") + std::string(Node.parent().attribute("name").value());
			for (const char* Attribute : {"string", "help", "invisible"})
			{
				const std::string Value = Node.attribute(Attribute).value();
				Out += Value.empty() ? std::string() : " " + Value;
			}
		}
		return Out;
	}

	void TwoOfANameTests()
	{
		Run("studio: of a field that stands twice on a form each is called, hidden, kept and shown at times by itself", []
		{
			for (const int Nth : {1, 2})
			{
				const FCardWorld World(TwiceOnCard());
				const auto Which = [Nth](const std::string& First, const std::string& Second)
				{ return Nth == 1 ? First : Second; };
				World.Arrange(FJsonDoc::array({SetAttribute(MailAt(Nth), "string", "Ours"), SetAttribute(MailAt(Nth), "help", "Said")}));
				CHECK_EQ(MailsOf(World.Seller), Which("top Ours Said, more Second", "top, more Ours Said"));
				World.Arrange(FJsonDoc::array({SetAttribute(MailAt(Nth), "invisible", "1")}), 1);
				CHECK_EQ(MailsOf(World.Seller), Which("top 1, more Second", "top, more Second 1"));
				World.Arrange(FJsonDoc::array({OnlyWhen(MailAt(Nth), "invisible", R"([["vat", "=", false]])")}), 2);
				const std::string At = MailsOf(World.Seller);
				CHECK(At.starts_with(Which("top not", "top, more Second not")) || At.starts_with(Which("top (", "top, more Second (")));
				CHECK_EQ(At.ends_with("more Second"), Nth == 1);
				World.Arrange(FJsonDoc::array({KeepTo(MailAt(Nth), SystemRole())}), 3);
				CHECK_EQ(MailsOf(World.Seller), Which("more Second", "top"));
				CHECK_EQ(MailsOf(World.Ada), std::string("top, more Second"));
				World.Arrange(FJsonDoc::array(), 4);
				CHECK_EQ(MailsOf(World.Seller), std::string("top, more Second"));
			}
		});

		Run("studio: the second of two fields of a name that is moved before the first has its number from then on", []
		{
			const FCardWorld World(TwiceOnCard());
			World.Arrange(FJsonDoc::array({MoveTo(MailAt(2), "before", MailAt(1)), SetAttribute(MailAt(1), "help", "Of the second"), SetAttribute(MailAt(2), "help", "Of the first"), KeepTo(MailAt(2), SystemRole())}));
			CHECK_EQ(MailsOf(World.Ada), std::string("top Second Of the second, top Of the first"));
			CHECK_EQ(MailsOf(World.Seller), std::string("top Second Of the second"));
			FCardWorld::AddView(World.Screen, AtPlace("//group[@name='top']", "before", City));
			CHECK_EQ(MailsOf(World.Seller), std::string("top Second Of the second"));
			CHECK_EQ(Notices(), std::string());
		});

		Run("studio: each of two fields of a name stays kept as it was while there are two, and both are where one goes or a third comes", []
		{
			for (const int Nth : {1, 2})
			{
				const FCardWorld World(TwiceOnCard());
				World.Arrange(FJsonDoc::array({KeepTo(MailAt(Nth), SystemRole())}));
				const std::string Open = Nth == 1 ? "more Second" : "top";
				CHECK_EQ(MailsOf(World.Seller), Open);
				const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace("//field[@name='vat']", "after", City));
				CHECK_EQ(MailsOf(World.Seller), Open);
				CHECK_EQ(Notices(), std::string());
				for (const char* Gone : {"(//field[@name='email'])[1]", "(//field[@name='email'])[2]"})
				{
					FCardWorld::Rewrite(Theirs, AtPlace(Gone, "replace", ""));
					CHECK_EQ(MailsOf(World.Seller), std::string());
					CHECK(!NamedIn(Notices()).empty());
				}
				for (const char* Where : {"before", "after"})
				{
					FCardWorld::Rewrite(Theirs, AtPlace("//group[@name='top']", Where, R"(<field name="email" string="Third"/>)"));
					CHECK_EQ(MailsOf(World.Seller), std::string());
					CHECK_EQ(MailsOf(World.Ada).empty(), false);
					CHECK(!NamedIn(Notices()).empty());
				}
				FCardWorld::TakeAway("ir.ui.view", Theirs);
				CHECK_EQ(MailsOf(World.Seller), Open);
				CHECK_EQ(Notices(), std::string());
			}
		});

		Run("studio: a field that stands once and is kept stays kept both times once an app shows it twice, before it and after it", []
		{
			const FCardWorld World(R"(<group name="top"><field name="name"/></group><group name="more"><field name="email"/></group>)");
			World.Arrange(FJsonDoc::array({SetAttribute(MailAt(1), "help", "Private"), KeepTo(MailAt(1), SystemRole())}));
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace("//field[@name='name']", "after", R"(<field name="email" string="Again"/>)"));
			CHECK_EQ(MailsOf(World.Seller), std::string());
			CHECK(!Has(World.ScreenOf(World.Seller), "Private"));
			FCardWorld::Rewrite(Theirs, AtPlace("//group[@name='more']", "after", R"(<field name="email" string="Again"/>)"));
			CHECK_EQ(MailsOf(World.Seller), std::string());
			CHECK(!Has(World.ScreenOf(World.Seller), "Private"));
		});
	}

	void AppsStudioTwiceTestsEach()
	{
		TwoOfANameTests();
	}
} // namespace

extern const FArea AppsStudioTwiceTests;
constinit const FArea AppsStudioTwiceTests("studio two of a name", {}, AppsStudioTwiceTestsEach);
