// Copying a printed document, and keeping the copies whole while apps and roles come and go (CopiedDocuments.h).
#include "Checks.h"
#include "CopiedDocuments.h"
#include "Paper.h"
#include "Screen.h"
#include "ScreenFields.h"
#include "Windows.h"

#include <Strata/Base.h>
#include <pugixml.hpp>

#include <algorithm>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

namespace
{
	constexpr int LevelOfFaults = 2; // of the server's log

	void Load(pugi::xml_document& Document, const std::string& Arch)
	{
		// not fuzzed: the engine read and bounded it before
		Document.load_buffer(Arch.data(), Arch.size());
	}

	std::string Written(const pugi::xml_document& Document)
	{
		std::ostringstream Out;
		Document.save(Out, "", pugi::format_raw | pugi::format_no_declaration, pugi::encoding_utf8);
		return Out.str();
	}

	// The parts of a text between signs of one kind, without the blanks round each; empty ones are left out.
	std::vector<std::string> PartsOf(std::string_view Text, char Between)
	{
		std::vector<std::string> Out;
		for (size_t At = 0; At < Text.size();)
		{
			const size_t End = std::min(Text.find(Between, At), Text.size());
			if (const std::string_view Part = Studio::Trimmed(Text.substr(At, End - At)); !Part.empty())
			{
				Out.emplace_back(Part);
			}
			At = End + 1;
		}
		return Out;
	}

	bool LeadsToField(const FRecordset& Records, std::string_view Path)
	{
		return Studio::SlotAlong(Records, Path) != nullptr;
	}

	// The fields a condition on paper asks for: the first text within each pair of brackets, as in [('state', '=', 'sale')].
	std::vector<std::string> FieldsAsked(std::string_view Condition)
	{
		std::vector<std::string> Out;
		bool bFirst = false; // whether a bracket was opened just before
		for (size_t At = 0; At < Condition.size(); ++At)
		{
			const char Letter = Condition[At];
			if (Letter == '\'' || Letter == '"')
			{
				const size_t From = At + 1;
				At = From;
				while (At < Condition.size() && Condition[At] != Letter)
				{
					At += Condition[At] == '\\' ? size_t{2} : size_t{1};
				}
				if (bFirst)
				{
					Out.emplace_back(Condition.substr(From, std::min(At, Condition.size()) - From));
				}
			}
			bFirst = Letter == '(' || Letter == '[' || (bFirst && Letter == ' ');
		}
		return Out;
	}

	// ---- taking out of a copy what names something that is not there ----
	// review: whether anything else in a document than the attributes read here names a field or a role; and that a part which one role
	// was not to see goes with that role, as "!name" shows it to everybody once the name says nothing

	// In all of these `Holder` is none of the records the fields are of, with the system's environment.
	void DropLost(pugi::xml_node Node, const char* Named, const FRecordset& Holder)
	{
		if (const pugi::xml_attribute Said = Node.attribute(Named); Said && !LeadsToField(Holder, Said.value()))
		{
			Node.remove_attribute(Named);
		}
	}

	bool IsHiddenFromLost(const FEnv& System, const std::string& List)
	{
		return std::ranges::any_of(PartsOf(List, ','), [&](const std::string& Role)
		{ return Role.starts_with('!') && Studio::RoleCalled(System, std::string(Studio::Trimmed(std::string_view(Role).substr(1)))).IsEmpty(); });
	}

	// Whether an element is there by a condition on a field that is gone, or for all but a role that is gone.
	bool AsksForLost(const pugi::xml_node& Node, const FRecordset& Holder)
	{
		const std::vector<std::string> Asked = FieldsAsked(Node.attribute("domain").value());
		if (std::ranges::any_of(Asked, [&](const std::string& Path)
		{ return !LeadsToField(Holder, Path); }))
		{
			return true;
		}
		const std::string Roles = std::string(Node.attribute("groups").value()) + ";" + Node.attribute("and_groups").value();
		return std::ranges::any_of(PartsOf(Roles, ';'), [&](const std::string& List)
		{ return IsHiddenFromLost(Holder.Env(), List); });
	}

	void FitOrder(pugi::xml_node List, const FRecordset& Lines)
	{
		const std::vector<std::string> Said = PartsOf(List.attribute("default_order").value(), ',');
		std::string Left;
		for (const std::string& One : Said)
		{
			if (LeadsToField(Lines, One.substr(0, One.find(' '))))
			{
				Left += (Left.empty() ? "" : ", ") + One;
			}
		}
		if (Left.empty())
		{
			List.remove_attribute("default_order");
		}
		else
		{
			List.attribute("default_order").set_value(Left.c_str());
		}
	}

	void FitInside(pugi::xml_node Node, const FRecordset& Holder);

	// Whether anything is left of a table.
	[[nodiscard]] bool FitTable(const pugi::xml_node& Table, const FRecordset& Holder)
	{
		const std::string Name = Table.attribute("name").value();
		const st_field_slot* const Slot = Studio::SlotOf(Holder, Name);
		const pugi::xml_node List = Table.child("list");
		if (!Slot || (Slot->type != ST_F_ONE2MANY && Slot->type != ST_F_MANY2MANY))
		{
			return false;
		}
		const FRecordset Lines = Holder.Related(Name);
		if (AsksForLost(List, Lines))
		{
			return false;
		}
		FitOrder(List, Lines);
		DropLost(List, "default_group_by", Lines);
		FitInside(List, Lines);
		return !List.child("field").empty();
	}

	void FitElement(pugi::xml_node Node, const FRecordset& Holder)
	{
		const std::string_view Tag = Node.name();
		const bool bField = Tag == "field";
		const bool bLost = AsksForLost(Node, Holder) || (bField && !LeadsToField(Holder, Node.attribute("name").value())) || (bField && Node.child("list") && !FitTable(Node, Holder));
		if (bLost && (Tag == "td" || Tag == "th"))
		{ // emptied: those behind it would move up under the wrong heading
			Node.remove_attributes();
			Node.remove_children();
		}
		else if (bLost)
		{
			Node.parent().remove_child(Node);
		}
		else if (!bField)
		{
			FitInside(Node, Holder);
		}
	}

	// As deep as the engine lets a view be.
	void FitInside(pugi::xml_node Node, const FRecordset& Holder)
	{
		for (pugi::xml_node Child = Node.first_child(); Child != nullptr;)
		{
			const pugi::xml_node Next = Child.next_sibling();
			if (Child.type() == pugi::node_element)
			{
				FitElement(Child, Holder);
			}
			Child = Next;
		}
	}

	void FitCopy(const FRecordset& Copy)
	{
		const std::string Model = Studio::TextIn(Copy, "model");
		if (!Copy.Env().HasModel(Model))
		{
			return; // its app is gone, and nobody can print it
		}
		pugi::xml_document Document;
		Load(Document, Studio::TextIn(Copy, "studio_copied"));
		const pugi::xml_node Whole = Document.document_element();
		const FRecordset Holder = Copy.Env()[Model];
		for (const char* Named : {"address", "lang", "copies"})
		{
			DropLost(Whole, Named, Holder);
		}
		FitInside(Whole, Holder);
		const std::string Fitted = Written(Document);
		if (Fitted != Studio::TextIn(Copy, "arch_db"))
		{
			Base::Write(Copy, Copy.Env().Vals({{"arch_db", Fitted}}));
		}
	}
} // namespace

std::string Studio::CopiedAs(const std::string& Arch, const std::string& Name)
{
	pugi::xml_document Document;
	Load(Document, Arch);
	pugi::xml_node Whole = Document.document_element();
	if (!Whole.attribute("string"))
	{
		Whole.append_attribute("string");
	}
	Whole.attribute("string").set_value(Name.c_str());
	return Written(Document);
}

// review: a copy the engine refuses for another reason than what is looked for here stays as it was, with what is gone in it: printing it
// leaves that out, and nobody is told but by the log. Where a role goes that is refused instead: the copy would show what was hidden
void Studio::FitCopies(const FEnv& System, bool bStrict)
{
	TakeScreensTurn(System);
	const FDomain Copies{{.Field = "key", .OperatorCode = ST_EQ, .Value = DocumentKey}, {.Field = "studio_copied", .OperatorCode = ST_NE, .Value = FValue()}};
	for (const FRecordset&& Copy : Base::Search(System["ir.ui.view"], FDomain(Copies).WithArchived()))
	{
		try
		{
			System.Atomic([&]
			{ FitCopy(Copy); });
		}
		catch (const FError& Refused)
		{
			if (bStrict)
			{
				throw;
			}
			const std::string Told = "a copied document, view " + std::to_string(Copy.Id()) + ", stays as it was: " + Refused.what();
			GApi->log(LevelOfFaults, Told.data(), Told.size());
		}
	}
}
