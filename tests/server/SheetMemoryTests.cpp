// Files written row after row and workbooks that are read (exchange/Sheets.h): what they hold meanwhile is counted before it
// is taken, and is let go of.
#include "Harness.h"
#include "Strata/Sdk.h"
#include "basics/MemoryByName.h"
#include "basics/MemoryLimits.h"
#include "exchange/Sheets.h"
#include "worlds/OfTest.h"
#include "worlds/SheetFiles.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <basics/WorkMeasure.h>
#include <basics/XmlMemory.h>
#include <miniz.h>
#include <pugixml.hpp>

using namespace Strata;
using Core::FWorkMeasure;
namespace Sheets = Core::Sheets;

using FWriter = std::unique_ptr<Sheets::ISheetWriter>;

constexpr size_t Megabyte = size_t{1} << 20U;

namespace
{
	// The most that was counted at once while a file of these rows was written, each with the next so many letters of the text.
	size_t MostHeld(Sheets::ISheetWriter& Writer, size_t Rows, std::string_view Text, size_t Letters)
	{
		size_t Most = 0;
		for (size_t Row = 0; Row < Rows; ++Row)
		{
			Writer.Add({{.Text = std::string(Text.substr(Row * Letters % Text.size(), Letters))}, {.Text = std::to_string(Row), .Kind = Sheets::FCell::EKind::Number}});
			Most = std::max(Most, FWorkMeasure::Answer());
		}
		return Most;
	}
} // namespace

// ---- what the XML reader takes, beside what was counted for it ----

namespace
{
	constinit TOfTest<std::map<void*, size_t>> GTakenAt;
	size_t GTaken = 0, GMostTaken = 0, GMostUncounted = 0;

	void* TakeForXml(size_t Size)
	{
		GTaken += Size;
		GMostTaken = std::max(GMostTaken, GTaken);
		GMostUncounted = std::max(GMostUncounted, GTaken - std::min(GTaken, FWorkMeasure::Answer()));
		void* const Out = NewBytes(Size);
		(*GTakenAt)[Out] = Size;
		return Out;
	}
	void LetGoForXml(void* Taken)
	{
		GTaken -= (*GTakenAt)[Taken];
		GTakenAt->erase(Taken);
		DeleteBytes(Taken);
	}

	// A workbook whose one sheet, or whose texts, are this.
	std::string WorkbookOf(const std::string& Sheet, const std::string& Texts = "<sst/>", const std::string& Relations = "", const std::string& Attributes = "")
	{
		mz_zip_archive Zip{};
		mz_zip_writer_init_heap(&Zip, 0, 0);
		for (const auto& [Name, Text] : std::initializer_list<std::pair<const char*, std::string>>{{"xl/workbook.xml", "<workbook><sheets><sheet name='One' r:id='a' " + Attributes + "/></sheets></workbook>"},
		                                                                                           {"xl/_rels/workbook.xml.rels", "<Relationships><Relationship Id='a' Type='t/worksheet' Target='s.xml'/><Relationship Id='b' Type='t/sharedStrings' Target='t.xml'/>" + Relations + "</Relationships>"},
		                                                                                           {"xl/t.xml", Texts},
		                                                                                           {"xl/s.xml", Sheet}})
		{
			mz_zip_writer_add_mem(&Zip, Name, Text.data(), Text.size(), MZ_BEST_SPEED);
		}
		void* Data = nullptr;
		size_t Size = 0;
		mz_zip_writer_finalize_heap_archive(&Zip, &Data, &Size);
		std::string Out(static_cast<const char*>(Data), Size);
		mz_free(Data);
		mz_zip_writer_end(&Zip);
		return Out;
	}

	std::string Repeated(std::string_view Text, size_t Count)
	{
		std::string Out;
		for (size_t At = 0; At < Count; ++At)
		{
			Out += Text;
		}
		return Out;
	}

	// What is still counted once a workbook has been read and let go of; none where a part of it is no XML.
	std::optional<size_t> LeftBy(const std::string& Workbook)
	{
		try
		{
			Sheets::Read(Workbook);
			return FWorkMeasure::Answer();
		}
		catch (const FError&)
		{
			return std::nullopt;
		}
	}

	void ServerSheetMemoryTestsEach()
	{
		Run("sheet memory: what reading a workbook's parts takes is never more than was counted, whatever stands in them", []
		{
			pugi::set_memory_management_functions(TakeForXml, LetGoForXml);
			constexpr size_t Often = 20000;
			const std::string Latin = "<?xml version='1.0' encoding='ISO-8859-1'?>";
			for (const std::string& Part : {Repeated("<a/>x", Often), Repeated("<a>></a>", Often), Repeated("<a>x></a>", Often), "<!--" + Repeated("</", Often) + "-->" + Repeated("<a>></a>", Often), Repeated("<a><![CDATA[x]]>></a>", Often),
			                                Repeated("<a b='<'>></a>", Often), Repeated("<a b=''/>", Often), "<a " + Repeated("b='' ", Often) + "/>", Repeated("<a>", 50), Repeated("<c r='A1'><v>1</v></c>", Often)})
			{
				for (const std::string& Whole : {"<x>" + Part + "</x>", std::string(Latin).append("<x>").append(Part).append(Repeated("\xE9", Often)).append("</x>")})
				{
					for (const bool bTexts : {false, true})
					{
						GMostTaken = GMostUncounted = 0;
						const FWorkMeasure Measure;
						const std::string Bytes = bTexts ? WorkbookOf("<worksheet/>", Whole) : WorkbookOf(Whole);
						if (const std::optional<size_t> Left = LeftBy(Bytes))
						{
							CHECK_EQ(*Left < 300 ? "" : Part.substr(0, 30) + " leaves " + std::to_string(*Left), std::string());
						}
						CHECK_EQ(GMostUncounted == 0 ? "" : Part.substr(0, 30) + " takes " + std::to_string(GMostUncounted) + " of " + std::to_string(GMostTaken) + " more than counted", std::string());
						CHECK_EQ(GTaken, size_t{0});
					}
				}
			}
		});

		Run("sheet memory: XML that is read is counted by its elements, its texts and its attributes", []
		{
			constexpr size_t OfNode = 64;
			constexpr size_t OfAttribute = 40; // as pugixml has them where an address is eight bytes
			const size_t Nothing = Core::BytesOfReadXml("");
			CHECK_EQ(Nothing, size_t(64) * 1024);
			const auto Of = [&](std::string_view Text) noexcept
			{ return Core::BytesOfReadXml(Text) - Nothing - (2 * Text.size()); };
			CHECK_EQ(Of("words"), size_t(0));
			CHECK_EQ(Of("<a></a>"), 2 * OfNode); // a text may stand before the first
			CHECK_EQ(Of("<a><b/></a>"), 3 * OfNode);
			CHECK_EQ(Of("<a>x</a>"), 3 * OfNode);
			CHECK_EQ(Of("<a>></a>"), 3 * OfNode);
			CHECK_EQ(Of("<a b='' c='='/>"), (2 * OfNode) + (3 * OfAttribute)); // one more in a value is one too many
		});

		Run("sheet memory: a workbook's lists are counted, however little stands in them", []
		{
			const auto IsRefused = [](const std::string& Bytes)
			{
				const FWorkMeasure Measure;
				CHECK_ERROR("of memory", Sheets::Read(Bytes));
			};
			Core::GMemoryLimit = 0;
			const std::string Texts = WorkbookOf("<worksheet/>", "<sst>" + Repeated("<a/>", 50000) + "</sst>");
			const std::string Rows = WorkbookOf("<worksheet><sheetData><row r='100000'><c><v>1</v></c></row></sheetData></worksheet>");
			Core::GMemoryLimit = 6 * Megabyte; // 50,000 texts are 3.2 MB of elements and 4.8 MB in the list
			IsRefused(Texts);
			IsRefused(Rows); // 100,000 rows that are not there but one
			Core::GMemoryLimit = 0;
			const FWorkMeasure Measure;
			CHECK_EQ(Sheets::Read(Rows).Rows.size(), size_t{100000});
			CHECK(FWorkMeasure::Answer() >= 100000 * (sizeof(std::vector<std::string>) + sizeof(std::vector<bool>)) && FWorkMeasure::Answer() < 16 * Megabyte);
		});

		Run("sheet memory: each part of a workbook is counted while it is unpacked, and what is kept of it after", []
		{
			const auto Reads = [](const std::string& Bytes, size_t Megabytes)
			{
				const FWorkMeasure Measure;
				Core::GMemoryLimit = Megabytes * Megabyte;
				Sheets::Read(Bytes);
				Core::GMemoryLimit = 0;
				return FWorkMeasure::Answer();
			};
			const std::string Long(2 * Megabyte, 'n');
			const std::string Sheet = "<worksheet><a>" + Long + "</a></worksheet>";
			const std::string One = WorkbookOf(Sheet);
			CHECK_ERROR("more than 5 MB of memory", Reads(One, 5)); // as it is unpacked, and twice as it is read
			CHECK(Reads(One, 7) < 1000);
			const std::string Both = WorkbookOf(Sheet, "<sst><si><t>" + Long + "</t></si></sst>");
			CHECK_ERROR("more than 7 MB of memory", Reads(Both, 7)); // the shared text is there meanwhile
			CHECK(Reads(Both, 9) < 1000);
			CHECK(Reads(WorkbookOf("<worksheet><sheetData><row><c t='inlineStr'><is><t>" + Long + "</t></is></c></row></sheetData></worksheet>"), 0) >= Long.size());
			CHECK(Reads(WorkbookOf("<worksheet/>", "<sst/>", "", Repeated("/><sheet name=''", 10000)), 0) >= 10000 * sizeof(std::string));
			std::string Relations;
			for (int Id = 0; Id < 50000; ++Id)
			{
				Relations += "<a Id='" + std::to_string(Id) + "'/>";
			}
			const std::string Many = WorkbookOf("<worksheet/>", "<sst/>", Relations);
			CHECK_ERROR("more than 10 MB of memory", Reads(Many, 10)); // 7 MB of elements, and 6 MB in the list
			CHECK(Reads(Many, 16) < 1000);
		});

		Run("sheet memory: a long text named by many cells is counted for each of them", []
		{
			const std::string Bytes = WorkbookOf("<worksheet><sheetData><row>" + Repeated("<c t='s'><v>0</v></c>", 50) + "<c t='s'><v>1</v></c></row></sheetData></worksheet>", "<sst><si><t>" + std::string(100000, 'n') + "</t></si></sst>");
			{
				const FWorkMeasure Measure;
				const std::vector<std::vector<std::string>> Rows = Sheets::Read(Bytes).Rows;
				CHECK(Rows.size() == 1 && Rows.at(0) == std::vector<std::string>(50, std::string(100000, 'n'))); // the second text is not there
				CHECK(FWorkMeasure::Answer() >= size_t{50} * 100000 && FWorkMeasure::Answer() < size_t{51} * 100000);
			}
			const FWorkMeasure Measure;
			Core::GMemoryLimit = 3 * Megabyte;
			CHECK_ERROR("more than 3 MB of memory", Sheets::Read(Bytes));
			Core::GMemoryLimit = 0;
		});

		// Copied for each of the others, the long name would be 3 TB on the way: this test would not end.
		Run("sheet memory: a long name in a workbook is looked at once, however much stands beside it", []
		{
			const std::string Long = Repeated(std::string(1000, 'n'), 10000);
			const std::string Bytes = WorkbookOf("<worksheet><sheetData><row><c><v>1</v></c></row></sheetData></worksheet>", "<sst/>",
			                                     "<Relationship Id='c' Type='t/styles' Target='" + Long + "'/>" + Repeated("<a/>", 300000), Repeated("b='' ", 300000));
			CHECK_EQ(Sheets::Read(Bytes).Rows, (std::vector<std::vector<std::string>>{{"1"}}));
			const std::string Other = WorkbookOf("<worksheet/>", "<sst/>", "", "b:id='" + Long + "' " + Repeated("b='' ", 300000));
			CHECK_ERROR("There is no sheet ''", Sheets::Read(Other)); // the last one said counts, and leads nowhere
		});

		Run("sheet memory: a CSV file in letters of another kind is counted for what turning them takes", []
		{
			std::string Wide = "\xFF\xFE";
			for (int Letter = 0; Letter < 1000000; ++Letter)
			{
				Wide += std::string("n\0", 2);
			}
			const std::string Latin = std::string(1999999, 'n') + "\xE9";
			Core::GMemoryLimit = 9 * Megabyte;
			{
				const FWorkMeasure Measure;
				CHECK_EQ(Sheets::Read(std::string(2000000, 'n')).Rows.at(0).at(0).size(), size_t(2000000)); // once as it came and once in its row
				CHECK(FWorkMeasure::Answer() < 3000000);
			}
			for (const std::string& Bytes : {Wide, Latin})
			{
				const FWorkMeasure Measure;
				CHECK_ERROR("more than 9 MB of memory", Sheets::Read(Bytes));
				CHECK_EQ(FWorkMeasure::Answer(), size_t(0));
			}
			Core::GMemoryLimit = 0;
			CHECK_EQ(Sheets::Read(Latin).Rows.at(0).at(0).size(), size_t(2000001));
			CHECK_EQ(Sheets::Read(Wide).Rows.at(0).at(0).size(), size_t(1000000));
		});

		Run("sheet memory: a workbook is packed as it goes, and its rows are not held", []
		{
			const FWorkMeasure Measure;
			const FWriter Writer = Sheets::WriteXlsx("Long", 3000);
			// Six letters of the file for each of the text: 48 MB in all, which pack to next to nothing.
			const size_t Most = MostHeld(*Writer, 3000, std::string(2700, '"'), 2700);
			CHECK(Most > size_t{100} * 2700 && Most < 2 * Megabyte);
			const std::string File = Writer->Finish();
			CHECK(File.size() < sizeof(tdefl_compressor) / 2 && FWorkMeasure::Answer() < sizeof(tdefl_compressor)); // what packs it is gone
			const std::vector<std::vector<std::string>> Rows = Sheets::Read(File).Rows;
			CHECK(Rows.size() == 3000 && Rows.at(2999) == (std::vector<std::string>{std::string(2700, '"'), "2999"}));
		});

		Run("sheet memory: what a file has become is counted before there is more of it", []
		{
			std::string Mixed; // hardly packs
			for (uint32_t At = 0, Number = 1; At < 4000000; ++At, Number = (Number * 1664525) + 1013904223)
			{
				Mixed += NumberAs<char>(' ' + ((Number >> 24U) % 95));
			}
			for (const bool bWorkbook : {true, false})
			{
				const FWorkMeasure Measure;
				const auto NewWriter = [&]
				{ return bWorkbook ? Sheets::WriteXlsx("Mixed", 200) : Sheets::WriteCsv(); };
				{
					const FWriter Writer = NewWriter();
					const size_t Most = MostHeld(*Writer, 200, Mixed, 20000);
					CHECK(Most >= 2 * Megabyte);
					const std::string File = Writer->Finish();
					CHECK(File.size() > 2 * Megabyte && FWorkMeasure::Answer() >= File.size());
					CHECK(Most < (2 * File.size()) + Megabyte); // what it was moved from is let go of
				}
				if (bWorkbook)
				{ // its largest part is there beside the whole while that is put together
					FWorkMeasure::AnswerIs(0);
					const FWriter Writer = NewWriter();
					MostHeld(*Writer, 200, Mixed, 20000);
					Core::GMemoryLimit = FWorkMeasure::Answer() + (2 * Megabyte);
					CHECK_ERROR("of memory", (void)Writer->Finish());
					Core::GMemoryLimit = 0;
				}
				FWorkMeasure::AnswerIs(0);
				Core::GMemoryLimit = 3 * Megabyte;
				const FWriter Writer = NewWriter();
				CHECK_ERROR("more than 3 MB of memory", MostHeld(*Writer, 200, Mixed, 20000), (void)Writer->Finish());
				Core::GMemoryLimit = 0;
			}
		});

		Run("sheet memory: the first rows of a workbook are counted while they wait for each other", []
		{
			const FWorkMeasure Measure;
			const FWriter Writer = Sheets::WriteXlsx("Wide", 101);
			const std::string Long(8000, 'x'); // so long that a hundred rows wait, and not a megabyte sooner
			CHECK(MostHeld(*Writer, 99, Long, Long.size()) > 99 * Long.size());
			const size_t After = MostHeld(*Writer, 1, "x", 1);
			CHECK(After < Megabyte && After >= sizeof(tdefl_compressor)); // the hundredth lets them go, and what packs is there from now on
			Core::GMemoryLimit = Megabyte / 2;
			const FWriter Other = Sheets::WriteXlsx("Wide", 101);
			CHECK_ERROR("MB of memory", MostHeld(*Other, 99, Long, Long.size()));
			Core::GMemoryLimit = 0;
		});

		Run("sheet memory: a CSV text in quotation marks has each of its own twice", []
		{
			CHECK_EQ(Sheets::ToCsv({{{"a\"b\"\"c"}, {"\"=1"}, {"=a;"}, {"plain"}}, {}}), std::string("\xEF\xBB\xBF\"a\"\"b\"\"\"\"c\",\"\"\"=1\",\"'=a;\",plain\r\n\r\n"));
		});
	}
} // namespace

extern const FArea ServerSheetMemoryTests;
constinit const FArea ServerSheetMemoryTests("sheet memory", {}, ServerSheetMemoryTestsEach);
