// What reading a file into rows and making one of rows may take, and who may have it done (500); how many columns an export
// has at the most, and what a change of the apps is let off (745).
#include "basics/Crypto.h"
#include "Harness.h"
#include "Strata/Server.h"
#include "basics/FairTurns.h"
#include "basics/MemoryLimits.h"
#include "basics/WorkMeasure.h"
#include "exchange/Exchange.h"
#include "exchange/Sheets.h"
#include "mounting/Runtime.h"
#include "server/Gate.h"
#include "server/ServerSheets.h"
#include "worlds/LoginWorld.h"
#include "worlds/SharePatience.h"
#include "worlds/SheetFiles.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;
namespace Sheets = Core::Sheets;

namespace
{
	constexpr size_t Megabyte = size_t{1} << 20U;

	// How many bytes one piece of work may hold, for as long as this lives.
	struct FMemoryBound
	{
		explicit FMemoryBound(size_t Bytes) noexcept
		{
			Core::GMemoryLimit = Bytes;
		}
		~FMemoryBound()
		{
			Core::GMemoryLimit = 0;
		}
		FMemoryBound(const FMemoryBound&) = delete;
		FMemoryBound& operator=(const FMemoryBound&) = delete;
		FMemoryBound(FMemoryBound&&) = delete;
		FMemoryBound& operator=(FMemoryBound&&) = delete;
	};

	std::string Base64(const std::string& Bytes)
	{
		return Core::Crypto::ToBase64(Bytes, Core::Crypto::EBase64::Standard);
	}
	FRemote ReadAs(const Server::FHeaders& Who, const std::string& Bytes)
	{
		return AskAs(Who, "POST", "/api/sheets/read", {{"data", Base64(Bytes)}});
	}
	FRemote WriteAs(const Server::FHeaders& Who)
	{
		return AskAs(Who, "POST", "/api/sheets/write", {{"name", "Pivot"}, {"rows", FJsonDoc::array({FJsonDoc::array({"a", 1})})}});
	}
	// So many rows of a hundred numbers each.
	std::vector<Sheets::FRow> NumberRows(size_t Rows)
	{
		return std::vector<Sheets::FRow>(Rows, Sheets::FRow(100, Sheets::FCell{.Text = "1", .Kind = Sheets::FCell::EKind::Number}));
	}
	// What the work of reading this counted as its answer.
	size_t CountedReading(const std::string& Bytes)
	{
		const Core::FWorkMeasure Measure;
		Sheets::Read(Bytes);
		return Core::FWorkMeasure::Answer();
	}

	void ReadingTests()
	{
		Run("sheet limits: a file is read into rows for whoever may import, and for nobody else; anybody has a file made of what they see", []
		{
			const FLoginWorld World;
			FLoginWorld::GiveImportRole(World.Sal);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			CHECK_EQ(ReadAs(Sal, "a,b").Status, 200);
			const FRemote Refused = ReadAs(Nia, "a,b");
			const FRemote Damaged = AskAs(Nia, "POST", "/api/sheets/read", {{"data", "?"}});
			CHECK(Refused.Status == 403 && Has(Refused.Error(), "You may not import records"));
			CHECK_EQ(Damaged.Body, Refused.Body); // before the file is looked at
			CHECK_EQ(AskAs({}, "POST", "/api/sheets/read", {{"data", "YSxi"}}).Status, 401);
			CHECK_EQ(WriteAs(Nia).Status, 200);
		});

		Run("sheet limits: one file is read at a time; who comes meanwhile waits with nothing open, or is told to come again", []
		{
			const FLoginWorld World;
			FLoginWorld::GiveImportRole(World.Sal);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			Core::FFairTurns& Turns = Server::SheetTurns();
			Turns.TakeAnyway(World.Nia);
			{
				const FSharePatience Short(20);
				const FRemote Busy = ReadAs(Sal, "a,b");
				CHECK(Busy.Status == 503 && Has(Busy.Error(), "other files are being read already"));
				CHECK_EQ(WriteAs(Sal).Status, 200);
			}
			const FSharePatience Patient(36'000'000);
			std::atomic<int> Status{0};
			std::thread Next([&]
			{ Status = ReadAs(Sal, "a,b").Status; });
			CHECK(Becomes([&]
			{ return Turns.Waiting() == 1; }));
			CHECK_EQ(Core::TheRuntime().OwningDatabase().Connections.TurnsHeld(), 0);
			CHECK_EQ(Status.load(), 0);
			Turns.Leave(World.Nia);
			Next.join();
			CHECK_EQ(Status.load(), 200);
			CHECK_EQ(Turns.Held(), 0);
		});

		Run("sheet limits: what reading a file makes is counted, and refused before it is made when it is more than a request may hold", []
		{
			constexpr size_t Cells = 100'000;
			const std::string Workbook = Sheets::ToXlsx("", NumberRows(Cells / 100));
			const std::string Csv = Sheets::ToCsv(NumberRows(Cells / 100));
			for (const std::string& Bytes : {Workbook, Csv})
			{ // the parts of a workbook, once they are read, count no more
				const size_t Counted = CountedReading(Bytes);
				CHECK(Counted >= Sheets::BytesOfCells(Cells) && Counted < Sheets::BytesOfCells(Cells) * 3 / 2);
			}
			std::vector<Sheets::FRow> Far(100'000); // rows with nothing in them take their place too, up to the last one that has something
			Far.back() = {Sheets::FCell{.Text = "x"}};
			CHECK(CountedReading(Sheets::ToXlsx("", Far)) >= Far.size() * sizeof(std::vector<std::string>));
			CHECK(CountedReading(Sheets::ToXlsx("", {Sheets::FRow(100, Sheets::FCell{std::string(30'000, 'x')})})) >= size_t{100} * 30'000);
			const FMemoryBound Bound(Sheets::BytesOfCells(Cells) * 3 / 2);
			const Core::FWorkMeasure Measure;
			CHECK_ERROR("MB of memory", Sheets::Read(Workbook)); // its cells alone would fit, the parts it is made of do not
			const std::string Longer = Sheets::ToCsv(NumberRows(Cells / 50));
			Core::FWorkMeasure::AnswerIs(0);
			CHECK_ERROR("MB of memory", Sheets::Read(Longer));
		});
	}

	void WritingTests()
	{
		Run("sheet limits: a file is made of so many values at the most, and what it takes is counted", []
		{
			using FJsonLists = Server::Exchange::FJson;
			FJsonLists Many = FJsonLists::array();
			for (int Row = 0; Row < 2; ++Row)
			{
				Many.push_back(FJsonLists(FJsonLists::array_t((Sheets::MostWritten / 2) + 1, FJsonLists(0))));
			}
			FJsonLists In = FJsonLists::object();
			In["rows"] = std::move(Many);
			CHECK_ERROR("more than 10485760 values", Server::Exchange::MakeFile(In));

			FJsonLists Few = FJsonLists::array();
			Few.push_back(FJsonLists(FJsonLists::array_t(100'000, FJsonLists("text"))));
			In["rows"] = std::move(Few);
			In["format"] = "csv";
			const FMemoryBound Bound(2 * Megabyte);
			const Core::FWorkMeasure Measure;
			CHECK_ERROR("MB of memory", Server::Exchange::MakeFile(In));
		});

		Run("sheet limits: an export has as many columns as a sheet holds, whatever the format; one more is refused before anything is read", []
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const auto Export = [&](size_t Columns, const char* Format)
			{ return On(Admin, "sale.order", "export", {{"ids", {World.Own}}, {"fields", std::vector<std::string>(Columns, "name")}, {"format", Format}}); };
			CHECK_EQ(Export(Sheets::MostColumns, "csv").Status, 200);
			for (const char* Format : {"csv", "xlsx"})
			{
				const FRemote Refused = Export(Sheets::MostColumns + 1, Format);
				CHECK(Refused.Status == 400 && Has(Refused.Error(), "16384 fields at the most"));
			}
		});
	}

	void ServerSheetLimitTestsEach()
	{
		ReadingTests();
		WritingTests();
		Run("request time: a change of the apps is not broken off by the limit on a request, however long it waited for the others", []
		{
			const FLoginWorld World(true, {"sale"});
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			std::atomic<int> Installed{0};
			std::thread Change;
			{
				const Server::FInside Inside(Server::Gate()); // a request under way, which the change waits for
				Core::GWholeRequestSeconds = 5;
				Change = std::thread([&]
				{ Installed = AskAs(Root, "POST", "/api/apps/thide/install", FJsonDoc::object()).Status; });
				CHECK(Becomes([]
				{ return Server::IsChangeWaiting(); }));
				std::this_thread::sleep_for(std::chrono::milliseconds(5100)); // until the limit is behind it
			}
			Change.join();
			Core::GWholeRequestSeconds = 0;
			CHECK_EQ(Installed.load(), 200);
		});
	}
} // namespace

extern const FArea ServerSheetLimitTests;
constinit const FArea ServerSheetLimitTests("sheet limits", {}, ServerSheetLimitTestsEach);
