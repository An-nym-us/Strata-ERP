// Fills a layout with a record's values (Print.h: Fill): its words before they are drawn, in the language of the work.
#include "documents/CompanyPaper.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "base/models/res_partner.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "documents/Document.h"
#include "documents/FieldPaths.h"
#include "documents/LayoutValues.h"
#include "documents/Print.h"
#include "documents/StoredPictures.h"
#include "documents/TableFilling.h"
#include "documents/ValueWords.h"
#include "documents/WordsReading.h"
#include "models/Field.h"
#include "models/ModelClass.h"

#include "Strata/BaseModels.h"
#include "basics/XmlMemory.h"
#include "records/Environment.h"
#include "views/WholeXml.h"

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

		// Reads the elements of a layout one after the other and writes down what a record says in each.
		// Every value and condition a layout names is read as the user; only the company and the currency are read as the system
		class FFilling
		{
		public:
			FFilling(const FRecordset& InRecord, FPictureShelf& Shelf)
				: Record(InRecord), Values(InRecord), Writing(InRecord, Values, Shelf)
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
				Out.Sheet = Root.attribute("labels") ? FSheet() : SheetOf(Root); // that of labels is read with how it is divided
				return std::move(Out);
			}

		private:
			const FRecordset Record;
			const FValueWords Values;
			FWordsReading Writing;
			FDocument Out{};

			[[nodiscard]] bool Shown(const Core::FField& Field) const
			{
				return SeesPath(Record, Core::NameToText(Field.Name));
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

			// A contact's name on the paper. Counted before it is copied: here, and as one of the lines it is written in.
			static std::string PrintedName(const FRecordset& Contact)
			{
				const std::string_view Name = Base::DisplayName(Contact);
				Core::FWorkMeasure::CountAnswer(2 * Name.size());
				return std::string(Name);
			}

			// `Home`: the country whose name is left out, as in letters within it.
			[[nodiscard]] std::vector<std::string> AddresseeOf(const FRecordset& Contact, int64_t Home) const
			{
				std::vector<std::string> Lines;
				if (Contact.IsEmpty())
				{
					return Lines;
				}
				Lines.push_back(PrintedName(Contact));
				std::string Address(Base::AddressOf(Contact, Home));
				// untested: no app keeps the company of a contact from anybody, yet
				const FRecordset Above = Values.PlaceOf(Contact, "parent_id").Field == nullptr ? Contact.Browse({}) : Contact.Related("parent_id").Seen();
				if (!Above.IsEmpty())
				{ // somebody at a company is written to there, unless they have an address of their own
					Lines.push_back(PrintedName(Above));
					Address = Address.empty() ? std::string(Base::AddressOf(Above, Home)) : Address;
				}
				const std::vector<std::string> Rest = LinesIn(Address);
				Lines.insert(Lines.end(), Rest.begin(), Rest.end());
				return Lines;
			}

			void ReadPart(const pugi::xml_node& Node)
			{
				const std::string_view Tag = Node.name();
				if (Tag == "title")
				{
					ReadTitle(Node);
				}
				else if (Tag == "group")
				{
					ReadGroup(Node);
				}
				else if (Tag == "field" && (Node.child("list") != nullptr))
				{
					FPart Part = ListedTable(Node, Record, Values);
					const bool bAny = !Part.Rows.empty();
					Keep(std::move(Part), bAny);
				}
				else if (Tag == "table")
				{
					FPart Part = OwnTable(Node, Record, Writing);
					const bool bAny = !Part.Grid.Rows.empty();
					Keep(std::move(Part), bAny);
				}
				else if (Tag == "columns" || Tag == "note" || (IsWriting(Node) && !IsPlain(Node)))
				{
					FPart Part = Tag == "columns" ? Writing.ColumnsOf(Node) : WritingOf(Node);
					const bool bAny = !Part.Beside.empty();
					Keep(std::move(Part), bAny);
				}
				else if (Tag == "pagebreak")
				{
					FPart Part;
					Part.Kind = FPart::EKind::Break;
					Keep(std::move(Part), true);
				}
				else if (Tag == "field" || Tag == "p")
				{
					ReadWords(Node);
				}
			}

			// Whether a paragraph has no look of its own and nothing but text in it, as all had before there were looks.
			static bool IsPlain(const pugi::xml_node& Node)
			{
				static constexpr auto Looks = FixedSet<std::string_view>({"align", "size", "color", "ground"});
				static constexpr auto Inside = FixedSet<std::string_view>({"b", "i", "u", "span", "field", "br"});
				const bool bLooks = std::ranges::any_of(Node.attributes(), [](const pugi::xml_attribute& Said)
				{ return Looks.contains(Said.name()); });
				const bool bInside = std::ranges::any_of(Node.children(), [](const pugi::xml_node& Child)
				{ return Inside.contains(Child.name()); });
				return std::string_view(Node.name()) == "p" && !bLooks && !bInside;
			}

			FPart WritingOf(const pugi::xml_node& Node)
			{
				FPart Part;
				Part.Kind = FPart::EKind::Blocks;
				FBlocks Blocks;
				Writing.AddWriting(Node, Blocks);
				if (!Blocks.empty())
				{
					Part.Beside.push_back(std::move(Blocks));
				}
				return Part;
			}

			void ReadTitle(const pugi::xml_node& Node)
			{
				Out.Title = Node.attribute("string").value();
				Out.Barcode.clear();
				for (const pugi::xml_node& Field : Node.children("field"))
				{
					const FSaid Said = Meets(Record, Field) ? Values.SaidOf(Field, Record) : FSaid();
					if (IsBarcode(Field) && !Said.bStandsIn)
					{
						Out.Barcode = Said.Words;
					}
					else
					{
						Out.Title += (Out.Title.empty() || Said.Words.empty() ? "" : " ") + Said.Words;
					}
				}
			}

			// The words that stand in an element itself, without those in a tag inside it.
			static std::string OwnWords(const pugi::xml_node& Node)
			{
				std::string Out;
				for (const pugi::xml_node& Child : Node.children())
				{
					Out += Child.type() == pugi::node_pcdata || Child.type() == pugi::node_cdata ? Child.value() : "";
				}
				return Out;
			}

			void ReadWords(const pugi::xml_node& Node)
			{
				const bool bParagraph = std::string_view(Node.name()) == "p";
				FSaid Said = bParagraph ? FSaid{.Words = OwnWords(Node), .bStandsIn = false} : Values.SaidOf(Node, Record);
				FPart Part;
				Part.Kind = IsBarcode(Node) && !Said.bStandsIn ? FPart::EKind::Barcode : FPart::EKind::Words;
				Part.bLarge = std::string_view(Node.attribute("class").value()) == "large";
				Part.Text = std::move(Said.Words);
				Part.Heading = bParagraph || Node.attribute("nolabel").as_bool() ? std::string() : LabelOf(Node, ClassOf(Record));
				const bool bAny = !Part.Text.empty();
				Keep(std::move(Part), bAny);
			}

			void Keep(FPart&& Part, bool bSaysSomething)
			{
				constexpr size_t MostParts = 2000;
				if (!bSaysSomething)
				{
					return;
				}
				if (Out.Parts.size() == MostParts)
				{
					throw FError("a document has at most " + std::to_string(MostParts) + " parts");
				}
				Core::FWorkMeasure::CountAnswer(sizeof(FPart));
				Out.Parts.push_back(std::move(Part));
			}

			void ReadGroup(const pugi::xml_node& Node)
			{
				FPart Part;
				Part.Kind = std::string_view(Node.attribute("class").value()) == "totals" ? FPart::EKind::Totals : FPart::EKind::Facts;
				for (const pugi::xml_node& Field : Node.children("field"))
				{
					const std::string Value = Meets(Record, Field) ? Values.ValueOf(Field, Record) : std::string();
					if (!Value.empty())
					{
						Part.Facts.push_back({.Label = LabelOf(Field, ClassOf(Record)), .Value = Value});
					}
				}
				const bool bAny = !Part.Facts.empty();
				Keep(std::move(Part), bAny);
			}
		};

	} // namespace

	FDocument Fill(const FRecordset& Record, const std::string& Layout, FPictureShelf& Shelf)
	{
		Core::FWorkMeasure::CountAnswer(Layout.size()); // the words it has of its own, in the document again
		Core::FWorkMeasure::FHeld Held;                 // until it is filled
		Held.Count(Core::BytesOfReadXml(Layout));
		pugi::xml_document Document;
		// fuzzed: Layout
		Core::ReadXml(Document, Layout);
		return FFilling(Record, Shelf).Read(Document.document_element());
	}

	FDocument Fill(const FRecordset& Record, const std::string& Layout)
	{
		FPictureShelf Shelf; // what the document shows of it, the document keeps
		return Fill(Record, Layout, Shelf);
	}

} // namespace Strata::Documents
