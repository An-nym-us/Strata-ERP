// Looking a printed document over before anybody prints it (Paper.h).
#include "Paper.h"
#include "ScreenFields.h"

#include <Strata/Base.h>
#include <pugixml.hpp>

#include <array>
#include <map>
#include <utility>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	// What the printing (src/documents/Filling.cpp) passes over, or stumbles on.
	enum class EPaperFault : uint8_t
	{
		Misplaced,
		Condition,
		Writing
	};
	// Each fault with what it is about, and how often it is there.
	using FPaperFaults = std::map<std::pair<EPaperFault, std::string>, int>;

	bool IsNumber(uint32_t Type)
	{
		return Type == ST_F_INT || Type == ST_F_FLOAT || Type == ST_F_MONETARY;
	}

	// review: this says what FFilling reads (src/documents/Filling.cpp), part by part, and has to be changed with it
	class FPaperReading
	{
	public:
		FPaperFaults Faults{};

		explicit FPaperReading(const FRecordset& InHolder)
			: Holder(InHolder)
		{
		}
		FPaperReading(const FPaperReading&) = delete;
		FPaperReading& operator=(const FPaperReading&) = delete;
		FPaperReading(FPaperReading&&) = delete;
		FPaperReading& operator=(FPaperReading&&) = delete;
		~FPaperReading() = default;

		void Read(const std::string& Arch)
		{
			pugi::xml_document Document;
			// not fuzzed: the engine read and bounded it before
			Document.load_buffer(Arch.data(), Arch.size());
			for (const pugi::xml_node& Part : Document.document_element().children())
			{
				ReadPart(Part);
			}
		}

	private:
		const FRecordset& Holder;

		void Note(EPaperFault Fault, const std::string& About)
		{
			++Faults[{Fault, About}];
		}

		static std::string Called(const pugi::xml_node& Node)
		{
			return std::string(Node.name()) + " " + Node.attribute("name").value();
		}

		static bool IsElement(const pugi::xml_node& Node)
		{
			return Node.type() == pugi::node_element;
		}

		void ReadPart(const pugi::xml_node& Part)
		{
			const std::string_view Tag = Part.name();
			if (Tag == "field" && Part.child("list"))
			{
				ReadTable(Part);
			}
			else if (Tag == "field")
			{
				ReadField(Holder, Part);
			}
			else if (Tag == "group" || Tag == "title" || Tag == "p")
			{
				ReadFields(Holder, Part, Tag == "group");
			}
			else if (IsElement(Part))
			{
				Note(EPaperFault::Misplaced, "document/" + Called(Part));
			}
		}

		// The fields that stand in a group, a title or the list of a table. `bAsked`: whether their conditions are looked at.
		void ReadFields(const FRecordset& Of, const pugi::xml_node& Outer, bool bAsked)
		{
			for (const pugi::xml_node& Node : Outer.children())
			{
				if (IsElement(Node) && (std::string_view(Node.name()) != "field" || std::string_view(Outer.name()) == "p"))
				{
					Note(EPaperFault::Misplaced, std::string(Outer.name()) + "/" + Called(Node));
				}
				else if (IsElement(Node))
				{
					ReadField(Of, Node);
					if (Node.attribute("domain") && !bAsked)
					{
						Note(EPaperFault::Condition, Called(Node));
					}
				}
			}
		}

		// A field that prints its own value: nothing within it is printed.
		void ReadField(const FRecordset& Of, const pugi::xml_node& Node)
		{
			for (const pugi::xml_node& Inner : Node.children())
			{
				if (IsElement(Inner))
				{
					Note(EPaperFault::Misplaced, Called(Node) + "/" + Called(Inner));
				}
			}
			const st_field_slot* const Slot = Studio::SlotOf(Of, Node.attribute("name").value());
			const std::string_view Written = Node.attribute("widget").value();
			// The printing follows a path to another record for its words alone, and stops at one that is to be money or a day.
			if ((Written == "monetary" && !(Slot && IsNumber(Slot->type))) || (Written == "date" && !(Slot && Slot->type == ST_F_DATETIME)))
			{
				Note(EPaperFault::Writing, Node.attribute("name").value());
			}
		}

		void ReadTable(const pugi::xml_node& Table)
		{
			const std::string Name = Table.attribute("name").value();
			const st_field_slot* const Slot = Studio::SlotOf(Holder, Name);
			if (!Slot || (Slot->type != ST_F_ONE2MANY && Slot->type != ST_F_MANY2MANY))
			{
				Note(EPaperFault::Misplaced, Called(Table) + "/list");
				return;
			}
			for (const pugi::xml_node& Inner : Table.children())
			{
				if (IsElement(Inner) && Inner != Table.child("list"))
				{
					Note(EPaperFault::Misplaced, Called(Table) + "/" + Called(Inner));
				}
			}
			ReadFields(Holder.Related(Name), Table.child("list"), false);
		}
	};

	[[noreturn]] void RefuseFault(EPaperFault Fault, const std::string& About)
	{
		if (Fault == EPaperFault::Condition)
		{
			throw FError(LOCTEXT("PaperCondition", "What stands in a title or in a table has no condition of its own. Give one to the whole title or table."));
		}
		if (Fault == EPaperFault::Writing)
		{
			throw FError(FLocText::Format(LOCTEXT("PaperWriting", "'{0}' cannot be written that way: only a number is an amount of money, and only a moment is a day."), About));
		}
		throw FError(LOCTEXT("PaperMisplaced", "A part stands where it would not be printed."));
	}

	// A value of a condition as the search takes it: what the printing makes of it when it is read again.
	FValue ValueOf(const Studio::FDocument& Said)
	{
		return Said.is_string() ? FValue(std::string_view(Said.get_ref<const std::string&>())) : Said.is_number_integer()            ? FValue(Said.get<int64_t>())
		                                                                                     : Said.is_number_float()                ? FValue(Said.get<double>())
		                                                                                     : Said.is_boolean() && Said.get<bool>() ? FValue(true)
		                                                                                                                             : FValue();
	}

	st_op OperatorOf(const std::string& Written)
	{
		static constexpr std::array<std::pair<std::string_view, st_op>, 6> Ways{{{"=", ST_EQ}, {"!=", ST_NE}, {">", ST_GT}, {"<", ST_LT}, {">=", ST_GE}, {"<=", ST_LE}}};
		return std::ranges::find(Ways, std::string_view(Written), &std::pair<std::string_view, st_op>::first)->second; // PrintRulesText let no other through
	}
} // namespace

void Studio::RequirePrinted(const FRecordset& Holder, const std::string& Shipped, const std::string& Arch)
{
	FPaperReading Before(Holder), After(Holder);
	Before.Read(Shipped);
	After.Read(Arch);
	for (const auto& [Fault, Count] : After.Faults)
	{
		if (Count > Before.Faults[Fault])
		{
			RefuseFault(Fault.first, Fault.second);
		}
	}
}

void Studio::RequirePrintRules(const FRecordset& Records, const FDocument& Changes)
{
	for (const FDocument& Change : Changes)
	{
		const std::string Doing = TextOf(Change, "do");
		const bool bAsks = Doing == "when" || Doing == "say"; // in any other the word means nothing, and nobody has read it
		const FDocument None = FDocument::array();
		for (const FDocument& Rule : bAsks ? ListOf(Change, "rules", None) : None)
		{
			const std::string Field = Rule[0].get<std::string>();
			try
			{
				// untested (without the condition on "id"): no record has that number, so that the database looks through none. What is
				// asked is checked all the same, before anything is looked for.
				Base::Search(Records, FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = 0}, {Field, OperatorOf(Rule[1].get<std::string>()), ValueOf(Rule[2])}}.Limit(1));
			}
			catch (const FError&)
			{
				throw FError(FLocText::Format(LOCTEXT("PaperRule", "A part cannot be printed by that condition on '{0}'."), Field));
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
