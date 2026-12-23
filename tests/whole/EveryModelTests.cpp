// Checks made from the lists themselves: every path the server answers, and every model and field
// of every app there is, asked by a user of each kind. A new route, model or field is covered the
// day it is added, with nothing to write here. A model none of whose records can be made from its
// fields alone fails the test until MakeOne() is told how.
#include "worlds/EveryWorld.h"

using namespace Strata;
using namespace Everything;

static void EveryPathTests()
{
	Run("every path: without a session it answers 401, and while a password must be changed 403", [&]
	{
		FLoginWorld World;
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"must_change_password", true}}));
			Env.Commit();
		});
		const Server::FHeaders Nia = LogIn("nia", NiaPw);
		CHECK(!Nia.empty());
		const std::set<std::string> Anyone{"/api/session/login", "/api/session/logout", "/api/session/passkeys/question", "/api/session/passkeys/login", "/api/session/password/forgot", "/api/session/password/choose"}, Changing{"/api/session", "/api/session/login", "/api/session/logout", "/api/session/password/forgot", "/api/session/password/choose", "/api/session/password", "/api/session/passkeys/question", "/api/session/passkeys/login", "/api/mcp"}; // an agent's key alone opens that one (AgentTests.cpp)
		const FStrings All = Server::Paths();
		for (const char* Path : {"/api", "/api/menus", "/api/actions/<id>", "/api/models/<model>", "/api/models/<model>/search", "/api/rpc/atomic", "/api/session", "/api/session/apikeys/of"})
		{ // one of each kind: a list that lost some would walk past them
			Hold(std::find(All.begin(), All.end(), Path) != All.end(), Path, "is not in the list of paths");
		}
		int Seen = 0;
		for (std::string Path : All)
		{
			const bool bAnyone = Anyone.count(Path) > 0, bChanging = Changing.count(Path) > 0;
			for (const auto& [What, With] : std::map<std::string, std::string>{{"<model>", "res.partner"}, {"<id>", "1"}, {"<method>", "display_name"}})
			{
				if (const size_t At = Path.find(What); At != std::string::npos)
				{
					Path.replace(At, What.size(), With);
				}
			}
			for (const char* Method : {"GET", "POST"})
			{
				const FRemote No = AskAs({}, Method, Path, std::string(Method) == "POST" ? FJsonDoc::object() : FJsonDoc(nullptr));
				if (No.Status == 405)
				{
					continue; // not asked this way
				}
				++Seen;
				Hold(bAnyone || (No.Status == 401 && No.Body.size() == 1), Path, std::string(Method) + " without a session: " + std::to_string(No.Status) + " " + No.Body.dump());
				if (!bChanging)
				{
					const FRemote First = AskAs(Nia, Method, Path, std::string(Method) == "POST" ? FJsonDoc::object() : FJsonDoc(nullptr));
					Hold(First.Status == 403 && CodeOf(First) == "password_change_required", Path, std::string(Method) + " before the password is changed: " + std::to_string(First.Status) + " " + First.Body.dump());
				}
			}
		}
		CHECK(Seen > 25);
	});
}

static void EveryModelTests()
{
	// A test for each person, each in a process of its own beside the others: for all six at once it took 14 minutes.
	for (const char* Login : {"sal", "bob", "duo", "nia", "eva", "admin"})
	{
		const std::string Name = std::string("every model: what a user may not read is in no answer, whichever way they ask (") + Login + ")";
		Run(Name.c_str(), [&]
		{
			FEveryWorld World;
			const std::vector<FModelFacts> Models = EveryModel();
			std::map<std::string, std::vector<st_id>> Ids; // every record, archived ones too; of long tables some
			AsSystem([&](FEnv& Env)
			{
				for (const FModelFacts& Model : Models)
				{
					std::vector<st_id> All = Base::Search(Env[Model.Name], FDomain().OrderBy("id").WithArchived()).Ids();
					if (All.size() > 60)
					{ // the first and the last made
						All.erase(All.begin() + 30, All.end() - 30);
					}
					Ids[Model.Name] = All;
				}
			});
			const FJsonDoc Archived{{"active_test", false}};
			for (const FWhoAsks& One : World.People)
			{
				if (One.Name != Login)
				{
					continue;
				}
				const auto Ask = [&](const std::string& Model, const std::string& Action, const FJsonDoc& Body)
				{
					FRemote Got = On(One.Who, Model, Action, Body);
					Hold(Got.Status < 500, One.Name + " " + Model + "/" + Action, Body.dump() + " failed: " + Got.Body.dump());
					return Got;
				};
				// What they may read is what reading it alone gives; every other way must agree with it.
				std::map<std::string, std::set<st_id>> Reads;
				std::map<std::string, std::set<std::string>> Fields;                              // by model, what they are told of; none: no such model for them
				std::map<std::string, std::vector<std::pair<std::string, std::string>>> Sortable; // those said to be sorted and grouped by, with their type
				for (const FModelFacts& Model : Models)
				{
					const FRemote Told = Ask(Model.Name, "fields_get", FJsonDoc::object());
					for (const FJsonDoc& Field : Told.Status == 200 ? Told.Body["fields"] : FJsonDoc::array())
					{
						Fields[Model.Name].insert(Field["name"].get<std::string>());
						if (Field["sortable"])
						{
							Sortable[Model.Name].emplace_back(Field["name"].get<std::string>(), Field["type"].get<std::string>());
						}
					}
					for (const st_id Id : Ids[Model.Name])
					{
						if (Ask(Model.Name, "read", {{"ids", {Id}}, {"fields", FJsonDoc::array()}}).Status == 200)
						{
							Reads[Model.Name].insert(Id);
						}
					}
				}
				for (const FModelFacts& Model : Models)
				{
					const std::string Where = One.Name + " " + Model.Name;
					const std::set<st_id>& Mine = Reads[Model.Name];
					const std::set<st_id> There(Ids[Model.Name].begin(), Ids[Model.Name].end());
					const bool bReads = !Mine.empty();
					const auto Only = [&](const char* Way, const std::set<st_id>& Given)
					{
						for (const st_id Id : Given)
						{
							Hold(Mine.count(Id) || !There.count(Id), Where, std::string(Way) + " gives record " + std::to_string(Id) + ", which they may not read");
						}
					};
					if (Fields[Model.Name].empty())
					{ // not there for them: as a model that does not exist, whatever is asked of it
						Hold(Mine.empty(), Where, "is not described to them, and yet read");
						for (const std::string& Path : Server::Paths())
						{
							const std::string Begins = "/api/models/<model>/";
							if (Path.rfind(Begins, 0) == 0 && Path.find('<', Begins.size()) == std::string::npos)
							{
								SameAnswer(One.Who, "POST", "/api/models/@/" + Path.substr(Begins.size()), R"({"ids": [#]})", Model.Name, "zz.zz", {1});
							}
						}
						SameAnswer(One.Who, "GET", "/api/models/@", "", Model.Name, "zz.zz");
						SameAnswer(One.Who, "POST", "/api/models/@/call/unlink", R"({"ids": [#]})", Model.Name, "zz.zz", {1});
						continue;
					}
					const FRemote Found = Ask(Model.Name, "search", {{"active_test", false}, {"limit", 0}});
					const FRemote Counted = Ask(Model.Name, "count", Archived);
					const FRemote Rows = Ask(Model.Name, "search_read", {{"active_test", false}, {"limit", 0}});
					const FRemote Named = Ask(Model.Name, "name_search", {{"name", ""}, {"limit", 0}});
					const FRemote Alive = Ask(Model.Name, "exists", {{"ids", Ids[Model.Name]}});
					const FRemote Grouped = Ask(Model.Name, "read_group", {{"groupby", FJsonDoc::array()}, {"aggregates", {"__count"}}, {"context", {{"active_test", false}}}});
					if (Found.Status != 200)
					{
						Hold(!bReads, Where, "reads records by id and may not search: " + Found.Body.dump());
						Hold(Counted.Status != 200 && Rows.Status != 200 && Named.Status != 200 && Grouped.Status != 200, Where, "may not search, and is answered another way");
						continue;
					}
					const std::set<st_id> Given = IdsOf(Found.Body["ids"]);
					Only("search", Given);
					for (const st_id Id : Mine)
					{
						Hold(Given.count(Id) > 0, Where, "search leaves out record " + std::to_string(Id) + ", which they may read");
					}
					Hold(Counted.Body["count"] == Given.size(), Where, "count says " + Counted.Body.dump() + ", search finds " + std::to_string(Given.size()));
					if (Named.Status == 200)
					{
						Only("name_search", IdsOf(Named.Body["result"]));
					}
					Hold(Alive.Status != 200 || IdsOf(Alive.Body["ids"]) == Mine, Where, "exists says " + Alive.Body.dump());
					if (Grouped.Status == 200 && Grouped.Body.contains("groups") && !Grouped.Body["groups"].empty())
					{
						Hold(Grouped.Body["groups"][0][0] == Given.size(), Where, "read_group counts " + Grouped.Body.dump() + ", search finds " + std::to_string(Given.size()));
					}
					for (const auto& [Field, Type] : Sortable[Model.Name])
					{ // what a list's headers and menus offer is answered
						if (Type != "one2many" && Type != "many2many")
						{
							const FRemote Sorted = Ask(Model.Name, "search", {{"active_test", false}, {"limit", 0}, {"order", Field + " desc"}});
							Hold(Sorted.Status == Found.Status && Sorted.Body["ids"].size() == Found.Body["ids"].size(), Where, "sorted by " + Field + ": " + Sorted.Body.dump().substr(0, 300));
						}
						if (Type != "one2many" && Type != "binary" && Type != "json")
						{
							const FRemote By = Ask(Model.Name, "read_group", {{"groupby", {Field}}, {"aggregates", {"__count"}}});
							Hold(By.Status == Found.Status, Where, "grouped by " + Field + ": " + By.Body.dump().substr(0, 300));
						}
					}
					for (const FModelFacts::FFieldFacts& Field : Model.Fields)
					{ // grouped by a link, the records add up and none is refused for what it links to
						if (Field.Type != ST_F_MANY2ONE || !Field.bStored || !Fields[Model.Name].count(Field.Name))
						{
							continue;
						}
						const FRemote By = Ask(Model.Name, "read_group", {{"groupby", FJsonDoc::array({Field.Name})}, {"aggregates", {"__count"}}, {"context", {{"active_test", false}}}});
						size_t Sum = 0;
						for (const FJsonDoc& Line : By.Status == 200 ? By.Body["groups"] : FJsonDoc::array())
						{
							Sum += Line[1].get<size_t>();
						}
						Hold(Sum == Given.size(), Where, "grouped by " + Field.Name + " gives " + std::to_string(Sum) + " of " + std::to_string(Given.size()) + " records: " + By.Body.dump());
					}
					// Each record whole: the fields they are told of and no others, and in its lists only what they may read.
					Hold(Rows.Status == 200 && Rows.Body["records"].size() == Given.size(), Where, "search_read: " + Rows.Body.dump());
					for (const FJsonDoc& Row : Rows.Status == 200 ? Rows.Body["records"] : FJsonDoc::array())
					{
						std::set<std::string> Names;
						for (auto Item = Row.begin(); Item != Row.end(); ++Item)
						{
							Names.insert(Item.key());
						}
						Names.erase("id");
						std::set<std::string> Told = Fields[Model.Name];
						Told.erase("id");
						Hold(Names == Told, Where, "search_read sends other fields than fields_get tells of");
						for (const FModelFacts::FFieldFacts& Field : Model.Fields)
						{
							if (Field.bPart && Row.contains(Field.Name) && Row[Field.Name].is_object())
							{ // the lines of an order are no way to read an order that is hidden
								const st_id Whole = Row[Field.Name]["id"].get<st_id>();
								const std::vector<st_id>& Other = Ids[Field.Comodel];
								Hold(std::find(Other.begin(), Other.end(), Whole) == Other.end() || Reads[Field.Comodel].count(Whole), Where, "record " + Row["id"].dump() + " is read, and is a part of " + Field.Comodel + "(" + std::to_string(Whole) + "), which they may not read");
							}
							if (!Field.bMany || !Row.contains(Field.Name))
							{
								continue;
							}
							for (const FJsonDoc& Linked : Row[Field.Name])
							{
								const std::vector<st_id>& Other = Ids[Field.Comodel];
								const bool bKnown = std::find(Other.begin(), Other.end(), Linked.get<st_id>()) != Other.end();
								Hold(!bKnown || Reads[Field.Comodel].count(Linked.get<st_id>()), Where, "record " + Row["id"].dump() + " lists " + Field.Name + " " + Linked.dump() + " (" + Field.Comodel + "), which they may not read");
							}
						}
					}
					// A field kept from them is one that does not exist, in every place a field is named.
					const FRemote Screens = Ask(Model.Name, "get_views", FJsonDoc::object());
					for (const FModelFacts::FFieldFacts& Field : Model.Fields)
					{
						if (Fields[Model.Name].count(Field.Name) || Field.Name == "id")
						{
							continue;
						}
						const st_id Any = bReads ? *Mine.begin() : 1;
						for (const char* Body : {R"({"fields": ["@"]})", R"({"domain": [["@", "=", "x"]]})", R"({"domain": [["@", "!=", false]]})", R"({"order": "@ desc"})"})
						{
							SameAnswer(One.Who, "POST", "/api/models/" + Model.Name + "/search", Body, Field.Name, "zz_none");
						}
						SameAnswer(One.Who, "POST", "/api/models/" + Model.Name + "/read", R"({"ids": [#], "fields": ["@"]})", Field.Name, "zz_none", {Any});
						SameAnswer(One.Who, "POST", "/api/models/" + Model.Name + "/read_group", R"({"groupby": ["@"]})", Field.Name, "zz_none");
						SameAnswer(One.Who, "POST", "/api/models/" + Model.Name + "/read_group", R"({"groupby": [], "aggregates": ["@:max"]})", Field.Name, "zz_none");
						SameAnswer(One.Who, "POST", "/api/models/" + Model.Name + "/write", R"({"ids": [#], "values": {"@": "x"}})", Field.Name, "zz_none", {Any});
						SameAnswer(One.Who, "POST", "/api/models/" + Model.Name + "/onchange", R"({"values": {"@": "x"}, "field": "@"})", Field.Name, "zz_none");
						Hold(Screens.Status != 200 || !Has(Screens.Body.dump(), ("name=\\\"" + Field.Name + "\\\"").c_str()), Where, "a screen names " + Field.Name + ", which is kept from them");
					}
				}
			}
		});
	}

	Run("every model: what a user may not change stays as it is, whichever way they try", [&]
	{
		FEveryWorld World;
		const std::vector<FModelFacts> Models = EveryModel();
		std::map<std::string, st_id> Last;
		AsSystem([&](FEnv& Env)
		{
			for (const FModelFacts& Model : Models)
			{
				Last[Model.Name] = Base::Search(Env[Model.Name], FDomain().OrderBy("id desc").Limit(1).WithArchived()).Id();
			}
		});
		for (const FWhoAsks& One : World.People)
		{
			const std::map<std::string, std::string> Before = WholeDatabase();
			int Tried = 0;
			for (const FModelFacts& Model : Models)
			{
				const FRemote Told = AskAs(One.Who, "GET", "/api/models/" + Model.Name);
				const FJsonDoc May = Told.Status == 200 ? Told.Body["may"] : FJsonDoc{{"create", false}, {"write", false}, {"unlink", false}};
				const FJsonDoc Id = IdList({Last[Model.Name]}), Nothing = FJsonDoc::object();
				const auto Refuse = [&](const std::string& Action, const FJsonDoc& Body)
				{
					++Tried;
					const FRemote Got = On(One.Who, Model.Name, Action, Body);
					Hold(Got.Status >= 400 && Got.Status < 500, One.Name + " " + Model.Name + "/" + Action, "may not, and is answered " + std::to_string(Got.Status) + " " + Got.Body.dump());
				};
				if (May["create"] == false)
				{
					Refuse("create", {{"values", Nothing}});
					Refuse("create", {{"values", FJsonDoc::array({Nothing, Nothing})}});
					Refuse("copy", {{"ids", Id}});
					Refuse("call/create", {{"args", FJsonDoc::array({Nothing})}});
				}
				if (May["write"] == false)
				{
					for (const FModelFacts::FFieldFacts& Field : Model.Fields)
					{
						if (Field.Type == ST_F_CHAR && Field.bStored)
						{
							Refuse("write", {{"ids", Id}, {"values", {{Field.Name, "taken over"}}}});
							Refuse("call/write", {{"ids", Id}, {"args", FJsonDoc::array({{{Field.Name, "taken over"}}})}});
							break;
						}
					}
				}
				if (May["unlink"] == false)
				{
					Refuse("unlink", {{"ids", Id}});
					Refuse("call/unlink", {{"ids", Id}});
				}
			}
			const std::string Changed = Differences(Before, WholeDatabase());
			Hold(Changed.empty(), One.Name, "refused, and yet: " + Changed);
			Hold(One.Name == "admin" || Tried > 50, One.Name, "only " + std::to_string(Tried) + " attempts were made");
		}
	});
}

// The owner, 2026-12-12: "when a user is assigned a company, they shoudl have no knowlege that
// other comapines exist". Whatever is asked, the mark of the other company's records is in no answer.
static void CompanyWallTests()
{
	Run("every model: whoever is told of it gets its fields, those of a model that keeps no records too", [&]
	{
		const FEveryWorld World;
		int Abstract = 0;
		for (const FWhoAsks& One : World.People)
		{
			const FRemote Told = AskAs(One.Who, "GET", "/api/models");
			CHECK_EQ(Told.Status, 200);
			for (const FJsonDoc& Model : Told.Body)
			{
				const std::string Name = Model["model"].get<std::string>();
				Abstract += Model["abstract"].get<bool>();
				const FRemote Got = AskAs(One.Who, "GET", "/api/models/" + Name);
				Hold(Got.Status == 200 && Got.Body["fields"].is_array(), One.Name + " " + Name, "answers " + std::to_string(Got.Status));
			}
		}
		CHECK(Abstract > 3);
	});
	Run("every model: a read-only field is refused from outside, whoever asks", [&]
	{
		const FEveryWorld World;
		int Tried = 0;
		for (const FModelFacts& Model : EveryModel())
		{
			for (const FWhoAsks& One : World.People)
			{
				const FRemote Told = AskAs(One.Who, "GET", "/api/models/" + Model.Name);
				if (Told.Status != 200)
				{
					continue; // not there for them
				}
				for (const FJsonDoc& Field : Told.Body["fields"])
				{
					const std::string Name = Field["name"].get<std::string>();
					if (!Field.value("readonly", false) || Field.value("computed", false) || Name == "id" || Name == "create_uid" || Name == "create_date" || Name == "write_uid" || Name == "write_date")
					{
						continue;
					}
					++Tried;
					const FRemote Got = On(One.Who, Model.Name, "create", {{"values", {{Name, nullptr}}}});
					Hold(Got.Status == 422 && Got.Body.dump().find("is read-only: it cannot be set from outside") != std::string::npos, One.Name + " " + Model.Name + "." + Name, "is read-only, and giving it is answered " + std::to_string(Got.Status) + " " + Got.Body.dump());
				}
			}
		}
		CHECK(Tried > 10);
	});

	Run("every model: an open list of it follows what others save, with no word about that in the model", [&]
	{
		FEveryWorld World;
		const FWhoAsks& Admin = World.People.back();
		int Followed = 0;
		for (const FModelFacts& Model : EveryModel())
		{
			const FJsonDoc Question = {{"domain", FJsonDoc::array()}, {"fields", {"id", "write_date"}}, {"active_test", false}};
			FJsonDoc Asked = Question;
			Asked["live"] = true;
			const FRemote Shown = On(Admin.Who, Model.Name, "search", Asked);
			if (Model.bTransient || Shown.Status != 200 || Shown.Body["records"].empty())
			{
				continue; // not there for them, or nothing to change
			}
			const st_id Id = Shown.Body["records"][0]["id"];
			AsSystem([&](FEnv& Env) { // whatever else it does, a save notes when
				const auto Field = std::find_if(Model.Fields.begin(), Model.Fields.end(), [](const FModelFacts::FFieldFacts& One)
				{ return One.bStored && !One.bComputed && !One.bMany && One.Name != "id" && One.Name != "create_uid" && One.Name != "create_date" && One.Name != "write_uid" && One.Name != "write_date" && One.Name != "password"; });
				const FRecordset One = Env[Model.Name].Browse({Id});
				const Core::FMakingKeysToLogIn AsTheLoginCode; // a login or a key is saved by the login code alone
				Base::Write(One, Env.Vals({{Field->Name, One.Get(Field->Name)}}));
				Env.Commit();
			});
			const FRemote Told = AskAs(Admin.Who, "POST", "/api/live", {{"questions", FJsonDoc::array({{{"model", Model.Name}, {"action", "search"}, {"body", Question}, {"basis", Shown.Body["live"]}}})}});
			Hold(Told.Status == 200 && Told.Body["answers"][0].contains("answer"), Model.Name, "a change of it does not reach an open list: " + Told.Body.dump());
			++Followed;
		}
		CHECK(Followed > 30);
	});

	Run("company wall: what belongs to another company alone is in no answer to one who does not work there, whatever they ask", [&]
	{
		FWalledWorld World;
		const std::vector<FModelFacts> Models = EveryModel();
		Hold(World.Walled.count("sale.order") && World.Walled.count("res.partner") && World.Walled.size() >= 3, "the wall", "too little is behind it: " + std::to_string(World.Walled.size()) + " models");
		for (const std::string& Why : World.Left)
		{
			Hold(false, "the wall", "no record of South alone could be made: " + Why);
		}
		int Asked = 0;
		const auto Clean = [&](const FRemote& Got, const std::string& Where)
		{
			++Asked;
			std::string Text = Got.Body.dump();
			if (Got.Body.is_object() && Got.Body.contains("data") && Got.Body["data"].is_string())
			{ // a file: read as what it holds
				std::string Bytes;
				Text += Core::Crypto::FromBase64(Got.Body["data"].get<std::string>(), Core::Crypto::EBase64::Standard, Bytes) ? Bytes : std::string();
			}
			const size_t At = Text.find(FWalledWorld::Mark);
			Hold(Got.Status < 500, Where, "failed: " + Text);
			Hold(At == std::string::npos, Where, "tells of what belongs to South alone: " + (At == std::string::npos ? std::string() : Text.substr(At > 100 ? At - 100 : 0, 260)));
		};
		// The mark is there to be found: who works in both companies reads it.
		const FRemote Duos = On(World.People[2].Who, "sale.order", "search_read", {{"context", {{"allowed_company_ids", {World.Company, World.South}}}}});
		Hold(World.People[2].Name == "duo" && Duos.Body.dump().find(FWalledWorld::Mark) != std::string::npos, "duo", "does not find the marked order: the test would notice nothing");
		for (const FWhoAsks& One : World.People)
		{
			if (One.Name != "sal" && One.Name != "nia")
			{
				continue; // the two who work in the first company alone: with a role, and with none
			}
			for (const FModelFacts& Model : Models)
			{
				const auto Found = World.Walled.find(Model.Name);
				for (const auto& [Action, Body] : WaysToRead(Model, Found == World.Walled.end() ? std::vector<st_id>() : Found->second))
				{
					Clean(On(One.Who, Model.Name, Action, Body), One.Name + " " + Model.Name + "/" + Action + " " + Shorten(Body.dump()));
					FJsonDoc There = Body; // and said to be working where they do not work
					There["context"] = {{"allowed_company_ids", {World.South}}};
					Clean(On(One.Who, Model.Name, Action, There), One.Name + " " + Model.Name + "/" + Action + " as if in South");
				}
				Clean(AskAs(One.Who, "GET", "/api/models/" + Model.Name), One.Name + " GET " + Model.Name);
			}
			for (const char* Path : {"/api", "/api/menus", "/api/models", "/api/session"})
			{
				Clean(AskAs(One.Who, "GET", Path), One.Name + " GET " + Path);
			}
			for (int Id = 1; Id < 40; ++Id)
			{
				Clean(AskAs(One.Who, "GET", "/api/actions/" + std::to_string(Id)), One.Name + " GET action " + std::to_string(Id));
			}
			Clean(On(One.Who, "mail.notification", "call/inbox", {{"args", {false, 0}}}), One.Name + " inbox");
			Clean(On(One.Who, "mail.notification", "call/systray", {{"args", {"2026-12-12"}}}), One.Name + " tray");
		}
		CHECK(Asked > 2000);
	});
}

static const FArea GArea("every", {}, []
{
	EveryPathTests();
	EveryModelTests();
	CompanyWallTests();
});
