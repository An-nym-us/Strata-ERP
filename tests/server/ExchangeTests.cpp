// Records as files and back: the files themselves (Excel, CSV), export and import.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "base/models/ir_model.h"
#include "basics/MemoryLimits.h"
#include "basics/Values.h"
#include "exchange/CellValues.h"
#include "exchange/Columns.h"
#include "exchange/Exchange.h"
#include "exchange/ImportParts.h"
#include "exchange/Sheets.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "storage/PostgresConnection.h"
#include "storage/Store.h"
#include "worlds/DatabaseRelay.h"
#include "worlds/HeardLog.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"
#include "worlds/SheetFiles.h"
#include "worlds/SmallMemory.h"

#include <base/models/ir_attachment.h>

#include <basics/Crypto.h>
#include <basics/WorkMeasure.h>
#include <exchange/RecordReader.h>
#include <exchange/RecordSaver.h>
#include <exchange/RequestParts.h>
#include <miniz.h>
#include <models/Registry.h>

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
namespace Sheets = Strata::Core::Sheets;

using FRows = std::vector<std::vector<std::string>>;

namespace
{
	constinit TOfTest<std::function<void()>> GBeforeCitySought; // what happens before a city is looked for by a part of its name
} // namespace

struct FTripCity : TModel<FTripCity>
{
	STRATA_MODEL_CLASS(FTripCity)
	static constexpr auto _name = "t.city";
	static constexpr auto _description = "City";
	FChar Name = Char("name").Required();

	STRATA_METHOD("name_search", OnNameSearch)
	FRecordset OnNameSearch_Implementation(FSuper Super, std::string_view Asked, FDomain Conditions, int64_t Limit)
	{
		if (*GBeforeCitySought)
		{
			(*GBeforeCitySought)();
		}
		return Super(Asked, Conditions, Limit);
	}
};

STRATA_STATIC_APP(AppTexchange, "texchange", "1.0", "")
{
	App.Register<FTripCity>();
	App.Model("t.trip")
		.Description("Trip")
		.Field("name", Char().Required())
		.Field("code", Char())
		.Field("note", Text())
		.Field("seats", Integer().Default(4))
		.Field("price", Float())
		.Field("paid", Boolean())
		.Field("day", Date())
		.Field("leaves", Datetime())
		.Field("kind", Selection({{"bus", "By bus"}, {"train", "By train"}}))
		.Field("city_id", Many2one("t.city"))
		.Field("city_ids", Many2many("t.city"))
		.Field("stop_ids", One2many("t.stop", "trip_id"))
		.Field("extra", Json())
		.Field("ticket", Binary())
		.Field("secret", Char().Groups("base.group_system"))
		.Field("best_id", Many2one("t.stop"))
		.Field("about_id", Reference({{"t.city", "City"}}))
		.Field("vault_id", Many2one("t.vault"))
		.Field("active", Boolean().Default(true))
		.Unique("code_uniq", {"code"}, "That code is taken");
	App.Model("t.vault").Description("Vault").Field("name", Char()); // nobody's but the system's
	App.Texts("fr", R"(msgctxt "t.trip,field.name"
msgid "Name"
msgstr "Nom"

msgctxt "t.trip,selection.kind.bus"
msgid "By bus"
msgstr "En bus"
)");
	App.Model("t.stop").Description("Stop").Field("name", Char().Required()).Field("hush", Boolean()).Rule("hushed", NSLOCTEXT("texchange", "Hushed", "Not the hushed ones"), FDomain{{.Field = "hush", .OperatorCode = ST_NE, .Value = true}}, EPerm::All, true).Field("minutes", Integer()).Field("trip_id", Many2one("t.trip").OnDelete(Cascade)).Field("city_id", Many2one("t.city")).Field("sealed", Integer().Readonly());
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "a_trip,trip,model_t_trip,base.group_user,1,1,1,1\n"
	                                         "a_stop,stop,model_t_stop,base.group_user,1,1,1,1\n"
	                                         "a_city,city,model_t_city,base.group_user,1,0,0,0\n");
}

namespace
{
	// What a file answer holds.
	std::string BytesOf(const FJsonDoc& Body)
	{
		std::string Out;
		CHECK(Core::Crypto::FromBase64(Body.value("data", "?"), Core::Crypto::EBase64::Standard, Out));
		return Out;
	}
	FRows RowsOf(const FRemote& Answer)
	{
		CHECK_EQ(Answer.Status, 200);
		return Answer.Status == 200 ? Sheets::Read(BytesOf(Answer.Body)).Rows : FRows();
	}

	// A workbook as another program writes one: the parts given, zipped.
	std::string Zipped(const std::vector<std::pair<std::string, std::string>>& Parts)
	{
		mz_zip_archive Zip{};
		void* Data = nullptr;
		size_t Size = 0;
		mz_zip_writer_init_heap(&Zip, 0, 0);
		for (const auto& [Name, Text] : Parts)
		{
			mz_zip_writer_add_mem(&Zip, Name.c_str(), Text.data(), Text.size(), MZ_BEST_COMPRESSION);
		}
		mz_zip_writer_finalize_heap_archive(&Zip, &Data, &Size);
		std::string Out(static_cast<const char*>(Data), Size);
		mz_free(Data);
		mz_zip_writer_end(&Zip);
		return Out;
	}
	std::string Workbook(const std::string& Sheet, const std::string& More = "")
	{
		return Zipped({{"xl/workbook.xml", "<x:workbook xmlns:x='m' xmlns:rel='r'>" + More + "<x:sheets><x:sheet name='One' rel:id='a'/><x:sheet name='Two' rel:id='b'/></x:sheets></x:workbook>"},
		               {"xl/_rels/workbook.xml.rels", "<Relationships><Relationship Id='a' Type='t/worksheet' Target='worksheets/s1.xml'/><Relationship Id='b' Type='t/worksheet' Target='/xl/worksheets/s2.xml'/>"
		                                              "<Relationship Id='c' Type='t/sharedStrings' Target='strings.xml'/><Relationship Id='d' Type='t/styles' Target='styles.xml'/></Relationships>"},
		               {"xl/strings.xml", "<sst><si><t>plain</t></si><si><r><t>two </t></r><r><t>parts</t></r><rPh><t>spoken</t></rPh></si></sst>"},
		               {"xl/styles.xml", "<styleSheet><numFmts><numFmt numFmtId='164' formatCode='[Red]\"day\"\\d0.00'/><numFmt numFmtId='165' formatCode='dd/mm/yy'/></numFmts>"
		                                 "<cellXfs><xf numFmtId='0'/><xf numFmtId='164'/><xf numFmtId='165'/><xf numFmtId='22'/></cellXfs></styleSheet>"},
		               {"xl/worksheets/s1.xml", "<worksheet><sheetData>" + Sheet + "</sheetData></worksheet>"},
		               {"xl/worksheets/s2.xml", "<worksheet><sheetData><row><c t='inlineStr'><is><t>second</t></is></c></row></sheetData></worksheet>"}});
	}

	// One part of a workbook that was written, as it stands in the file.
	std::string PartOf(const std::string& Bytes, const char* Name)
	{
		mz_zip_archive Zip{};
		size_t Size = 0;
		mz_zip_reader_init_mem(&Zip, Bytes.data(), Bytes.size(), 0);
		void* Data = mz_zip_reader_extract_file_to_heap(&Zip, Name, &Size, 0);
		const std::string Out = (Data != nullptr) ? std::string(static_cast<const char*>(Data), Size) : std::string();
		mz_free(Data);
		mz_zip_reader_end(&Zip);
		return Out;
	}

	void SheetTests()
	{
		Run("sheets: a workbook is written word for word as Excel takes it", [&]
		{
			using EKind = Sheets::FCell::EKind;
			const std::vector<Sheets::FRow> Rows{{{.Text = "Name", .Kind = EKind::Text}, {.Text = "Number", .Kind = EKind::Text}},
			                                     {{.Text = "<&>\"\r\t\n\x01'", .Kind = EKind::Text}, {.Text = "1234567890.5", .Kind = EKind::Number}, {.Text = "1", .Kind = EKind::Logical}, {.Text = "1900-03-01", .Kind = EKind::Date}, {.Text = "1900-03-01 12:00:00", .Kind = EKind::Moment}},
			                                     {{.Text = std::string(60, 'w'), .Kind = EKind::Text}, {.Text = "", .Kind = EKind::Text}, {.Text = "1850-01-01", .Kind = EKind::Date}, {.Text = "never", .Kind = EKind::Moment}}};
			const auto Text = [&](const char* Place, const std::string& Says, const char* Style = "")
			{ return "<c r=\"" + std::string(Place) + "\"" + Style + R"( t="inlineStr"><is><t xml:space="preserve">)" + Says + "</t></is></c>"; };
			const auto Sheet = [&](const char* Frozen, const char* Head)
			{
				return R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">)" +
				       std::string(Frozen) + R"(<cols><col min="1" max="1" width="50" customWidth="1"/><col min="2" max="2" width="14" customWidth="1"/></cols><sheetData><row r="1">)" + Text("A1", "Name", Head) + Text("B1", "Number", Head) + "</row><row r=\"2\">" + Text("A2", "&lt;&amp;&gt;&quot;&#13;\t\n'") +
				       R"(<c r="B2"><v>1234567890.5</v></c><c r="C2" t="b"><v>1</v></c><c r="D2" s="2"><v>61</v></c><c r="E2" s="3"><v>61.5</v></c></row><row r="3">)" + Text("A3", std::string(60, 'w')) + Text("C3", "1850-01-01") + Text("D3", "never") + "</row></sheetData></worksheet>";
			};
			const char* const Part = "xl/worksheets/sheet1.xml";
			CHECK_EQ(PartOf(Sheets::ToXlsx("T", Rows), Part), Sheet(R"(<sheetViews><sheetView workbookViewId="0"><pane ySplit="1" topLeftCell="A2" activePane="bottomLeft" state="frozen"/></sheetView></sheetViews>)", " s=\"1\""));
			CHECK_EQ(PartOf(Sheets::ToXlsx("T", Rows, false), Part), Sheet("", ""));
			for (const std::vector<Sheets::FRow>& Bare : {std::vector<Sheets::FRow>{}, std::vector<Sheets::FRow>{{}}})
			{
				CHECK(!Has(PartOf(Sheets::ToXlsx("T", Bare), Part), "<cols>"));
			}
			// The sheet's name: 31 characters, not bytes.
			std::string Long;
			for (int At = 0; At < 40; ++At)
			{
				Long += "\xC3\xA9";
			}
			CHECK_EQ(Sheets::Read(Sheets::ToXlsx(Long, {{{"x"}}})).Name, Long.substr(0, 62));
			CHECK_EQ(Sheets::Read(Sheets::ToXlsx(std::string(31, 'n'), {{{"x"}}})).Name, std::string(31, 'n'));
			CHECK_EQ(Sheets::Read(Sheets::ToXlsx("", std::vector<Sheets::FRow>(Sheets::MostRows))).Rows.size(), size_t{0}); // as many as a sheet holds
		});
		Run("sheets: odd places, odd numbers and odd formats are read for what they are", [&]
		{
			const auto Cells = [](const std::string& Line, const std::string& More = "")
			{ return Sheets::Read(Workbook("<row>" + Line + "</row>", More)); };
			const auto One = [&](const std::string& Place)
			{ return Cells("<c r='" + Place + "'><v>1</v></c>").Rows.at(0).size(); };
			CHECK_EQ(One("C1"), size_t{3});
			CHECK_EQ(One("C1048576"), size_t{3});
			CHECK_EQ(One("XFD1"), size_t{16384});
			for (const char* None : {"5", "C0", "C1x", "C1048577", "C99999999999999999999999", "XFE1", "c1", "", "C"})
			{ // no place there is: the next one
				CHECK_EQ(None + std::to_string(One(None)), None + std::string("1"));
			}
			std::string Full;
			for (size_t At = 0; At < Sheets::MostColumns; ++At)
			{
				Full += "<c><v>1</v></c>";
			}
			CHECK_EQ(Cells(Full).Rows.at(0).size(), Sheets::MostColumns);
			CHECK_ERROR("too large", Cells(Full + "<c><v>1</v></c>"));
			CHECK_ERROR("damaged", Sheets::Read(Workbook("<row r='1048577'><c><v>1</v></c></row>")));
			const Sheets::FBook Odd = Cells("<c><v>1x</v></c><c><v>inf</v></c><c t='n'><v>1.50</v></c><c t='str'><v>1.50</v></c><c t='inlineStr'><v>9</v><is><t>x</t></is></c><c s='2'><v>-1</v></c><c s='2'><v>2958466</v></c><c s='2'><v>2958465</v></c>");
			CHECK_EQ(Odd.Rows, (FRows{{"1x", "inf", "1.5", "1.50", "x", "-1", "2958466", "9999-12-31"}}));
			CHECK(Odd.Numbers.at(0) == (std::vector<bool>{false, false, true, false, false, true, true, false}));
			// Which formats show a day.
			const auto Shown = [](const char* Format)
			{
				return Sheets::Read(Zipped({{"xl/workbook.xml", "<workbook><sheets><sheet name='One' r:id='a'/></sheets></workbook>"},
				                            {"xl/_rels/workbook.xml.rels", "<Relationships><Relationship Id='a' Type='t/worksheet' Target='s.xml'/><Relationship Id='d' Type='t/styles' Target='styles.xml'/></Relationships>"},
				                            {"xl/styles.xml", "<styleSheet><numFmts><numFmt numFmtId='200' formatCode='" + std::string(Format) + "'/></numFmts><cellXfs><xf numFmtId='200'/></cellXfs></styleSheet>"},
				                            {"xl/s.xml", "<worksheet><sheetData><row><c s='0'><v>61</v></c></row></sheetData></worksheet>"}}))
				    .Rows.at(0)
				    .at(0);
			};
			for (const char* Day : {"dd", "[Red]dd", "\"x\"YY", "0_.d", "0*.d", "0\\.d"})
			{
				CHECK_EQ(Day + Shown(Day), Day + std::string("1900-03-01"));
			}
			for (const char* Number : {"0.00", "[Red]0", "0\"days\"", "0_d", "0*d", "0\\d"})
			{
				CHECK_EQ(Number + Shown(Number), Number + std::string("61"));
			}
			// A sheet whose part is not there is passed over; a part that is cut or changed is said.
			CHECK_EQ(Sheets::Read(Zipped({{"xl/workbook.xml", "<workbook><sheets><sheet name='Gone' r:id='z'/><sheet name='One' r:id='a'/></sheets></workbook>"}, {"xl/_rels/workbook.xml.rels", "<Relationships><Relationship Id='a' Type='t/worksheet' Target='s.xml'/></Relationships>"}, {"xl/s.xml", "<worksheet><sheetData><row><c><v>7</v></c></row></sheetData></worksheet>"}})).Name, "One");
			// A remark at the end of the zip, of any length: what says where its parts are stands before it, and is looked for 4 KB at a time.
			const std::string Unremarked = Workbook("<row><c><v>1</v></c></row>");
			for (const uint16_t Length : std::to_array<uint16_t>({0, 1, 4074, 4075, 4078, 4096, 8167, 8168, 65535}))
			{
				const auto Said = std::bit_cast<std::array<char, 2>>(Length);
				std::string Remarked = Unremarked.substr(0, Unremarked.size() - Said.size());
				Remarked.append(Said.data(), Said.size()).append(Length, 'x');
				CHECK_EQ(Sheets::Read(Remarked).Rows, (FRows{{"1"}}));
			}
			std::string Broken = Unremarked;
			const size_t Name = Broken.find("xl/worksheets/s1.xml");
			Broken.at(Name + 20 + 10) = NumberCutTo<char>(NumberCutTo<unsigned char>(Broken.at(Name + 20 + 10)) ^ 0x55U);
			CHECK_ERROR("damaged", Sheets::Read(Broken));
			// A long text is no heavy one: what is counted are its marks, "<" and "=".
			const auto Shared = [](const std::string& Text)
			{
				return Sheets::Read(Zipped({{"xl/workbook.xml", "<workbook><sheets><sheet name='One' r:id='a'/></sheets></workbook>"}, {"xl/_rels/workbook.xml.rels", "<Relationships><Relationship Id='a' Type='t/worksheet' Target='s.xml'/><Relationship Id='b' Type='t/sharedStrings' Target='t.xml'/></Relationships>"}, {"xl/t.xml", "<sst><si><t>" + Text + "</t></si></sst>"}, {"xl/s.xml", "<worksheet><sheetData><row><c t='s'><v>0</v></c></row></sheetData></worksheet>"}}));
			};
			const auto Many = [](size_t Count, char Sign)
			{
				std::string Text;
				Text.resize(Count, Sign);
				return Text;
			};
			CHECK_EQ(Shared(Many(12500000, 'x')).Rows.at(0).at(0).size(), size_t{12500000});
			CHECK_EQ(Shared(Many(11999980, '=')).Rows.at(0).at(0).size(), size_t{11999980});
			CHECK_ERROR("too large", Shared(Many(12000001, '=')));
		});
		Run("sheets: what is written as a workbook or as CSV is read back the same", [&]
		{
			using EKind = Sheets::FCell::EKind;
			const std::string Odd = "a<b>&\"c\" 'd'\n\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80, e;";
			const std::vector<Sheets::FRow> Rows{{{.Text = "Name", .Kind = EKind::Text}, {.Text = "Number", .Kind = EKind::Text}},
			                                     {{.Text = Odd, .Kind = EKind::Text}, {.Text = "-12.5", .Kind = EKind::Number}, {.Text = "1", .Kind = EKind::Logical}, {.Text = "2026-02-28", .Kind = EKind::Date}, {.Text = "2026-02-28 23:59:58", .Kind = EKind::Moment}},
			                                     {},
			                                     {{.Text = "  spaces  ", .Kind = EKind::Text}, {}, {.Text = "0", .Kind = EKind::Logical}, {.Text = "1850-01-01", .Kind = EKind::Date}}};
			const FRows Want{{"Name", "Number"}, {Odd, "-12.5", "TRUE", "2026-02-28", "2026-02-28 23:59:58"}, {}, {"  spaces  ", "", "FALSE", "1850-01-01"}};
			const Sheets::FBook Book = Sheets::Read(Sheets::ToXlsx("A: trip/[1]", Rows));
			CHECK_EQ(Book.Rows, Want);
			CHECK_EQ(Book.Names, std::vector<std::string>{"A  trip  1 "});
			const Sheets::FBook Csv = Sheets::Read(Sheets::ToCsv(Rows));
			CHECK_EQ(Csv.Rows, Want);
			CHECK_EQ(Csv.Separator, ',');
			CHECK(Csv.Names.empty());
		});
		Run("sheets: a text that would run as a formula is written as text", [&]
		{
			using EKind = Sheets::FCell::EKind;
			const std::string Csv = Sheets::ToCsv({{{.Text = "=1+1", .Kind = EKind::Text}, {.Text = "@x", .Kind = EKind::Text}, {.Text = "-5", .Kind = EKind::Number}, {.Text = "a=1", .Kind = EKind::Text}}});
			CHECK_EQ(Csv, "\xEF\xBB\xBF'=1+1,'@x,-5,a=1\r\n");
			const FRows Texts{{"+33 1 23", "'=1", "''-", "'quoted'", "'", "-"}};
			std::vector<Sheets::FRow> Cells(1);
			for (const std::string& Text : Texts.at(0))
			{
				Cells.at(0).push_back({.Text = Text, .Kind = EKind::Text});
			}
			CHECK_EQ(Sheets::Read(Sheets::ToCsv(Cells)).Rows, Texts); // the ' is taken off again
			CHECK_EQ(Sheets::Read(Sheets::ToXlsx("", {{{"=1+1", EKind::Text}, {std::string("a\x01") + "b", EKind::Text}}})).Rows, (FRows{{"=1+1", "ab"}}));
			CHECK(Strata::HasPart(Sheets::Read(Sheets::ToXlsx("", {{{std::string(32768, 'x'), EKind::Text}}})).Rows.at(0).at(0), "too long"));
			CHECK_EQ(Sheets::Read(Sheets::ToXlsx("", {{{std::string(32767, 'x'), EKind::Text}}})).Rows.at(0).at(0).size(), size_t{32767});
		});
		Run("sheets: Excel's cell limit is counted in UTF-16 units", [&]
		{
			using EKind = Sheets::FCell::EKind;
			const std::string TwoBytes = "\xC3\xA9";          // two bytes in UTF-8, one UTF-16 unit
			const std::string ThreeBytes = "\xE2\x82\xAC";    // three bytes in UTF-8, one UTF-16 unit
			const std::string FourBytes = "\xF0\x9F\x98\x80"; // four bytes in UTF-8, two UTF-16 units
			const auto Repeated = [](const std::string& Letter, size_t Count)
			{
				std::string Out;
				for (size_t At = 0; At < Count; ++At)
				{
					Out += Letter;
				}
				return Out;
			};
			const auto Shown = [](const std::string& Text)
			{
				return Sheets::Read(Sheets::ToXlsx("", {{{.Text = Text, .Kind = EKind::Text}}})).Rows.at(0).at(0);
			};
			CHECK_EQ(Shown(Repeated(TwoBytes, 32767)).size(), size_t{32767} * 2);
			CHECK(Strata::HasPart(Shown(Repeated(TwoBytes, 32768)), "too long"));
			CHECK_EQ(Shown(Repeated(ThreeBytes, 32767)).size(), size_t{32767} * 3);
			CHECK(Strata::HasPart(Shown(Repeated(ThreeBytes, 32768)), "too long"));
			// Four-byte letters take two UTF-16 units each: 16,383 with an ASCII letter fill the limit, one more does not.
			const std::string Filled = Repeated(FourBytes, 16383) + "x";
			CHECK_EQ(Shown(Filled).size(), Filled.size());
			CHECK(Strata::HasPart(Shown(Filled + "x"), "too long"));
			CHECK(Strata::HasPart(Shown(Repeated(FourBytes, 16384)), "too long"));
		});
		Run("sheets: an Excel sheet wider than 16,384 columns is refused", [&]
		{
			const auto RowOf = [](size_t Width)
			{
				Sheets::FRow Row(Width);
				for (Sheets::FCell& Cell : Row)
				{
					Cell.Text = "x";
				}
				return Row;
			};
			CHECK_EQ(Sheets::Read(Sheets::ToXlsx("", {RowOf(Sheets::MostColumns)})).Rows.at(0).size(), Sheets::MostColumns);
			CHECK_EQ(Sheets::Read(Sheets::ToXlsx("", {RowOf(1), RowOf(Sheets::MostColumns)})).Rows.at(1).size(), Sheets::MostColumns);
			CHECK_ERROR("Excel sheet holds 16384 columns and this would be 16385. Choose fewer fields, or CSV.", Sheets::ToXlsx("", {RowOf(Sheets::MostColumns + 1)}));
			CHECK_ERROR("Excel sheet holds 16384 columns and this would be 16385. Choose fewer fields, or CSV.", Sheets::ToXlsx("", {RowOf(1), RowOf(Sheets::MostColumns + 1)}));
		});
		Run("sheets: workbooks of other programs", [&]
		{
			const std::string Rows = "<row r='2'><c r='B2' t='s'><v>0</v></c><c r='D2' t='s'><v>1</v></c><c r='E2' t='s'><v>9</v></c></row>"
									 "<row r='4'><c><v>1.50</v></c><c s='1'><v>2</v></c><c s='2'><v>45000</v></c><c s='3'><v>45000.5</v></c><c t='b'><v>1</v></c><c t='str'><v>made</v></c><c t='e'><v>#N/A</v></c><c s='2'/></row>";
			Sheets::FBook const Book = Sheets::Read(Workbook(Rows));
			CHECK_EQ(Book.Names, (std::vector<std::string>{"One", "Two"}));
			CHECK_EQ(Book.Name, "One");
			CHECK_EQ(Book.Rows, (FRows{{}, {"", "plain", "", "two parts"}, {}, {"1.5", "2", "2023-03-15", "2023-03-15 12:00:00", "TRUE", "made", "#N/A"}}));
			CHECK(Book.Numbers == (std::vector<std::vector<bool>>{{}, {false, false, false, false}, {}, {true, true, false, false, false, false, false}}));
			CHECK_EQ(Sheets::Read(Workbook(Rows), "Two").Rows, (FRows{{"second"}}));
			CHECK_EQ(Sheets::Read(Workbook("<row r='1'><c s='2'><v>0</v></c><c s='2'><v>43538</v></c></row>", "<x:workbookPr date1904='1'/>")).Rows, (FRows{{"1904-01-01", "2023-03-15"}}));
			CHECK_ERROR("no sheet 'Three'", Sheets::Read(Workbook(Rows), "Three"));
		});
		Run("sheets: Excel serial dates before March 1900 are read as Excel shows them", [&]
		{
			const auto Shown = [](const char* Serial, const char* More = "")
			{
				return Sheets::Read(Workbook("<row><c s='2'><v>" + std::string(Serial) + "</v></c></row>", More)).Rows.at(0).at(0);
			};
			CHECK_EQ(Shown("1"), "1900-01-01");
			CHECK_EQ(Shown("59"), "1900-02-28");
			CHECK_EQ(Shown("60"), "1900-02-28"); // Excel's 1900-02-29 never was: its serial 60 is read as the day before
			CHECK_EQ(Shown("61"), "1900-03-01");
			CHECK_EQ(Shown("1.5"), "1900-01-01 12:00:00");
			CHECK_EQ(Shown("60.5"), "1900-02-28 12:00:00");
			CHECK_EQ(Shown("1", "<x:workbookPr date1904='1'/>"), "1904-01-02"); // the 1904 system has no such day
			CHECK_EQ(Shown("0.5"), "1899-12-30 12:00:00");                      // below 1 a serial is only a time of day
			// The last day there is, and nothing past it: a moment that is read as the next day's first second is a number (595).
			CHECK_EQ(Shown("2958465.9999"), "9999-12-31 23:59:51");
			CHECK_EQ(Shown("2958465.9999999995"), "2958465.9999999995");
			CHECK_EQ(Shown("2957003", "<x:workbookPr date1904='1'/>"), "9999-12-31");
			CHECK_EQ(Shown("2957004", "<x:workbookPr date1904='1'/>"), "2957004");
			CHECK_EQ(Shown("1e308"), Shown("1e308", "<x:workbookPr date1904='1'/>"));
		});
		Run("sheets: files that are no table, or too much of one, are refused in plain words", [&]
		{
			CHECK_ERROR("Excel 97-2003", Sheets::Read("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1"));
			CHECK_ERROR("not an Excel workbook", Sheets::Read(Zipped({{"word/document.xml", "<a/>"}})));
			CHECK_ERROR("not an Excel workbook", Sheets::Read("PK and nothing"));
			CHECK_ERROR("not an Excel workbook", Sheets::Read(std::string("a,b\0c", 5)));
			CHECK_ERROR("damaged", Sheets::Read(Workbook("<row r='3'/><row r='3'><c><v>1</v></c></row><row r='2'><c><v>1</v></c></row>")));
			CHECK_ERROR("damaged", Sheets::Read(Workbook("<row r='9999999'><c><v>1</v></c></row>")));
			CHECK_ERROR("damaged", Sheets::Read(Workbook("<row <<")));
			CHECK_ERROR("no sheet", Sheets::Read(Zipped({{"xl/workbook.xml", "<workbook/>"}})));
			CHECK_ERROR("too large", Sheets::Read(Zipped({{"xl/workbook.xml", std::string(130 * size_t{1024} * 1024, ' ')}})));
			// Small files that would take the memory: many marks, one long text named by many cells, parts that are large together.
			std::string Marks;
			for (int At = 0; At < 12000001; ++At)
			{
				Marks += "<c/>";
			}
			CHECK_ERROR("too large", Sheets::Read(Workbook("<row>" + Marks + "</row>")));
			Marks.clear();
			for (int At = 0; At < 140; ++At)
			{
				Marks += "<row><c t='s'><v>0</v></c></row>";
			}
			const std::string Links = "<Relationships><Relationship Id='a' Type='t/worksheet' Target='s.xml'/><Relationship Id='b' Type='t/sharedStrings' Target='t.xml'/></Relationships>";
			const auto Long = [&](size_t Letters, size_t Spaces)
			{
				return Zipped({{"xl/workbook.xml", "<workbook><sheets><sheet name='One' r:id='a'/></sheets></workbook>"}, {"xl/_rels/workbook.xml.rels", Links}, {"xl/t.xml", "<sst><si><t>" + std::string(Letters, 'x') + "</t></si></sst>"}, {"xl/s.xml", "<worksheet><sheetData>" + Marks + "</sheetData>" + std::string(Spaces, ' ') + "</worksheet>"}});
			};
			CHECK_ERROR("too large", Sheets::Read(Long(Megabyte, 0)));
			CHECK_ERROR("too large", Sheets::Read(Long(70 * Megabyte, 70 * Megabyte)));
			Marks.clear();
			CHECK_ERROR("too large", Sheets::Read(Long(70 * Megabyte, 70 * Megabyte)));
			CHECK_ERROR("too large", Sheets::Read(std::string(5000001, ',')));
			CHECK_ERROR("too large", Sheets::Read(std::string(2000000, '\n')));
			// Parts in parts in parts: no deeper than the format goes, however deep the file does.
			std::string Deep;
			std::string Ends;
			for (int At = 0; At < 100000; ++At)
			{
				Deep += "<r>";
				Ends += "</r>";
			}
			CHECK_EQ(Sheets::Read(Workbook("<row><c t='inlineStr'><is>" + Deep + "<t>x</t>" + Ends + "<r><t>y</t></r></is></c></row>")).Rows, (FRows{{"y"}}));
			std::string Wide;
			for (int Row = 1; Row <= 400; ++Row)
			{
				Wide += "<row r='" + std::to_string(Row) + "'><c r='XFD" + std::to_string(Row) + "'><v>1</v></c></row>";
			}
			CHECK_ERROR("too large", Sheets::Read(Workbook(Wide)));
			CHECK_ERROR("Excel sheet holds", Sheets::ToXlsx("", std::vector<Sheets::FRow>(Sheets::MostRows + 1)));
		});
		Run("sheets: CSV in the ways programs write it", [&]
		{
			CHECK_EQ(Sheets::Read("a;b,c\n1;2,5\n").Rows, (FRows{{"a", "b,c"}, {"1", "2,5"}}));
			CHECK_EQ(Sheets::Read("a\tb\n").Separator, '\t');
			CHECK_EQ(Sheets::Read("a|b\n").Separator, '|');
			CHECK_EQ(Sheets::Read("\"a;b;c\",d").Rows, (FRows{{"a;b;c", "d"}}));
			CHECK_EQ(Sheets::Read("a,b;c", "", ',').Rows, (FRows{{"a", "b;c"}}));
			// What stands in quotes does not count, however the quotes stand.
			for (const auto& [Text, Parts] : std::vector<std::pair<const char*, char>>{{R"("a"";b;c;d",e)", ','}, {R"("a";b;c)", ';'}, {R"(a,5" b;c;d;e)", ';'}, {R"(x,"a;b;c")", ','}, {"\xEF\xBB\xBF\"a;b;c\",d", ','}, {R"("";"a,b,c")", ';'}, {"a,b\na,b\na,b\na,b\na,b\na,b\na,b\na,b\na,b\na,b\n;;;;;;;;;;;;;;;;;;;;", ','}})
			{
				CHECK_EQ(Text + std::string(1, Sheets::Read(Text).Separator), Text + std::string(1, Parts));
			}
			// A quote opens where a value starts; anywhere else it is one of its characters.
			CHECK_EQ(Sheets::Read("name;size\npipe;5\" wide\nrod;3\"\n").Rows, (FRows{{"name", "size"}, {"pipe", "5\" wide"}, {"rod", "3\""}}));
			CHECK_EQ(Sheets::Read("\"a\"b\"c\",\"\"\"d,\"\"\",\"\"e\"\n").Rows, (FRows{{"ab\"c\"", "\"d,\"", "e\""}}));
			CHECK_EQ(Sheets::Read("a\r\n\r\nb").Rows, (FRows{{"a"}, {}, {"b"}}));                  // an empty line keeps its place
			CHECK_EQ(Sheets::Read("caf\xE9,\x80").Rows, (FRows{{"caf\xC3\xA9", "\xE2\x82\xAC"}})); // Windows' western code page
			CHECK_EQ(Sheets::Read(std::string("\xFF\xFE\xE9\x00,\x00z\x00", 8)).Rows, (FRows{{"\xC3\xA9", "z"}}));
			CHECK_EQ(Sheets::Read(std::string("\xFE\xFF\x00\xE9\x00,\x00z", 8)).Rows, (FRows{{"\xC3\xA9", "z"}}));
		});
		Run("sheets: a separator that stands alike on every line wins over decimal commas", [&]
		{
			const Sheets::FBook Euro = Sheets::Read("1,5;2,5\n3,5;4,5\n");
			CHECK_EQ(Euro.Separator, ';');
			CHECK_EQ(Euro.Rows, (FRows{{"1,5", "2,5"}, {"3,5", "4,5"}}));
			CHECK_EQ(Sheets::Read("1,50;2,50").Rows, (FRows{{"1,50", "2,50"}})); // one line, still a semicolon's
			CHECK_EQ(Sheets::Read("a,b\tc,d\ne,f\tg,h\n").Rows, (FRows{{"a,b", "c,d"}, {"e,f", "g,h"}}));
			CHECK_EQ(Sheets::Read("a,b|c,d\ne,f|g,h\n").Rows, (FRows{{"a,b", "c,d"}, {"e,f", "g,h"}}));
			CHECK_EQ(Sheets::Read("a\tb;c\td\ne\tf;g\th\n").Separator, '\t'); // steady twice each: the most frequent
			CHECK_EQ(Sheets::Read("a;b\nc;d;e\n").Separator, ';');            // none steady: the most frequent
			CHECK_EQ(Sheets::Read("a,b;c\nd\n").Separator, ';');              // no steady one: as many commas, tie to the other
			CHECK_EQ(Sheets::Read("1,5;2,5\n\n3,5;4,5\n").Separator, ';');    // a blank line is no row
			CHECK_EQ(Sheets::Read("").Separator, ',');
		});
		Run("sheets: numbers and words", [&]
		{
			CHECK_EQ(Sheets::NumberText(0.1), "0.1");
			CHECK_EQ(Sheets::NumberText(-1234567890123.5), "-1234567890123.5");
			CHECK_EQ(Sheets::NumberText(1e300), "1e+300");
			CHECK_EQ(Sheets::NumberText(0), "0");
			CHECK_EQ(Sheets::NumberText(1e-6), "0.000001");
			CHECK_EQ(Sheets::NumberText(1e-7), "1e-07");
			CHECK_EQ(Sheets::NumberText(1e20), "100000000000000000000");
			CHECK_EQ(Sheets::NumberText(1e21), "1e+21");
			CHECK(Sheets::SameWord("\xC3\x89T\xC3\x89", "\xC3\xA9t\xC3\xA9"));
			CHECK(Sheets::SameWord("", ""));
			CHECK(!Sheets::SameWord("a", "ab"));
		});
	}

	// A person in the trips' database: one who may export, and one who may not.
	struct FTrips
	{
		FLoginWorld Logins{true, {"texchange", "sale"}};
		Server::FHeaders Admin = LogIn("admin", AdminPw), Nia = LogIn("nia", NiaPw);
		st_id Paris = 0, Rome = 0, Trip = 0;

		FTrips() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({Logins.Nia}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_user").Id(), Env.Ref("base.group_allow_import").Id()})}}));
				Paris = Base::Create(Env["t.city"], Env.Vals({{"name", "Paris"}})).Id();
				Rome = Base::Create(Env["t.city"], Env.Vals({{"name", "Rome"}})).Id();
				Base::Create(Env["t.city"], Env.Vals({{"name", "Parish"}}));
				Trip = Base::Create(Env["t.trip"], Env.Vals({{"name", "First"}, {"price", 12.5}, {"paid", true}, {"day", "2026-03-01"}, {"leaves", "2026-03-01 23:30:00"}, {"kind", "bus"}, {"city_id", FValue::Ref(Paris)}, {"city_ids", FValue::Ids({Paris, Rome})}, {"secret", "s3"}})).Id();
				for (const auto& [Name, City] : std::vector<std::pair<const char*, st_id>>{{"Gare", Paris}, {"Termini", Rome}})
				{
					Base::Create(Env["t.stop"], Env.Vals({{"name", Name}, {"minutes", 5}, {"trip_id", FValue::Ref(Trip)}, {"city_id", FValue::Ref(City)}}));
				}
				Env.Commit();
			});
		}
		FTrips(const FTrips&) = delete;
		FTrips& operator=(const FTrips&) = delete;
		FTrips(FTrips&&) = delete;
		FTrips& operator=(FTrips&&) = delete;
		~FTrips() = default;
		// `Fields`: one for each column, "" for one to leave out.
		FJsonDoc Import(const std::vector<std::string>& Names, const FRows& Rows, const std::string& Mode = "save", FJsonDoc More = FJsonDoc::object(), int Status = 200) const
		{
			FJsonDoc Fields = FJsonDoc::array();
			for (const std::string& Name : Names)
			{
				Fields.push_back(Name.empty() ? FJsonDoc() : FJsonDoc(Name));
			}
			More["fields"] = Fields;
			More["rows"] = Rows;
			More["mode"] = Mode;
			const FRemote Answer = On(Nia, "t.trip", "import", More);
			CHECK_EQ(Answer.Status, Status);
			return Answer.Body;
		}
		FJsonDoc Read(const FJsonDoc& Ids, const FJsonDoc& Fields, const char* Model = "t.trip") const
		{
			return On(Admin, Model, "read", {{"ids", Ids}, {"fields", Fields}}).Body.at("records");
		}
		[[nodiscard]] int64_t Count() const
		{
			return On(Nia, "t.trip", "count").Body.value("count", int64_t{-1});
		}
	};

	void LongFileTests()
	{
		Run("import: the lines a file makes are not counted, however many one record has or all together (547)", [&]
		{
			const FTrips World;
			FRows Rows;
			for (int Stop = 0; Stop < 50001; ++Stop)
			{
				Rows.push_back({Stop ? "" : "Long", "S", "1"});
			}
			// Refused for a field nobody may set, which is found out once the lines are counted, and before one of them is made.
			const std::string Said = World.Import({"name", "stop_ids/name", "stop_ids/sealed"}, Rows, "test").dump();
			CHECK(Has(Said, "is read-only") && !Has(Said, "commands"));
		});
	}

	// What a row of an import becomes, for tests that import without a request.
	Server::Exchange::FValuesOf NamesOnly(const FEnv& Env)
	{
		return [Env](const Core::FModelClass*, const Server::Exchange::FJson& Values)
		{ return Env.Vals({{"name", Env.Hold(Values["name"].get<std::string>())}}); };
	}

	void ImportsAtOnceTests()
	{
		Run("import: files imported at once that name the same external id make one record, which the later one changes (511)", []
		{
			const FTrips World;
			const auto Rows = [](const char* Id, const char* Name)
			{ return FJsonDoc{{"fields", {"id", "name"}}, {"rows", FRows{{Id, Name}}}, {"mode", "save"}}; };
			// The first is done and not saved yet when the second comes.
			const auto Handle = Host::NewEnvAs(World.Logins.Nia);
			const FEnv Env(Handle.get());
			Core::FEnv* const Own = Core::Owner(Env.Raw());
			const Server::Exchange::FJson First = Server::Exchange::Import(Own, Own->ModelRegistry->Get(Core::FindPermanentName("t.trip")), Server::Exchange::FJson::parse(Rows("once", "First file").dump()), NamesOnly(Env));
			CHECK(First["saved"] == true && First["created"] == 1);
			FJsonDoc Second;
			std::atomic<bool> bOver = false;
			std::thread Beside([&]
			{
				Second = On(World.Nia, "t.trip", "import", Rows("__import__.once", "Second file")).Body;
				bOver = true;
			});
			CHECK(Becomes([&]
			{ return bOver || SomeoneWaitsForALock(); }));
			CHECK(!bOver); // it waits for the first
			Env.Commit();
			Beside.join();
			CHECK(Second["saved"] == true && Second["created"] == 0 && Second["updated"] == 1);
			CHECK_EQ(World.Count(), 2); // with the one there was
			CHECK_EQ(World.Read(Second["ids"], {"name"})[0]["name"], "Second file");
		});

		Run("import: an external id given to a record since the file was read is not taken from it, and its row is not saved (511)", []
		{
			const FTrips World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Trip = Env["t.trip"].Browse({World.Trip});
				FIrModelData::Assign(Env, "__import__.given", Trip);
				const FRecordset Gone = Base::Create(Env["t.trip"], Env.Vals({{"name", "Gone"}}));
				FIrModelData::Assign(Env, "__import__.gone", Gone);
				const Server::Exchange::FValuesOf Values = NamesOnly(Env);
				const FStrings NewIds{"__import__.given", "__import__.gone", "__import__.free"};
				std::vector<Server::Exchange::FParsed> Parsed(3);
				for (size_t Row = 0; Row < Parsed.size(); ++Row)
				{
					Parsed.at(Row).Row = Row;
					Parsed.at(Row).Values = {{"name", "Row " + std::to_string(Row)}};
					Parsed.at(Row).NewExternalId = NewIds.at(Row);
				}
				Base::Unlink(Gone);
				Base::Create(Env["ir.model.data"], Env.Vals({{"module", "__import__"}, {"name", "left"}, {"model", "t.trip"}, {"res_id", int64_t{99999999}}}));
				Parsed.push_back(Parsed.at(2));
				Parsed.at(3).Row = 3;
				Parsed.at(3).Values = {{"name", "Row 3"}};
				Parsed.at(3).NewExternalId = "__import__.left"; // its record is gone: free again
				Server::Exchange::FImportProblems Problems;
				const Server::Exchange::FSaved Saved = Server::Exchange::FRecordSaver(Core::Owner(Env.Raw()), Core::Owner(Env.Raw())->ModelRegistry->Get(Core::FindPermanentName("t.trip")), Values, Problems).SaveAll(Parsed, Parsed.size(), nullptr);
				CHECK(Saved.Created == 3 && Problems.HasFailed(0) && !Problems.HasFailed(1) && !Problems.HasFailed(2) && !Problems.HasFailed(3));
				Server::Exchange::FJson Said = Server::Exchange::FJson::object();
				Problems.PutInto(Said);
				CHECK(Has(Said.dump(), "'__import__.given' cannot be used"));
				CHECK_EQ(Env.Ref("__import__.given").Id(), World.Trip);
				CHECK_EQ(std::string(Env.Ref("__import__.left").Get("name").AsStr()), "Row 3");
			});
		});

		Run("import: one that keeps nothing takes back its own work alone, and the other calls of an all-or-nothing batch stay (534)", []
		{
			const FTrips World;
			const auto Call = [](const char* Action, const FJsonDoc& Params)
			{ return FJsonDoc{{"jsonrpc", "2.0"}, {"id", Action}, {"method", std::string("t.trip.") + Action}, {"params", Params}}; };
			const auto Import = [&](const char* Mode, const FRows& Rows)
			{ return Call("import", {{"fields", {"name", "code"}}, {"rows", Rows}, {"mode", Mode}}); };
			const FJsonDoc Said = AskAs(World.Nia, "POST", "/api/rpc/atomic",
			                            FJsonDoc::array({Call("create", {{"values", {{"name", "Before"}, {"code", "b"}}}}), Import("test", {{"Tried", "t"}}), Import("save", {{"Good", "g"}, {"Taken", "b"}}), Import("save", {{"Kept", "k"}}), Import("good", {{"Taken too", "k"}})}))
			                          .Body;
			CHECK_EQ(Said.size(), size_t{5});
			for (const FJsonDoc& One : Said)
			{
				CHECK(One.contains("result"));
			}
			CHECK(Said[1]["result"]["saved"] == false && Said[2]["result"]["saved"] == false && Said[3]["result"]["saved"] == true && Said[4]["result"]["saved"] == false);
			const FJsonDoc Names = On(World.Admin, "t.trip", "search_read", {{"order", "id"}, {"fields", {"name"}}}).Body.at("records");
			CHECK_EQ(Names.size(), size_t{3});
			CHECK(Names[0]["name"] == "First" && Names[1]["name"] == "Before" && Names[2]["name"] == "Kept");
		});
	}

	// The errors that are no fault of a line.
	enum class ENoFault : uint8_t
	{
		Lost,
		Away,
		Clash
	};
	constexpr std::array<ENoFault, 3> EveryNoFault{{ENoFault::Lost, ENoFault::Away, ENoFault::Clash}};

	std::string WordsOf(ENoFault Kind)
	{
		if (Kind == ENoFault::Lost)
		{
			return Core::ConnectionLost;
		}
		return Kind == ENoFault::Away ? Core::NoConnection : std::string(Core::RefusalWords("40001"));
	}
	[[noreturn]] void Meet(ENoFault Kind)
	{
		if (Kind == ENoFault::Lost)
		{
			throw Core::FConnectionLost(Core::ConnectionLost);
		}
		if (Kind == ENoFault::Away)
		{
			throw Core::FNoConnection(WordsOf(Kind));
		}
		throw FError(WordsOf(Kind));
	}

	void NoFaultTests()
	{
		Run("import: a cell in which the connection to the database breaks, or none is to be had, ends the import there, and after a clash it is done again", []
		{
			const FTrips World;
			const FRows Rows{{"A", "Nowhere"}, {"B", "Not there"}}; // no city's names: each is looked for by a part of it, too
			for (const ENoFault Kind : EveryNoFault)
			{
				int Sought = 0;
				*GBeforeCitySought = [&Sought, Kind]
				{
					if (++Sought == 1)
					{
						Meet(Kind);
					}
				};
				const FRemote Got = On(World.Nia, "t.trip", "import", {{"fields", {"name", "city_id"}}, {"rows", Rows}, {"mode", "good"}});
				*GBeforeCitySought = nullptr;
				if (Kind == ENoFault::Lost)
				{
					CheckLost(Got);
				}
				else if (Kind == ENoFault::Away)
				{
					CHECK_EQ(Got.Status, 503);
				}
				else
				{
					CHECK_EQ(Got.Status, 200);
					CHECK_EQ(Got.Body["problems"].size(), size_t{2}); // what is wrong with the lines themselves
					CHECK(!Has(Got.Body.dump(), WordsOf(Kind)));
				}
				CHECK_EQ(Sought, Kind == ENoFault::Clash ? 3 : 1);
			}
		});

		Run("import: an error that is no fault of a line ends the saving where it is met, in many lines together or in one by itself, and calls none bad", []
		{
			const FTrips World;
			AsSystem([&](FEnv& Env)
			{
				std::vector<Server::Exchange::FParsed> Parsed(3);
				for (size_t Row = 0; Row < Parsed.size(); ++Row)
				{
					Parsed.at(Row).Row = Row;
				}
				Core::FEnv* const Own = Core::Owner(Env.Raw());
				for (const ENoFault Kind : EveryNoFault)
				{
					for (const int Alone : {0, 1})
					{
						int Calls = 0;
						const Server::Exchange::FValuesOf Values = [&](const Core::FModelClass*, const Server::Exchange::FJson&)
						{
							if (++Calls == Alone)
							{
								throw FError("one of these lines is bad"); // from here on each is saved by itself
							}
							if (Calls == Alone + 1)
							{
								Meet(Kind);
							}
							return Env.Vals({{"name", "Row"}});
						};
						Server::Exchange::FImportProblems Problems;
						Server::Exchange::FRecordSaver Saver(Own, Own->ModelRegistry->Get(Core::FindPermanentName("t.trip")), Values, Problems);
						int Steps = 0;
						const Server::Exchange::FProgress Progress = [&Steps](int64_t, int64_t) noexcept
						{ ++Steps; };
						CHECK_ERROR(WordsOf(Kind), Saver.SaveAll(Parsed, Parsed.size(), Progress));
						CHECK_EQ(Calls, Alone + 1);
						CHECK(!Problems.AnyFailed());
						CHECK_EQ(Steps, 0);
					}
				}
			});
			CHECK_EQ(World.Count(), 1);
		});

		Run("import: where its connection to the database is cut, the import says so once and keeps nothing, and the same file comes in afterwards", []
		{
			if (!OnPostgres())
			{
				Skip("in memory there is no connection that could break");
				return;
			}
			FDatabaseRelay Relay;
			const FTrips World;
			const auto Import = [&]
			{ return On(World.Nia, "t.trip", "import", {{"fields", {"name"}}, {"rows", FRows{{"A"}, {"B"}, {"C"}}}, {"mode", "good"}}); };
			Relay.BreakNext(EBreak::InStatement);
			{
				const FHeardLog Log;
				CheckLost(Import());
				CHECK(!Has(Log.Text(), "while setting a savepoint")); // no line was tried by itself on the connection that is gone
			}
			CHECK_EQ(World.Count(), 1);
			const FRemote Again = Import();
			CHECK_EQ(Again.Status, 200);
			CHECK(Again.Body["created"] == 3 && Again.Body["problems"].empty());
			CHECK_EQ(World.Count(), 4);
		});
	}

	void ExportTests()
	{
		Run("export: the values people see, a line for each record of a list, and a head for each column", [&]
		{
			const FTrips World;
			const FJsonDoc Fields{"name", "seats", "price", "paid", "day", "leaves", "kind", "city_id", "city_ids", "stop_ids/name", "stop_ids/city_id/name", ".id"};
			const std::string Id = std::to_string(World.Trip);
			const FRemote Excel = On(World.Admin, "t.trip", "export", {{"fields", Fields}, {"context", {{"tz", "Europe/Paris"}}}});
			CHECK_EQ(RowsOf(Excel), (FRows{{"Name", "Seats", "Price", "Paid", "Day", "Leaves", "Kind", "City", "City", "Stop/Name", "Stop/City/Name", "ID"},
			                               {"First", "4", "12.5", "TRUE", "2026-03-01", "2026-03-02 00:30:00", "By bus", "Paris", "Paris,Rome", "Gare", "Paris", Id},
			                               {"", "", "", "", "", "", "", "", "", "Termini", "Rome"}}));
			CHECK_EQ(Excel.Body["name"], "Trip.xlsx");
			CHECK_EQ(Excel.Body["rows"], 2);
			const FRemote Csv = On(World.Admin, "t.trip", "export", {{"fields", {"name", "city_id/id", "id"}}, {"format", "csv"}, {"compatible", true}});
			CHECK_EQ(BytesOf(Csv.Body), "\xEF\xBB\xBFname,city_id/id,id\r\nFirst,,\r\n");
		});
		Run("export: only for who holds the role, only what they may read, and only what they choose", [&]
		{
			const FTrips World;
			CHECK_EQ(On(World.Nia, "t.trip", "export", {{"fields", {"name"}}}).Status, 403);
			CHECK_EQ(AskAs(World.Nia, "GET", "/api/session").Body.at("may_export"), false);
			CHECK_EQ(AskAs(World.Admin, "GET", "/api/session").Body.at("may_export"), true);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Logins.Nia}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_user").Id(), Env.Ref("base.group_allow_export").Id(), Env.Ref("base.group_allow_import").Id()})}}));
				Base::Write(Base::Search(Env["t.stop"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Gare"}}), Env.Vals({{"hush", true}})); // from here on nobody's
				Env.Commit();
			});
			const FRemote Hidden = On(World.Nia, "t.trip", "export", {{"fields", {"secret"}}});
			const FRemote None = On(World.Nia, "t.trip", "export", {{"fields", {"secrez"}}});
			CHECK_EQ(Hidden.Status, None.Status);
			CHECK(Hidden.Status == 400 && Strata::HasPart(Hidden.Body.dump(), "secret"));
			CHECK_EQ(RowsOf(On(World.Nia, "t.trip", "export", {{"fields", {"name", "stop_ids/name"}}})), (FRows{{"Name", "Stop/Name"}, {"First", "Termini"}}));
			CHECK_EQ(On(World.Nia, "sale.order", "export", {{"fields", {"name"}}}).Status, 404);
			for (const FJsonDoc& Bad : std::vector<FJsonDoc>{{{"fields", "name"}}, {{"fields", {1}}}, {{"fields", {"name/x"}}}, {{"fields", {"id/name"}}}, {{"fields", {"name"}}, {"format", "pdf"}}, {{"fields", {"name"}}, {"compatible", 1}}, {{"fields", {"stop_ids/trip_id/stop_ids/trip_id/stop_ids/trip_id/stop_ids/trip_id/name"}}}, {{"fields", {"name"}}, {"order", 3}}})
			{
				CHECK_EQ(Bad.dump() + std::to_string(On(World.Admin, "t.trip", "export", Bad).Status), Bad.dump() + "400");
			}
		});
		Run("export: a file in a cell, a time zone there is none of: said, and nothing given", [&]
		{
			const FTrips World;
			CHECK_EQ(On(World.Admin, "t.trip", "export", {{"fields", {"ticket"}}}).Status, 422);
			CHECK(Has(On(World.Admin, "t.trip", "export", {{"fields", {"ticket/name"}}}).Error(), "'ticket' does not lead to other records"));
			CHECK_EQ(On(World.Admin, "t.trip", "export", {{"fields", {"name"}}, {"context", {{"tz", "Moon/Base"}}}}).Status, 422);
		});
		Run("export: a search in its order, with the archived ones when asked for, or the records named", [&]
		{
			const FTrips World;
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["t.trip"], Env.Vals({{"name", "Second"}}));
				Base::Create(Env["t.trip"], Env.Vals({{"name", "Old"}, {"active", false}}));
				Env.Commit();
			});
			const auto Names = [&](FJsonDoc In)
			{
				In["fields"] = {"name"};
				std::string Out;
				for (const std::vector<std::string>& Row : RowsOf(On(World.Admin, "t.trip", "export", In)))
				{
					Out += Row.at(0) + " ";
				}
				return Out;
			};
			CHECK_EQ(Names({{"order", "name desc"}}), "Name Second First ");
			CHECK_EQ(Names({{"order", "name"}, {"active_test", false}}), "Name First Old Second ");
			CHECK_EQ(Names({{"domain", FRows{{"name", "=", "Second"}}}}), "Name Second ");
			CHECK_EQ(Names({{"ids", {World.Trip}}}), "Name First ");
			CHECK_EQ(Names({{"domain", FRows{{"name", "=", "Nothing"}}}}), "Name ");
		});
		Run("export: lists in lists are stopped before they take the memory", [&]
		{
			const FTrips World;
			AsSystem([&](FEnv& Env)
			{
				std::vector<FVals> const Stops(60, Env.Vals({{"name", "S"}, {"trip_id", FValue::Ref(World.Trip)}}));
				Env["t.stop"].CreateMany(Stops);
				const st_id Second = Base::Create(Env["t.trip"], Env.Vals({{"name", "Second"}})).Id();
				Env["t.stop"].CreateMany(std::vector<FVals>(62, Env.Vals({{"name", "S"}, {"trip_id", FValue::Ref(Second)}})));
				Env.Commit();
			});
			FJsonDoc Fields = FJsonDoc::array();
			for (const char* Last : {"name", "seats", "price", "paid", "day", "leaves"})
			{ // twice 62 stops three deep: 238,328 lines of 24 values each, too many together
				for (const char* Own : {"", "stop_ids/trip_id/", "stop_ids/trip_id/stop_ids/trip_id/", "stop_ids/trip_id/stop_ids/trip_id/stop_ids/trip_id/"})
				{
					Fields.push_back(std::string(Own) + Last);
				}
			}
			const FRemote Out = On(World.Admin, "t.trip", "export", {{"fields", Fields}, {"format", "csv"}});
			CHECK_EQ(Out.Status, 422);
			CHECK(Strata::HasPart(Out.Body.dump(), "more than 10"));
		});
	}

	void WordTests()
	{
		Run("export: what a link leads to is shown as far as each step may be read, and no request is guessed at", [&]
		{
			const FTrips World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Logins.Nia}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_user").Id(), Env.Ref("base.group_allow_export").Id(), Env.Ref("base.group_allow_import").Id()})}}));
				const FRecordset Best = Base::Search(Env["t.stop"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Gare"}});
				Base::Write(Env["t.trip"].Browse({World.Trip}), Env.Vals({{"best_id", FValue::Ref(Best.Id())}, {"kind", "train"}}));
				Base::Write(Best, Env.Vals({{"hush", true}}));
				Base::Create(Env["t.trip"], Env.Vals({{"name", "Bare"}, {"seats", FValue()}, {"paid", FValue()}, {"kind", "bus"}}));
				Env.Commit();
			});
			const auto Rows = [&](const FJsonDoc& Fields, const FJsonDoc& Context = FJsonDoc::object())
			{ return RowsOf(On(World.Nia, "t.trip", "export", {{"fields", Fields}, {"context", Context}, {"order", "id"}})); };
			CHECK_EQ(Rows({"best_id", "best_id/name", "best_id/minutes", "best_id/city_id/name"}), (FRows{{"Best", "Best/Name", "Best/Minutes", "Best/City/Name"}, {"Gare"}})); // its name, as everywhere; nothing of what is in it
			CHECK_EQ(Rows({"name", "best_id/.id"}), (FRows{{"Name", "Best/ID"}, {"First"}, {"Bare"}}));
			CHECK_EQ(Rows({"name", "seats", "paid", "kind", "leaves"}), (FRows{{"Name", "Seats", "Paid", "Kind", "Leaves"}, {"First", "4", "TRUE", "By train", "2026-03-01 23:30:00"}, {"Bare", "", "", "By bus"}}));
			CHECK_EQ(Rows({"name", "kind"}, {{"lang", "fr"}}), (FRows{{"Nom", "Kind"}, {"First", "By train"}, {"Bare", "En bus"}}));
			CHECK_EQ(On(World.Nia, "t.trip", "export", {{"fields", {"vault_id"}}}).Body.at("rows"), 2);
			CHECK_EQ(On(World.Nia, "t.trip", "export", {{"fields", {"vault_id/name"}}}).Status, 403);
			CHECK_EQ(On(World.Nia, "t.trip", "export", {{"fields", {"vault_id/.id"}}}).Status, 403);
			CHECK_EQ(On(World.Nia, "t.trip", "export", {{"fields", {"stop_ids/trip_id/stop_ids/trip_id/stop_ids/trip_id/stop_ids/name"}}}).Status, 200); // eight steps
			const auto Said = [&](const FJsonDoc& In, const char* Method = "export")
			{ return On(World.Nia, "t.trip", Method, In).Body.dump(); };
			CHECK(Has(Said({{"fields", {1}}}), "is a list of fields, like"));
			CHECK(Has(Said(FJsonDoc::object()), "is a list of fields, like"));
			CHECK(Has(Said({{"fields", FJsonDoc::array()}}), "Choose at least one field"));
			CHECK(Has(Said({{"fields", {"name"}}, {"format", 5}}), "is text"));
			CHECK(Has(Said({{"fields", {"name"}}, {"format", "pdf"}}), R"(is one of \"xlsx\", \"csv\")"));
			CHECK(Has(Said({{"fields", {"name"}}, {"compatible", "yes"}}), "is true or false"));
			CHECK_EQ(On(World.Nia, "t.trip", "export", {{"fields", {"name"}}, {"format", nullptr}, {"compatible", false}}).Body.at("name"), "Trip.xlsx");
			CHECK_EQ(RowsOf(On(World.Nia, "t.trip", "export", {{"fields", {"name"}}, {"compatible", false}})).at(0), (std::vector<std::string>{"Name"}));
			const FJsonDoc One = FJsonDoc::array({FJsonDoc::array({"x", nullptr})});
			CHECK(Has(Said({{"fields", {1}}, {"rows", One}}, "import"), "one for each column, with null"));
			CHECK(Has(Said({{"fields", {"name"}}, {"rows", {{true}}}}, "import"), "each a list of texts and numbers"));
			CHECK(Has(Said({{"fields", {"name"}}, {"rows", FJsonDoc::array({"a", "b"})}}, "import"), "each a list of texts and numbers"));
			CHECK(Has(Said({{"fields", {"name"}}, {"rows", FJsonDoc::array({FJsonDoc::array({FJsonDoc::array()})})}}, "import"), "each a list of texts and numbers"));
			CHECK(Has(Said({{"fields", {"name"}}, {"rows", One}, {"tracking", 1}}, "import"), "is true or false"));
			CHECK_EQ(On(World.Nia, "t.trip", "import", {{"fields", {"name", "note"}}, {"rows", One}, {"mode", "save"}}).Body.at("saved"), true);
			const FJsonDoc Short = FJsonDoc::array({FJsonDoc::array({"y"})}); // the cells left out at its end are empty
			CHECK_EQ(On(World.Nia, "t.trip", "import", {{"fields", {"name", "note", "seats"}}, {"rows", Short}, {"mode", "save"}}).Body.at("saved"), true);
		});
		Run("import: a cell is refused in words that say what it should have been", [&]
		{
			const FTrips World;
			const auto Said = [&](const char* Field, const FJsonDoc& Cell, FJsonDoc How = FJsonDoc::object()) -> std::string
			{
				const FJsonDoc Out = On(World.Nia, "t.trip", "import", [&]
				{ How["fields"] = {"name", Field}; How["rows"] = FJsonDoc::array({FJsonDoc::array({"N", Cell})}); How["mode"] = "test"; return How; }())
				                         .Body;
				return Out["problems"].empty() ? std::string() : Out["problems"][0]["message"].get<std::string>();
			};
			for (const auto& [Field, Cell, Want] : std::vector<std::tuple<const char*, const char*, std::string>>{{"paid", "perhaps", "neither yes nor no"}, {"seats", "1.5", "not a whole number"}, {"seats", "9007199254740994", "not a whole number"}, {"price", "1e999", "not a number"}, {"kind", "plane", "not one of the choices"}, {"extra", "{", "is not JSON"}, //
			                                                                                                      {"day", "31x12x2026", "not a date"},

			                                                                                                      {"day", "31.12.2026.", "not a date"},
			                                                                                                      {"day", "31.12", "not a date"},
			                                                                                                      {"day", "/12/2026", "not a date"},
			                                                                                                      {"day", "-255/2/2026", "not a date"},
			                                                                                                      {"stop_ids", "Gare", "field by field"},
			                                                                                                      {"city_ids/id", "base.x", "There is no 'base.x' in City"}})
			{
				const std::string Told = Said(Field, Cell, {{"dates", "dmy"}});
				CHECK_EQ(std::string(Cell) + ": " + (Has(Told, Want) && Told.empty() == Want.empty() ? Want : Told), std::string(Cell) + ": " + Want);
			}
			CHECK_EQ(Said("seats", "9007199254740992"), "");
			CHECK_EQ(Said("kind", "en BUS", {{"context", {{"lang", "fr"}}}}), "");
			CHECK_EQ(Said("kind", "by bus", {{"context", {{"lang", "fr"}}}}), "");
			CHECK(Has(Said("kind", "en BUS"), "not one of the choices"));
			CHECK_EQ(World.Count(), 1); // each was a trial, the good ones too
		});
		Run("import: links by their ids, several at once, and what empty cells leave alone", [&]
		{
			const FTrips World;
			AsSystem([&](FEnv& Env)
			{
				FIrModelData::Assign(Env, "texchange.rome", Env["t.city"].Browse({World.Rome}));
				FIrModelData::Assign(Env, "__import__.paris", Env["t.city"].Browse({World.Paris}));
				FIrModelData::Assign(Env, "lines.hidden", Base::Create(Env["t.stop"], Env.Vals({{"name", "Hidden"}, {"hush", true}})));
				Env.Commit();
			});
			const FJsonDoc Out = World.Import({"id", "name", "city_id/id", "city_ids", "leaves"}, FRows{{"", "A", "texchange.rome", "Paris, ,Rome,", "2026-01-01 10:00"}, {"", "B", "paris", "", ""}});
			CHECK_EQ(Out["created"], 2);
			const FJsonDoc Rows = World.Read(Out["ids"], {"city_id", "city_ids", "leaves"});
			CHECK(Rows[0]["city_id"]["id"] == World.Rome && Rows[0]["city_ids"].size() == 2 && Rows[0]["leaves"] == "2026-01-01 10:00:00"); // no time zone: as it stands
			CHECK_EQ(Rows[1]["city_id"]["id"], World.Paris);
			const std::string Id = Out["ids"][0].dump();
			CHECK_EQ(World.Import({".id"}, FRows{{Id}}).at("updated"), 1);
			// A trip keeps its stops when a file that changes it says nothing of them.
			CHECK_EQ(World.Import({".id", "name", "stop_ids/name"}, FRows{{std::to_string(World.Trip), "Still", ""}}).at("updated"), 1);
			CHECK_EQ(World.Read({World.Trip}, {"stop_ids"})[0]["stop_ids"].size(), size_t{2});
			// A record is left out for its own cell though its lines are good.
			const FJsonDoc Half = World.Import({"name", "seats", "stop_ids/name"}, FRows{{"Bad", "many", "S"}}, "good");
			CHECK(Half["saved"] == false && Half["created"] == 0);
			// An id of another model's record, of one that is hidden, and of one that was deleted.
			CHECK_EQ(World.Import({"id", "name"}, FRows{{"mine.trip", "T"}}).at("created"), 1);
			const auto Stop = [&](const char* Xid)
			{ return On(World.Nia, "t.stop", "import", {{"fields", {"id", "name"}}, {"rows", FRows{{Xid, "S"}}}, {"mode", "save"}}).Body; };
			// The same words for each, and for an id that is none: they do not say that there is a record out of reach.
			for (const char* Xid : {"mine.trip", "lines.hidden", "mine.", ".trip"})
			{
				CHECK(Has(Stop(Xid).dump(), std::string("The external id '") + Xid + "' cannot be used"));
			}
			const FJsonDoc Gone = On(World.Admin, "t.trip", "search", {{"domain", FRows{{"name", "=", "T"}}}}).Body.at("ids");
			CHECK_EQ(On(World.Admin, "t.trip", "unlink", {{"ids", Gone}}).Status, 200);
			CHECK_EQ(Stop("mine.trip")["created"], 1);
		});
	}

	void ImportTests()
	{
		Run("import: an exact name is found past a hundred that contain or resemble it", [&]
		{
			const FTrips World;
			st_id Par = 0;
			st_id Percent = 0;
			st_id Wild = 0;
			st_id Slash = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Cities = Env["t.city"];
				for (int Index = 0; Index < 120; ++Index)
				{
					Base::Create(Cities, Env.Vals({{"name", "Parish " + std::to_string(Index)}}));
					Base::Create(Cities, Env.Vals({{"name", "A%B" + std::to_string(Index) + "B"}}));
					Base::Create(Cities, Env.Vals({{"name", "A_B%Z" + std::to_string(Index) + "Z"}}));
					std::string Under = "A";
					const unsigned Code = 0x100 + NumberAs<unsigned>(Index);
					Under += NumberCutTo<char>(0xC0U | (Code >> 6U));
					Under += NumberCutTo<char>(0x80U | (Code & 0x3FU));
					Under += "B%Z";
					Base::Create(Cities, Env.Vals({{"name", Under}}));
					Base::Create(Cities, Env.Vals({{"name", "C:\\dir" + std::to_string(Index)}}));
				}
				Par = Base::Create(Cities, Env.Vals({{"name", "Par"}})).Id();
				Percent = Base::Create(Cities, Env.Vals({{"name", "A%B"}})).Id();
				Wild = Base::Create(Cities, Env.Vals({{"name", "A_B%Z"}})).Id();
				Slash = Base::Create(Cities, Env.Vals({{"name", "C:\\dir"}})).Id();
				Env.Commit();
			});
			for (const auto& [Said, Id] : std::vector<std::pair<const char*, st_id>>{{"Par", Par}, {"PAR", Par}, {"A%B", Percent}, {"A_B%Z", Wild}, {"C:\\dir", Slash}})
			{
				const FJsonDoc Out = World.Import({"name", "city_id"}, FRows{{"Via", Said}});
				CHECK_EQ(Out["saved"], true);
				CHECK_EQ(World.Read(Out["ids"], {"city_id"})[0]["city_id"]["id"].get<st_id>(), Id);
			}
		});
		Run("import: numbers, days and times are never taken for another one", [&]
		{
			const FTrips World;
			// What a cell says, and what is saved; nothing: it is refused.
			const auto Takes = [&](const char* Field, const FJsonDoc& Cell, const FJsonDoc& How) -> std::string
			{
				FJsonDoc In = How;
				In["fields"] = {"name", Field};
				In["rows"] = FJsonDoc::array({FJsonDoc::array({"N", Cell})});
				In["mode"] = "save";
				const FRemote Answer = On(World.Nia, "t.trip", "import", In);
				CHECK_EQ(Answer.Status, Field == std::string_view("name") ? 422 : 200);
				const FJsonDoc& Out = Answer.Body;
				return Out.value("saved", false) ? World.Read(Out["ids"], {Field})[0][Field].dump() : std::string();
			};
			const FJsonDoc Point = FJsonDoc::object();
			const FJsonDoc Comma{{"decimal", ","}};
			for (const auto& [Cell, Want] : std::vector<std::pair<const char*, const char*>>{{"1,234.5", "1234.5"}, {"12,345,678", "12345678.0"}, {"12,34,567", "1234567.0"}, {"-1,234", "-1234.0"}, {"+1 234", "1234.0"}, {"1\xC2\xA0"
			                                                                                                                                                                                                                "234.25",
			                                                                                                                                                                                                                "1234.25"},
			                                                                                 {"1.5e3", "1500.0"},
			                                                                                 {".5", "0.5"},
			                                                                                 {"1'234", "1234.0"}, //
			                                                                                 {"2,5", ""},
			                                                                                 {"2,50", ""},
			                                                                                 {"1234,567", ""},
			                                                                                 {"0,500", ""},
			                                                                                 {",123", ""},
			                                                                                 {"1,2345", ""},
			                                                                                 {"1.234,5", ""},
			                                                                                 {"1,23", ""},
			                                                                                 {"1,2,345", ""},
			                                                                                 {"123,456,789", "123456789.0"},
			                                                                                 {"inf", ""},
			                                                                                 {"nan", ""},
			                                                                                 {"1e999", ""},
			                                                                                 {"++1", ""},
			                                                                                 {"1 2", ""},
			                                                                                 {"-", ""}})
			{
				CHECK_EQ(std::string(Cell) + ": " + Takes("price", Cell, Point), std::string(Cell) + ": " + Want);
			}
			CHECK_EQ(Takes("price", "1.234,5", Comma), "1234.5");
			// A cell far longer than any number is refused at once, and only its beginning is said (538).
			std::string Gaps;
			for (int Count = 0; Count < 500'000; ++Count)
			{
				Gaps += "\xC2\xA0";
			}
			for (const char* Field : {"price", "seats", "day"})
			{
				const std::string Said = World.Import({"name", Field}, FRows{{"N", "x" + Gaps}}).dump();
				CHECK(Has(Said, " is not a") && Said.size() < 2000);
			}
			CHECK_EQ(Takes("price", ("1" + std::string(999, '0')).c_str(), Point), "");
			CHECK_EQ(Takes("price", (std::string(999, '0') + "7").c_str(), Point), "7.0"); // the longest that is read
			CHECK_EQ(Takes("price", (std::string(1000, '0') + "7").c_str(), Point), "");
			CHECK_EQ(Takes("price", "1.5", Comma), "");
			CHECK_EQ(Takes("price", 1.234, Comma), "1.234"); // a number in the workbook itself
			CHECK_EQ(Takes("seats", 1234, Comma), "1234");
			CHECK_EQ(Takes("name", 33123456789, Point).empty(), true); // two columns for one field
			const FJsonDoc Iso = FJsonDoc::object();
			const FJsonDoc Dmy{{"dates", "dmy"}};
			const FJsonDoc Mdy{{"dates", "mdy"}};
			CHECK_EQ(Takes("day", "31/12/26", Iso), "");
			CHECK_EQ(Takes("day", "2026/12/31", Iso), "\"2026-12-31\"");
			CHECK_EQ(Takes("day", "31/12/26", Dmy), "\"2026-12-31\"");
			CHECK_EQ(Takes("day", "1/2/69", Dmy), "\"1969-02-01\"");
			CHECK_EQ(Takes("day", "1/2/68", Dmy), "\"2068-02-01\"");
			CHECK_EQ(Takes("day", "1/2/126", Dmy), "");
			CHECK_EQ(Takes("day", "1/257/2026", Dmy), "");
			CHECK_EQ(Takes("day", "257/1/2026", Dmy), "");
			CHECK_EQ(Takes("day", "0/1/2026", Dmy), "");
			for (const auto& [Cell, Want] : std::vector<std::pair<const char*, const char*>>{{"1/2/00", "\"2000-02-01\""}, {"1/2/99999999999", ""}, {"1/2/", ""}, {"1/1/1000", "\"1000-01-01\""}, {"1/1/999", ""}, {"31/12/9999", "\"9999-12-31\""}, {"1/1/10000", ""}})
			{
				CHECK_EQ(std::string(Cell) + ": " + Takes("day", Cell, Dmy), std::string(Cell) + ": " + Want);
			}
			const auto In = [](FJsonDoc How)
			{
				How["context"] = {{"tz", "Europe/Paris"}};
				return How;
			};
			for (const auto& [Cell, Want] : std::vector<std::pair<const char*, const char*>>{{"12/31/2026 9:30", "2026-12-31 08:30:00"}, {"12/31/2026 9:30 PM", "2026-12-31 20:30:00"}, {"12/31/2026 12:05:07 am", "2026-12-30 23:05:07"}, {"12/31/2026 12:05pm", "2026-12-31 11:05:00"}, //
			                                                                                 {"2026-12-31T10:00:00Z", "2026-12-31 10:00:00"},
			                                                                                 {"2026-12-31T10:00:00.000Z", "2026-12-31 10:00:00"},
			                                                                                 {"2026-12-31T10:00+02:00", "2026-12-31 08:00:00"},
			                                                                                 {"2026-12-31 10:00:00-0530", "2026-12-31 15:30:00"},
			                                                                                 {"2026-12-31 10:00+02", "2026-12-31 08:00:00"},
			                                                                                 {"2026-12-31", "2026-12-30 23:00:00"}, //
			                                                                                 {"2026-12-31 13:00 PM", ""},
			                                                                                 {"12/31/2026 1:05 AM", "2026-12-31 00:05:00"},
			                                                                                 {"2026-12-31 1", ""},
			                                                                                 {"2026-12-31 0:30 AM", ""},
			                                                                                 {"2026-12-31 10", ""},
			                                                                                 {"2026-12-31 10:00+2", ""},
			                                                                                 {"2026-12-31 10:00+02:00:00", ""},
			                                                                                 {"2026-12-31 PM", ""},
			                                                                                 {"2026-12-31 10:00+ab", ""}})
			{
				CHECK_EQ(std::string(Cell) + ": " + Takes("leaves", Cell, In(Mdy)), std::string(Cell) + ": " + (*Want ? "\"" + std::string(Want) + "\"" : ""));
			}
			CHECK_EQ(Takes("extra", std::string(3000, '[') + std::string(3000, ']'), Point), ""); // not followed to its end
		});
		Run("import: one record, one line of a list and one link are each said once, and are whose they are", [&]
		{
			const FTrips World;
			for (const std::vector<std::string>& Twice : std::vector<std::vector<std::string>>{{"city_id", "city_id/id"}, {"city_id/id", "city_id/.id"}, {"id", ".id"}, {"stop_ids/id", "stop_ids/.id"}, {"stop_ids/city_id", "stop_ids/city_id/.id"}})
			{
				CHECK(Strata::HasPart(World.Import(Twice, FRows{{"", ""}}, "save", FJsonDoc::object(), 422).dump(), "Two columns"));
			}
			const FJsonDoc New = World.Import({"id", "name"}, FRows{{"twin", "A"}, {"other", "B"}, {"__import__.twin", "C"}});
			CHECK_EQ(New["saved"], false);
			CHECK_EQ(New["failed"], FJsonDoc{2});
			CHECK(Strata::HasPart(New.dump(), "stands twice"));
			// A line of another trip is not moved here, nor changed.
			const std::string Stop = On(World.Admin, "t.stop", "search", {{"domain", {{"trip_id", "=", World.Trip}}}}).Body.at("ids").at(0).dump();
			const st_id Second = World.Import({"name"}, FRows{{"Second"}}).at("ids").at(0).get<st_id>();
			for (const std::string& Owner : {std::to_string(Second), std::string()})
			{
				const FJsonDoc Out = World.Import({".id", "name", "stop_ids/.id", "stop_ids/name"}, FRows{{Owner, "Mine", Stop, "Taken"}}, "good");
				CHECK_EQ(Out["saved"], false);
				CHECK(Strata::HasPart(Out.dump(), "belongs to another record"));
			}
			CHECK(Strata::HasPart(World.Import({"name", "stop_ids/id", "stop_ids/name"}, FRows{{"T", "a.b", "New"}}).dump(), "There is no line 'a.b'"));
		});
		Run("import: every kind of value as people write it", [&]
		{
			const FTrips World;
			const FJsonDoc Out = World.Import({"name", "seats", "price", "paid", "day", "leaves", "kind", "city_id", "city_ids", "extra", ""},
			                                  {{"A", "1'200", "1.234,5", "Yes", "28.2.2026", "1/3/26 00:30", "by TRAIN", "paris", "Rome, Paris", "{\"a\": 1}", "left out"},
			                                   {" B ", "", "", "0", "2026-02-28", "", "bus", "", "", "", ""}},
			                                  "save", {{"dates", "dmy"}, {"decimal", ","}, {"context", {{"tz", "Europe/Paris"}}}});
			CHECK_EQ(Out["problems"], FJsonDoc::array());
			CHECK_EQ(Out["saved"], true);
			CHECK_EQ(Out["created"], 2);
			const FJsonDoc Rows = World.Read(Out["ids"], {"name", "seats", "price", "paid", "day", "leaves", "kind", "city_id", "city_ids", "extra"});
			CHECK_EQ(Rows[0]["seats"], 1200);
			CHECK_EQ(Rows[0]["price"], 1234.5);
			CHECK_EQ(Rows[0]["paid"], true);
			CHECK_EQ(Rows[0]["day"], "2026-02-28");
			CHECK_EQ(Rows[0]["leaves"], "2026-02-28 23:30:00");
			CHECK_EQ(Rows[0]["kind"], "train");
			CHECK_EQ(Rows[0]["city_id"]["id"], World.Paris);
			CHECK_EQ(Rows[0]["city_ids"].size(), size_t{2});
			CHECK_EQ(Rows[0]["extra"]["a"], 1);
			CHECK_EQ(Rows[1]["name"], "B");
			CHECK_EQ(Rows[1]["seats"], 4); // nothing said: the default
			CHECK_EQ(Rows[1]["paid"], false);
			CHECK_EQ(World.Import({"name", "day"}, FRows{{"C", "12/31/2026"}}, "save", {{"dates", "mdy"}}).at("saved"), true);
			CHECK_EQ(World.Import({"name", "price"}, FRows{{"D", "1,234.5"}}).at("saved"), true);
		});
		Run("import: what a cell cannot be is said by line and column, and nothing is saved", [&]
		{
			const FTrips World;
			const std::vector<std::pair<std::string, std::string>> Cells{{"seats", "1.5"}, {"seats", "many"}, {"price", "1.2.3"}, {"paid", "perhaps"}, {"day", "31.2.2026"}, {"day", "tomorrow"}, {"day", "2026-13-01"}, {"day", "2026/1"}, {"leaves", "2026-01-01 25:00"}, {"kind", "plane"}, {"city_id", "Par"}, {"city_ids", "Paris,Oslo"}, {"extra", "{"}, {"stop_ids", "Gare"}, {"city_id/id", "base.nothing"}, {"city_id/id", "base.main_company"}, {"city_id/.id", "99999"}, {"city_id/.id", "1x"}};
			for (const auto& [Field, Said] : Cells)
			{
				const FJsonDoc Out = World.Import(std::vector<std::string>{"name", Field}, {{"Good", ""}, {"Bad", Said}});
				const bool bRight = Out["saved"] == false && Out["failed"] == FJsonDoc{1} && Out["problems"].size() == 1 && Out["problems"][0]["row"] == 1 && Out["problems"][0]["column"] == 1 && Out["ids"].empty();
				CHECK_EQ(bRight ? "" : std::string(Field).append(" ").append(Said).append(": ").append(Out.dump()), "");
			}
			CHECK_EQ(World.Count(), 1);
			const FJsonDoc Missing = World.Import({"name", "seats"}, FRows{{"", "3"}}); // found by saving it: about the line, not a cell
			CHECK(Missing["saved"] == false && Missing["problems"][0]["column"].is_null());
			// A link to a record of any kind is read when the line is saved: what is wrong with it is about that line alone, not the whole request.
			const FJsonDoc About = World.Import({"name", "about_id"}, FRows{{"Good", "t.city," + std::to_string(World.Rome)}, {"Bad", "Rome"}}, "good");
			CHECK(About["created"] == 1 && About["failed"] == FJsonDoc{1} && Has(About.dump(), "expects a model and a record id"));
			for (const auto& [Fields, Status] : std::vector<std::pair<std::vector<std::string>, int>>{{{"name", "name"}, 422}, {{""}, 422}, {{"nothing"}, 400}, {{"secret"}, 400}, {{"ticket"}, 422}, {{"city_id/name"}, 400}, {{"name/id"}, 400}, {{".id/name"}, 400}, {{"stop_ids/city_id/name"}, 400}})
			{
				World.Import(Fields, FRows{{"x", "y"}}, "save", FJsonDoc::object(), Status);
			}
			World.Import({"name"}, FRows{{"x"}}, "maybe", FJsonDoc::object(), 400);
			for (const char* Wrong : {R"({"fields": ["name"], "rows": [[true]]})", R"({"fields": ["name"], "rows": ["x"]})", R"({"fields": [1], "rows": [["x"]]})", R"({"fields": ["name"]})", R"({"fields": ["name"], "rows": [["x"]], "decimal": ";"})"})
			{
				CHECK_EQ(On(World.Nia, "t.trip", "import", FJsonDoc::parse(Wrong)).Status, 400);
			}
		});
		Run("import: a test run saves nothing, 'good' keeps what can be kept, and the lines that failed are named", [&]
		{
			const FTrips World;
			const std::vector<std::string> Fields{"name", "code", "stop_ids/name", "stop_ids/minutes"};
			const FRows Rows{{"A", "a", "a1", "1"}, {"", "", "a2", "2"}, {"", "", "", ""}, {"B", "a", "b1", "1"}, {"C", "c", "c1", "1"}, {"", "", "c2", "long"}, {"D", "d", "", ""}};
			const FJsonDoc Test = World.Import(Fields, Rows, "test");
			CHECK_EQ(Test["saved"], false);
			CHECK_EQ(Test["created"], 2);
			CHECK_EQ(Test["failed"], (FJsonDoc{3, 4, 5}));
			CHECK_EQ(Test["problems"].size(), size_t{2});
			CHECK(Strata::HasPart(Test.dump(), "That code is taken"));
			CHECK_EQ(World.Count(), 1);
			CHECK_EQ(World.Import(Fields, Rows).at("saved"), false);
			CHECK_EQ(World.Count(), 1);
			const FJsonDoc Good = World.Import(Fields, Rows, "good");
			CHECK_EQ(Good["saved"], true);
			CHECK_EQ(Good["failed"], (FJsonDoc{3, 4, 5}));
			CHECK_EQ(World.Count(), 3);
			const FJsonDoc Kept = World.Read(Good["ids"], {"name", "stop_ids"});
			CHECK_EQ(Kept[0]["name"], "A");
			CHECK_EQ(Kept[0]["stop_ids"].size(), size_t{2});
			CHECK_EQ(Kept[1]["name"], "D");
			CHECK_EQ(World.Import({"name"}, FRows{{""}, {""}}, "good").at("saved"), false); // nothing in it
		});
		Run("import: records are found again by their external id or number, and changed", [&]
		{
			const FTrips World;
			CHECK_EQ(World.Import({"id", "name", "seats"}, FRows{{"trip_a", "A", "7"}, {"other.b", "B", ""}}).at("created"), 2);
			const FJsonDoc Again = World.Import({"id", "name", "seats"}, FRows{{"__import__.trip_a", "A2", ""}, {"other.b", "B", "9"}, {"", "C", ""}});
			CHECK_EQ(Again["updated"], 2);
			CHECK_EQ(Again["created"], 1);
			const FJsonDoc Rows = On(World.Admin, "t.trip", "search_read", {{"order", "id desc"}, {"limit", 3}, {"fields", {"name", "seats"}}}).Body.at("records");
			CHECK_EQ(Rows[2]["name"], "A2");
			CHECK_EQ(Rows[2]["seats"], nullptr); // an empty cell empties a field of a record there is
			CHECK_EQ(Rows[1]["seats"], 9);
			CHECK_EQ(World.Import({".id", "city_id/id", "city_ids", "paid"}, FRows{{std::to_string(World.Trip), "", "", ""}}).at("updated"), 1);
			const FJsonDoc First = World.Read({World.Trip}, {"city_id", "city_ids", "paid", "name"})[0];
			CHECK(First["city_id"].is_null() && First["city_ids"].empty() && First["paid"] == false && First["name"] == "First");
			// One that is another model's, one in an app's name, a record there is not.
			CHECK(Strata::HasPart(World.Import({"id", "name"}, FRows{{"base.main_company", "X"}}).dump(), "cannot be used"));
			CHECK(Strata::HasPart(World.Import({"id", "name"}, FRows{{"texchange.mine", "X"}}).dump(), "cannot be used"));
			CHECK_EQ(World.Import({".id", "name"}, FRows{{"99999", "X"}}).at("saved"), false);
			const FJsonDoc Lines = On(World.Admin, "t.stop", "search", {{"domain", {{"trip_id", "=", World.Trip}}}}).Body.at("ids");
			CHECK_EQ(World.Import({".id", "stop_ids/.id", "stop_ids/minutes"}, FRows{{std::to_string(World.Trip), Lines[0].dump(), "55"}, {"", "", ""}}).at("saved"), true);
			CHECK_EQ(World.Read(FJsonDoc::array({Lines[0]}), {"minutes"}, "t.stop")[0]["minutes"], 55);
			// A line of no trip is not one of a trip that is not there yet either.
			st_id ValueOfAnyType = 0;
			AsSystem([&](FEnv& Env)
			{
				ValueOfAnyType = Base::Create(Env["t.stop"], Env.Vals({{"name", "Loose"}})).Id();
				Env.Commit();
			});
			const FJsonDoc Taken = World.Import({"name", "stop_ids/.id", "stop_ids/minutes"}, FRows{{"New", "", "1"}, {"Other", std::to_string(ValueOfAnyType), "5"}});
			CHECK(Taken["saved"] == false && Has(Taken.dump(), "This line belongs to another record"));
			CHECK_EQ(Taken["failed"], (FJsonDoc{0, 1}));
		});
		Run("import: more lines than go in one step, with one that the database refuses among them", [&]
		{
			const FTrips World;
			FRows Rows;
			for (int Row = 0; Row < 1100; ++Row)
			{
				Rows.push_back({"R" + std::to_string(Row), std::to_string(Row == 700 ? 3 : Row), Row < 600 ? "Paris" : "x" + std::to_string(Row)});
			}
			const FJsonDoc Out = World.Import({"name", "code", "city_id"}, Rows, "good");
			CHECK_EQ(Out["created"], 600);
			CHECK_EQ(Out["problems"].size(), size_t{500});
			CHECK_EQ(Out["more_problems"], 0);
			const FJsonDoc Plain = World.Import({"name", "code", ""}, Rows, "good");
			CHECK_EQ(Plain["created"], 499);
			CHECK_EQ(Plain["more_problems"], 101);
			CHECK_EQ(Plain["failed"].size(), size_t{601});
		});
		// The server refuses: the client only leaves the entry out (the owner, 2026-12-16: never a check in the client alone).
		Run("import: only for who holds the role, refused by the server whatever the client shows, and no job made", [&]
		{
			const FTrips World;
			const auto Jobs = []
			{
				size_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::Search(Env["ir.job"], FDomain()).Num(); });
				return Count;
			};
			CHECK_EQ(AskAs(World.Nia, "GET", "/api/session").Body.at("may_import"), true);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Logins.Nia}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}}));
				Env.Commit();
			});
			const size_t Before = Jobs();
			const int64_t Trips = World.Count();
			CHECK_EQ(AskAs(World.Nia, "GET", "/api/session").Body.at("may_import"), false);
			const FRemote Now = On(World.Nia, "t.trip", "import", {{"fields", {"name"}}, {"rows", FRows{{"Sneaked"}}}, {"mode", "save"}});
			CHECK_EQ(Now.Status, 403);
			CHECK(Has(Now.Error(), "Ask your administrator for the role 'Access to import feature'"));
			const FRemote Later = On(World.Nia, "t.trip", "import", {{"fields", {"name"}}, {"rows", FRows{{"Sneaked"}}}, {"mode", "save"}, {"later", "Mine"}});
			CHECK_EQ(Later.Status, 403);
			CHECK_EQ(On(World.Nia, "t.trip", "import", {{"fields", {"name"}}, {"rows", FRows{{"Sneaked"}}}, {"mode", "test"}}).Status, 403); // not even tried
			CHECK_EQ(Jobs(), Before);
			CHECK_EQ(World.Count(), Trips);
			// An administrator holds it through Settings, and is not refused.
			CHECK_EQ(AskAs(World.Admin, "GET", "/api/session").Body.at("may_import"), true);
			CHECK_EQ(On(World.Admin, "t.trip", "import", {{"fields", {"name"}}, {"rows", FRows{{"Brought in"}}}, {"mode", "save"}}).Body.at("saved"), true);
			CHECK_EQ(World.Count(), Trips + 1);
		});

		Run("import: who may not create or change records of a model may not import them", [&]
		{
			const FTrips World;
			CHECK_EQ(On(World.Nia, "t.city", "import", {{"fields", {"name"}}, {"rows", FRows{{"Oslo"}}}, {"mode", "good"}}).Status, 403);
			CHECK_EQ(On(World.Nia, "sale.order", "import", {{"fields", {"name"}}, {"rows", FRows{{"x"}}}}).Status, 404);
			AsSystem([&](FEnv& Env) { // may change trips, and not make them
				Base::Write(Env.Ref("texchange.a_trip"), Env.Vals({{"perm_create", false}}));
				Base::Create(Env["t.city"], Env.Vals({{"name", "ROME"}}));
				Env.Commit();
			});
			CHECK_EQ(World.Import({"name"}, FRows{{"New"}}, "good").at("saved"), false);
			const FJsonDoc Changed = World.Import({".id", "city_id"}, FRows{{std::to_string(World.Trip), "Rome"}});
			CHECK_EQ(Changed["saved"], true);
			CHECK(Changed["problems"][0]["warning"] == true && Changed["failed"].empty()); // two of that name: the first, and said
		});
	}

	void FileTests()
	{
		Run("files: a file becomes rows and rows become a file, over HTTP", [&]
		{
			const FTrips World;
			const FRemote Made = AskAs(World.Nia, "POST", "/api/sheets/write", {{"name", "Lines"}, {"rows", {{"a", 1.5, nullptr}, {"b"}}}});
			CHECK_EQ(Made.Body["name"], "Lines.xlsx");
			const FRemote Read = AskAs(World.Nia, "POST", "/api/sheets/read", {{"data", Made.Body["data"]}});
			CHECK_EQ(Read.Body["rows"], (FJsonDoc::array({FJsonDoc::array({"a", 1.5}), FJsonDoc::array({"b"})}))); // a number comes as one
			CHECK_EQ(Read.Body["sheet"], "Lines");
			CHECK(Read.Body["sheets"] == FJsonDoc::array({"Lines"}) && Read.Body["separator"].is_null());
			CHECK_EQ(AskAs(World.Nia, "POST", "/api/sheets/read", {{"data", "YSxi"}}).Body.at("separator"), ",");
			CHECK_EQ(AskAs(World.Nia, "POST", "/api/sheets/read", {{"data", "YSxi"}, {"separator", ";"}}).Body.at("rows"), (FJsonDoc::array({FJsonDoc::array({"a,b"})})));
			for (const FJsonDoc& Bad : std::vector<FJsonDoc>{FJsonDoc::object(), {{"data", "?"}}, {{"data", "YQ=="}, {"separator", ";;"}}, {{"data", "YQ=="}, {"sheet", 1}}, {{"data", "YQ=="}, {"x", 1}}, {{"data", 5}}, {{"data", "YQ=="}, {"separator", "\""}}, {{"data", "YQ=="}, {"separator", "\n"}}, {{"data", "YQ=="}, {"separator", "\r"}}})
			{
				CHECK_EQ(AskAs(World.Nia, "POST", "/api/sheets/read", Bad).Status, 400);
			}
			CHECK(Has(AskAs(World.Nia, "POST", "/api/sheets/read", {{"data", 5}}).Error(), "\"data\" is the file's bytes as base64 text"));
			CHECK_EQ(AskAs(World.Nia, "POST", "/api/sheets/write", {{"rows", {1}}}).Status, 400);
			CHECK_EQ(AskAs(World.Nia, "GET", "/api/sheets/read").Status, 405);
			CHECK_EQ(AskAs(World.Nia, "POST", "/api/sheets/other").Status, 404);
		});
	}

	// The background job of an export: what the system sees of it, its result as JSON.
	FJsonDoc ExportJob(st_id Id)
	{
		FJsonDoc Out;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Job = Env["ir.job"].Browse({Id});
			Out = {{"state", std::string(Job.Get("state").AsStr())}, {"done", Job.Get("done_count").AsInt()}, {"total", Job.Get("total_count").AsInt()}, {"problem", std::string(Job.Get("problem").AsStr())}, {"result", FJsonDoc::parse(std::string(Job.Get("result").AsStr()), nullptr, false)}};
		});
		return Out;
	}
	// How many background jobs there are.
	int64_t ExportJobs()
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env["ir.job"], FDomain()); });
		return Count;
	}
	// Runs the jobs that are due, which must all go without a word.
	void RunExports()
	{
		std::string Problems;
		Host::RunDueJobs(Problems);
		CHECK_EQ(Problems, std::string());
	}
	// The rows of a file kept on the server, fetched as `Who`; none when they may not have it.
	FRows KeptRows(const Server::FHeaders& Who, const FJsonDoc& File)
	{
		const Server::FReply Got = Server::Handle("GET", "/api/files/" + std::to_string(File.value("id", st_id{0})) + "/content", "", Who);
		return Got.Status == 200 && Got.Read ? Sheets::Read(Got.Read(0, NumberAs<size_t>(Got.Size))).Rows : FRows(); // a file is read as it is sent
	}

	void ExportLaterTests()
	{
		Run("export: a big one runs in the background, and its file is kept for whoever asked for it alone", [&]
		{
			const FKeptFiles Files;
			const FTrips World;
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["t.trip"], Env.Vals({{"name", "Second"}}));
				Env.Commit();
			});
			const FRemote Asked = On(World.Admin, "t.trip", "export", {{"fields", {"name", "stop_ids/name"}}, {"order", "name"}, {"later", "Export of Trips"}});
			CHECK_EQ(Asked.Status, 200);
			const st_id Id = Asked.Body.value("job", st_id{0});
			CHECK_EQ(ExportJob(Id)["state"], "waiting");
			RunExports();
			const FJsonDoc Job = ExportJob(Id);
			CHECK(Job["state"] == "done" && Job["done"] == 2 && Job["total"] == 2);
			const FJsonDoc& File = Job["result"]["file"];
			CHECK(File["name"] == "Trip.xlsx" && !File.contains("data") && File["size"].get<int64_t>() > 0);
			CHECK_EQ(Job["result"]["rows"], 3);
			CHECK_EQ(KeptRows(World.Admin, File), (FRows{{"Name", "Stop/Name"}, {"First", "Gare"}, {"", "Termini"}, {"Second"}}));            // a workbook keeps no empty cell at the end of a line
			CHECK_EQ(Server::Handle("GET", "/api/files/" + std::to_string(File["id"].get<st_id>()) + "/content", "", World.Nia).Status, 404); // nobody else's
			const st_id Named = On(World.Admin, "t.trip", "export", {{"fields", {"name"}}, {"ids", {World.Trip}}, {"format", "csv"}, {"later", "One trip"}}).Body.value("job", st_id{0});
			RunExports();
			CHECK_EQ(KeptRows(World.Admin, ExportJob(Named)["result"]["file"]), (FRows{{"Name"}, {"First"}}));
		});
		Run("export: one for later is refused at once for what would refuse it then, and runs as whoever asked", [&]
		{
			const FTrips World;
			CHECK_EQ(On(World.Admin, "t.trip", "export", {{"fields", {"name"}}, {"later", "Nowhere"}}).Status, 503); // a server that keeps no files
			const FKeptFiles Files;
			CHECK_EQ(On(World.Nia, "t.trip", "export", {{"fields", {"name"}}, {"later", "Mine"}}).Status, 403); // without the role
			CHECK(Has(On(World.Admin, "t.trip", "export", {{"fields", {"name"}}, {"later", 5}}).Error(), "\"later\" is what the job is called, like"));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Logins.Nia}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_user").Id(), Env.Ref("base.group_allow_export").Id(), Env.Ref("base.group_allow_import").Id()})}}));
				Base::Write(Base::Search(Env["t.stop"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Gare"}}), Env.Vals({{"hush", true}})); // from here on nobody's
				Env.Commit();
			});
			for (const FJsonDoc& Bad : std::vector<FJsonDoc>{{{"fields", {"secret"}}}, {{"fields", FJsonDoc::array()}}, {{"fields", {"name"}}, {"format", "pdf"}}, {{"fields", {"name"}}, {"domain", FRows{{"secret", "=", "s3"}}}}, {{"fields", {"name"}}, {"ids", {World.Trip + 1000}}}})
			{
				FJsonDoc Later = Bad;
				Later["later"] = "Mine";
				const int Now = On(World.Nia, "t.trip", "export", Bad).Status;
				CHECK_EQ(Bad.dump() + std::to_string(On(World.Nia, "t.trip", "export", Later).Status), Bad.dump() + std::to_string(Now));
				CHECK(Now != 200);
			}
			CHECK_EQ(ExportJobs(), 0);
			const st_id Id = On(World.Nia, "t.trip", "export", {{"fields", {"name", "stop_ids/name"}}, {"later", "Mine"}}).Body.value("job", st_id{0});
			RunExports();
			CHECK_EQ(KeptRows(World.Nia, ExportJob(Id)["result"]["file"]), (FRows{{"Name", "Stop/Name"}, {"First", "Termini"}}));
		});
		Run("export: one for later counts towards the files a person may hold unsaved, before and after", [&]
		{
			const FKeptFiles Files;
			const FTrips World;
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("unsaved_files_mb", int64_t{1});
				Env.Commit();
			});
			st_id Admin = 0;
			AsSystem([&](FEnv& Env)
			{ Admin = Env.Ref("base.user_admin").Id(); });
			const auto Hold = [&](size_t Bytes)
			{
				const auto Handle = Host::NewEnvAs(Admin);
				const FEnv Theirs(Handle.get());
				Base::AddFile(Theirs, "held.bin", std::string(Bytes, 'x'));
				Theirs.Commit();
			};
			Hold((1024 * 1024) - 64); // room for less than any workbook
			const st_id Id = On(World.Admin, "t.trip", "export", {{"fields", {"name"}}, {"later", "Too big"}}).Body.value("job", st_id{0});
			CHECK(Id != 0);
			std::string Problems;
			Host::RunDueJobs(Problems);
			CHECK(ExportJob(Id)["state"] == "failed" && Has(ExportJob(Id)["problem"].get<std::string>(), "many files"));
			Hold(128);
			CHECK_EQ(On(World.Admin, "t.trip", "export", {{"fields", {"name"}}, {"later", "Too many"}}).Status, 429);
		});
		Run("export: one for later is refused where files have no room left, and not tried again when it was gone at the end", [&]
		{
			const FKeptFiles Files;
			const FTrips World;
			const auto Asks = [&]
			{ return On(World.Admin, "t.trip", "export", {{"fields", {"name"}}, {"later", "Trips"}}); };
			AsSystem([](FEnv& Env)
			{
				Base::AddFile(Env, "held.bin", "0123456789");
				Env.Commit();
			});
			Core::SetRoomForFiles(10 + 1, 0); // for one byte more, and no workbook
			const st_id Id = Asks().Body.value("job", st_id{0});
			CHECK(Id != 0);
			std::string Problems;
			Host::RunDueJobs(Problems); // once: one that is to be tried again would wait, and not have failed
			CHECK(ExportJob(Id)["state"] == "failed" && Has(ExportJob(Id)["problem"].get<std::string>(), "no room left"));
			Core::SetRoomForFiles(10, 0);
			const FRemote Full = Asks();
			CHECK(Full.Status == 507 && Has(Full.Error(), "no room left"));
			Core::SetRoomForFiles(0, std::numeric_limits<uint64_t>::max() / 2); // the disk is to stay emptier than it is, which is seen where the file is made (785)
			const st_id Late = Asks().Body.value("job", st_id{0});
			CHECK(Late != 0);
			Host::RunDueJobs(Problems);
			CHECK(ExportJob(Late)["state"] == "failed" && Has(ExportJob(Late)["problem"].get<std::string>(), "no room left"));
			Core::SetRoomForFiles(0, 0);
		});
	}

	void MemoryTests()
	{
		Run("import: the records read from the rows are counted at what they hold, and for as long as they are there", []
		{
			const FTrips World;
			AsSystem([&](FEnv& Env)
			{
				Core::FEnv* const Own = Core::Owner(Env.Raw());
				Core::FModelClass* const Model = Own->ModelRegistry->Get(Core::FindPermanentName("t.trip"));
				// What a hundred such rows count as records, whether all of them can be read or not.
				const auto Counted = [&](const FJsonDoc& Fields, const std::vector<std::string>& Cells)
				{
					const Server::Exchange::FJson In = Server::Exchange::FJson::parse(FJsonDoc{{"fields", Fields}, {"rows", FRows(100, Cells)}}.dump());
					const Server::Exchange::FImportRows Rows(In);
					const Server::Exchange::FCellValues Values("iso", ".", nullptr);
					Server::Exchange::FImportProblems Problems;
					const Core::FWorkMeasure Measure;
					size_t Most = 0;
					{
						Core::FWorkMeasure::FHeld Held;
						Server::Exchange::FRecordReader(Own, Rows, Values, Problems, Held).ReadAll(Model, Server::Exchange::ColumnsOf(Own, Model, In["fields"]));
						Most = Core::FWorkMeasure::Answer();
					}
					CHECK_EQ(Core::FWorkMeasure::Answer(), size_t{0});
					return Most / 100;
				};
				const size_t Short = Counted({"name"}, {"A"});
				CHECK(Short >= sizeof(Server::Exchange::FParsed) + sizeof(Server::Exchange::FJson) && Short < 1000);
				CHECK_EQ(Counted({"note"}, {std::string(5000, 'n')}) - Short, size_t{4999});
				std::string Links = "Paris";
				for (int Link = 0; Link < 999; ++Link)
				{
					Links += ",Paris";
				}
				CHECK(Counted({"name", "city_ids"}, {"A", Links}) >= Links.size() + (1000 * sizeof(Server::Exchange::FJson)));
				CHECK(Counted({"name", "stop_ids/name"}, {"A", "S"}) >= 2 * Short); // a line is a record in its record
				// All hundred rows give the same external id: the first keeps it, the others are refused.
				CHECK(Counted({"id"}, {std::string(5000, '7')}) >= Counted({"id"}, {"7"}) + 49);
			});
		});

		Run("export: a workbook is written without holding its rows, and one row that is too much is refused", []
		{
			const FTrips World;
			std::vector<st_id> Ids;
			AsSystem([&](FEnv& Env)
			{
				Ids = Env["t.trip"].CreateMany(std::vector<FVals>(40, Env.Vals({{"name", "Far"}, {"note", Env.Hold(std::string(30000, 'n'))}}))).Ids();
				Env.Commit();
			});
			const auto Handle = Host::NewEnvAs(Administrator()); // who may export
			const FEnv Env(Handle.get());
			Core::FEnv* const Own = Core::Owner(Env.Raw());
			const auto Written = [&](const std::vector<st_id>& Of, size_t Columns, const char* Format)
			{
				const Server::Exchange::FJson In = Server::Exchange::FJson::parse(FJsonDoc{{"fields", std::vector<std::string>(Columns, "note")}, {"format", Format}}.dump());
				const Core::FWorkMeasure Measure;
				Core::FModelClass const* const Trip = Own->ModelRegistry->Get(Core::FindPermanentName("t.trip"));
				const Server::Exchange::FJson Out = Server::Exchange::Export(Own, Trip, Env["t.trip"].Browse(Of), In);
				return Out.at("rows").get<int64_t>();
			};
			Core::GMemoryLimit = size_t{9} << 20U;
			CHECK_EQ(Written(Ids, 10, "xlsx"), 40); // 12 MB of cells, packed as they come, out of 1.2 MB of records
			CHECK_ERROR("9 MB of memory", Written(Ids, 10, "csv"));
			CHECK_ERROR("9 MB of memory", Written({Ids.at(0)}, 400, "xlsx"));
			Core::GMemoryLimit = 0;
		});

		Run("export: a file that is answered is counted as the text it is sent as, there twice", []
		{
			const Core::FWorkMeasure Measure;
			const std::string Bytes(3000, 'b');
			const Server::Exchange::FJson Out = Server::Exchange::FileJson("a.pdf", Bytes);
			CHECK_EQ(Out["data"].get_ref<const std::string&>().size(), size_t{4000});
			CHECK(Core::FWorkMeasure::Answer() >= 8000 && Core::FWorkMeasure::Answer() < 8100);
		});
	}

	void ServerExchangeTestsEach()
	{
		SheetTests();
		LongFileTests();
		ExportTests();
		ExportLaterTests();
		WordTests();
		ImportTests();
		ImportsAtOnceTests();
		NoFaultTests();
		MemoryTests();
		FileTests();
	}
} // namespace

extern const FArea ServerExchangeTests;
constinit const FArea ServerExchangeTests("export and import", {&AppTexchange}, ServerExchangeTestsEach);
