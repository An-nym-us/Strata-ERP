// Data files in Odoo's XML: <record>, <menuitem>, <function> and <delete>, inside <odoo> or <data>.
#include "basics/Text.h"
#include "Strata/Sdk.h"
#include "basics/Crypto.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "mounting/DataFormats.h"
#include "mounting/DataLoad.h"
#include "mounting/GivenRecord.h"
#include "records/Environment.h"
#include "views/Views.h"
#include "views/WholeXml.h"
#include "views/XmlShape.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// A view's text with each %(external id)d in it as the number of that record, as Odoo writes the
		// action a button opens: <button type="action" name="%(action_tasks)d"/>.
		std::string WithIds(FDataLoad& Load, const std::string& Text)
		{
			std::string Out;
			size_t From = 0;
			for (size_t At = Text.find("%("); At != std::string::npos; At = Text.find("%(", From))
			{
				const size_t End = Text.find(")d", At);
				if (End == std::string::npos)
				{
					break;
				}
				Out += Text.substr(From, At - From) + std::to_string(Load.RecordOf(Text.substr(At + 2, End - At - 2)).Id);
				From = End + 2;
			}
			return Out + Text.substr(From);
		}

		// Reads an XML document, or says what is wrong with it.
		void ReadWhole(const FDataLoad& Load, pugi::xml_document& Document, std::string_view Bytes)
		{
			// fuzzed: DataXml
			const pugi::xml_parse_result Parsed = ReadXml(Document, Bytes);
			if (!Parsed)
			{
				const size_t Line = 1 + NumberAs<size_t>(std::ranges::count(Bytes.substr(0, NumberAs<size_t>(Parsed.offset)), '\n'));
				Load.Fail(std::string("it is not well-formed XML: ") + Parsed.description() + " (line " + std::to_string(Line) + ")");
			}
			const FXmlShape Shape = XmlShape(Document);
			if (!Shape.Repeated.empty())
			{
				Load.Fail("it is not well-formed XML: " + Shape.Repeated);
			}
			if (Shape.Depth > DeepestXml)
			{ // <data> and <menuitem> are read by calling the reader again per level
				Load.Fail("its elements are nested more than " + std::to_string(DeepestXml) + " deep");
			}
		}

		// Does the work of one attribute; whatever goes wrong meanwhile is said with where it stands.
		template <class FWork>
		void Within(FDataLoad& Load, const std::string& Attribute, const FWork& Work)
		{
			const std::string Before = Load.WhereNow();
			Load.NowAt(Before + ", " + Attribute);
			Work();
			Load.NowAt(Before);
		}

		// <field name="body" type="html" file="app/static/body.html"/>: the value is what a file of the app holds.
		void LoadPackedFile(FDataLoad& Load, FGivenRecord& Record, const FField& Field, std::string_view Kind, std::string_view Path)
		{
			const std::string_view Bytes = Load.PackedFile(Path);
			if (Field.Type == ST_F_BINARY || Kind == "base64")
			{
				Record.SetBytes(Field, Bytes);
				return;
			}
			if (!IsUtf8(Bytes))
			{
				Load.Fail("the file is not UTF-8 text; a picture or another file of bytes goes into a binary field, with type=\"base64\"");
			}
			if (Kind == "xml")
			{
				pugi::xml_document Document;
				ReadWhole(Load, Document, Bytes);
				Record.Set(NameToText(Field.Name), WithIds(Load, PrintedXml(Document.document_element())));
			}
			else if (Kind.empty() || Kind == "html" || Kind == "text" || Kind == "char")
			{
				Record.SetText(Field, Bytes);
			}
			else
			{
				Load.Fail("type=\"" + std::string(Kind) + "\" takes no file=; base64, xml, html and text do");
			}
		}

		// <field name="image" type="base64">iVBOR...</field>
		void LoadBase64(const FDataLoad& Load, FGivenRecord& Record, const FField& Field, std::string Written)
		{
			std::erase_if(Written, Ascii::IsSpace);
			std::string Bytes;
			if (!Crypto::FromBase64(Written, Crypto::EBase64::Standard, Bytes))
			{
				Load.Fail(Record.WhichField(Field) + ": the text is not base64");
			}
			Record.SetBytes(Field, Bytes);
		}

		// One <field> of a <record>.
		void LoadField(FDataLoad& Load, FGivenRecord& Record, const pugi::xml_node& Node)
		{
			const std::string Name = Node.attribute("name").value();
			const FField& Field = Record.FieldOf(Name);
			const std::string_view Kind = Node.attribute("type").value();
			if (const pugi::xml_attribute Ref = Node.attribute("ref"))
			{
				if (IsMany(Field.Type))
				{
					Load.Fail(Record.WhichField(Field) + " lists records: give it with eval=\"[ref('...')]\"");
				}
				Record.SetRecord(Field, Ref.value());
			}
			else if (const pugi::xml_attribute Eval = Node.attribute("eval"))
			{
				Record.SetPython(Field, Eval.value());
			}
			else if (const pugi::xml_attribute Search = Node.attribute("search"))
			{
				Within(Load, "search= of " + Record.WhichField(Field), [&]
				{ Record.SetFound(Field, {.Conditions = Search.value(), .Model = Node.attribute("model").value(), .Use = Node.attribute("use").value()}); });
			}
			else if (const pugi::xml_attribute File = Node.attribute("file"))
			{
				Within(Load, "file= of " + Record.WhichField(Field), [&]
				{ LoadPackedFile(Load, Record, Field, Kind, File.value()); });
			}
			else if (Kind == "base64")
			{
				LoadBase64(Load, Record, Field, Node.text().get());
			}
			else if (Field.Type == ST_F_HTML || Kind == "html" || Kind == "xml")
			{ // the markup inside, as it is written
				std::string Markup;
				for (const pugi::xml_node& Child : Node.children())
				{
					Markup += PrintedXml(Child);
				}
				Record.Set(Name, FValue(Load.AppEnv().Hold(Kind == "xml" ? WithIds(Load, Markup) : Markup)));
			}
			else
			{
				Record.SetText(Field, Node.text().get());
			}
		}

		// formerly="app.id": the record is one that another app gave before, and moves here with all that leads to it.
		void TakeOverFormer(FDataLoad& Load, const pugi::xml_node& Node, const FModelClass* Model)
		{
			if (const pugi::xml_attribute Formerly = Node.attribute("formerly"))
			{
				Load.TakeOver(Model, Node.attribute("id").value(), Formerly.value());
			}
		}

		void LoadRecord(FDataLoad& Load, const pugi::xml_node& Node)
		{
			const std::string Id = Node.attribute("id").value();
			const FModelClass* const Model = Load.ModelOf(Node.attribute("model").value(), "<record id=\"" + Id + "\">");
			TakeOverFormer(Load, Node, Model);
			FGivenRecord Record(Load, Model);
			for (const pugi::xml_node& FieldNode : Node.children("field"))
			{
				LoadField(Load, Record, FieldNode);
			}
			Record.Save(Id);
		}

		// <menuitem id="menu_orders" name="Orders" parent="menu_sale_root" action="action_orders" sequence="10"/>
		// A menu entry written inside another is its child.
		void LoadMenu(FDataLoad& Load, const pugi::xml_node& Node, const std::string& Outer)
		{
			const std::string Id = Node.attribute("id").value();
			const FModelClass* const Menus = Load.ModelOf("ir.ui.menu", "<menuitem id=\"" + Id + "\">");
			TakeOverFormer(Load, Node, Menus);
			FGivenRecord Menu(Load, Menus);
			std::string Name = Node.attribute("name").value();
			if (const pugi::xml_attribute Action = Node.attribute("action"))
			{
				const FReferred& Opened = Load.RecordOf(Action.value());
				Menu.Set("action", Opened.Text());
				if (Name.empty())
				{ // an entry without a name takes its action's
					Name = std::string(Load.AppEnv()[Opened.Model].Browse({Opened.Id}).Get("name").AsStr());
				}
			}
			if (!Name.empty())
			{
				Menu.Set("name", Name);
			}
			const std::string Parent = (Node.attribute("parent") != nullptr) ? std::string(Node.attribute("parent").value()) : Outer;
			if (!Parent.empty())
			{
				Menu.Set("parent_id", FValue::Ref(Load.RecordOf(Parent).Id));
			}
			if (const pugi::xml_attribute Sequence = Node.attribute("sequence"))
			{
				Menu.SetText(Menu.FieldOf("sequence"), Sequence.value());
			}
			if (const pugi::xml_attribute Icon = Node.attribute("web_icon"))
			{
				Menu.Set("web_icon", FValue(Load.AppEnv().Hold(Icon.value())));
			}
			if (const pugi::xml_attribute Active = Node.attribute("active"))
			{
				Menu.SetText(Menu.FieldOf("active"), Active.value());
			}
			// groups="base.group_system,sale.group_sale_manager": the roles the entry is for. Written
			// each time, so an entry whose file no longer names any is for everyone again.
			std::vector<st_id> Roles;
			for (const std::string& Role : Split(Node.attribute("groups").value(), ','))
			{
				Roles.push_back(Load.RecordOf(Role).Id);
			}
			Menu.Set("group_ids", FValue::Ids(Roles));
			Menu.Save(Id);
			for (const pugi::xml_node& Child : Node.children("menuitem"))
			{
				LoadMenu(Load, Child, Id);
			}
		}

		void LoadNodes(FDataLoad& Load, const pugi::xml_node& Parent)
		{
			for (const pugi::xml_node& Node : Parent.children())
			{
				if (Node.type() != pugi::node_element)
				{
					continue;
				}
				const std::string_view Tag = Node.name();
				if (Tag == "data")
				{ // noupdate="1" is read past: an upgrade leaves what people have changed as it is in any case (FDataLoad::KeepWhatIsThere)
					LoadNodes(Load, Node);
				}
				else if (Tag == "record")
				{
					LoadRecord(Load, Node);
				}
				else if (Tag == "menuitem")
				{
					LoadMenu(Load, Node, std::string());
				}
				else if (Tag == "function")
				{
					const std::string Method = Node.attribute("name").value();
					Load.ModelOf(Node.attribute("model").value(), "<function name=\"" + Method + "\">");
					const FContextScope Told = Load.AppEnv().WithContext({{"records_made_again", FValue(Load.MadeAgain())}});
					Load.AppEnv()[Node.attribute("model").value()].CallDynamic(Method);
				}
				else if (Tag == "delete")
				{
					Load.DeleteRecord(Node.attribute("id").value());
				}
				else
				{
					Load.Fail("<" + std::string(Tag) + "> is not something a data file can hold (record, menuitem, function, delete, data)");
				}
			}
		}

		// The external ids of <record>, <menuitem> (inside another, too) and <delete>, inside <odoo> or <data>, or the former ones.
		void AddIdsIn(const pugi::xml_node& Parent, const std::string& App, const char* Attribute, std::vector<std::string>& Out)
		{
			for (const pugi::xml_node& Node : Parent.children())
			{
				const std::string_view Tag = Node.name();
				const std::string_view Id = Node.attribute(Attribute).value();
				if ((Tag == "record" || Tag == "menuitem" || Tag == "delete") && !Id.empty())
				{
					Out.push_back(FullId(App, Id));
				}
				if (Tag == "data" || Tag == "menuitem")
				{
					AddIdsIn(Node, App, Attribute, Out);
				}
			}
		}

		class FXmlFormat final : public IDataFormat
		{
		public:
			FXmlFormat() = default;
			FXmlFormat(const FXmlFormat&) = delete;
			FXmlFormat& operator=(const FXmlFormat&) = delete;
			FXmlFormat(FXmlFormat&&) = delete;
			FXmlFormat& operator=(FXmlFormat&&) = delete;
			~FXmlFormat() override = default;
			void LoadRecords(FDataLoad& Load, const FAppDef::FFile& File) const override
			{
				pugi::xml_document Document;
				ReadWhole(Load, Document, File.Bytes);
				const pugi::xml_node Root = Document.document_element();
				const std::string_view Tag = Root.name();
				if (Tag != "odoo" && Tag != "openerp" && Tag != "strata")
				{
					Load.Fail("a data file starts with <odoo>, not <" + std::string(Tag) + ">");
				}
				LoadNodes(Load, Root);
			}

			void AddIds(const std::string& App, const FAppDef::FFile& File, const char* Attribute, std::vector<std::string>& Out) const override
			{
				pugi::xml_document Document;
				// Read by calling the reader again per level, as loading does: a file nested too deep is refused when it is loaded.
				// fuzzed: DataXml
				if (ReadXml(Document, File.Bytes) && XmlShape(Document).Depth <= DeepestXml)
				{
					AddIdsIn(Document.document_element(), App, Attribute, Out);
				}
			}
		};

	} // namespace

	const IDataFormat& XmlFormat() noexcept
	{
		static TKeptToTheEnd<FXmlFormat> const Format; // it holds nothing
		return *Format;
	}

} // namespace Strata::Core
