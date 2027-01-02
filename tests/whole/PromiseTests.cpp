// What Strata promises to keep as it is (docs/STABILITY.md), written out by the program itself, a line for each thing, into
// tests/snapshots: promised-names (the models, fields and methods of the shipped apps), promised-settings (strata.conf),
// promised-requests (every address, what it is asked with and the shape of what it answers, not the values) and promised-parts
// (the shipped screens and the names of what is on them, which changes made in Studio and by other apps hold on to). A line that goes
// or changes breaks whoever relies on it: tools/versions.mjs holds these files against those of every version released.
#include "basics/Version.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "basics/Crypto.h"
#include "login/TwoFactor.h"
#include "mounting/AppsFolder.h"
#include "server/Certificate.h"
#include "server/ServerSettings.h"
#include "views/InheritedViews.h"
#include "worlds/EveryWorld.h"
#include "worlds/LoginWorld.h"
#include "worlds/MadeCertificates.h"
#include "worlds/PasskeyDevice.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include <pugixml.hpp>

using namespace Strata;

namespace
{

	std::string TextOf(const std::set<std::string>& Lines)
	{
		std::string Out;
		for (const std::string& Line : Lines)
		{
			Out += Line + "\n";
		}
		return Out;
	}

	const char* KindOf(const FJsonDoc& Value) noexcept
	{
		if (Value.is_null())
		{
			return "nothing";
		}
		if (Value.is_boolean())
		{
			return "yes or no";
		}
		if (Value.is_number())
		{
			return "a number";
		}
		if (Value.is_string())
		{
			return "a text";
		}
		return Value.is_array() ? "a list" : "an object";
	}

	// What a request was made of, without its values: {"domain": a list, "limit": a number}.
	std::string AskedWith(const FJsonDoc& Body)
	{
		if (!Body.is_object())
		{
			return KindOf(Body);
		}
		std::string Out;
		for (const auto& [Key, Value] : Body.items())
		{
			Out += (Out.empty() ? "" : ", ") + Key + ": " + AskedWith(Value);
		}
		return "{" + Out + "}";
	}

	// Every request of the promise, asked once: notes what it was asked with and the shape of its answer.
	class FRecorder
	{
	public:
		std::set<std::string> Lines;

		// `Route` as Paths() has it; `Path` with its parts in <> filled in, or empty when it has none. `Free`: places of the
		// answer whose keys are names that depend on what was asked for or is there ("[].values"): written as <name>.
		FJsonDoc Ask(const Server::FHeaders& Who, const char* Method, const std::string& Route, const FJsonDoc& Body = nullptr, const std::string& Path = "", const FStrings& Free = {})
		{
			const FRemote Got = AskAs(Who, Method, Path.empty() ? Route : Path, Body);
			const std::string Of = std::string(Method) + " " + Route;
			Everything::Hold(Got.Status == 200, Of, "answers " + std::to_string(Got.Status) + " " + Got.Body.dump().substr(0, 300));
			Note(Of, Body);
			Write(Of + " answers ", "", Got.Body, Free);
			return Got.Body;
		}
		FJsonDoc Post(const Server::FHeaders& Who, const std::string& Route, const FJsonDoc& Body, const std::string& Path = "", const FStrings& Free = {})
		{
			return Ask(Who, "POST", Route, Body, Path, Free);
		}
		// An action on a model's records.
		FJsonDoc On(const Server::FHeaders& Who, const std::string& Model, const std::string& Action, const FJsonDoc& Body, const FStrings& Free = {})
		{
			return Post(Who, "/api/models/<model>/" + Action, Body, "/api/models/" + Model + "/" + Action, Free);
		}
		void Note(const std::string& Of, const FJsonDoc& Body)
		{
			Asked.insert(Of);
			Lines.insert("request " + Of + (Body.is_null() ? "" : " with " + AskedWith(Body)));
		}
		bool HasAsked(const std::string& Of) const
		{
			return Asked.contains(Of);
		}

	private:
		std::set<std::string> Asked;

		void Write(const std::string& Of, const std::string& At, const FJsonDoc& Value, const FStrings& Free)
		{
			Lines.insert("request " + Of + (At.empty() ? "" : At + ": ") + KindOf(Value));
			if (Value.is_array())
			{
				for (const FJsonDoc& One : Value)
				{
					Write(Of, At + "[]", One, Free);
				}
			}
			else if (Value.is_object())
			{
				const bool bFree = std::ranges::find(Free, At) != Free.end();
				for (const auto& [Key, One] : Value.items())
				{
					Write(Of, At + "." + (bFree ? "<name>" : Key), One, Free);
				}
			}
		}
	};

	// A database with the shipped apps that have something to answer with, and people who ask.
	struct FPromisedWorld : FLoginWorld
	{
		const FKeptFiles Files;
		Server::FHeaders AsAdmin{}, AsSal{};
		st_id Partners = 0, Stages = 0; // a window that opens contacts, and a stage of a project
		FRecorder Record{};

		FPromisedWorld(const FPromisedWorld&) = delete;
		FPromisedWorld& operator=(const FPromisedWorld&) = delete;
		FPromisedWorld(FPromisedWorld&&) = delete;
		FPromisedWorld& operator=(FPromisedWorld&&) = delete;
		~FPromisedWorld() = default;
		FPromisedWorld() noexcept(false)
			: FLoginWorld(true, {"contacts", "sale", "project", "thide"})
		{
			AsAdmin = LogIn("admin", AdminPw);
			AsSal = LogIn("sal", SalPw);
			AsSystem([&](FEnv& Env)
			{
				Partners = Env.Ref("contacts.action_partners").Id();
				Stages = Base::Create(Env["project.task.type"], Env.Vals({{"name", "First"}})).Id();
				Base::Write(Env["res.users"].Browse({Sal}), Env.Vals({{"email", "sal@house.example"}}));
				Env.Commit();
			});
		}
	};

	// What there is, described: nothing changes.
	void AskDescriptions(FPromisedWorld& World)
	{
		FRecorder& To = World.Record;
		To.Ask(World.AsAdmin, "GET", "/api");
		To.Ask(World.AsAdmin, "GET", "/api/menus");
		To.Post(World.AsAdmin, "/api/menus", {{"context", {{"lang", "fr"}}}});
		To.Ask(World.AsAdmin, "GET", "/api/screens");
		To.Post(World.AsAdmin, "/api/screens", {{"context", {{"lang", "fr"}}}});
		To.Ask(World.AsAdmin, "GET", "/api/actions/<id>", nullptr, "/api/actions/" + std::to_string(World.Partners));
		To.Post(World.AsAdmin, "/api/actions/<id>", {{"context", {{"lang", "fr"}}}}, "/api/actions/" + std::to_string(World.Partners));
		To.Ask(World.AsAdmin, "GET", "/api/models");
		for (const char* Model : {"sale.order", "sale.order.line", "res.partner", "res.config.settings"})
		{
			To.Ask(World.AsAdmin, "GET", "/api/models/<model>", nullptr, std::string("/api/models/") + Model);
		}
		To.Post(World.AsAdmin, "/api/debug/record", {{"model", "sale.order"}, {"id", World.Own}});
		To.Post(World.AsAdmin, "/api/debug/screen", {{"model", "sale.order"}, {"view_type", "form"}});
	}

	// Reading records.
	void AskReading(FPromisedWorld& World)
	{
		FRecorder& To = World.Record;
		const FJsonDoc Every = FJsonDoc::array();
		const FJsonDoc Own = {World.Own};
		const FJsonDoc Fields = {"name", "partner_id", "line_ids"};
		To.On(World.AsAdmin, "sale.order", "search", {{"domain", Every}});
		To.On(World.AsAdmin, "sale.order", "search", {{"domain", Every}, {"order", "name desc"}, {"offset", 0}, {"limit", 100}, {"fields", Fields}}, {".records[]"});
		To.On(World.AsAdmin, "sale.order", "search_read", {{"domain", Every}, {"fields", Fields}}, {".records[]"});
		To.On(World.AsAdmin, "sale.order", "read", {{"ids", Own}, {"fields", Fields}}, {".records[]"});
		To.On(World.AsAdmin, "sale.order", "count", {{"domain", Every}});
		To.On(World.AsAdmin, "sale.order", "exists", {{"ids", Own}});
		To.On(World.AsAdmin, "res.partner", "linked_counts", {{"id", World.Partner}, {"links", {"sale.order.partner_id"}}}, {".counts"});
		To.On(World.AsAdmin, "sale.order", "name_search", {{"name", ""}, {"limit", 5}});
		To.On(World.AsAdmin, "sale.order", "read_group", {{"domain", Every}, {"groupby", {"partner_id"}}, {"aggregates", {"__count"}}}, {".groups[]"});
		To.On(World.AsAdmin, "sale.order", "fields_get", FJsonDoc::object(), {".fields"});
		To.On(World.AsAdmin, "sale.order", "get_views", {{"views", {{false, "form"}, {false, "list"}}}}, {".views", ".fields", ".models"});
		To.On(World.AsAdmin, "sale.order", "default_get", FJsonDoc::object(), {".values"});
		To.On(World.AsAdmin, "sale.order", "onchange", {{"values", {{"name", "typed"}}}, {"field", "name"}}, {".values"});
		To.On(World.AsAdmin, "sale.order", "check_save", {{"values", {{"name", "typed"}}}});
		To.On(World.AsAdmin, "res.partner", "export", {{"domain", Every}, {"fields", {"name"}}, {"format", "csv"}});
		To.Post(World.AsAdmin, "/api/models/<model>/call/<method>", {{"ids", {World.Partner}}, {"args", FJsonDoc::array()}}, "/api/models/res.partner/call/display_name");
		const FJsonDoc Seen = On(World.AsAdmin, "sale.order", "count", {{"domain", Every}, {"live", true}}).Body;
		To.Post(World.AsAdmin, "/api/live", {{"questions", {{{"model", "sale.order"}, {"action", "count"}, {"body", {{"domain", Every}}}, {"basis", Seen.value("live", "")}}}}});
		const st_id Paper = [&]
		{
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{ Out = Env.Ref("sale.document_order").Id(); });
			return Out;
		}();
		To.On(World.AsAdmin, "sale.order", "print", {{"ids", Own}, {"document", Paper}});
		To.On(World.AsAdmin, "sale.order", "print", {{"ids", Own}, {"document", Paper}, {"keep", true}});
	}

	// Changing them, and the ways that take many calls at once.
	void AskChanges(FPromisedWorld& World)
	{
		FRecorder& To = World.Record;
		const st_id Ada = To.On(World.AsAdmin, "res.partner", "create", {{"values", {{"name", "Ada"}}}}).value("id", st_id{0});
		To.On(World.AsAdmin, "res.partner", "write", {{"ids", {Ada}}, {"values", {{"name", "Ada L."}}}});
		To.On(World.AsAdmin, "res.partner", "write", {{"each", {{{"id", Ada}, {"values", {{"name", "Ada"}}}}}}});
		To.On(World.AsAdmin, "res.partner", "copy", {{"ids", {Ada}}});
		To.On(World.AsAdmin, "res.partner", "unlink", {{"ids", {Ada}}});
		const FJsonDoc SaveId = To.On(World.AsAdmin, "res.partner", "new_id", FJsonDoc::object()).value("id", FJsonDoc());
		const st_id Kept = To.On(World.AsAdmin, "res.partner", "create", {{"values", {{"name", "Ada"}}}, {"save_id", SaveId}}).value("id", st_id{0});
		To.On(World.AsAdmin, "res.partner", "create", {{"save_id", SaveId}}); // whether it is there
		const FJsonDoc Stamps = To.On(World.AsAdmin, "res.partner", "read", {{"ids", {Kept}}, {"fields", {"name"}}, {"stamps", true}}).value("stamps", FJsonDoc());
		To.On(World.AsAdmin, "res.partner", "write", {{"ids", {Kept}}, {"values", {{"name", "Ada"}}}, {"stamps", Stamps}});
		To.On(World.AsAdmin, "project.task.type", "resequence", {{"ids", {World.Stages}}});
		To.On(World.AsAdmin, "res.partner", "import", {{"fields", {"name"}}, {"rows", {{"Bob"}}}, {"mode", "test"}});
		st_id Runs = 0;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Model = Base::Search(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "res.partner"}});
			Runs = Base::Create(Env["ir.actions.server"], Env.Vals({{"name", "Name it"}, {"model_id", FValue::Ref(Model.Id())}, {"state", "object_write"}, {"update_path", "phone"}, {"value", "\"5\""}})).Id();
			Env.Commit();
		});
		To.On(World.AsAdmin, "res.partner", "run_action", {{"action", Runs}, {"ids", {World.Partner}}});
		FJsonDoc Screen{{"model", "sale.order"}, {"view_type", "form"}};
		const FJsonDoc Now = To.Post(World.AsAdmin, "/api/debug/view", Screen, "", {".views"}); // each view by its id
		Screen["arch"] = R"(<field name="partner_id" position="attributes"><attribute name="string">Buyer</attribute></field>)";
		To.Post(World.AsAdmin, "/api/debug/view/try", Screen);
		Screen["version"] = Now.value("version", st_id{0});
		To.Post(World.AsAdmin, "/api/debug/view/save", Screen, "", {".views"});
		const FJsonDoc Call{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "res.partner.count"}, {"params", {{"domain", FJsonDoc::array()}}}};
		To.Post(World.AsAdmin, "/api/rpc", Call);
		To.Post(World.AsAdmin, "/api/rpc/atomic", FJsonDoc::array({Call}));
		const FJsonDoc Made = To.Post(World.AsAdmin, "/api/sheets/write", {{"name", "Lines"}, {"rows", FJsonDoc::array({FJsonDoc::array({"a", 1.5}), FJsonDoc::array({"b", 2})})}, {"format", "xlsx"}});
		To.Post(World.AsAdmin, "/api/sheets/read", {{"data", Made.at("data")}});
		const FJsonDoc File = To.Post(World.AsAdmin, "/api/files", {{"name", "plan.txt"}, {"size", 5}});
		const std::string At = "/api/files/" + std::to_string(File.value("id", st_id{0}));
		CHECK_EQ(Server::Handle("POST", At + "/0", "hello", World.AsAdmin).Status, 200);
		To.Note("POST /api/files/<id>/<what>", "the bytes, <what> saying from where");
		To.Ask(World.AsAdmin, "GET", "/api/files/<id>", nullptr, At);
		CHECK_EQ(Server::Handle("GET", At + "/content", "", World.AsAdmin).Status, 200);
		To.Note("GET /api/files/<id>/<what>", nullptr);
	}

	// The apps and the certificate, for an administrator.
	void AskHousekeeping(FPromisedWorld& World)
	{
		FRecorder& To = World.Record;
		const FFolder Folder;
		Folder.Put("weak");
		Folder.Put("keeping-1.0");
		const FJsonDoc Nothing = FJsonDoc::object();
		To.Ask(World.AsAdmin, "GET", "/api/apps");
		To.Post(World.AsAdmin, "/api/apps", {{"context", {{"lang", "fr"}}}});
		To.Post(World.AsAdmin, "/api/apps/look", Nothing);
		To.Post(World.AsAdmin, "/api/apps/<app>/run_anyway", Nothing, "/api/apps/weak/run_anyway");
		To.Post(World.AsAdmin, "/api/apps/<app>/install", Nothing, "/api/apps/weak/install");
		To.Post(World.AsAdmin, "/api/apps/<app>/upgrade", Nothing, "/api/apps/thide/upgrade");
		To.Post(World.AsAdmin, "/api/apps/<app>/changes", Nothing, "/api/apps/sale/changes", {".models[].values"});
		To.Post(World.AsAdmin, "/api/apps/<app>/what_goes", Nothing, "/api/apps/thide/what_goes");
		To.Post(World.AsAdmin, "/api/apps/<app>/uninstall", {{"confirm", "thide"}}, "/api/apps/thide/uninstall");
		// An app whose next version leaves out a field, whose column is kept until somebody deletes it.
		To.Post(World.AsAdmin, "/api/apps/<app>/install", Nothing, "/api/apps/keeping/install");
		Folder.Put("keeping-1.1");
		To.Post(World.AsAdmin, "/api/apps/look", Nothing);
		To.Post(World.AsAdmin, "/api/apps/<app>/upgrade", Nothing, "/api/apps/keeping/upgrade");
		To.Post(World.AsAdmin, "/api/apps/<app>/kept", Nothing, "/api/apps/keeping/kept");
		To.Post(World.AsAdmin, "/api/apps/<app>/delete_kept", {{"model", "keeping.thing"}, {"field", "spare"}, {"confirm", "spare"}}, "/api/apps/keeping/delete_kept");
		Server::FHeaders Here = World.AsAdmin;
		Here.emplace_back(Server::HostName, "127.0.0.1");
		const MadeCertificates::FAuthorities Made;
		Core::TrustAlsoForTests(Made.Root.Certificate);
		const auto InBase64 = [](const std::string& Text)
		{ return Core::Crypto::ToBase64(Text, Core::Crypto::EBase64::Standard); };
		To.Ask(Here, "GET", "/api/certificate");
		To.Post(Here, "/api/certificate", {{"certificate", InBase64(Made.Chain())}, {"key", InBase64(Made.Server.Key)}});
		To.Ask(Here, "GET", "/api/certificate");
		To.Post(Here, "/api/certificate/forget", Nothing);
	}

	// Who the request is for, passwords and the links that let one be chosen.
	void AskPasswords(FPromisedWorld& World)
	{
		FRecorder& To = World.Record;
		const std::string At = "/api/session";
		To.Post({}, At + "/login", {{"login", "sam"}, {"password", "sam's own password"}});
		To.Ask(World.AsSal, "GET", At);
		To.Post(World.AsSal, At, {{"context", {{"lang", "fr"}}}});
		To.Post(World.AsSal, At + "/companies", {{"ids", {World.Company}}});
		To.Post(LogIn("nia", NiaPw), At + "/password", {{"old", NiaPw}, {"new", "nia's next password"}});
		To.Post(World.AsAdmin, At + "/password/give", {{"id", World.Nia}, {"password", AdminPw}});
		To.Post(World.AsAdmin, At + "/password/give", {{"id", World.Nia}, {"password", AdminPw}, {"new", "nia's third password"}});
		To.Ask({}, "GET", At + "/password/forgot");
		To.Post({}, At + "/password/forgot", {{"login", "nobody"}});
		To.Post(World.AsAdmin, At + "/password/link", {{"id", World.Nia}, {"password", AdminPw}});
		To.Post(World.AsAdmin, At + "/password/link/end", {{"id", World.Nia}});
		const FJsonDoc Link = To.Post(World.AsAdmin, At + "/password/link", {{"id", World.Nia}, {"password", AdminPw}});
		To.Post({}, At + "/password/choose", {{"key", Link.value("key", "")}, {"new", "nia's chosen password"}});
		To.Ask(World.AsSal, "GET", At + "/password/address");
		To.Post(World.AsAdmin, At + "/password/address", {{"id", World.Sal}, {"email", "sal@house.example"}, {"password", AdminPw}});
		To.Post(LogIn("nia", "nia's chosen password"), At + "/logout", FJsonDoc::object());
	}

	// The keys, agents and logins of a person.
	void AskKeys(FPromisedWorld& World)
	{
		FRecorder& To = World.Record;
		const std::string At = "/api/session";
		const FJsonDoc Sals{{"id", World.Sal}};
		const FJsonDoc Key = To.Post(World.AsSal, At + "/apikeys", {{"name", "stock sync"}, {"password", SalPw}});
		To.Ask(World.AsSal, "GET", At + "/apikeys");
		To.Post(World.AsAdmin, At + "/apikeys/of", Sals);
		To.Post(World.AsSal, At + "/apikeys/revoke", {{"id", Key.at("id")}});
		const FJsonDoc Ticks = {{{"app", "sale"}, {"look", true}, {"change", false}, {"delete", false}}};
		const FJsonDoc Agent = To.Post(World.AsSal, At + "/agents", {{"name", "Reader"}, {"password", SalPw}, {"apps", Ticks}});
		const Server::FHeaders ByAgent{{"Authorization", "Bearer " + Agent.value("key", "")}};
		const auto Tool = [](const char* Method, const FJsonDoc& Given)
		{ return FJsonDoc{{"jsonrpc", "2.0"}, {"id", 1}, {"method", Method}, {"params", Given}}; };
		To.Post(ByAgent, "/api/mcp", Tool("initialize", {{"protocolVersion", "2025-06-18"}, {"capabilities", FJsonDoc::object()}, {"clientInfo", {{"name", "a client"}, {"version", "1"}}}}));
		To.Post(ByAgent, "/api/mcp", Tool("tools/list", FJsonDoc::object()), "", {".result.tools[].inputSchema.properties"});
		To.Post(ByAgent, "/api/mcp", Tool("tools/call", {{"name", "read_records"}, {"arguments", {{"model", "sale.order"}, {"ids", {World.Own}}, {"fields", {"name"}}}}}), "", {".result.structuredContent.records[]"});
		To.Ask(World.AsSal, "GET", At + "/agents");
		To.Post(World.AsSal, At + "/agents/change", {{"id", Agent.at("id")}, {"password", SalPw}, {"apps", Ticks}});
		To.Post(World.AsSal, At + "/agents/did", {{"id", Agent.at("id")}});
		To.Post(World.AsAdmin, At + "/agents/of", Sals);
		To.Post(World.AsSal, At + "/agents/stop", {{"id", Agent.at("id")}});
		To.Ask(World.AsSal, "GET", At + "/logins");
		To.Post(World.AsAdmin, At + "/logins/of", Sals);
		CHECK(!LogIn("sal", SalPw).empty());
		To.Post(World.AsSal, At + "/logins/end", {{"others", true}});
	}

	// Two-factor login and passkeys.
	void AskDevices(FPromisedWorld& World)
	{
		using namespace Passkey;
		FRecorder& To = World.Record;
		const std::string Two = "/api/session/twofactor";
		const std::string Keys = "/api/session/passkeys";
		const FJsonDoc Sals{{"id", World.Sal}};
		const FJsonDoc Own{{"password", SalPw}};
		static const int64_t Moment = FDatetimeValue::Now().Micros / 1000000;
		Core::Auth::TwoFactor::SetClock([]
		{ return Moment; }); // no half minute ends in the middle
		const std::string Secret = Core::Crypto::FromBase32(To.Post(World.AsSal, Two + "/begin", Own).value("secret", ""));
		To.Post(World.AsSal, Two + "/confirm", {{"code", Core::Crypto::TimeCode(Secret, Moment / 30)}});
		To.Ask(World.AsSal, "GET", Two);
		To.Post(World.AsSal, Two + "/codes", Own);
		To.Post(World.AsAdmin, Two + "/of", Sals);
		To.Post(World.AsSal, Two + "/off", Own);

		const Server::FHeaders There = At(World.AsSal);
		const FDevice Phone;
		FJsonDoc Answer = Phone.Answer(To.Post(There, Keys + "/begin", Own).value("challenge", ""), true);
		Answer["name"] = "My phone";
		const FJsonDoc Made = To.Post(There, Keys, Answer);
		const FJsonDoc Question = To.Post(At({}), Keys + "/question", FJsonDoc::object());
		To.Post(At({}), Keys + "/login", Phone.Answer(Question.value("challenge", ""), false));
		To.Ask(There, "GET", Keys);
		To.Post(At(World.AsAdmin), Keys + "/of", Sals);
		To.Post(There, Keys + "/remove", {{"id", Made.at(0).at("id")}, {"password", SalPw}});
	}

	// No address is left out: each is asked with nothing, and one that answers is one the lists above have to ask rightly.
	void CheckNoneMissing(const FPromisedWorld& World)
	{
		const Server::FHeaders Admin = LogIn("admin", AdminPw);
		constexpr auto Parts = std::to_array<std::pair<std::string_view, std::string_view>>({{"<model>", "res.partner"}, {"<id>", "1"}, {"<app>", "nowhere"}});
		for (const std::string& Route : Server::Paths())
		{
			std::string Path = Route;
			for (const auto& Filled : Parts)
			{
				if (const size_t At = Path.find(Filled.first); At != std::string::npos)
				{
					Path.replace(At, Filled.first.size(), Filled.second);
				}
			}
			for (const char* Method : {"GET", "POST"})
			{
				const std::string Of = std::string(Method) + " " + Route;
				if (!World.Record.HasAsked(Of))
				{
					const FRemote Got = AskAs(Admin, Method, Path, std::string(Method) == "POST" ? FJsonDoc::object() : FJsonDoc(nullptr));
					Everything::Hold(Got.Status == 405 || Got.Status == 404, Of, "is answered, " + std::to_string(Got.Status) + ", and no request in PromiseTests.cpp asks it: its answer is not promised to anybody");
				}
			}
		}
	}

	void WholePromiseTestsEach()
	{
		Run("promise: the models, fields and methods of the shipped apps are those of tests/snapshots/promised-names.txt", []
		{
			const FLoginWorld World(true, {"contacts", "sale", "loyalty", "mail", "project", "resource", "helpdesk", "stock", "purchase", "purchase_requisition", "studio", "website"});
			Everything::SwitchEverythingOn();
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			std::set<std::string> Lines;
			std::set<std::string> OnEvery;
			// A name that begins with _ is its app's own. What the model "base" has every model has: written once.
			const auto Write = [&](const FJsonDoc& Told, const std::string& Model)
			{
				Lines.insert("model " + Model);
				for (const FJsonDoc& Field : Told.at("fields"))
				{
					Lines.insert("field " + Model + "." + Field.value("name", "") + " is " + Field.value("type", "") + (Field.contains("model") ? " to " + Field.at("model").get<std::string>() : ""));
				}
				for (const FJsonDoc& Method : Told.at("methods"))
				{
					std::string Takes;
					const std::string Name = Method.value("name", "");
					for (const FJsonDoc& Argument : Method.at("args"))
					{
						Takes.append(Takes.empty() ? "" : ", ").append(Argument.get<std::string>());
					}
					std::string Rest = Name;
					Rest.append(" takes (").append(Takes).append(") and gives ").append(Method.value("returns", ""));
					if (!Name.starts_with("_") && (Model == "base" ? OnEvery.insert(Rest).second : !OnEvery.contains(Rest)))
					{
						Lines.insert(std::string("method ").append(Model).append(".").append(Rest));
					}
				}
			};
			Write(AskAs(Admin, "GET", "/api/models/base").Body, "base");
			for (const FJsonDoc& Model : AskAs(Admin, "GET", "/api/models").Body)
			{
				Write(AskAs(Admin, "GET", "/api/models/" + Model.value("model", "")).Body, Model.value("model", ""));
			}
			for (const Core::FDeprecated& One : Core::Deprecations())
			{
				Lines.insert("deprecated " + One.What + " until " + One.Goes + ": " + One.Instead);
			}
			CompareSnapshot("promised-names", TextOf(Lines));
		});
		Run("promise: the named parts of the shipped screens are those of tests/snapshots/promised-parts.txt", [] { // what people arrange in Studio, and what another app changes, holds on to such a name: one that goes is told in CHANGES.md (1126)
			const FLoginWorld World(true, {"contacts", "sale", "loyalty", "mail", "project", "resource", "helpdesk", "stock", "purchase", "purchase_requisition"});
			AsSystem([](FEnv& Env)
			{
				std::set<std::string> Lines;
				for (const FRecordset&& Known : Base::Search(Env["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "ir.ui.view"}}))
				{
					const FRecordset View = Env["ir.ui.view"].Browse({Known.Get("res_id").AsInt()});
					if (Core::IsExtension(View))
					{
						continue; // its changes are in the whole of the one it changes
					}
					const std::string Screen = std::string(Known.Get("module").AsStr()) + "." + std::string(Known.Get("name").AsStr());
					Lines.insert("view " + Screen);
					pugi::xml_document Whole;
					std::ignore = Core::CombineView(Env, View, Whole, {.bOwnChanges = false});
					for (const pugi::xpath_node& Found : Whole.select_nodes("//*[@name and not(self::field)]"))
					{
						const std::string Name = Found.node().attribute("name").value();
						if (Name.find_first_not_of("0123456789") != std::string::npos) // the number of an action is another one in every database
						{
							Lines.insert(std::string("part ").append(Screen).append("/").append(Found.node().name()).append("/").append(Name));
						}
					}
				}
				CompareSnapshot("promised-parts", TextOf(Lines));
			});
		});
		Run("promise: the settings of strata.conf are those of tests/snapshots/promised-settings.txt", []
		{
			const FStrings All = Server::SettingsPromised();
			CompareSnapshot("promised-settings", TextOf({All.begin(), All.end()}));
		});
		Run("promise: every address is asked and answers in the shape tests/snapshots/promised-requests.txt has", []
		{
			FPromisedWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sam}), Env.Vals({{"password", "sam's own password"}}));
				Env.Commit();
			});
			AskDescriptions(World);
			AskReading(World);
			AskChanges(World);
			AskKeys(World);
			AskDevices(World);
			AskPasswords(World);
			AskHousekeeping(World);
			CheckNoneMissing(World);
			CompareSnapshot("promised-requests", TextOf(World.Record.Lines));
		});
	}
} // namespace

extern const FArea WholePromiseTests;
constinit const FArea WholePromiseTests("promise", {}, WholePromiseTestsEach);
