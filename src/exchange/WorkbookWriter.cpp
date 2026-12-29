// Writing an Excel workbook of one sheet (Sheets.h: WriteXlsx): the XML of its parts, packed as it is made, and the zip they are in.
#include "Strata/Sdk.h"
#include "basics/UnicodeLibrary.h"
#include "basics/WorkMeasure.h"
#include "exchange/CountedBytes.h"
#include "exchange/Sheets.h"
#include "exchange/Workbook.h"

#include <miniz.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core::Sheets
{
	namespace
	{
		// A column's letters: 0 is A, 26 is AA.
		std::string ColumnName(size_t Column)
		{
			std::string Out;
			for (++Column; Column > 0; Column = (Column - 1) / 26)
			{
				Out.insert(Out.begin(), NumberCutTo<char>('A' + ((Column - 1) % 26)));
			}
			return Out;
		}

		// How many characters Excel counts a text as: UTF-16 code units, where a letter past U+FFFF takes two.
		// Bytes that are no UTF-8 letter count as replacement letters. Never more than the bytes: a text too long for ICU
		// to count is too long for Excel as well.
		size_t ExcelCharacterCount(TListView<const char> Text) noexcept
		{
			if (std::cmp_greater(Text.size(), INT32_MAX)) // untested (always so): a cell of 2 GB
			{
				return Text.size();
			}
			UErrorCode Trouble = U_ZERO_ERROR;
			int32_t Units = 0;
			u_strFromUTF8WithSub(nullptr, 0, &Units, Text.data(), NumberCutTo<int32_t>(Text.size()), 0xFFFD, nullptr, &Trouble);
			return static_cast<size_t>(Units);
		}

		// Text as XML holds it; characters XML has no way to say are left out.
		void PutXml(std::string& Out, std::string_view Text)
		{
			for (const char Character : Text)
			{
				switch (Character)
				{
					case '&':
						Out += "&amp;";
						break;
					case '<':
						Out += "&lt;";
						break;
					case '>':
						Out += "&gt;";
						break;
					case '"':
						Out += "&quot;";
						break;
					case '\r': // a parser would make it a line end of its own
						Out += "&#13;";
						break;
					default:
						if (NumberCutTo<unsigned char>(Character) >= 0x20 || Character == '\t' || Character == '\n')
						{
							Out += Character;
						}
				}
			}
		}

		// A date or a moment as the number Excel keeps: days, and the time as a part of one.
		std::optional<double> SerialOf(const FCell& Cell)
		{
			FDatetimeValue At; // of a date alone its midnight, which is a whole number of days
			return FDatetimeValue::Parse(Cell.Text, At) && At.Micros > Epoch * DayMicros ? std::optional<double>(static_cast<double>(At.Micros - (Epoch * DayMicros)) / static_cast<double>(DayMicros)) : std::nullopt;
		}

		// A sheet's name as Excel allows it: 31 characters, and none of []:*?/\ in it.
		std::string SheetName(const std::string& Title)
		{
			std::string Out;
			size_t Characters = 0;
			for (const char Character : Title)
			{
				const bool bStarts = (NumberCutTo<unsigned char>(Character) & 0xC0U) != 0x80;
				if (bStarts && ++Characters > 31)
				{
					break;
				}
				Out += !Strata::HasPart(std::string_view("[]:*?/\\'"), Character) ? Character : ' ';
			}
			return Out.empty() ? "Sheet1" : Out;
		}

		enum class EStyle : uint8_t // the places of the formats in styles.xml below
		{
			Plain = 0,
			Head = 1,
			Day = 2,
			Moment = 3
		};
		constexpr const char* Styles = R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<styleSheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><numFmts count="2"><numFmt numFmtId="164" formatCode="yyyy\-mm\-dd"/><numFmt numFmtId="165" formatCode="yyyy\-mm\-dd\ hh:mm:ss"/></numFmts><fonts count="2"><font><sz val="11"/><name val="Calibri"/></font><font><b/><sz val="11"/><name val="Calibri"/></font></fonts><fills count="2"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill></fills><borders count="1"><border/></borders><cellStyleXfs count="1"><xf/></cellStyleXfs><cellXfs count="4"><xf/><xf fontId="1" applyFont="1"/><xf numFmtId="164" applyNumberFormat="1"/><xf numFmtId="165" applyNumberFormat="1"/></cellXfs></styleSheet>)";
		constexpr const char* Types = R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/><Override PartName="/xl/worksheets/sheet1.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/><Override PartName="/xl/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml"/></Types>)";
		constexpr const char* Relations = R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="xl/workbook.xml"/></Relationships>)";
		constexpr const char* BookRelations = R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet1.xml"/><Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/></Relationships>)";

		// A file in the zip: where it stands there, and what it holds.
		struct FPartOfBook
		{
			const char* Name;
			std::string_view Text;
		};

		[[noreturn]] void RefuseUnmade()
		{
			throw FError("the workbook could not be put together"); // untested: only when memory runs out, or a sheet of 4 GB
		}

		// A part of the zip, packed as it is written: neither all of its text nor a second copy of it is ever held.
		class FPackedPart
		{
		public:
			FPackedPart() = default;
			FPackedPart(const FPackedPart&) = delete;
			FPackedPart& operator=(const FPackedPart&) = delete;
			FPackedPart(FPackedPart&&) = delete;
			FPackedPart& operator=(FPackedPart&&) = delete;
			~FPackedPart() = default;

			void Add(std::string_view Text)
			{
				Pack(Text, TDEFL_NO_FLUSH);
			}
			// Ends the packing; the part goes into the zip, and what it took here is let go of.
			void End()
			{
				Pack({}, TDEFL_FINISH);
				Packer.reset();
				Held.LetGo();
			}
			[[nodiscard]] size_t PackedSize() const noexcept
			{
				return Packed.View().size();
			}
			bool PutInto(mz_zip_archive& Zip, const char* Name) noexcept
			{
				const std::string_view Bytes = Packed.View();
				const bool bMade = mz_zip_writer_add_mem_ex(&Zip, Name, Bytes.data(), Bytes.size(), nullptr, 0, mz_uint{MZ_BEST_SPEED} | mz_uint{MZ_ZIP_FLAG_COMPRESSED_DATA}, Size, Sum) != MZ_FALSE;
				Packed.Clear();
				return bMade;
			}

		private:
			FWorkMeasure::FHeld Held{};
			std::unique_ptr<tdefl_compressor> Packer{};
			FCountedBytes Packed{};
			mz_uint64 Size = 0; // of the text, and its sum
			mz_uint32 Sum = MZ_CRC32_INIT;

			void Begin()
			{
				Held.Count(sizeof(tdefl_compressor));
				Packer = std::make_unique<tdefl_compressor>();
				tdefl_init(Packer.get(), nullptr, nullptr, NumberAs<int>(tdefl_create_comp_flags_from_zip_params(MZ_BEST_SPEED, -MZ_DEFAULT_WINDOW_BITS, MZ_DEFAULT_STRATEGY)));
			}

			void Pack(std::string_view Text, tdefl_flush Flush)
			{
				if (!Packer)
				{
					Begin();
				}
				Sum = NumberAs<mz_uint32>(mz_crc32(Sum, Detail::BytesOf(Text).data(), Text.size()));
				Size += Text.size();
				std::array<char, 8192> Room{};
				tdefl_status Status = TDEFL_STATUS_OKAY;
				while (!Text.empty() || (Flush == TDEFL_FINISH && Status == TDEFL_STATUS_OKAY))
				{
					size_t Taken = Text.size();
					size_t Given = Room.size();
					Status = tdefl_compress(Packer.get(), Text.data(), &Taken, Room.data(), &Given, Flush);
					if (Status < TDEFL_STATUS_OKAY)
					{ // untested: it packs whatever it is given
						RefuseUnmade();
					}
					Text.remove_prefix(Taken);
					Packed.Add({Room.data(), Given});
				}
			}
		};

		// Writes the sheet row by row. The first hundred wait, or as many as make a megabyte: how wide the columns are stands before
		// them all.
		class FXlsxWriter final : public ISheetWriter
		{
		public:
			FXlsxWriter(std::string InTitle, bool bInHeader) noexcept
				: Title(std::move(InTitle)), bHeader(bInHeader)
			{
			}
			FXlsxWriter(const FXlsxWriter&) = delete;
			FXlsxWriter& operator=(const FXlsxWriter&) = delete;
			FXlsxWriter(FXlsxWriter&&) = delete;
			FXlsxWriter& operator=(FXlsxWriter&&) = delete;
			~FXlsxWriter() override = default;

			void Add(FRow Row) override
			{
				if (Row.size() > MostColumns)
				{
					throw FError(FLocText::Format(NSLOCTEXT("Sheets", "TooManyColumns", "An Excel sheet holds {0} columns and this would be {1}. Choose fewer fields, or CSV."), int64_t{MostColumns}, NumberAs<int64_t>(Row.size())));
				}
				if (bBegun)
				{
					WriteRow(Row);
					return;
				}
				const size_t Bytes = BytesOfRow(Row);
				Held.Count(Bytes);
				Waiting += Bytes;
				First.push_back(std::move(Row));
				if (First.size() == FirstRows || Waiting >= MostWaiting)
				{
					Begin();
				}
			}

			std::string Finish() override
			{
				if (!bBegun)
				{
					Begin();
				}
				Put("</sheetData></worksheet>");
				Sheet.Add(std::exchange(Xml, {}));
				Sheet.End();
				return Zipped();
			}

		private:
			static constexpr size_t FirstRows = 100, MostWaiting = size_t{1} << 20U, PieceSize = size_t{64} * 1024;

			const std::string Title;
			const bool bHeader;
			std::vector<FRow> First{};
			FWorkMeasure::FHeld Held{}; // the first rows
			size_t Waiting = 0;         // how many bytes they are
			bool bBegun = false;
			size_t Written = 0;
			std::string Xml{}; // not packed yet: a piece, and the one cell it ends with
			FPackedPart Sheet{};

			void Put(std::string_view Text)
			{
				Xml += Text;
				if (Xml.size() >= PieceSize) // untested: only spares holding more of it
				{
					Sheet.Add(Xml);
					Xml.clear();
				}
			}

			// What stands before the rows, and the first of them.
			void Begin()
			{
				bBegun = true;
				Put(R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">)");
				if (bHeader)
				{
					Put(R"(<sheetViews><sheetView workbookViewId="0"><pane ySplit="1" topLeftCell="A2" activePane="bottomLeft" state="frozen"/></sheetView></sheetViews>)");
				}
				if (!First.empty() && !First.front().empty())
				{ // wide enough for what the first rows hold
					Put("<cols>");
					for (size_t Column = 0; Column < First.front().size(); ++Column)
					{
						const std::string Place = std::to_string(Column + 1);
						std::string Wide = "<col min=\"";
						Wide.append(Place).append("\" max=\"").append(Place).append("\" width=\"").append(std::to_string(WidthOf(Column))).append(R"(" customWidth="1"/>)");
						Put(Wide);
					}
					Put("</cols>");
				}
				Put("<sheetData>");
				for (const FRow& Row : First)
				{
					WriteRow(Row);
				}
				First = {};
				Held.LetGo();
			}

			[[nodiscard]] size_t WidthOf(size_t Column) const
			{
				size_t Widest = 8;
				for (const FRow& Row : First)
				{
					Widest = Column < Row.size() ? std::max(Widest, Row.at(Column).Text.size()) : Widest;
				}
				return std::min<size_t>(Widest, 48) + 2;
			}

			void WriteRow(const FRow& Row)
			{
				const std::string Number = std::to_string(++Written);
				Put("<row r=\"" + Number + "\">");
				size_t Column = 0;
				for (const FCell& Cell : Row)
				{
					if (!Cell.Text.empty())
					{
						Put("<c r=\"" + ColumnName(Column) + Number + "\"");
						WriteCell(Cell);
					}
					++Column;
				}
				Put("</row>");
			}

			void WriteCell(const FCell& Cell)
			{
				const std::optional<double> Serial = Cell.Kind == FCell::EKind::Date || Cell.Kind == FCell::EKind::Moment ? SerialOf(Cell) : std::nullopt;
				if (Serial)
				{
					Put(" s=\"" + std::to_string(static_cast<int>(Cell.Kind == FCell::EKind::Date ? EStyle::Day : EStyle::Moment)) + "\"><v>" + NumberText(*Serial) + "</v></c>");
				}
				else if (Cell.Kind == FCell::EKind::Number || Cell.Kind == FCell::EKind::Logical)
				{
					Put(Cell.Kind == FCell::EKind::Logical ? " t=\"b\"><v>" : "><v>");
					PutXml(Xml, Cell.Text);
					Put("</v></c>");
				}
				else
				{
					Put(bHeader && Written == 1 ? " s=\"" + std::to_string(static_cast<int>(EStyle::Head)) + "\"" : std::string());
					Put(R"( t="inlineStr"><is><t xml:space="preserve">)");
					PutXml(Xml, Cell.Text.size() > 32767 && ExcelCharacterCount(Cell.Text) > 32767 ? std::string_view("This text is too long for Excel (32,767 characters); export it as CSV") : std::string_view(Cell.Text));
					Put("</t></is></c>");
				}
			}

			// The workbook's parts as one file. The sheet is the largest of them: with room for it from the start, nothing is
			// moved while they are put together.
			std::string Zipped()
			{
				std::string Book = R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<workbook xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><sheets><sheet name=")";
				PutXml(Book, SheetName(Title));
				Book += R"(" sheetId="1" r:id="rId1"/></sheets></workbook>)";
				const size_t Room = Sheet.PackedSize() + PieceSize;
				FWorkMeasure::FHeld Whole;
				Whole.Count(Room);
				mz_zip_archive Zip{};
				const std::unique_ptr<mz_zip_archive, decltype(&mz_zip_writer_end)> Ended(&Zip, &mz_zip_writer_end);
				bool bMade = mz_zip_writer_init_heap(&Zip, 0, Room) != MZ_FALSE;
				for (const auto [Name, Text] : std::initializer_list<FPartOfBook>{{.Name = "[Content_Types].xml", .Text = Types}, {.Name = "_rels/.rels", .Text = Relations}, {.Name = "xl/workbook.xml", .Text = Book}, {.Name = "xl/_rels/workbook.xml.rels", .Text = BookRelations}, {.Name = "xl/styles.xml", .Text = Styles}})
				{
					bMade = bMade && mz_zip_writer_add_mem(&Zip, Name, Text.data(), Text.size(), mz_uint{MZ_BEST_SPEED}) != MZ_FALSE; // untested (without "bMade"): only when memory runs out
				}
				void* Data = nullptr;
				size_t Size = 0;
				if (!bMade || !Sheet.PutInto(Zip, "xl/worksheets/sheet1.xml") || mz_zip_writer_finalize_heap_archive(&Zip, &Data, &Size) == MZ_FALSE)
				{
					RefuseUnmade();
				}
				const std::unique_ptr<void, decltype(&mz_free)> Given(Data, &mz_free);
				FWorkMeasure::CountAnswer(Size);
				return {static_cast<const char*>(Data), Size};
			}
		};

	} // namespace

	std::unique_ptr<ISheetWriter> WriteXlsx(const std::string& Title, size_t Rows, bool bHeader)
	{
		if (Rows > MostRows)
		{
			throw FError(FLocText::Format(NSLOCTEXT("Sheets", "TooMany", "An Excel sheet holds {0} rows and this would be {1}. Choose fewer records, or CSV."), int64_t{MostRows}, NumberAs<int64_t>(Rows)));
		}
		return std::make_unique<FXlsxWriter>(Title, bHeader);
	}

} // namespace Strata::Core::Sheets
