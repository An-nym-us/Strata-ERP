// Looking a printed document over before anybody prints it (Paper.h).
#include "Paper.h"
#include "ChangeParts.h"
#include "FlowValues.h"
#include "LabelSheets.h"
#include "ScreenFields.h"

#include <Strata/Base.h>
#include <pugixml.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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
	// What the printing (src/documents/Filling.cpp) passes over, or stumbles on.
	enum class EPaperFault : uint8_t
	{
		Misplaced,
		Condition,
		Writing,
		Barcode,
		Square,
		SquareWidth,
		Coded,
		Sum,
		Order,
		SheetSize,
		NoLabels,
		LabelTable,
		LabelAddress,
		LabelCopies,
		LabelSmall
	};
	// Each fault with what it is about, and how often it is there.
	using FPaperFaults = std::map<std::pair<EPaperFault, std::string>, int>;

	// Where a field stands.
	enum class EFieldPlace : uint8_t
	{
		Alone,
		Title,
		Group,
		Column,
		Words
	};

	constexpr int64_t LeastSquare = 10; // millimetres a QR code is wide, as the sentence about it says too

	bool IsNumber(uint32_t Type)
	{
		return Type == ST_F_INT || Type == ST_F_FLOAT || Type == ST_F_MONETARY;
	}

	bool IsElement(const pugi::xml_node& Node)
	{
		return Node.type() == pugi::node_element;
	}

	bool IsList(std::string_view Tag)
	{
		return Tag == "ul" || Tag == "ol";
	}

	// What holds words, and in them b, i, u, span and fields.
	bool HoldsWords(std::string_view Tag)
	{
		static constexpr std::array<std::string_view, 10> Known{{"p", "h1", "h2", "h3", "li", "sign", "b", "i", "u", "span"}};
		return Studio::IsAmong(Known, Tag);
	}

	// Parts an app writes, whose insides nobody arranges here.
	bool IsOnlyOfApps(std::string_view Tag)
	{
		static constexpr std::array<std::string_view, 5> Known{{"table", "columns", "note", "sign", "picture"}};
		return Studio::IsAmong(Known, Tag);
	}

	void Load(pugi::xml_document& Document, const std::string& Arch)
	{
		// not fuzzed: the engine read and bounded it before
		Document.load_buffer(Arch.data(), Arch.size());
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
			Load(Document, Arch);
			const pugi::xml_node Whole = Document.document_element();
			bLabels = !Whole.attribute("labels").empty();
			ReadSheet(Whole);
			for (const pugi::xml_node& Part : Whole.children())
			{
				ReadPart(Part);
			}
		}

		// Whether what was read is a sheet of labels, and no letter.
		[[nodiscard]] bool IsOfLabels() const noexcept
		{
			return bLabels;
		}

	private:
		const FRecordset& Holder;
		bool bLabels = false;

		// What the whole says of its paper, which means other things on a letter and on a sheet of labels.
		void ReadSheet(const pugi::xml_node& Whole)
		{
			const std::string Size = Whole.attribute("paper").value(), Copies = Whole.attribute("copies").value();
			if (!bLabels && !Copies.empty())
			{
				Note(EPaperFault::NoLabels, "copies");
			}
			if (!bLabels && !Size.empty() && !Studio::IsLetterPaper(Size))
			{
				Note(EPaperFault::SheetSize, Size);
			}
			if (bLabels && !std::string_view(Whole.attribute("address").value()).empty())
			{
				Note(EPaperFault::LabelAddress, "");
			}
			if (bLabels && !Copies.empty() && !IsWholeNumber(Copies))
			{
				Note(EPaperFault::LabelCopies, Copies);
			}
			if (bLabels && !Studio::HasRoomForLine(Whole.attribute("labels").value(), Size))
			{
				Note(EPaperFault::LabelSmall, "");
			}
		}

		// Whether this is a whole number of the document's records themselves, as what says how many labels are printed.
		[[nodiscard]] bool IsWholeNumber(const std::string& Name) const
		{
			const st_field_slot* const Slot = Studio::SlotOf(Holder, Name);
			return Slot && Slot->type == ST_F_INT;
		}

		void Note(EPaperFault Fault, const std::string& About)
		{
			++Faults[{Fault, About}];
		}

		static std::string Called(const pugi::xml_node& Node)
		{
			return std::string(Node.name()) + " " + Node.attribute("name").value();
		}

		void ReadPart(const pugi::xml_node& Part)
		{
			const std::string_view Tag = Part.name();
			if (bLabels && Tag == "field" && Part.child("list"))
			{
				Note(EPaperFault::LabelTable, Part.attribute("name").value());
			}
			else if (Tag == "field" && Part.child("list"))
			{
				ReadTable(Part);
			}
			else if (Tag == "field")
			{
				ReadField(Holder, Part, EFieldPlace::Alone);
			}
			else if (Tag == "group" || Tag == "title")
			{
				ReadFields(Holder, Part, Tag == "group" ? EFieldPlace::Group : EFieldPlace::Title);
			}
			else if (IsElement(Part) && !IsOnlyOfApps(Tag))
			{
				ReadWriting(Part);
			}
		}

		// Words, a list, a line or the end of a page.
		void ReadWriting(const pugi::xml_node& Part)
		{
			const std::string_view Tag = Part.name();
			if (!HoldsWords(Tag) && !Studio::IsAmong(Studio::WrittenParts, Tag))
			{
				Note(EPaperFault::Misplaced, "document/" + Called(Part));
				return;
			}
			ReadWords(Part);
		}

		// review: it calls itself as deep as the view is, which the engine bounded
		void ReadWords(const pugi::xml_node& Outer)
		{
			const std::string_view In = Outer.name();
			for (const pugi::xml_node& Node : Outer.children())
			{
				const std::string_view Tag = Node.name();
				const bool bMark = Tag == "b" || Tag == "i" || Tag == "u" || Tag == "span";
				if (!IsElement(Node) || (HoldsWords(In) && Tag == "br"))
				{
					continue;
				}
				if (HoldsWords(In) && Tag == "field")
				{
					ReadField(Holder, Node, EFieldPlace::Words);
				}
				else if ((HoldsWords(In) && bMark) || (IsList(In) && Tag == "li") || (In == "li" && IsList(Tag)))
				{
					ReadWords(Node);
				}
				else
				{
					Note(EPaperFault::Misplaced, std::string(In) + "/" + Called(Node));
				}
			}
		}

		// The fields that stand in a group, a title or the list of a table. In the last two nobody looks at their conditions.
		void ReadFields(const FRecordset& Of, const pugi::xml_node& Outer, EFieldPlace Place)
		{
			for (const pugi::xml_node& Node : Outer.children())
			{
				if (IsElement(Node) && std::string_view(Node.name()) != "field")
				{
					Note(EPaperFault::Misplaced, std::string(Outer.name()) + "/" + Called(Node));
				}
				else if (IsElement(Node))
				{
					ReadField(Of, Node, Place);
					if (Node.attribute("domain") && Place != EFieldPlace::Group)
					{
						Note(EPaperFault::Condition, Called(Node));
					}
				}
			}
		}

		// A field that prints its own value: nothing within it is printed.
		void ReadField(const FRecordset& Of, const pugi::xml_node& Node, EFieldPlace Place)
		{
			for (const pugi::xml_node& Inner : Node.children())
			{
				if (IsElement(Inner))
				{
					Note(EPaperFault::Misplaced, Called(Node) + "/" + Called(Inner));
				}
			}
			const std::string Name = Node.attribute("name").value();
			if (!bLabels && std::string_view(Node.attribute("class").value()) == "large")
			{
				Note(EPaperFault::NoLabels, Name);
			}
			const st_field_slot* const Slot = Studio::SlotOf(Of, Name);
			const std::string_view Written = Node.attribute("widget").value();
			// What another record says is printed as it stands there, never as money or as a day.
			if ((Written == "monetary" && !(Slot && IsNumber(Slot->type))) || (Written == "date" && !(Slot && Slot->type == ST_F_DATETIME)))
			{
				Note(EPaperFault::Writing, Name);
			}
			ReadCode(Of, Node, Place);
			const st_field_slot* const Summed = Node.attribute("sum") ? Studio::SlotAlong(Of, Name) : nullptr;
			if (Node.attribute("sum") && !(Summed && IsNumber(Summed->type) && Place == EFieldPlace::Column))
			{
				Note(EPaperFault::Sum, Name);
			}
		}

		// A field that is drawn as bars or squares, of which each has its places.
		void ReadCode(const FRecordset& Of, const pugi::xml_node& Node, EFieldPlace Place)
		{
			const std::string_view Written = Node.attribute("widget").value();
			if (Written != "barcode" && Written != "qrcode")
			{
				return;
			}
			const std::string Name = Node.attribute("name").value();
			const st_field_slot* const Slot = Studio::SlotAlong(Of, Name);
			if (!Slot || (Slot->type != ST_F_CHAR && Slot->type != ST_F_TEXT && Slot->type != ST_F_INT))
			{
				Note(EPaperFault::Coded, Name);
			}
			const bool bSquare = Written == "qrcode";
			if (Place != EFieldPlace::Alone && (bSquare || (Place != EFieldPlace::Title && Place != EFieldPlace::Column)))
			{
				Note(bSquare ? EPaperFault::Square : EPaperFault::Barcode, Name);
			}
			if (bSquare && Node.attribute("width") && Node.attribute("width").as_llong() < LeastSquare)
			{
				Note(EPaperFault::SquareWidth, Name);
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
			const pugi::xml_node List = Table.child("list");
			for (const pugi::xml_node& Inner : Table.children())
			{
				if (IsElement(Inner) && Inner != List)
				{
					Note(EPaperFault::Misplaced, Called(Table) + "/" + Called(Inner));
				}
			}
			const FRecordset Lines = Holder.Related(Name);
			ReadFields(Lines, List, EFieldPlace::Column);
			ReadOrder(Lines, List);
		}

		// What the lines of a table go by: the database has to have it, and a group is of one plain value.
		void ReadOrder(const FRecordset& Lines, const pugi::xml_node& List)
		{
			for (std::string_view Rest = List.attribute("default_order").value(); !Rest.empty();)
			{
				const size_t End = std::min(Rest.find(','), Rest.size());
				const std::string_view One = Studio::Trimmed(Rest.substr(0, End));
				const std::string Name(One.substr(0, One.find(' ')));
				const st_field_slot* const Slot = Studio::SlotOf(Lines, Name);
				if (!Slot || (Slot->flags & ST_FF_STORED) == 0 || (Slot->flags & ST_FF_SECRET) != 0 || !IsPlainValue(*Slot))
				{
					Note(EPaperFault::Order, Name);
				}
				Rest.remove_prefix(std::min(End + 1, Rest.size()));
			}
			const std::string Group = List.attribute("default_group_by").value();
			const st_field_slot* const Slot = Studio::SlotAlong(Lines, Group);
			if (!Group.empty() && !(Slot && IsPlainValue(*Slot)))
			{
				Note(EPaperFault::Order, Group);
			}
		}

		static bool IsPlainValue(const st_field_slot& Slot)
		{
			static constexpr std::array<uint32_t, 6> Others{{ST_F_ONE2MANY, ST_F_MANY2MANY, ST_F_HTML, ST_F_BINARY, ST_F_JSON, ST_F_REFERENCE}};
			return std::ranges::find(Others, Slot.type) == Others.end();
		}
	};

	[[noreturn]] void RefuseFault(EPaperFault Fault, const std::string& About)
	{
		if (Fault == EPaperFault::SheetSize)
		{
			Studio::RefuseChange();
		}
		if (Fault == EPaperFault::LabelSmall)
		{
			Studio::RefuseSmallLabel();
		}
		const std::vector<std::pair<EPaperFault, FLocText>> Sentences{
			{EPaperFault::Misplaced, LOCTEXT("PaperMisplaced", "A part stands where it would not be printed.")},
			{EPaperFault::Condition, LOCTEXT("PaperCondition", "What stands in a title or in a table has no condition of its own. Give one to the whole title or table.")},
			{EPaperFault::Writing, LOCTEXT("PaperWriting", "'{0}' cannot be written that way: only a number is an amount of money, and only a moment is a day.")},
			{EPaperFault::Barcode, LOCTEXT("PaperBarcode", "A barcode stands by itself, in a title or in a table. Take it out of its group first.")},
			{EPaperFault::Square, LOCTEXT("PaperSquare", "A QR code stands by itself. Take it out of its group, its title or its table first.")},
			{EPaperFault::SquareWidth, LOCTEXT("PaperSquareWidth", "A QR code is at least 10 millimetres wide.")},
			{EPaperFault::Coded, LOCTEXT("PaperCoded", "'{0}' cannot be a barcode: only a text or a whole number can.")},
			{EPaperFault::Sum, LOCTEXT("PaperSum", "'{0}' cannot be added up: only the numbers in a table can.")},
			{EPaperFault::Order, LOCTEXT("PaperOrder", "The lines of a table cannot be put in order or together by '{0}'.")},
			{EPaperFault::NoLabels, LOCTEXT("PaperNoLabels", "This is a letter, not a sheet of labels.")},
			{EPaperFault::LabelTable, LOCTEXT("LabelTable", "A label has no room for a table.")},
			{EPaperFault::LabelAddress, LOCTEXT("LabelAddress", "A label is written to nobody.")},
			{EPaperFault::LabelCopies, LOCTEXT("LabelCopies", "'{0}' is no whole number, so it cannot say how many are printed.")},
		};
		const auto Found = std::ranges::find(Sentences, Fault, &std::pair<EPaperFault, FLocText>::first);
		throw FError(FLocText::Format(Found->second, About));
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

	// Fields of linked records, each with the field whose lines it is a column of, empty for the document's own records.
	using FLinkedFields = std::set<std::pair<std::string, std::string>>;

	// review: it calls itself as deep as the view is, which the engine bounded
	void AddLinkedFields(const pugi::xml_node& Outer, const std::string& Lines, FLinkedFields& Out)
	{
		for (const pugi::xml_node& Node : Outer.children())
		{
			const std::string Name = std::string_view(Node.name()) == "field" ? Node.attribute("name").value() : "";
			if (Name.find('.') != std::string::npos)
			{
				Out.emplace(Lines, Name);
			}
			AddLinkedFields(Node, Node.child("list") ? Name : Lines, Out);
		}
	}

	FLinkedFields LinkedFieldsIn(const std::string& Arch)
	{
		pugi::xml_document Document;
		Load(Document, Arch);
		FLinkedFields Out;
		AddLinkedFields(Document, "", Out);
		return Out;
	}

	[[noreturn]] void RefuseLinked(const std::string& Path)
	{
		throw FError(FLocText::Format(LOCTEXT("PaperLinked", "There is no field '{0}' that could be printed here."), Path));
	}

	// How many marks and fields within words ask for a role. `bInWords`: whether the element is within such a part.
	size_t RolesWithin(const pugi::xml_node& Outer, bool bInWords)
	{
		size_t Out = 0;
		for (const pugi::xml_node& Node : Outer.children())
		{
			const bool bAsks = Node.attribute("groups") || Node.attribute("and_groups");
			Out += (bInWords && bAsks ? size_t{1} : size_t{0}) + RolesWithin(Node, bInWords || HoldsWords(Node.name()) || IsList(Node.name()));
		}
		return Out;
	}
	size_t RolesInWords(const std::string& Arch)
	{
		pugi::xml_document Document;
		Load(Document, Arch);
		return RolesWithin(Document, false);
	}
} // namespace

bool Studio::IsOffered(const FDocument& Changes)
{
	return std::ranges::none_of(Changes, [](const FDocument& Change)
	{ return TextOf(Change, "do") == "set" && TextOf(Change, "attribute") == "menu"; });
}

void Studio::RequirePrinted(const FRecordset& Holder, const std::string& Shipped, const std::string& Arch)
{
	FPaperReading Before(Holder), After(Holder);
	Before.Read(Shipped);
	After.Read(Arch);
	if (Before.IsOfLabels() != After.IsOfLabels())
	{
		RefuseFault(EPaperFault::NoLabels, "");
	}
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

void Studio::RequireLinkedFields(const FRecordset& AsPerson, const std::vector<std::string>& Known, const std::string& Arch)
{
	constexpr size_t MostLinkedFields = 20; // that are new: each takes reading another record
	FLinkedFields There;
	for (const std::string& One : Known)
	{
		There.merge(LinkedFieldsIn(One));
	}
	FLinkedFields Asked = LinkedFieldsIn(Arch);
	std::erase_if(Asked, [&](const std::pair<std::string, std::string>& One)
	{ return There.contains(One); });
	if (Asked.size() > MostLinkedFields)
	{
		throw FError(FLocText::Format(LOCTEXT("PaperLinkedMost", "At most {0} fields of linked records can be put on a document at once."), MostLinkedFields));
	}
	for (const auto& [Lines, Path] : Asked)
	{
		if (!ReachedBy(Lines.empty() ? AsPerson : AsPerson.Related(Lines), Path)) // access: as whoever arranges, who may see every step
		{
			RefuseLinked(Path);
		}
	}
}

std::string Studio::WithLinkedFields(const std::function<std::string()>& Look, const std::string& Layer)
{
	try
	{
		return Look();
	}
	catch (const FError& Refused)
	{
		const std::string_view Why = Refused.what();
		for (const auto& [Lines, Path] : LinkedFieldsIn(Layer))
		{
			if (HasPart(Why, "'" + Path + "'"))
			{
				RefuseLinked(Path);
			}
		}
		throw;
	}
}

bool Studio::SaysWords(const FDocument& Change)
{
	return TextOf(Change, "do") == "say";
}

// Each is looked at by itself, on the document as the changes before it leave it: which part it names is counted there.
void Studio::RequireRolesInWords(const std::function<std::string(const FDocument& Changes)>& Look, const FDocument& Changes)
{
	FDocument Before = FDocument::array();
	if (RolesInWords(Look(Before)) == 0)
	{
		return;
	}
	for (const FDocument& Change : Changes)
	{
		FDocument After = Before;
		After.push_back(Change);
		if (SaysWords(Change) && RolesInWords(Look(After)) < RolesInWords(Look(Before)))
		{
			throw FError(LOCTEXT("PaperRolesInWords", "Some of these words are only for people with a certain role, so they cannot be written anew here. They can be moved, or taken off."));
		}
		Before = std::move(After);
	}
}

#undef LOCTEXT_NAMESPACE
