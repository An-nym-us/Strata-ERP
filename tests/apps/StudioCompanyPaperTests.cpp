// Studio: arranging the paper of a company (apps/studio, CompanyPaper.h). What publishing it writes into the company and what it never
// touches, what cannot stand on paper, somebody who changes the company on its own form meanwhile, and whose paper one may arrange.
#include "StudioWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StudioTests;

namespace
{
	// A company whose paper `Admin` and `Ada` may arrange.
	struct FCompanyPaperWorld : FStudioWorld
	{
		FCompanyPaperWorld() noexcept(false) = default;
		FCompanyPaperWorld(const FCompanyPaperWorld&) = delete;
		FCompanyPaperWorld& operator=(const FCompanyPaperWorld&) = delete;
		FCompanyPaperWorld(FCompanyPaperWorld&&) = delete;
		FCompanyPaperWorld& operator=(FCompanyPaperWorld&&) = delete;
		~FCompanyPaperWorld() = default;

		static FRemote Call(const Server::FHeaders& Who, const std::string& Method, const FJsonDoc& Arguments)
		{
			return On(Who, "studio.paper", "call/" + Method, FJsonDoc{{"args", Arguments}});
		}
		// What there is to work on, for this person.
		[[nodiscard]] FJsonDoc Work(const Server::FHeaders& Who) const
		{
			const FRemote Got = Call(Who, "work_on", FJsonDoc::array({Company}));
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? FJsonDoc::parse(Got.Body["result"].get<std::string>()) : FJsonDoc::object();
		}
		// Keeps a draft of the paper as it is now with these members said otherwise, JSON: why not, "" where it is kept. `Based`: on which
		// version.
		[[nodiscard]] std::string KeepWith(const std::string& Others, int64_t Based = 1) const
		{
			const FJsonDoc Now = Work(Admin);
			const FJsonDoc Mark = Now.at("draft").is_null() ? Now.at("state") : Now.at("draft").at("mark");
			FJsonDoc Paper = Now.at("content");
			Paper.update(FJsonDoc::parse(Others));
			return Call(Admin, "keep_draft", FJsonDoc::array({Company, Paper.dump(), Based, Mark})).Error();
		}
		[[nodiscard]] FRemote PublishPaper(int64_t Based) const
		{
			return Call(Admin, "publish", FJsonDoc::array({Company, "", Based}));
		}
		// What the company says itself, by its fields: "#1f4e79, sans".
		[[nodiscard]] std::string Says(const FStrings& Fields) const
		{
			std::string Out;
			AsSystem([&](const FEnv& Env)
			{
				const FRecordset Found = Env["res.company"].Browse({Company});
				for (const std::string& Field : Fields)
				{
					Out += (Out.empty() ? "" : ", ") + std::string(Found.Get(Field).AsStr());
				}
			});
			return Out;
		}
		// Somebody changes the company on its own form.
		void ChangeCompany(const char* Field, const char* Value) const
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.company"].Browse({Company}), Env.Vals({{Field, Value}}));
				Env.Commit();
			});
		}
	};

	void PublishedTests()
	{
		Run("studio company paper: what is published stands in the company, with two lines under its name, and nothing else of it changes", []
		{
			const FCompanyPaperWorld World;
			const FStrings Looks{"primary_color", "secondary_color", "report_look"};
			const std::string Before = World.Says(Looks), Name = World.Says({"name"});
			CHECK_EQ(World.Work(World.Admin).at("published"), 1); // as it is when somebody looks first
			CHECK_EQ(World.KeepWith(R"({"primary": "#aa0000", "look": "bold", "tagline": "One\nTwo"})"), std::string());
			CHECK_EQ(World.Says(Looks), Before); // a draft is on nobody's paper
			CHECK_EQ(World.PublishPaper(1).Body["result"], 2);
			CHECK_EQ(World.Says(Looks), std::string("#aa0000, #6b788c, bold"));
			CHECK_EQ(World.Says({"report_header", "name"}), "One\nTwo, " + Name);
			CHECK_EQ(World.Work(World.Ada).at("published"), 2); // what was published is not taken for a change from outside
			CHECK_EQ(World.KeepWith(R"({"format": "custom", "width": 100, "height": 150.5, "tagline": ""})", 2), std::string());
			CHECK_EQ(World.PublishPaper(2).Body["result"], 3);
			CHECK_EQ(World.Says({"report_header"}), std::string());
			const FJsonDoc Now = World.Work(World.Ada);
			CHECK_EQ(Now.at("published"), 3);
			CHECK_EQ(Now.at("content").at("height"), 150.5);
		});

		Run("studio company paper: what cannot stand on paper is refused, and what the company has already is let be", []
		{
			const FCompanyPaperWorld World;
			const std::string Color = "A colour is written like #1f4e79.";
			const std::string Side = "Paper is 50 to 1200 millimetres wide and high, with one digit after the point.";
			const std::string Unread = "This arrangement cannot be read.";
			const std::vector<std::pair<std::string, std::string>> Refused{
				{R"({"primary": "red"})", Color},
				{R"({"secondary": "#12345"})", Color},
				{R"({"format": "custom", "width": 49.9, "height": 100})", Side},
				{R"({"format": "custom", "width": 100.25, "height": 100})", Side},
				{R"({"format": "custom", "width": 100})", Unread},
				{R"({"width": 100})", Unread},
				{R"({"logo": "x"})", Unread},
				{R"({"look": 1})", Unread},
			};
			for (const auto& [Said, Why] : Refused)
			{
				CHECK_EQ(Said + World.KeepWith(Said), Said + Why);
			}
			CHECK(!World.KeepWith(R"({"look": "golden"})").empty()); // the company itself knows which there are
			CHECK(Has(World.KeepWith(R"({"tagline": "1\n2\n3"})"), "room for two lines"));
			CHECK(Has(World.KeepWith(R"({"footer": ")" + std::string(501, 'x') + "\"}"), "room for two lines"));
			World.ChangeCompany("primary_color", "red");
			CHECK_EQ(World.KeepWith(R"({"font": "serif"})", 2), std::string());
		});
	}

	void OutsideTests()
	{
		Run("studio company paper: who changed the company on its own form meanwhile is not written over, and the draft is kept", []
		{
			const FCompanyPaperWorld World;
			CHECK_EQ(World.KeepWith(R"({"primary": "#aa0000"})"), std::string());
			World.ChangeCompany("secondary_color", "#00aa00");
			CHECK(Has(World.PublishPaper(1).Error(), "published a newer version while you were working"));
			CHECK_EQ(World.Says({"primary_color", "secondary_color"}), std::string("#1f4e79, #00aa00"));
			const FJsonDoc Now = World.Work(World.Admin);
			CHECK_EQ(Now.at("published"), 2);
			CHECK_EQ(Now.at("history").at(0).at("note"), "Changed in the company's settings");
			CHECK_EQ(Now.at("draft").at("content").at("primary"), "#aa0000");
		});

		Run("studio company paper: one arranges that of one's own companies, and others are not there", []
		{
			const FCompanyPaperWorld World;
			st_id Role = 0;
			AsSystem([&](const FEnv& Env)
			{ Role = Env.Ref("sale.group_sale_manager").Id(); });
			const st_id West = MakeWest("sal", Role);
			for (const st_id Other : {West, st_id{999999}})
			{
				const FRemote Got = FCompanyPaperWorld::Call(World.Ada, "work_on", FJsonDoc::array({Other}));
				CHECK_EQ(std::to_string(Got.Status) + Got.Error(), std::string("404This company is not there."));
			}
			CHECK_EQ(FCompanyPaperWorld::Call(World.Seller, "work_on", FJsonDoc::array({World.Company})).Status, 404); // no such model is there for who does not look after the settings
			CHECK_EQ(World.KeepWith(R"({"font": "serif"})"), std::string());
			const auto Seen = [](const Server::FHeaders& Who)
			{
				const FRemote Got = On(Who, "studio.paper", "count", FJsonDoc{{"domain", FJsonDoc::array()}});
				return Got.Body.value("count", -1);
			};
			CHECK_EQ(Seen(World.Admin), 2); // the version there is, and one's own draft
			CHECK_EQ(Seen(World.Ada), 1);
		});
	}

	void AppsStudioCompanyPaperTestsEach()
	{
		PublishedTests();
		OutsideTests();
	}
} // namespace

extern const FArea AppsStudioCompanyPaperTests;
constinit const FArea AppsStudioCompanyPaperTests("studio company paper", {}, AppsStudioCompanyPaperTestsEach);
