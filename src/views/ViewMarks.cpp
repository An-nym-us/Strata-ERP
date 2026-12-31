// Marking where the elements of a view were written (ViewMarks.h).
#include "views/ViewMarks.h"
#include "Strata/Sdk.h"
#include "basics/Text.h"
#include "views/WholeXml.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// Walks every element, first to last, without calling itself once per level.
		template <typename EachType>
		struct FEachElement : pugi::xml_tree_walker
		{
			EachType Each;
			explicit FEachElement(EachType InEach)
				: Each(std::move(InEach))
			{
			}
			FEachElement(const FEachElement&) = delete;
			FEachElement& operator=(const FEachElement&) = delete;
			FEachElement(FEachElement&&) = delete;
			FEachElement& operator=(FEachElement&&) = delete;
			~FEachElement() override = default;
			bool for_each(pugi::xml_node& Node) override
			{
				if (Node.type() == pugi::node_element)
				{
					Each(Node);
				}
				return true;
			}
		};
		template <typename EachType>
		FEachElement(EachType) -> FEachElement<EachType>;

		void TakeAttribute(pugi::xml_node Node, const char* Name)
		{
			while (Node.remove_attribute(Name))
			{
			}
		}

		void TakeMarks(const pugi::xml_node& Node)
		{
			for (const char* Name : {WrittenIn, ChangedBy, AttributesBy})
			{
				TakeAttribute(Node, Name);
			}
		}

		// Writes one mark more behind those an element has under this name.
		void AddMark(const pugi::xml_node& Target, const char* Name, const std::string& Mark)
		{
			const std::string Before = Target.attribute(Name).value();
			WriteAttribute(Target, Name, (Before.empty() ? "" : Before + " ") + Mark);
		}
	} // namespace

	void FLineCounter::GoTo(size_t Place)
	{
		for (const size_t End = std::min(Place, Text.size()); At < End;)
		{
			const bool bEnds = Text.at(At) == '\n';
			++At;
			if (bEnds)
			{
				++LineNow;
				LineBegan = At;
			}
		}
	}

	void MarkElements(pugi::xml_document& Document, std::string_view Text, const std::string& Whose)
	{
		FLineCounter Lines(Text);
		FEachElement Marking([&](pugi::xml_node& Node)
		{
			TakeMarks(Node); // one an author wrote says nothing
			Lines.GoTo(NumberAs<size_t>(std::max<std::ptrdiff_t>(Node.offset_debug(), 0)));
			WriteAttribute(Node, WrittenIn, Whose + ":" + std::to_string(Lines.Line()));
		});
		Document.traverse(Marking);
	}

	void NoteChange(const pugi::xml_node& Target, const pugi::xml_node& Change)
	{
		const pugi::xml_attribute Mark = Change.attribute(WrittenIn);
		if (!Mark || Target.type() != pugi::node_element)
		{
			return;
		}
		const std::string Said = Mark.value();
		AddMark(Target, ChangedBy, Said);
		if (std::string_view(Change.name()) == "attribute")
		{
			AddMark(Target, AttributesBy, Said.substr(0, Said.find(':') + 1) + Change.attribute("name").value());
		}
	}

	bool IsMark(std::string_view Attribute) noexcept
	{
		return Attribute == WrittenIn || Attribute == ChangedBy || Attribute == AttributesBy;
	}

	std::string MarksOf(const pugi::xml_node& Node)
	{
		const std::string From = Node.attribute(WrittenIn).value();
		const std::string Changed = Node.attribute(ChangedBy).value();
		return Changed.empty() ? From : From + " " + Changed;
	}

	int OwnLineIn(std::string_view Marks)
	{
		const std::string Own = std::string(OwnMark) + ":";
		const size_t Last = Marks.rfind(Own);
		int Line = 0;
		if (Last != std::string_view::npos)
		{
			ReadNumber(Marks.substr(Last + Own.size()), Line); // up to the space before the next mark
		}
		return Line;
	}

	bool HasWritten(const pugi::xml_node& Node, std::string_view Attribute, std::string_view Whose)
	{
		const std::string Mark = std::string(Whose) + ":";
		const std::vector<std::string> Set = Split(Node.attribute(AttributesBy).value(), ' ');
		return std::string_view(Node.attribute(WrittenIn).value()).starts_with(Mark) || std::ranges::find(Set, Mark + std::string(Attribute)) != Set.end();
	}

	void ForgetMarks(const pugi::xml_node& Top)
	{
		pugi::xml_node From = Top;
		TakeMarks(From);
		FEachElement Taking([](pugi::xml_node& Node)
		{ TakeMarks(Node); });
		From.traverse(Taking);
	}

	void ForgetAttributeMarks(const pugi::xml_node& Top)
	{
		pugi::xml_node From = Top;
		TakeAttribute(From, AttributesBy);
		FEachElement Taking([](pugi::xml_node& Node)
		{ TakeAttribute(Node, AttributesBy); });
		From.traverse(Taking);
	}

} // namespace Strata::Core
