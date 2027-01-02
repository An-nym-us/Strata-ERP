// What people are told of something that a later version of Strata no longer has: whoever's program asks for it, whoever runs the
// server, and whoever has an app that builds on it. The list itself is empty until something is on its way out: these tests add to it.
#include "basics/Version.h"
#include "Harness.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "server/ServerSettings.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{

	// What the answer to a request warns of, a line each.
	std::string WarnedOf(const Server::FHeaders& Who, const char* Method, const std::string& Path, const FJsonDoc& Body = nullptr)
	{
		const Server::FReply Reply = Server::Handle(Method, Path, Body.is_null() ? std::string() : Body.dump(), Who);
		std::string Out;
		for (const auto& [Name, Value] : Reply.Headers)
		{
			Out += Name == "Warning" ? Value + "\n" : "";
		}
		return Out;
	}
	std::string Line(const std::string& Text)
	{
		return "299 strata \"" + Text + "\"\n";
	}

	void ServerDeprecatedTestsEach()
	{
		Run("deprecated: nothing is warned of while nothing is on its way out, and only what is named exactly", []
		{
			CHECK(Core::DeprecationOf("field", "sale.order.name").empty());
			Core::Deprecations().push_back({.What = "field sale.order.name", .Instead = "use sale.order.number", .Goes = "2.0.0"});
			CHECK_EQ(Core::DeprecationOf("field", "sale.order.name"), std::string("field sale.order.name is deprecated and goes in Strata 2.0.0: use sale.order.number"));
			for (const auto& [Kind, Name] : std::vector<std::pair<const char*, const char*>>{{"method", "sale.order.name"}, {"field", "sale.order.names"}, {"field", "order.name"}, {"field", ""}, {"fiel", "d sale.order.name"}, {"field ", "ale.order.name"}})
			{
				CHECK(Core::DeprecationOf(Kind, Name).empty());
			}
		});
		Run("deprecated: an answer warns whoever asks for a field, a method, a model or an address, and the operator reads of each once", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FJsonDoc Read{{"ids", {World.Own}}, {"fields", {"name"}}};
			const FJsonDoc Call{{"ids", {World.Partner}}, {"args", FJsonDoc::array()}};
			CHECK_EQ(WarnedOf(Sal, "POST", "/api/models/sale.order/read", Read), std::string());
			Core::Deprecations() = {{.What = "field sale.order.name", .Instead = "use sale.order.number", .Goes = "2.0.0"}, {.What = "method res.partner.greeting", .Instead = "use res.partner.display_name", .Goes = "2.0.0"}, {.What = "model sale.order.line", .Instead = "use sale.order", .Goes = "3.0.0"}, {.What = "route /api/models/<model>/count", .Instead = "use search", .Goes = "2.0.0"}, {.What = "route /api/certificate", .Instead = "use the program", .Goes = "2.0.0"}};
			const std::string Name = Core::DeprecationOf("field", "sale.order.name");
			const std::string Greeting = Core::DeprecationOf("method", "res.partner.greeting");
			const std::string Lines = Core::DeprecationOf("model", "sale.order.line");
			const std::string Count = Core::DeprecationOf("route", "/api/models/<model>/count");
			CHECK_EQ(WarnedOf(Sal, "POST", "/api/models/sale.order/read", Read), Line(Name));
			CHECK_EQ(WarnedOf(Sal, "POST", "/api/models/sale.order/read", FJsonDoc{{"ids", {World.Own}}, {"fields", {"partner_id"}}}), std::string()); // what the request before used is not said again
			CHECK_EQ(WarnedOf(Sal, "POST", "/api/models/sale.order/search", FJsonDoc{{"domain", {{"name", "!=", "x"}}}, {"order", "name"}}), Line(Name));
			CHECK_EQ(WarnedOf(Sal, "POST", "/api/models/res.partner/call/greeting", Call), Line(Greeting));
			CHECK_EQ(WarnedOf(Sal, "POST", "/api/models/sale.order.line/search", FJsonDoc::object()), Line(Lines));
			CHECK_EQ(WarnedOf(Sal, "POST", "/api/models/sale.order/count", FJsonDoc::object()), Line(Count));
			// Who may not know of it is told nothing: neither of a model that is not there for them, nor of an address.
			CHECK_EQ(WarnedOf(Nia, "POST", "/api/models/sale.order/read", Read), std::string());
			CHECK_EQ(WarnedOf(Nia, "POST", "/api/models/sale.order.line/search", FJsonDoc::object()), std::string());
			CHECK_EQ(WarnedOf(Sal, "GET", "/api/certificate"), std::string());
			CHECK_EQ(WarnedOf({}, "GET", "/api/certificate"), std::string());
			CHECK_EQ(WarnedOf({}, "POST", "/api/models/sale.order/count", FJsonDoc::object()), std::string());
			CHECK_EQ(WarnedOf(Admin, "GET", "/api/certificate"), Line(Core::DeprecationOf("route", "/api/certificate")));
			// The descriptions say it too.
			const FJsonDoc Order = AskAs(Sal, "GET", "/api/models/sale.order").Body;
			const FJsonDoc Partner = AskAs(Sal, "GET", "/api/models/res.partner").Body;
			for (const FJsonDoc& Field : Order["fields"])
			{
				CHECK_EQ(Field.value("deprecated", ""), Field["name"] == "name" ? Name : std::string());
			}
			for (const FJsonDoc& Method : Partner["methods"])
			{
				CHECK_EQ(Method.value("deprecated", ""), Method["name"] == "greeting" ? Greeting : std::string());
			}
			CHECK_EQ(AskAs(Sal, "GET", "/api/models/sale.order.line").Body.value("deprecated", ""), Lines);
			const FStrings Notices = NoticesOf("deprecated"); // the field was asked for twice, and is told of once
			CHECK(Notices.size() == 5 && Notices.front() == "1: A program that uses this server asks for something a later version no longer has: " + Name + ".");
		});
		Run("deprecated: a setting given in the file, the environment or on the command line is warned of at the start, once", []
		{
			Core::Deprecations().push_back({.What = "option http_port", .Instead = "use http_interface", .Goes = "2.0.0"});
			Core::Deprecations().push_back({.What = "option --db", .Instead = "use db_name", .Goes = "2.0.0"});
			const std::filesystem::path Folder = OwnTempPath("deprecated");
			std::filesystem::create_directories(Folder);
			const auto WarnedBy = [&](const FStrings& Words)
			{
				FStrings Left;
				FStrings Warnings;
				Server::ReadServerSettings(Words, Folder.string(), [](const char*)
				{ return std::string(); }, Left, Warnings);
				return Warnings;
			};
			CHECK(WarnedBy({"--limit-time-real", "5"}).empty());
			CHECK_EQ(WarnedBy({"-p", "8701"}), FStrings{Core::DeprecationOf("option", "http_port")});
			CHECK_EQ(WarnedBy({"--db", "postgres:dbname=x"}), FStrings{Core::DeprecationOf("option", "--db")});
			std::ofstream(Folder / "strata.conf") << "[options]\nhttp_port = 8702\n";
			CHECK_EQ(WarnedBy({"-p", "8701"}).size(), size_t{1});
			std::filesystem::remove_all(Folder);
		});
		Run("deprecated: an app that changes such a method or field, or works a field out from it, is named by the check of the apps", []
		{
			const FLoginWorld World(true, {"sale", "loyalty"});
			const auto WarnedOfApps = [](const char* What)
			{
				Core::Deprecations() = {{.What = What, .Instead = "use another", .Goes = "2.0.0"}};
				std::vector<Host::FAppProblem> Found;
				std::string Why;
				std::string Out;
				CHECK(Host::CheckApps("", Found, Why));
				for (const Host::FAppProblem& One : Found)
				{
					if (Has(One.Text, " builds on "))
					{
						CHECK(One.Kind == Host::FAppProblem::Warning && Has(One.Text, "'" + One.App + "' builds on " + What + " is deprecated and goes in Strata 2.0.0: use another"));
						Out += One.App + " ";
					}
				}
				return Out;
			};
			CHECK_EQ(WarnedOfApps("method res.partner.greeting"), std::string("loyalty sale ")); // the contacts app's own
			CHECK_EQ(WarnedOfApps("field res.partner.name"), std::string("loyalty "));           // it works its label out from it
			CHECK_EQ(WarnedOfApps("field loyalty.card.points"), std::string());                  // loyalty's own, for itself
			CHECK_EQ(WarnedOfApps("field res.partner.nothing"), std::string());
			CHECK_EQ(WarnedOfApps("method res.partner.nothing"), std::string());
			CHECK_EQ(WarnedOfApps("method no.model.greeting"), std::string());
			CHECK_EQ(WarnedOfApps("option http_port"), std::string());
		});
	}
} // namespace

extern const FArea ServerDeprecatedTests;
constinit const FArea ServerDeprecatedTests("deprecated", {}, ServerDeprecatedTestsEach);
