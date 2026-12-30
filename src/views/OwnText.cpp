// Reading the changes somebody writes for a screen (OwnText.h).
#include "views/OwnText.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "views/InheritedViews.h"
#include "views/ViewForUser.h"
#include "views/ViewMarks.h"
#include "views/WholeXml.h"
#include "views/XmlShape.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// What stands behind the last ":" of a name: "x:script" is a script, too.
		std::string_view LastPart(std::string_view Name)
		{
			return Name.substr(Name.rfind(':') + 1);
		}

		// review: whether the three lists below leave out anything a browser runs or loads. They are the second wall: the client draws
		// no element it does not know, and no attribute as it stands.
		// Elements a page would run, load or draw by itself. No screen of Strata has them, and none is sent one.
		bool IsForbiddenElement(std::string_view Name)
		{
			static constexpr auto Names = FixedSet<std::string_view>({"script", "style", "iframe", "frame", "frameset", "object", "embed", "applet", "link", "meta", "base", "svg", "math", "img", "video", "audio", "source", "track", "portal", "noscript", "template"});
			return Names.contains(Ascii::Lower(LastPart(Name)));
		}

		// Attributes that run something ("onclick"), draw by themselves (style) or fetch from an address.
		bool IsForbiddenAttribute(std::string_view Name)
		{
			static constexpr auto Names = FixedSet<std::string_view>({"style", "href", "src", "srcset", "srcdoc", "formaction", "background", "poster", "ping", "xmlns"});
			const std::string Said = Ascii::Lower(Name);
			const std::string_view Last = LastPart(Said);
			const bool bHandler = Last.starts_with("on") && Last.size() > 2 && std::ranges::all_of(Last, Ascii::IsLetter);
			return bHandler || Names.contains(Last) || Said.starts_with("xmlns");
		}

		// Whether a value is an address that runs what it holds, however it is spaced: "java\nscript:".
		bool IsRunningAddress(std::string_view Value)
		{
			std::string Said;
			for (const char Letter : Value)
			{
				if (NumberCutTo<unsigned char>(Letter) > ' ')
				{
					Said += Letter;
				}
			}
			Said = Ascii::Lower(Said);
			return Said.starts_with("javascript:") || Said.starts_with("vbscript:") || Said.starts_with("data:");
		}

		std::string WhyUnread(pugi::xml_parse_status Status, bool bAtEnd)
		{
			if (Status == pugi::status_end_element_mismatch)
			{
				return bAtEnd ? NSLOCTEXT("Base", "XmlNotClosed", "An element is opened and never closed.").ToString() : NSLOCTEXT("Base", "XmlCrossed", "This closes an element that is not the one opened last.").ToString();
			}
			if (Status == pugi::status_bad_attribute)
			{
				return NSLOCTEXT("Base", "XmlBadAttribute", "An attribute is not written as name=\"value\".").ToString();
			}
			if (Status == pugi::status_bad_start_element || Status == pugi::status_unrecognized_tag)
			{
				return NSLOCTEXT("Base", "XmlBadStart", "An element does not begin as <name ...>. A < in a text is written &lt;.").ToString();
			}
			if (Status == pugi::status_bad_end_element)
			{
				return NSLOCTEXT("Base", "XmlBadEnd", "The end of an element is not written as </name>.").ToString();
			}
			if (Status == pugi::status_bad_comment)
			{
				return NSLOCTEXT("Base", "XmlBadComment", "A comment is not closed with -->.").ToString();
			}
			if (Status == pugi::status_no_document_element)
			{
				return NSLOCTEXT("Base", "XmlNoElement", "There is no element in the text.").ToString();
			}
			return NSLOCTEXT("Base", "XmlUnread", "The XML cannot be read from here on.").ToString();
		}

		// Goes through the elements of the changes, first to last, and notes what no screen may hold.
		class FTextCheck : public pugi::xml_tree_walker
		{
		public:
			explicit FTextCheck(std::string_view Text)
				: Lines(Text)
			{
			}
			std::vector<FViewFault> TakeFaults() noexcept
			{
				return std::move(Faults);
			}

			bool for_each(pugi::xml_node& Node) override
			{
				if (Node.type() == pugi::node_element)
				{
					Lines.GoTo(NumberAs<size_t>(std::max<std::ptrdiff_t>(Node.offset_debug(), 0)));
					CheckElement(Node);
				}
				return Faults.size() < MostFaultsTold;
			}

		private:
			FLineCounter Lines;
			std::vector<FViewFault> Faults{};

			void Tell(std::string Why)
			{
				Faults.push_back({.Line = Lines.Line(), .Column = Lines.Column(), .Change = -1, .Why = std::move(Why)});
			}

			void CheckElement(const pugi::xml_node& Node)
			{
				const std::string Tag = Node.name();
				const pugi::xml_node Holder = Node.parent();
				const bool bChange = Holder.type() == pugi::node_document || (std::string_view(Holder.name()) == "data" && Holder.parent().type() == pugi::node_document);
				if (IsForbiddenElement(Tag))
				{
					Tell(FLocText::Format(NSLOCTEXT("Base", "XmlNoSuchElement", "<{0}> cannot be in a screen: it would run, load or draw something by itself."), Tag));
				}
				if (bChange && IsSubview(Tag) && !Node.attribute("position"))
				{
					Tell(FLocText::Format(NSLOCTEXT("Base", "XmlWholeView", "This is a whole <{0}>. Write what changes in the one there is: <xpath expr=\"...\" position=\"after\">."), Tag));
				}
				CheckAttributes(Node);
			}

			void CheckAttributes(const pugi::xml_node& Node)
			{
				std::set<std::string_view> Seen;
				const bool bChange = std::string_view(Node.name()) == "attribute"; // <attribute name="onclick">...</attribute>
				for (const pugi::xml_attribute& Attribute : Node.attributes())
				{
					const std::string_view Named = bChange && std::string_view(Attribute.name()) == "name" ? Attribute.value() : Attribute.name();
					if (IsForbiddenAttribute(Named) || IsMark(Named))
					{
						Tell(FLocText::Format(NSLOCTEXT("Base", "XmlNoSuchAttribute", "The attribute '{0}' cannot be in a screen: no scripts, styles or addresses are written in one."), std::string(Named)));
					}
					if (IsRunningAddress(Attribute.value()))
					{
						Tell(NSLOCTEXT("Base", "XmlRunningAddress", "An address that runs something cannot be in a screen.").ToString());
					}
					if (!Seen.insert(Attribute.name()).second)
					{
						Tell(FLocText::Format(NSLOCTEXT("Base", "XmlTwice", "<{0}> has the attribute '{1}' twice."), std::string(Node.name()), std::string(Attribute.name())));
					}
				}
				if (bChange && IsRunningAddress(Node.text().get()))
				{
					Tell(NSLOCTEXT("Base", "XmlRunningAddress", "An address that runs something cannot be in a screen.").ToString());
				}
			}
		};

		FViewFault AtPlace(std::string_view Text, size_t Place, std::string Why)
		{
			FLineCounter Lines(Text);
			Lines.GoTo(Place);
			return {.Line = Lines.Line(), .Column = Lines.Column(), .Change = -1, .Why = std::move(Why)};
		}

		// The view changes are made to stands on its own, or there is none and the screen is made from the fields.
		void CheckWhatItChanges(const FRecordset& View)
		{
			const FRecordset Parent = View.Related("inherit_id");
			const FViewKind Kind = KindOf(View);
			if (Kind.Model.empty() || Kind.Type.empty() || (!Parent.IsEmpty() && IsExtension(Parent)))
			{
				ViewFail(View, "changes made on a screen itself name its model and type, and the view that stands on its own where there is one");
			}
			FDomain Same{{.Field = "key", .OperatorCode = ST_EQ, .Value = OwnChangesKey}, {.Field = "id", .OperatorCode = ST_NE, .Value = View.Id()}, {.Field = "inherit_id", .OperatorCode = ST_EQ, .Value = Parent.IsEmpty() ? FValue() : FValue::Ref(Parent.Id())}};
			if (Parent.IsEmpty())
			{
				Same = Same && FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Kind.Model}, {.Field = "type", .OperatorCode = ST_EQ, .Value = Kind.Type}};
			}
			if (!Base::Search(View.Env()["ir.ui.view"], Same.WithArchived()).IsEmpty())
			{
				ViewFail(View, "this screen has changes of its own already: write these beside them");
			}
		}
	} // namespace

	std::vector<FViewFault> FaultsOfText(std::string_view Text)
	{
		if (Text.size() > LongestOwnText)
		{
			return {{.Line = 1, .Column = 0, .Change = -1, .Why = FLocText::Format(NSLOCTEXT("Base", "XmlTooLong", "The changes are longer than {0} characters."), NumberAs<int64_t>(LongestOwnText))}};
		}
		const auto Control = std::ranges::find_if(Text, [](char Letter)
		{ return NumberCutTo<unsigned char>(Letter) < ' ' && Letter != '\t' && Letter != '\r' && Letter != '\n'; });
		if (Control != Text.end())
		{
			return {AtPlace(Text, NumberAs<size_t>(Control - Text.begin()), NSLOCTEXT("Base", "XmlControl", "There is a sign here that no text has.").ToString())};
		}
		pugi::xml_document Document;
		const std::string Ended = std::string(Text) + "\n"; // so that what is only wrong at the end is told apart from the last sign
		// fuzzed: OwnChanges
		const pugi::xml_parse_result Read = ReadXml(Document, Ended, pugi::encoding_utf8);
		if (!Read)
		{
			const auto Place = NumberAs<size_t>(std::max<std::ptrdiff_t>(Read.offset, 0));
			return {AtPlace(Text, Place, WhyUnread(Read.status, Place >= Text.size()))};
		}
		if (const std::string Problem = ShapeProblem(XmlShape(Document), "its elements are"); !Problem.empty())
		{
			return {{.Line = 1, .Column = 0, .Change = -1, .Why = FLocText::Format(NSLOCTEXT("Base", "XmlTooMuch", "The changes are too much for one screen: {0}."), Problem)}};
		}
		FTextCheck Check(Text);
		Document.traverse(Check);
		return Check.TakeFaults();
	}

	bool HoldsChanges(std::string_view Text)
	{
		return !ChangeAnchors(Text).empty();
	}

	void CheckOwnView(const FRecordset& View)
	{
		if (!View.Get("layer").AsBool() || !IsExtension(View))
		{
			ViewFail(View, "changes made on a screen itself are a layer (layer, mode extension)");
		}
		CheckWhatItChanges(View);
		const std::vector<FViewFault> Faults = FaultsOfText(View.Get("arch_db").AsStr());
		if (!Faults.empty())
		{
			ViewFail(View, "line " + std::to_string(Faults.front().Line) + ": " + Faults.front().Why);
		}
	}

} // namespace Strata::Core
