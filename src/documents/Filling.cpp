// Fills a layout with a record's values (Print.h: Fill): its words before they are drawn, in the language of the work.
#include "documents/CompanyPaper.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "base/models/res_partner.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "documents/Document.h"
#include "documents/Print.h"
#include "models/Field.h"
#include "models/ModelClass.h"

#include "Strata/BaseModels.h"
#include "basics/PythonText.h"
#include "basics/XmlMemory.h"
#include "records/Environment.h"
#include "views/WholeXml.h"
#include <base/models/ir_wording.h>

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Documents
{

	namespace
	{
		using Core::ClassOf;

		const Core::FField* FieldOf(const Core::FModelClass* Model, std::string_view Name)
		{
			return RequirePointed(Model).FieldNamed(Core::FindPermanentName(Name));
		}

		// Whether whoever prints may see every field a dotted path goes through. One that is not there is let through: the
		// search then says the layout is wrong.
		bool SeesPath(const FRecordset& Record, std::string_view Path)
		{
			const Core::FModelClass* Model = ClassOf(Record);
			for (std::string_view Rest = Path; Model != nullptr;)
			{
				const size_t DotAt = std::min(Rest.find('.'), Rest.size());
				const Core::FField* const Field = FieldOf(Model, Rest.substr(0, DotAt));
				if (Field == nullptr)
				{
					return true;
				}
				if (!Core::FieldShownThrough(Record.Env().Raw(), Model, *Field))
				{
					return false;
				}
				if (DotAt == Rest.size())
				{
					return true;
				}
				Model = Field->LinkedModel;
				Rest.remove_prefix(DotAt + 1);
			}
			return true;
		}

		// The field a dotted path ends at ("product_id.barcode") and the model that has it; none where it leads nowhere.
		struct FPathEnd
		{
			const Core::FModelClass* Model = nullptr;
			const Core::FField* Field = nullptr;
		};
		FPathEnd EndOf(const Core::FModelClass* Model, std::string_view Path)
		{
			for (std::string_view Rest = Path;;)
			{
				const size_t DotAt = std::min(Rest.find('.'), Rest.size());
				const Core::FField* const Field = FieldOf(Model, Rest.substr(0, DotAt));
				if (Field == nullptr || DotAt == Rest.size())
				{
					return {.Model = Model, .Field = Field};
				}
				if (Field->Type != ST_F_MANY2ONE)
				{
					return {};
				}
				Model = Field->LinkedModel;
				Rest.remove_prefix(DotAt + 1);
			}
		}

		// A value of a condition, as the search takes it. The texts stay where `Said` has them.
		FValue ValueSaid(const Core::FPythonValue& Said)
		{
			using FPythonValue = Core::FPythonValue;
			if (Said.Kind == FPythonValue::Str)
			{
				return std::string_view(Said.Text);
			}
			if (Said.Kind == FPythonValue::Int)
			{
				return Said.Number;
			}
			if (Said.Kind == FPythonValue::Float)
			{
				return Said.Real;
			}
			return Said.Kind == FPythonValue::Bool && (Said.Number != 0) ? FValue(true) : FValue();
		}

		// Whether a record meets the conditions an element has, all of them: [('state', '=', 'draft')]. Asked as the reader: a
		// condition on what they may not see is not met, or whether an element is printed would tell its value (S23).
		bool Meets(const FRecordset& Record, const pugi::xml_node& Node)
		{
			const pugi::xml_attribute Written = Node.attribute("domain");
			if (!Written)
			{
				return true;
			}
			const Core::FPythonValue Said = Core::ReadPython(Written.value());
			FDomain Domain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Record.Id()}};
			for (const Core::FPythonValue& One : Said.Items)
			{
				const std::string Way = One.Items.size() == 3 ? One.Items.at(1).Text : std::string();
				static constexpr auto Ways = FixedMap<std::string_view, st_op>({{"=", ST_EQ}, {"!=", ST_NE}, {">", ST_GT}, {"<", ST_LT}, {">=", ST_GE}, {"<=", ST_LE}});
				const auto Found = Ways.find(Way);
				if (Found == Ways.end())
				{
					throw FError(std::string("a document's domain is a list of conditions like ('state', '=', 'draft'), which '") + Written.value() + "' is not");
				}
				if (!SeesPath(Record, One.Items.at(0).Text))
				{
					return false;
				}
				Domain = Domain && FDomain{{.Field = One.Items.at(0).Text, .OperatorCode = Found->second, .Value = ValueSaid(One.Items.at(2))}};
			}
			return Base::SearchCount(Record, Domain.WithArchived()) > 0;
		}

		// Reads the elements of a layout one after the other and writes down what a record says in each.
		// Every value and condition a layout names is read as the user; only the company and the currency are read as the system
		class FFilling
		{
		public:
			explicit FFilling(const FRecordset& InRecord)
				: Record(InRecord), Currency(CurrencyOf())
			{
			}
			FFilling(const FFilling&) = delete;
			FFilling& operator=(const FFilling&) = delete;
			FFilling(FFilling&&) = delete;
			FFilling& operator=(FFilling&&) = delete;
			~FFilling() = default;

			FDocument Read(const pugi::xml_node& Root)
			{
				const Core::FField* const Address = FieldOf(ClassOf(Record), Root.attribute("address").value());
				if ((Address != nullptr) && Address->Type == ST_F_MANY2ONE && Shown(*Address)) // a link the user may not see is not followed
				{
					Out.Addressee = AddresseeOf(Record.Related(Core::NameToText(Address->Name)).Seen(), CompanyOf(Record).Related("country_id").Id());
				}
				for (const pugi::xml_node& Node : Root.children())
				{
					if (Meets(Record, Node)) // text and comments have no conditions, and no tag ReadPart knows
					{
						ReadPart(Node);
					}
				}
				Out.Title = Out.Title.empty() ? Root.attribute("string").value() : Out.Title;
				Out.Copies = CopiesOf(Root.attribute("copies").value());
				return std::move(Out);
			}

		private:
			const FRecordset Record;
			const FRecordset Currency;
			FDocument Out{};

			[[nodiscard]] FRecordset CurrencyOf() const
			{
				const bool bOwn = FieldOf(ClassOf(Record), "currency_id") != nullptr;
				const FRecordset Own = bOwn ? Record.Sudo().Related("currency_id") : CompanyOf(Record).Related("currency_id");
				return Own.IsEmpty() ? CompanyOf(Record).Related("currency_id") : Own;
			}

			[[nodiscard]] bool Shown(const Core::FField& Field) const
			{
				return Core::FieldShownThrough(Record.Env().Raw(), ClassOf(Record), Field);
			}

			[[nodiscard]] static bool IsBarcode(const pugi::xml_node& Node)
			{
				return std::string_view(Node.attribute("widget").value()) == "barcode";
			}

			// How often a label is printed: what the whole number named by copies="…" says, once where none is named or it is not theirs to see.
			[[nodiscard]] uint32_t CopiesOf(const std::string& Name) const
			{
				if (Name.empty())
				{
					return 1;
				}
				const Core::FField* const Field = FieldOf(ClassOf(Record), Name);
				if (Field == nullptr || Field->Type != ST_F_INT)
				{
					throw FError("copies=\"" + Name + "\" of a document names no whole number of '" + std::string(Record.Model()) + "'");
				}
				return Shown(*Field) ? NumberAs<uint32_t>(std::clamp<int64_t>(Record.Get(Core::NameToText(Field->Name)).AsInt(), 0, UINT32_MAX)) : 1;
			}

			// Whether a cell stays blank: one of a column that is left out where nothing stands in it (hide_empty="1"), with nothing in it or 0.
			[[nodiscard]] static bool IsBlank(const pugi::xml_node& Node, const FRecordset& Of)
			{
				const Core::FField* const Field = FieldOf(ClassOf(Of), Node.attribute("name").value());
				return Node.attribute("hide_empty").as_bool() && Field != nullptr && (Field->Type == ST_F_INT || Field->Type == ST_F_FLOAT || Field->Type == ST_F_MONETARY) && Detail::IsNothing(Of.Get(Core::NameToText(Field->Name)).AsFloat());
			}
			// Leaves out the columns that say so and have nothing in any row.
			static void LeaveOutEmpty(FPart& Table, const std::vector<pugi::xml_node>& Fields)
			{
				for (size_t Place = Fields.size(); Place > 0; --Place)
				{
					const size_t At = Place - 1;
					if (Fields.at(At).attribute("hide_empty").as_bool() && std::ranges::all_of(Table.Rows, [At](const std::vector<std::string>& Cells)
					{ return Cells.at(At).empty(); }))
					{
						const auto Behind = NumberAs<std::ptrdiff_t>(At);
						Table.Columns.erase(Table.Columns.begin() + Behind);
						for (std::vector<std::string>& Cells : Table.Rows)
						{
							Cells.erase(Cells.begin() + Behind);
						}
					}
				}
			}

			// What a <field> shows of a record, in words; nothing where the user may not see it, or where the app that
			// had the field is gone.
			[[nodiscard]] std::string ValueOf(const pugi::xml_node& Node, const FRecordset& Of) const
			{
				Core::FWorkMeasure::CountAnswer(64); // one with nothing in it takes its place in a table, too
				const char* const Name = Node.attribute("name").value();
				if (!Base::LeadsToField(Of.Env(), Of.Env().Hold(Of.Model()), Name))
				{
					return {};
				}
				const std::string_view Said = Base::Worded(Of, Name);
				Core::FWorkMeasure::CountAnswer(2 * Said.size()); // as it is held until it is drawn, and in the part it stands in
				const std::string Words(Said);
				const std::string_view Widget = Words.empty() ? "" : Node.attribute("widget").value(); // what is empty or hidden stays so
				Core::FWorkMeasure::CountAnswer(Widget == "barcode" ? 4096 : 0);                       // its bars in the file, a box each
				if (Widget == "monetary")
				{
					return std::string(Base::WordedMoney(Currency, Of.Get(Name).AsFloat()));
				}
				return Widget == "date" ? std::string(Base::WordedDay(Of.Env(), Of.Get(Name).AsDatetime())) : Words;
			}

			static std::string LabelOf(const pugi::xml_node& Node, const Core::FModelClass* Model)
			{
				const pugi::xml_attribute Own = Node.attribute("string");
				const std::string Name = Node.attribute("name").value();
				if (Own != nullptr)
				{
					return Own.value();
				}
				const FPathEnd End = EndOf(Model, Name);
				return (End.Field != nullptr) ? Core::DeclaredText(End.Model, "field." + Core::NameToText(End.Field->Name), End.Field->Label) : Name;
			}

			// A contact's name on the paper. Counted before it is copied: here, and as one of the lines it is written in.
			static std::string PrintedName(const FRecordset& Contact)
			{
				const std::string_view Name = Base::DisplayName(Contact);
				Core::FWorkMeasure::CountAnswer(2 * Name.size());
				return std::string(Name);
			}

			// `Home`: the country whose name is left out, as in letters within it.
			static std::vector<std::string> AddresseeOf(const FRecordset& Contact, int64_t Home)
			{
				std::vector<std::string> Out;
				if (Contact.IsEmpty())
				{
					return Out;
				}
				Out.push_back(PrintedName(Contact));
				std::string Address(Base::AddressOf(Contact, Home));
				const FRecordset Above = Contact.Related("parent_id").Seen();
				if (!Above.IsEmpty())
				{ // somebody at a company is written to there, unless they have an address of their own
					Out.push_back(PrintedName(Above));
					Address = Address.empty() ? std::string(Base::AddressOf(Above, Home)) : Address;
				}
				const std::vector<std::string> Rest = LinesIn(Address);
				Out.insert(Out.end(), Rest.begin(), Rest.end());
				return Out;
			}

			void ReadPart(const pugi::xml_node& Node)
			{
				const std::string_view Tag = Node.name();
				if (Tag == "title")
				{
					Out.Title = Node.attribute("string").value();
					Out.Barcode.clear();
					for (const pugi::xml_node& Field : Node.children("field"))
					{
						const std::string Value = ValueOf(Field, Record);
						if (IsBarcode(Field))
						{
							Out.Barcode = Value;
						}
						else
						{
							Out.Title += (Out.Title.empty() || Value.empty() ? "" : " ") + Value;
						}
					}
				}
				else if (Tag == "group")
				{
					ReadGroup(Node);
				}
				else if (Tag == "field" && (Node.child("list") != nullptr))
				{
					ReadTable(Node);
				}
				else if (Tag == "field" || Tag == "p")
				{
					FPart Part;
					Part.Kind = IsBarcode(Node) ? FPart::EKind::Barcode : FPart::EKind::Words;
					Part.bLarge = std::string_view(Node.attribute("class").value()) == "large";
					Part.Text = Tag == "p" ? std::string(Node.child_value()) : ValueOf(Node, Record);
					Part.Heading = Tag == "p" || Node.attribute("nolabel").as_bool() ? std::string() : LabelOf(Node, ClassOf(Record));
					Keep(std::move(Part), !Part.Text.empty());
				}
			}

			void Keep(FPart&& Part, bool bSaysSomething)
			{
				if (bSaysSomething)
				{
					Out.Parts.push_back(std::move(Part));
				}
			}

			void ReadGroup(const pugi::xml_node& Node)
			{
				FPart Part;
				Part.Kind = std::string_view(Node.attribute("class").value()) == "totals" ? FPart::EKind::Totals : FPart::EKind::Facts;
				for (const pugi::xml_node& Field : Node.children("field"))
				{
					const std::string Value = Meets(Record, Field) ? ValueOf(Field, Record) : std::string();
					if (!Value.empty())
					{
						Part.Facts.push_back({.Label = LabelOf(Field, ClassOf(Record)), .Value = Value});
					}
				}
				const bool bAny = !Part.Facts.empty();
				Keep(std::move(Part), bAny);
			}

			void ReadTable(const pugi::xml_node& Node)
			{
				FPart Part;
				Part.Kind = FPart::EKind::Table;
				const Core::FField* const Link = FieldOf(ClassOf(Record), Node.attribute("name").value());
				if ((Link == nullptr) || !Core::IsMany(Link->Type) || !Shown(*Link))
				{
					return; // its app is gone, or the user may not see it
				}
				const FRecordset Rows = Record.Related(Core::NameToText(Link->Name)).Seen();
				constexpr uint32_t MostRows = 10000; // some 250 pages: what is read for a table is held until it is drawn (O9)
				if (Rows.Num() > MostRows)
				{
					throw FError("a table of more than " + std::to_string(MostRows) + " lines is not printed, and '" + Core::NameToText(Link->Name) + "' has " + std::to_string(Rows.Num()));
				}
				std::vector<pugi::xml_node> Fields;
				for (const pugi::xml_node& Field : Node.child("list").children("field"))
				{
					if (const Core::FField* const Column = EndOf(ClassOf(Rows), Field.attribute("name").value()).Field)
					{ // one whose app is gone is left out
						Fields.push_back(Field);
						Part.Columns.push_back({.Label = LabelOf(Field, ClassOf(Rows)), .bRight = Column->Type == ST_F_INT || Column->Type == ST_F_FLOAT || Column->Type == ST_F_MONETARY, .bBarcode = IsBarcode(Field)});
					}
				}
				for (const FRecordset&& Row : Rows)
				{
					std::vector<std::string>& Cells = Part.Rows.emplace_back();
					for (const pugi::xml_node& Field : Fields)
					{
						std::string Said = ValueOf(Field, Row); // nothing where the user may not see it
						Cells.push_back(!Said.empty() && IsBlank(Field, Row) ? std::string() : std::move(Said));
					}
				}
				LeaveOutEmpty(Part, Fields);
				Keep(std::move(Part), !Rows.IsEmpty());
			}
		};

	} // namespace

	FDocument Fill(const FRecordset& Record, const std::string& Layout)
	{
		Core::FWorkMeasure::CountAnswer(Layout.size()); // the words it has of its own, in the document again
		Core::FWorkMeasure::FHeld Held;                 // until it is filled
		Held.Count(Core::BytesOfReadXml(Layout));
		pugi::xml_document Document;
		// fuzzed: Layout
		Core::ReadXml(Document, Layout);
		return FFilling(Record).Read(Document.document_element());
	}

} // namespace Strata::Documents
