// Reading a sheet of an Excel workbook (Workbook.h). The file is given from outside, so every size is bounded before it is used.
#include "Strata/Sdk.h"
#include "basics/WorkMeasure.h"
#include "basics/XmlMemory.h"
#include "exchange/Sheets.h"
#include "exchange/Workbook.h"

#include <miniz.h>
#include <pugixml.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core::Sheets
{

	namespace
	{
		constexpr size_t MostBytes = size_t{128} * 1024 * 1024; // what the files read from one workbook may unpack to, together; and the texts of its cells
		constexpr size_t MostMarks = 12000000;                  // elements and attributes of one of them

		[[noreturn]] void TooBig()
		{
			throw FError(NSLOCTEXT("Sheets", "TooBig", "This workbook is too large to read in one go; split it into several files."));
		}
		[[noreturn]] void RefuseDamagedFile()
		{
			throw FError(NSLOCTEXT("Sheets", "Damaged", "This workbook is damaged: a part of it cannot be unpacked."));
		}

		// A part of the workbook, and what is counted for it (FWorkMeasure) until it goes.
		struct FXmlPart
		{
			FXmlPart() = default;
			FXmlPart(FXmlPart&&) = default;
			~FXmlPart() = default;
			FXmlPart(const FXmlPart&) = delete;
			FXmlPart& operator=(const FXmlPart&) = delete;
			FXmlPart& operator=(FXmlPart&&) = delete;

			FWorkMeasure::FHeld Held{};
			pugi::xml_document Document{};
		};

		// A zip file that is read, closed when it goes. One that is none has nothing in it.
		class FZip
		{
		public:
			explicit FZip(std::string_view Bytes) noexcept
			{
				mz_zip_reader_init_mem(&Zip, Bytes.data(), Bytes.size(), 0);
			}
			~FZip()
			{
				mz_zip_reader_end(&Zip); // untested: memory given back
			}
			FZip(const FZip&) = delete;
			FZip& operator=(const FZip&) = delete;
			FZip(FZip&&) = delete;
			FZip& operator=(FZip&&) = delete;

			bool Has(const char* Name) noexcept
			{
				return mz_zip_reader_locate_file(&Zip, Name, nullptr, 0) >= 0;
			}
			// One file in it, read as XML. Empty: there is none of that name.
			FXmlPart Xml(const std::string& Name)
			{
				FWorkMeasure::FHeld Unpacked;
				std::string Text;
				FXmlPart Out;
				const bool bThere = Part(Name, Text, Unpacked);
				const auto Marks = NumberCutTo<size_t>(std::ranges::count_if(Text, [](char Character) noexcept
				{ return Character == '<' || Character == '='; }));
				if (Marks > MostMarks) // untested (> as >=): one mark more or less of a million
				{
					TooBig();
				}
				Out.Held.Count(BytesOfReadXml(Text));
				// fuzzed: Sheet
				if (bThere && !Out.Document.load_buffer(Text.data(), Text.size(), pugi::parse_default | pugi::parse_ws_pcdata_single))
				{
					RefuseDamagedFile();
				}
				return Out;
			}

		private:
			mz_zip_archive Zip{};
			size_t Left = MostBytes; // what may still be unpacked

			// One file in it. False: there is none of that name.
			bool Part(const std::string& Name, std::string& Out, FWorkMeasure::FHeld& Held)
			{
				const int Index = mz_zip_reader_locate_file(&Zip, Name.c_str(), nullptr, 0);
				mz_zip_archive_file_stat Stat{};
				if (Index < 0 || (mz_zip_reader_file_stat(&Zip, NumberCutTo<mz_uint>(Index), &Stat) == 0)) // untested (without "Index < 0"): there is nothing to tell of a part without a place
				{
					return false;
				}
				if (Stat.m_uncomp_size > Left) // untested (> as >=): one byte more or less
				{                              // what a small file says it unpacks to is not believed past this
					TooBig();
				}
				const auto Size = NumberAs<size_t>(Stat.m_uncomp_size);
				Left -= Size;
				Held.Count(Size);
				Out.resize(Size);
				if (mz_zip_reader_extract_to_mem(&Zip, NumberCutTo<mz_uint>(Index), Out.data(), Out.size(), 0) == 0)
				{
					RefuseDamagedFile();
				}
				return true;
			}
		};

		// An element's name without the prefix some programs write before it ("x:row").
		std::string_view Plainly(const pugi::xml_node& Node)
		{
			const std::string_view Name = Node.name();
			const size_t Colon = Name.find(':');
			return Colon == std::string_view::npos ? Name : Name.substr(Colon + 1);
		}
		pugi::xml_node Child(const pugi::xml_node& Node, std::string_view Name)
		{
			for (const pugi::xml_node& One : Node.children())
			{
				if (Plainly(One) == Name)
				{
					return One;
				}
			}
			return {};
		}
		// The text of a cell, whole or in parts that look different (r), in order; what is only said about
		// its pronunciation (rPh) is not part of it. One step deep, as the format has it: what nests deeper
		// in a file somebody made is not followed.
		void TextIn(const pugi::xml_node& Node, std::string& Out)
		{
			for (const pugi::xml_node& One : Node.children())
			{
				if (Plainly(One) == "t")
				{
					Out += One.child_value();
				}
				else if (Plainly(One) == "r")
				{
					Out += Child(One, "t").child_value();
				}
			}
		}

		// Whether a number format shows a date or a time: it names a part of one outside quotes,
		// brackets and escapes.
		constexpr bool IsMomentFormat(std::string_view Code) noexcept
		{
			char Closes = '\0';
			bool bShownAsItIs = false;
			for (const char Character : Code)
			{
				if (bShownAsItIs)
				{
					bShownAsItIs = false;
				}
				else if (Closes != 0)
				{
					Closes = Character == Closes ? '\0' : Closes;
				}
				else if (Character == '"' || Character == '[')
				{
					Closes = Character == '[' ? ']' : '"';
				}
				else if (Character == '\\' || Character == '_' || Character == '*')
				{
					bShownAsItIs = true; // the next one
				}
				else if (Strata::HasPart(std::string_view("dmyhsDMYHS"), Character))
				{
					return true;
				}
			}
			return false;
		}

		// Which of a workbook's cell formats show a date, by place.
		std::vector<bool> MomentFormats(FZip& Zip, const std::string& Path)
		{
			std::vector<bool> Out;
			const FXmlPart Styles = Zip.Xml(Path);
			const pugi::xml_node Sheet = Styles.Document.document_element();
			FWorkMeasure::FHeld Held; // the list of the workbook's own formats
			std::map<int, bool> Own;
			for (const pugi::xml_node& Format : Child(Sheet, "numFmts").children())
			{
				Held.Count(8 * sizeof(void*)); // untested: beside the element it is said in
				Own[Format.attribute("numFmtId").as_int()] = IsMomentFormat(Format.attribute("formatCode").value());
			}
			for (const pugi::xml_node& Format : Child(Sheet, "cellXfs").children())
			{
				const int Id = Format.attribute("numFmtId").as_int();
				const auto Found = Own.find(Id);
				// The numbers below 164 are Excel's own; these are its dates and times (ECMA-376, 18.8.30).
				Out.push_back(Found != Own.end() ? Found->second : (Id >= 14 && Id <= 22) || (Id >= 27 && Id <= 36) || (Id >= 45 && Id <= 47) || (Id >= 50 && Id <= 58));
			}
			return Out;
		}

		// "BC12" as a place: column and row, both from 0. Nothing for what is no such name.
		std::optional<std::pair<size_t, size_t>> PlaceOf(std::string_view Name)
		{
			size_t Column = 0;
			size_t Row = 0;
			size_t At = 0;
			for (; At < Name.size() && Name.at(At) >= 'A' && Name.at(At) <= 'Z' && At < 4; ++At)
			{
				Column = (Column * 26) + NumberCutTo<size_t>(Name.at(At)) - 'A' + 1;
			}
			if (Column == 0 || Column > MostColumns || !ReadNumber(Name.substr(At), Row).bWholeText || Row == 0 || Row > MostRows)
			{
				return std::nullopt;
			}
			return std::pair(Column - 1, Row - 1);
		}

		// Makes a number from a cell the text it is read as: whole as it is, a date when its format says so.
		// True: it stayed a number.
		bool NumberIn(std::string& Text, bool bMoment, int64_t From)
		{
			double Value = 0;
			if (!ReadNumber(Text, Value).bWholeText || !std::isfinite(Value))
			{
				return false;
			}
			// The last day there is, 9999-12-31, is the one before this one, counted from 1970: asked of the whole second, as
			// that is what is read, and of the day the workbook counts from (595).
			constexpr int64_t EndDay = 2932897;
			const double Rounded = std::round(Value * 86400);
			if (!bMoment || Value < 0 || Rounded >= static_cast<double>((EndDay - From) * 86400))
			{
				Text = NumberText(Value);
				return true;
			}
			const auto Seconds = static_cast<int64_t>(Rounded);
			// Excel counts 1900-01-01 as 1, but also counts a 1900-02-29 that never was as 60: serials 1 to 59 are
			// a day later than the epoch of 1899-12-30 gives. Serial 60, and the rest of its day, is read as
			// 1900-02-28, the day before the one it names. A serial below 1 is only a time of day. The 1904 system
			// has no such day.
			const bool bShiftedByLeapDay = From == Epoch && Seconds >= 86400 && Seconds < int64_t{60} * 86400;
			const FDatetimeValue At{((From + (bShiftedByLeapDay ? 1 : 0)) * DayMicros) + (Seconds * 1000000)};
			Text = Seconds % 86400 == 0 ? At.Date().ToString() : At.ToString();
			return false;
		}

		// Reads one sheet of a workbook: which files it is made of, what its cells refer to, and then the cells.
		class FWorkbookReader
		{
		public:
			explicit FWorkbookReader(std::string_view Bytes)
				: Zip(Bytes)
			{
			}
			FWorkbookReader(const FWorkbookReader&) = delete;
			FWorkbookReader& operator=(const FWorkbookReader&) = delete;
			FWorkbookReader(FWorkbookReader&&) = delete;
			FWorkbookReader& operator=(FWorkbookReader&&) = delete;
			~FWorkbookReader() = default;

			FBook Read(const std::string& Wanted)
			{
				if (!Zip.Has("xl/workbook.xml"))
				{
					RefuseUnknownFile();
				}
				ReadRelations();
				const std::string Path = FindSheet(Wanted);
				ReadSharedTexts();
				Moments = MomentFormats(Zip, Formats);
				const FXmlPart Sheet = Zip.Xml(Path);
				for (const pugi::xml_node& Line : Child(Sheet.Document.document_element(), "sheetData").children())
				{
					ReadRow(Line);
				}
				return std::move(Out);
			}

		private:
			FZip Zip;
			FBook Out{};
			FWorkMeasure::FHeld Held{};                              // the lists below
			std::map<std::string, std::string, std::less<>> Paths{}; // a relation's id, and the file it leads to
			std::string Strings{}, Formats{};                        // the files that hold the shared texts and the formats
			std::vector<std::string> Shared{};                       // the texts that cells name by their number
			std::vector<bool> Moments{};                             // which formats show a date
			int64_t From = Epoch;                                    // the day this workbook counts from
			size_t Cells = 0, Characters = 0;                        // in all rows so far

			void ReadRelations()
			{
				const FXmlPart Links = Zip.Xml("xl/_rels/workbook.xml.rels");
				for (const pugi::xml_node& Link : Links.Document.document_element().children())
				{
					const std::string_view Target = Link.attribute("Target").value();
					const std::string_view Type = Link.attribute("Type").value();
					const std::string_view Id = Link.attribute("Id").value();
					Held.Count((4 * sizeof(std::string)) + Id.size() + Target.size());
					const std::string Path = Target.starts_with(std::string_view("/")) ? std::string(Target.substr(1)) : "xl/" + std::string(Target);
					Paths[std::string(Id)] = Path;
					// Only where one is said: kept by copying it, a long name among very many relations would take hours.
					if (Type.ends_with("/sharedStrings"))
					{
						Strings = Path;
					}
					else if (Type.ends_with("/styles"))
					{
						Formats = Path;
					}
				}
			}

			// Notes the names of all sheets and gives the file of the one that is wanted.
			std::string FindSheet(const std::string& Wanted)
			{
				const FXmlPart Book = Zip.Xml("xl/workbook.xml");
				const pugi::xml_node Root = Book.Document.document_element();
				std::string Path;
				for (const pugi::xml_node& Sheet : Child(Root, "sheets").children())
				{
					std::string_view Relation; // not copied, as an element may have very many attributes beside a long one
					for (const pugi::xml_attribute& Attribute : Sheet.attributes())
					{ // r:id, whatever the prefix is
						Relation = std::string_view(Attribute.name()).ends_with(":id") ? Attribute.value() : Relation;
					}
					const std::string_view Name = Sheet.attribute("name").value();
					FWorkMeasure::CountAnswer((3 * sizeof(std::string)) + Name.size());
					Out.Names.emplace_back(Name);
					if (Path.empty() && (Wanted.empty() || Wanted == Out.Names.back()))
					{
						const auto Leads = Paths.find(Relation);
						Path = Leads == Paths.end() ? std::string() : Leads->second;
						Out.Name = Out.Names.back();
					}
				}
				if (Path.empty())
				{
					throw FError(FLocText::Format(NSLOCTEXT("Sheets", "NoSheet", "There is no sheet '{0}' in this workbook."), Wanted));
				}
				const bool b1904 = Child(Root, "workbookPr").attribute("date1904").as_bool();
				From = b1904 ? Epoch + 1462 : Epoch;
				return Path;
			}

			void ReadSharedTexts()
			{
				const FXmlPart Texts = Zip.Xml(Strings); // without a name there is no such part, and it is empty
				for (const pugi::xml_node& One : Texts.Document.document_element().children())
				{
					Held.Count(3 * sizeof(std::string)); // one with nothing in it takes its place in the list, too
					TextIn(One, Shared.emplace_back());
					Held.Count(Shared.back().size());
				}
			}

			// What a cell says, counted. `bNumber` is set when it is a number and stays one.
			std::string TextOfCell(const pugi::xml_node& Cell, bool& bNumber) const
			{
				const std::string_view Type = Cell.attribute("t").value();
				const std::string_view Value = Child(Cell, "v").child_value();
				std::string Text;
				if (Type == "s")
				{
					size_t At = Shared.size();
					ReadNumber(Value, At);
					const std::string_view Named = At < Shared.size() ? std::string_view(Shared.at(At)) : std::string_view();
					FWorkMeasure::CountAnswer(Named.size()); // before it is copied: many cells may name one long text
					Text = Named;
					return Text;
				}
				if (Type == "inlineStr")
				{
					TextIn(Child(Cell, "is"), Text);
				}
				else if (Type == "b")
				{
					Text = Value == "1" ? "TRUE" : "FALSE";
				}
				else
				{
					Text = Value;
				}
				if (Type.empty() || Type == "n")
				{
					const size_t Style = Cell.attribute("s").as_uint();
					bNumber = NumberIn(Text, Style < Moments.size() && Moments.at(Style), From);
				}
				FWorkMeasure::CountAnswer(Text.size()); // until now it was a part of what its element was counted for (XmlMemory.h)
				return Text;
			}

			void ReadRow(const pugi::xml_node& Line)
			{
				const size_t Said = Line.attribute("r").as_ullong();
				const size_t Row = Said > 0 ? Said - 1 : Out.Rows.size(); // a row without a number follows the one before
				if (Row >= MostRows || Row < Out.Rows.size())
				{
					RefuseDamagedFile();
				}
				std::vector<std::string> Values;
				std::vector<bool> Numbers;
				for (const pugi::xml_node& Cell : Line.children())
				{
					const std::optional<std::pair<size_t, size_t>> Place = PlaceOf(Cell.attribute("r").value());
					const size_t Column = Place ? Place->first : Values.size();
					bool bNumber = false;
					std::string Text = TextOfCell(Cell, bNumber);
					if (Text.empty())
					{
						continue; // a cell with a colour and nothing in it
					}
					Cells += Column + 1 > Values.size() ? Column + 1 - Values.size() : 0;
					Characters += Text.size();                                                // many cells may name one long text
					if (Column >= MostColumns || Cells > MostCells || Characters > MostBytes) // untested (> as >=): one cell or byte more or less
					{
						TooBig();
					}
					Values.resize(std::max(Values.size(), Column + 1));
					Numbers.resize(Values.size());
					Values.at(Column) = std::move(Text);
					Numbers.at(Column) = bNumber;
				}
				if (!Values.empty())
				{
					constexpr size_t OfOneRow = 2 * (sizeof(std::vector<std::string>) + sizeof(std::vector<bool>));
					FWorkMeasure::CountAnswer(BytesOfCells(Values.size()) + ((Row + 1 - Out.Rows.size()) * OfOneRow));
					Out.Rows.resize(Row); // rows with nothing in them are not in the file; they count, so that a line has the number Excel shows
					Out.Rows.push_back(std::move(Values));
					Out.Numbers.resize(Row);
					Out.Numbers.push_back(std::move(Numbers));
				}
			}
		};

	} // namespace

	FBook ReadWorkbook(std::string_view Bytes, const std::string& Wanted)
	{
		return FWorkbookReader(Bytes).Read(Wanted);
	}

} // namespace Strata::Core::Sheets
