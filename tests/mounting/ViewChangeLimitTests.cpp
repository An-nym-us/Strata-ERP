// What changes to a view may do to the server (src/views/ViewChanger.h, ElementSearch.h): how deep they may make it between
// two of them, what an XPath costs in a view that was changed, where an element may be moved, and how long the roles are
// that go with what is put in place of an element; and what they make when the memory runs out in the middle of one. On
// documents alone: nothing is saved.
#include "Harness.h"
#include "Strata/Sdk.h"
#include "worlds/XmlMemory.h"

#include "views/ViewChanger.h"
#include "views/WholeXml.h"
#include "views/XmlShape.h"

#include <pugixml.hpp>

#include <array>
#include <cstddef>
#include <new>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

using namespace Strata;

namespace
{
	std::string Repeated(std::string_view One, size_t Times)
	{
		std::string Out;
		for (size_t Nth = 0; Nth < Times; ++Nth)
		{
			Out += One;
		}
		return Out;
	}

	// The view after these changes, or why one of them is refused.
	std::string Changed(const std::string& View, const std::string& Changes, Core::EChangedBy By = Core::EChangedBy::App)
	{
		pugi::xml_document Document;
		pugi::xml_document Specs;
		if (!Document.load_string(View.c_str()) || !Specs.load_string(("<data>" + Changes + "</data>").c_str()))
		{
			return "no XML";
		}
		Core::FViewChanger Changer(Document);
		try
		{
			for (const pugi::xml_node& Spec : Specs.document_element().children())
			{
				Changer.ApplySpec(Spec, By);
			}
		}
		catch (const FError& Problem)
		{
			return Problem.what();
		}
		std::ostringstream Out;
		Document.print(Out, "", pugi::format_raw);
		return Out.str();
	}

	// The first "n" of FoundBy()'s elements that is not there any more.
	std::string MissingFrom(const std::string& After)
	{
		for (int Nth = 0; Nth <= 11; ++Nth)
		{
			if (!Has(After, "n=\"" + std::to_string(Nth) + "\""))
			{
				return std::to_string(Nth);
			}
		}
		return "none";
	}

	// "n" of the element an expression finds first, after the changes `Before`.
	std::string FoundBy(const std::string& Expression, const std::string& Before = "")
	{
		const std::string View = R"(<form n="0"><g n="1"><a n="2"><b n="3"/><a n="4"><b n="5"/></a><b n="6"/></a><b n="7"/></g><g n="8"><a n="9"><b n="10"/></a></g><b n="11"/></form>)";
		const std::string After = Changed(View, Before + "<xpath expr=\"" + Expression + R"(" position="attributes"><attribute name="n">found</attribute></xpath>)");
		return Has(After, "n=\"found\"") ? MissingFrom(After) : After;
	}
	// A change that finds something and does nothing.
	std::string Looking(const std::string& Expression)
	{
		return "<xpath expr=\"" + Expression + R"(" position="attributes"/>)";
	}

	void DepthTests()
	{
		Run("view changes: a view is no deeper than a view may be between two changes either", []
		{
			// Each change puts 60 elements into the innermost; the last takes all away again.
			const std::string Deeper = "<x position=\"replace\">" + Repeated("<g>", 60) + "<x/>" + Repeated("</g>", 60) + "</x>";
			const std::string Away = R"(<xpath expr="/form" position="replace"><form/></xpath>)";
			CHECK_EQ(Changed("<form><x/></form>", Deeper + Away), std::string("<form/>"));
			CHECK(Has(Changed("<form><x/></form>", Deeper + Deeper + Away), "with the changes made to it so far, the elements of the view are nested more than 100 deep"));
			// Moved into each other, as well as written.
			const std::string Moved = R"(<x position="replace">)" + Repeated("<g>", 60) + "<x/>" + Repeated("</g>", 60) + R"(</x><y position="after"><h>)" + Repeated("<g>", 60) + "<z/>" + Repeated("</g>", 60) + R"(</h></y><z position="after"><xpath expr="/form/g" position="move"/></z>)";
			CHECK(Has(Changed("<form><x/><y/></form>", Moved + Away), "nested more than 100 deep"));
		});

		Run("view changes: an element is taken away however deep it is, and what stands beside it stays", []
		{
			constexpr int Levels = 200000; // one call for each would be past the end of any stack
			pugi::xml_document Document;
			pugi::xml_node Form = Document.append_child("form");
			pugi::xml_node At = Form.append_child("a");
			Form.append_child("b");
			for (int Level = 0; Level < Levels; ++Level)
			{
				At.append_child(pugi::node_pcdata).set_value("t");
				At = At.append_child("g");
			}
			Core::RemoveElement(Form.first_child());
			std::ostringstream Out;
			Document.print(Out, "", pugi::format_raw);
			CHECK_EQ(Out.str(), std::string("<form><b/></form>"));
		});
	}

	void SearchTests()
	{
		Run("view changes: the first element an XPath finds is the first in the view, whatever was moved before", []
		{
			const std::string Second = R"(<a n="9" position="after"><g n="1" position="move"/></a>)"; // g 1 with all in it goes behind a 9
			struct FCase
			{
				const char* Expression;
				const char* AsWritten;
				const char* AfterMove;
			};
			for (const FCase& One : {FCase{.Expression = "//b", .AsWritten = "3", .AfterMove = "10"}, FCase{.Expression = "(//b)[2]", .AsWritten = "5", .AfterMove = "3"}, FCase{.Expression = "(//b)[last()]", .AsWritten = "11", .AfterMove = "11"}, FCase{.Expression = "(//b | //a)[last()]", .AsWritten = "11", .AfterMove = "11"}, FCase{.Expression = "(//a/b | //g/b)[last()]", .AsWritten = "10", .AfterMove = "7"},
			                         FCase{.Expression = "//g/b | //a", .AsWritten = "2", .AfterMove = "9"}, FCase{.Expression = "((//a)[2]/b | //b[@n='11'])[1]", .AsWritten = "5", .AfterMove = "3"}, FCase{.Expression = "(//b/@n | //a/@n)[3]/..", .AsWritten = "4", .AfterMove = "2"}, FCase{.Expression = "(//a[@n='4']/ancestor::*)[1]", .AsWritten = "0", .AfterMove = "0"},
			                         FCase{.Expression = "//b[@n='6']/preceding-sibling::*[1]", .AsWritten = "4", .AfterMove = "4"}, FCase{.Expression = "(((//b)))[4]", .AsWritten = "7", .AfterMove = "6"}, FCase{.Expression = "(//b)[@n='7' or @n='6'][1]", .AsWritten = "6", .AfterMove = "6"}, FCase{.Expression = "(//a[contains(@n, '4')]) /b", .AsWritten = "5", .AfterMove = "5"}})
			{
				CHECK_EQ(One.Expression + std::string(" ") + FoundBy(One.Expression), One.Expression + std::string(" ") + One.AsWritten);
				CHECK_EQ(One.Expression + std::string(" ") + FoundBy(One.Expression, Second), One.Expression + std::string(" ") + One.AfterMove);
			}
		});

		Run("view changes: an XPath that compares every two of what it finds is not run", []
		{
			constexpr auto NotRun = std::to_array<std::pair<const char*, const char*>>({
				{"//a[contains(@x | @y, 'q')]", "a condition in [ ] holds a |"},
				{"//a[@* = @*]", "reads children once"},
				{"//a[b = @*]", "reads children once"},
				{"//a[attribute::node() = b]", "reads children once"},
				{"//a[contains(@x, @y)]", "contains() is taken only with what it looks for written in quotes"},
				{"//a[contains(concat(@x, 'q'), concat('q', 'r'))]", "contains() is taken only"},
				{"//a[translate(@x, 'q', @y)]", "translate() is taken only"},
				{"//a[substring-before(@x, @y)]", "substring-before() is taken only"},
				{"//a[substring-after(@x, @y)]", "substring-after() is taken only"},
				{"//a[lang('en')]", "lang() is not taken"},
				{"//a[namespace-uri(b)='x']", "namespace-uri() is not taken"},
				{"$f1", "it names a variable ($)"},
				{"(//a)[1] | $f1", "it names a variable ($)"},
			});
			for (const auto& [Expression, Why] : NotRun)
			{
				const std::string Said = FoundBy(Expression);
				CHECK_EQ(Expression + std::string(" ") + (Has(Said, Why) ? Why : Said), Expression + std::string(" ") + Why);
			}
			// What a text holds is only text, and one attribute with another is taken.
			CHECK_EQ(FoundBy("//b[not(@n='$f1|@*') and @n &gt; 5]"), std::string("6"));
			CHECK_EQ(FoundBy("//b[contains(concat(' ', @n, ')'), ' 7)')]"), std::string("7"));
			CHECK_EQ(FoundBy("//b[@n = @n and @* = '10']"), std::string("10"));
		});

		// What is counted is asked with a view that takes little time to go through; the changes that are too many are refused.
		Run("view changes: what an XPath asks for and searches for counts, and so does putting what it finds in order", []
		{
			const std::string View = "<form>" + Repeated("<a c='" + std::string(100000, 'c') + "'/>", 5) + "<b/></form>"; // half a million characters: one look
			const auto Fits = [&](const std::string& Expression, size_t Times)
			{ return !Has(Changed(View, Repeated(Looking(Expression + " | /form"), Times)), "go through more than"); };
			CHECK(Fits("//b", 100)); // three looks each: for the change, for the expression, and to have its two elements in order
			CHECK(Fits("//b[@c or @d]", 100) && !Fits("//b[" + Repeated("@d or ", 30) + "@c]", 100));
			CHECK(Fits("//b[contains(@d, 'cc')]", 100) && !Fits("//b[contains(@d, '" + std::string(200, 'c') + "')]", 100));
			CHECK(!Fits("//b[hasclass('" + std::string(200, 'c') + "')]", 100));
			CHECK(Fits("//b[@c='" + std::string(200, 'c') + "']", 100));                          // compared, not searched for
			CHECK(Fits("(//b)", 450) && !Fits("(//b | //a)", 450));                               // four looks, and five
			CHECK(!Fits("//b[" + Repeated("string(", 30) + "@c" + Repeated(")", 30) + "]", 100)); // each goes through all of it again
			// An element written as itself is looked for by each of its attributes.
			CHECK(!Has(Changed(View, Repeated("<b position='attributes'/>", 500)), "go through more than"));
			std::string Much = "<b";
			for (int Nth = 0; Nth < 10; ++Nth)
			{
				Much += " a" + std::to_string(Nth) + "=''";
			}
			CHECK(Has(Changed(View, Repeated(Much + " position='attributes'/>", 500)), "go through more than"));
			// Which number is larger is asked of each child, with all of the attribute read again: 100,000 letters and 999 children.
			const std::string Wide = "<form><a x='" + std::string(100000, 'x') + "' y='1'>" + Repeated("<b/>", 999) + "</a></form>";
			const auto Compared = [&](const std::string& Condition, size_t Times)
			{ return !Has(Changed(Wide, Repeated(Looking("//a[" + Condition + "] | /form"), Times)), "go through more than"); };
			CHECK(Compared("b &lt; @x", 5) && !Compared("b &lt; @x", 15) && !Compared("@x &gt; b", 15));
			CHECK(Compared("b = @x", 15) && Compared("@y &gt; 0", 15));
		});

		Run("view changes: the names of elements count as the characters of a view too", []
		{
			pugi::xml_document Document;
			CHECK(Document.load_string(R"(<form><ab c="de">fgh</ab></form>)"));
			CHECK_EQ(std::to_string(Core::XmlShape(Document).Characters), std::string("12"));
		});

		// One word as long as all of them, so that what is counted is refused before much is done.
		Run("view changes: lists of words and roles count each time they are taken apart, and long changes each time they are gone through", []
		{
			const std::string Long(100000, 'r');
			const std::string Spent = "go through more than";
			const std::string View = "<form><g and_groups='" + Long + "' class='" + Long + "'><q/></g><z/></form>";
			const auto Attribute = [&](const std::string& One, size_t Times, Core::EChangedBy By)
			{ return !Has(Changed(View, "<g position='attributes'>" + Repeated(One, Times) + "</g>", By), Spent); };
			const char* const Roles = "<attribute name='and_groups'>a.b</attribute>";
			const char* const Words = "<attribute name='class' add='b'/>";
			CHECK(Attribute(Roles, 150, Core::EChangedBy::Layer) && !Attribute(Roles, 160, Core::EChangedBy::Layer));
			CHECK(Attribute(Words, 305, Core::EChangedBy::App) && !Attribute(Words, 320, Core::EChangedBy::App));
			CHECK(Attribute("<attribute name='class'>b</attribute>", 900, Core::EChangedBy::App));
			// Out of the element with the roles, and in again; and another in its place.
			const auto Layered = [&](const std::string& Changes, size_t Times)
			{ return !Has(Changed("<form><g groups='" + Long + "'><q/></g><z/></form>", Repeated(Changes, Times), Core::EChangedBy::Layer), Spent); };
			const std::string Moves = "<z position='after'><q position='move'/></z><g position='inside'><q position='move'/></g>";
			CHECK(Layered(Moves, 31) && !Layered(Moves, 35));
			CHECK(Layered("<g position='replace'><g/></g>", 100) && !Layered("<g position='replace'><g/></g>", 200));
			const auto Replaced = [&](size_t Times)
			{ return !Has(Changed("<form><a/><b/></form>", Repeated("<a position='replace'><a/></a>", Times) + "<b position='inside'>" + std::string(950000, 'x') + "</b>"), Spent); };
			CHECK(Replaced(500) && !Replaced(990));
		});
	}

	void PlaceTests()
	{
		Run("view changes: an element is moved beside itself without a change, and into itself or its own place never", []
		{
			const std::string View = "<form><g><a/><b/></g><c/></form>";
			CHECK_EQ(Changed(View, R"(<a position="before"><a position="move"/></a>)"), View);
			CHECK_EQ(Changed(View, R"(<a position="after"><a position="move"/><c position="move"/></a>)"), std::string("<form><g><a/><c/><b/></g></form>"));
			CHECK_EQ(Changed(View, R"(<b position="after"><c position="move"/><c position="move"/><n/></b>)"), std::string("<form><g><a/><b/><c/><n/></g></form>"));
			CHECK_EQ(Changed(View, R"(<a position="replace"><w/><b position="move"/></a>)"), std::string("<form><g><w/><b/></g><c/></form>"));
			for (const char* Impossible : {R"(<a position="inside"><g position="move"/></a>)", R"(<a position="after"><g position="move"/></a>)", R"(<a position="before"><g position="move"/></a>)",
			                               R"(<a position="inside"><a position="move"/></a>)", R"(<a position="replace"><a position="move"/></a>)"})
			{
				CHECK_EQ(Impossible + std::string(Has(Changed(View, Impossible), "cannot be moved there") ? "" : " was made"), std::string(Impossible));
			}
			CHECK_EQ(Changed(View, R"(<c position="after">words<n/><m/></c>)"), std::string("<form><g><a/><b/></g><c/>words<n/><m/></form>"));
			CHECK(Has(Changed(View, R"(<xpath expr="/" position="replace"><n/></xpath>)"), "name its top element")); // said, not left out without a word
		});
	}

	void RoleLengthTests()
	{
		Run("view changes: the roles that go with what is put in place of an element are no longer than a view", []
		{
			const std::string Roles = Repeated("a.b,", 2500); // 10,000 letters, asked for by every element put there
			const auto Put = [&](size_t Times)
			{ return Changed("<form><g groups=\"" + Roles + "\"/></form>", R"(<g position="replace">)" + Repeated("<q/>", Times) + "</g>", Core::EChangedBy::Layer); };
			CHECK(Put(99).starts_with("<form><q "));
			CHECK(Has(Put(101), "the roles that go with what is put in place of an element, or moved, take more than 1000000 characters"));
		});

		Run("view changes: roles and words are each there once, in the order they came", []
		{
			CHECK_EQ(Changed(R"(<form><g class="a b c b"/></form>)", R"(<g position="attributes"><attribute name="class" remove="b d" add="e a e" separator=" "/></g>)"), std::string(R"(<form><g class="a c e"/></form>)"));
			CHECK_EQ(Changed(R"(<form><g groups="a.b" and_groups="a.c;a.d"/></form>)", R"(<g position="replace"><q groups="a.c" and_groups="a.e"/></g>)", Core::EChangedBy::Layer), std::string(R"(<form><q groups="a.c" and_groups="a.e;a.b;a.d"/></form>)"));
		});

		Run("view changes: what a layer moves out of several elements asks for the roles of each, the nearest first", []
		{
			CHECK_EQ(Changed(R"(<form><g groups="a.b"><h groups="a.c" and_groups="a.d"><i groups="a.b"><q and_groups="a.d"/></i></h></g><z/></form>)", R"(<z position="after"><q position="move"/></z>)", Core::EChangedBy::Layer),
			         std::string(R"(<form><g groups="a.b"><h groups="a.c" and_groups="a.d"><i groups="a.b"/></h></g><z/><q and_groups="a.d;a.b;a.c"/></form>)"));
		});

		Run("view changes: an element is told of in 500 letters at the most", []
		{
			pugi::xml_document Document;
			pugi::xml_node Node = Document.append_child("a");
			pugi::xml_attribute Attribute = Node.append_attribute("b");
			Attribute.set_value(std::string(493, 'x').c_str());
			CHECK_EQ(Core::DescribeElement(Node), "<a b=\"" + std::string(493, 'x') + "\">"); // 500 before its end
			Attribute.set_value(std::string(494, 'x').c_str());
			CHECK_EQ(Core::DescribeElement(Node), "<a b=\"" + std::string(494, 'x') + "...>");
		});
	}

	// What changes make of a view, or why not; where the library has no memory for a part of it, std::bad_alloc.
	std::string WithoutHalves(const std::string& View, const std::string& Changes, Core::EChangedBy By)
	{
		pugi::xml_document Document;
		pugi::xml_document Specs;
		Core::ReadXml(Document, View);
		Core::ReadXml(Specs, "<data>" + Changes + "</data>");
		Core::FViewChanger Changer(Document);
		try
		{
			for (const pugi::xml_node& Spec : Specs.document_element().children())
			{
				Changer.ApplySpec(Spec, By);
			}
		}
		catch (const FError& Problem)
		{
			return Problem.what();
		}
		return Core::PrintedXml(Document);
	}

	void MemoryTests()
	{
		// Longer than what the library asks for at once, so that each such text is a piece of its own.
		const std::string Long(40000, 'r');

		Run("view changes: without memory for all of a change it is refused, and nothing loses its roles", [ManyLetters = std::string(Long)]
		{
			const std::string View = "<form><g groups='a.b'><q name='n'/></g><h/><z/></form>";
			const std::string Put = "<w groups='" + ManyLetters + "' help='" + ManyLetters + "'><b groups='a.c'>" + ManyLetters + "</b>t</w>";
			const auto Tried = [&](const std::string& Changes, Core::EChangedBy By)
			{
				CHECK(RefusedOrWhole<std::bad_alloc>([&]
				{ return WithoutHalves(View, Changes, By); }) > 3);
			};
			for (const char* Where : {"inside", "before", "after", "replace"})
			{
				Tried("<h position='" + std::string(Where) + "'>" + Put + "</h>", Core::EChangedBy::App);
			}
			Tried("<h position='replace'><v help='" + ManyLetters + "'>$0</v></h><h position='attributes'><attribute name='groups'>" + ManyLetters + "</attribute></h><h position='replace'><v>$0</v></h>", Core::EChangedBy::App);
			Tried("<q position='attributes'><attribute name='and_groups'>" + ManyLetters + "</attribute><attribute name='class' add='" + ManyLetters + "'/></q><z position='after'><q position='move'/></z>", Core::EChangedBy::Layer);
			Tried("<xpath expr='(//q | //z)[1]' position='after'>" + Put + "</xpath>", Core::EChangedBy::Layer);
		});

		Run("view changes: an attribute without memory for its name or its value is not left there half", [ManyLetters = std::string(Long)]
		{
			const auto Written = [&](const std::string& Name, const std::string& Value)
			{
				return RefusedOrWhole<std::bad_alloc>([&]
				{
					pugi::xml_document Document;
					Core::WriteAttribute(Core::AppendWholeCopy(Document, pugi::xml_document().append_child("a")), Name.c_str(), Value);
					return Core::PrintedXml(Document);
				});
			};
			CHECK(Written("groups", ManyLetters) >= 2);
			CHECK(Written(ManyLetters, "x") >= 2);
		});

		Run("view changes: XML is read as the library reads it, and without memory not at all", [ManyLetters = std::string(Long)]
		{
			const auto Read = [&](const std::string& Text)
			{
				pugi::xml_document Document;
				const std::string Said = Core::ReadXml(Document, Text).description();
				return Said + " " + Core::PrintedXml(Document);
			};
			CHECK_EQ(Read("<a b='c'> d </a>"), "No error <a b=\"c\"> d </a>");
			CHECK(Read("<a><b></a>").starts_with("Start-end tags mismatch"));
			CHECK(Read("").starts_with("No document element found"));
			CHECK(RefusedOrWhole<std::bad_alloc>([&]
			{ return Read("<a b='" + ManyLetters + "'>" + Repeated("<c d='e'/>", 2000) + "</a>"); }) > 3);
		});
	}

	void MountingViewChangeLimitTestsEach()
	{
		MemoryTests();
		DepthTests();
		SearchTests();
		PlaceTests();
		RoleLengthTests();
	}
} // namespace

extern const FArea MountingViewChangeLimitTests;
constinit const FArea MountingViewChangeLimitTests("view changes", {}, MountingViewChangeLimitTestsEach);
