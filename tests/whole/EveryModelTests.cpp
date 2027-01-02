// Checks made from the lists themselves: every path the server answers, and every model and field
// of every app there is, asked by a user of each kind. A new route, model or field is covered the
// day it is added, with nothing to write here. A model none of whose records can be made from its
// fields alone fails the test until MakeOne() is told how.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "worlds/EveryWorld.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Everything;

namespace
{
	void EveryPathTests()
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
			const std::set<std::string> Anyone{"/api/session/login", "/api/session/logout", "/api/session/passkeys/question", "/api/session/passkeys/login", "/api/session/password/forgot", "/api/session/password/choose"};
			const std::set<std::string> Changing{"/api/session", "/api/session/login", "/api/session/logout", "/api/session/password/forgot", "/api/session/password/choose", "/api/session/password", "/api/session/passkeys/question", "/api/session/passkeys/login", "/api/mcp"}; // an agent's key alone opens that one (AgentTests.cpp)
			const FStrings All = Server::Paths();
			for (const char* Path : {"/api", "/api/menus", "/api/actions/<id>", "/api/models/<model>", "/api/models/<model>/search", "/api/rpc/atomic", "/api/session", "/api/session/apikeys/of", "/api/apps/<app>/run_anyway", "/api/sheets/write"})
			{ // one of each kind: a list that lost some would walk past them
				Hold(std::ranges::find(All, Path) != All.end(), Path, "is not in the list of paths");
			}
			size_t Seen = 0;
			for (std::string Path : All)
			{
				const bool bAnyone = Anyone.contains(Path);
				const bool bChanging = Changing.contains(Path);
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

	// Whether they are told of this field and that it may be set, so that a refusal is for the model; so for every field of a
	// model they are not told of.
	bool MayBeSet(const FRemote& Told, const std::string& Name)
	{
		return Told.Status != 200 || std::ranges::any_of(Told.Body["fields"], [&](const FJsonDoc& Field)
		{ return Field["name"] == Name && !Field.value("readonly", false); });
	}

	// What the rows of rights let this user do, as model and operation: read from the rows alone, not asked of the code that
	// is tested (584).
	std::set<std::pair<std::string, std::string>> GivenByRows(const std::string& Login)
	{
		std::set<std::pair<std::string, std::string>> Out;
		AsSystem([&](FEnv& Env)
		{
			std::set<st_id> Roles;
			std::vector<st_id> New = Base::Search(Env["res.users"], FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = Login}}).Related("group_ids").Ids();
			while (!New.empty())
			{
				const st_id Role = New.back();
				New.pop_back();
				if (Roles.insert(Role).second)
				{
					const std::vector<st_id> Within = Env["res.groups"].Browse({Role}).Related("implied_ids").Ids();
					New.insert(New.end(), Within.begin(), Within.end());
				}
			}
			for (const FRecordset&& Row : Base::Search(Env["ir.model.access"], FDomain{{.Field = "mode", .OperatorCode = ST_EQ, .Value = "allow"}}))
			{
				const FRecordset Role = Row.Related("group_id");
				if (!Role.IsEmpty() && !Roles.contains(Role.Id()))
				{
					continue;
				}
				for (const char* Operation : {"create", "write", "unlink"})
				{
					if (Row.Get((std::string("perm_") + Operation).c_str()).AsBool())
					{
						Out.emplace(std::string(Row.Related("model_id").Get("model").AsStr()), Operation);
					}
				}
			}
		});
		return Out;
	}

	void EveryModelTests()
	{
		// A test for each person, each in a process of its own beside the others: for all six at once it took 14 minutes.
		for (const char* Login : {"sal", "bob", "duo", "nia", "eva", "admin"})
		{
			const std::string Name = std::string("every model: what a user may not read is in no answer, whichever way they ask (") + Login + ")";
			Run(Name.c_str(), [&]
			{
				FEveryWorld const World;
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
						Hold(Got.Status < 500, std::format("{} {}/{}", One.Name, Model, Action), Body.dump() + " failed: " + Got.Body.dump());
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
								Hold(Mine.contains(Id) || !There.contains(Id), Where, std::string(Way) + " gives record " + std::to_string(Id) + ", which they may not read");
							}
						};
						if (Fields[Model.Name].empty())
						{ // not there for them: as a model that does not exist, whatever is asked of it
							Hold(Mine.empty(), Where, "is not described to them, and yet read");
							for (const std::string& Path : Server::Paths())
							{
								const std::string Begins = "/api/models/<model>/";
								if (Path.starts_with(Begins) && Path.find('<', Begins.size()) == std::string::npos)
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
							Hold(Given.contains(Id), Where, "search leaves out record " + std::to_string(Id) + ", which they may read");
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
							if (Field.Type != ST_F_MANY2ONE || !Field.bStored || !Fields[Model.Name].contains(Field.Name))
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
									Hold(std::ranges::find(Other, Whole) == Other.end() || Reads[Field.Comodel].contains(Whole), Where, "record " + Row["id"].dump() + " is read, and is a part of " + Field.Comodel + "(" + std::to_string(Whole) + "), which they may not read");
								}
								if (!Field.bMany || !Row.contains(Field.Name))
								{
									continue;
								}
								for (const FJsonDoc& Linked : Row[Field.Name])
								{
									const std::vector<st_id>& Other = Ids[Field.Comodel];
									const bool bKnown = std::ranges::find(Other, Linked.get<st_id>()) != Other.end();
									Hold(!bKnown || Reads[Field.Comodel].contains(Linked.get<st_id>()), Where, "record " + Row["id"].dump() + " lists " + Field.Name + " " + Linked.dump() + " (" + Field.Comodel + "), which they may not read");
								}
							}
						}
						// A field kept from them is one that does not exist, in every place a field is named.
						const FRemote Screens = Ask(Model.Name, "get_views", FJsonDoc::object());
						for (const FModelFacts::FFieldFacts& Field : Model.Fields)
						{
							if (Fields[Model.Name].contains(Field.Name) || Field.Name == "id")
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
							Hold(Screens.Status != 200 || !Has(Screens.Body.dump(), "name=\\\"" + Field.Name + "\\\""), Where, "a screen names " + Field.Name + ", which is kept from them");
						}
					}
				}
			});
		}

		// A form opens on a record nothing is typed into yet: what works its values out finds every link still empty.
		Run("every model: a new record's form opens with nothing filled in", [&]
		{
			FEveryWorld const World;
			size_t Opened = 0;
			for (const FWhoAsks& One : World.People)
			{
				for (const FModelFacts& Model : EveryModel())
				{
					const FRemote Got = On(One.Who, Model.Name, "onchange", FJsonDoc{{"values", FJsonDoc::object()}});
					Hold(Got.Status == 200 || Got.Status == 403 || Got.Status == 404, One.Name + " " + Model.Name, "its empty form answered " + std::to_string(Got.Status) + ": " + Got.Body.dump());
					Opened += Got.Status == 200;
				}
			}
			CHECK(Opened > 100);
		});

		Run("every model: what a user may not change stays as it is, whichever way they try", [&]
		{
			FEveryWorld const World;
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
				const std::set<std::pair<std::string, std::string>> Given = GivenByRows(One.Name);
				const std::map<std::string, std::string> Before = WholeDatabase();
				size_t Tried = 0;
				for (const FModelFacts& Model : Models)
				{
					const FRemote Told = AskAs(One.Who, "GET", "/api/models/" + Model.Name);
					const FJsonDoc May = Told.Status == 200 ? Told.Body["may"] : FJsonDoc{{"create", false}, {"write", false}, {"unlink", false}};
					for (const char* Operation : {"create", "write", "unlink"})
					{ // an administrator may do what no row gives to anybody; what is reached through another record has no rows
						Hold(May[Operation] == false || Model.bThroughAnother || One.Name == "admin" || Given.contains({Model.Name, Operation}), One.Name + " " + Model.Name, std::string("is said to be theirs to ") + Operation + ", and no row of rights says so");
					}
					const FJsonDoc Id = IdList({Last[Model.Name]});
					const FJsonDoc Nothing = FJsonDoc::object();
					const auto Refuse = [&](const std::string& Action, const FJsonDoc& Body)
					{
						++Tried;
						const FRemote Got = On(One.Who, Model.Name, Action, Body);
						// For what they may not do, and not for a value that is wrong; a model they are not told of is not there.
						Hold(Got.Status == (Told.Status == 200 ? 403 : 404), One.Name + " " + Model.Name + "/" + Action, "may not, and is answered " + std::to_string(Got.Status) + " " + Got.Body.dump());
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
							if (Field.Type == ST_F_CHAR && Field.bStored && MayBeSet(Told, Field.Name))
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
	void CompanyWallTests()
	{
		Run("every model: whoever is told of it gets its fields, those of a model that keeps no records too", [&]
		{
			const FEveryWorld World;
			size_t Abstract = 0;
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
		Run("every model: a field is said to be searchable when a search on it is answered, and only then", [&]
		{
			const FEveryWorld World;
			std::map<bool, size_t> Tried;
			std::map<std::string, bool> Said;
			for (const FWhoAsks& One : World.People)
			{
				for (const FModelFacts& Model : One.Name == "admin" ? EveryModel() : std::vector<FModelFacts>())
				{
					const FRemote Told = AskAs(One.Who, "GET", "/api/models/" + Model.Name);
					if (Told.Status != 200 || On(One.Who, Model.Name, "count", {{"domain", FJsonDoc::array()}}).Status != 200)
					{
						continue; // not there for them, or it keeps no records
					}
					for (const FJsonDoc& Field : Told.Body.at("fields"))
					{
						const std::string Name = Field.at("name").get<std::string>();
						const std::string Where = Model.Name + "." + Name;
						const bool bSaid = Field.at("searchable").get<bool>();
						const FRemote Got = On(One.Who, Model.Name, "count", {{"domain", FJsonDoc::array({FJsonDoc::array({Name, "=", false})})}});
						Hold(Got.Status == (bSaid ? 200 : 422), Where, std::string(bSaid ? "is" : "is not") + " said to be searchable, and a search is answered " + std::to_string(Got.Status) + " " + Got.Body.dump());
						++Tried[bSaid];
						Said[Where] = bSaid;
					}
				}
			}
			CHECK(Tried[true] > 500 && Tried[false] > 20);
			CHECK(!Said.at("res.partner.activity_date_deadline") && !Said.at("res.users.activity_date_deadline")); // the user has it of their contact
		});

		Run("every model: a read-only field is refused from outside, whoever asks", [&]
		{
			const FEveryWorld World;
			size_t Tried = 0;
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
						Hold(Got.Status == 422 && Strata::HasPart(Got.Body.dump(), "is read-only: it cannot be set from outside"), One.Name + " " + Model.Name + "." + Name, "is read-only, and giving it is answered " + std::to_string(Got.Status) + " " + Got.Body.dump());
					}
				}
			}
			CHECK(Tried > 10);
		});

		Run("every model: an open list of it follows what others save, with no word about that in the model", [&]
		{
			FEveryWorld World;
			const FWhoAsks& Admin = World.People.back();
			size_t Followed = 0;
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
				bool bSaved = false;
				std::string Why;
				AsSystem([&](FEnv& Env) { // whatever else it does, a save notes when
					const auto Field = std::ranges::find_if(Model.Fields, [](const FModelFacts::FFieldFacts& One)
					{ return One.bStored && !One.bComputed && !One.bMany && One.Name != "id" && One.Name != "create_uid" && One.Name != "create_date" && One.Name != "write_uid" && One.Name != "write_date" && One.Name != "password"; });
					const Core::FMakingKeysToLogIn AsTheLoginCode; // a login or a key is saved by the login code alone
					for (const FJsonDoc& Record : Shown.Body["records"])
					{
						const FRecordset One = Env[Model.Name].Browse({Record["id"].get<st_id>()});
						try
						{
							Env.Atomic([&]
							{ Base::Write(One, Env.Vals({{Field->Name, One.Get(Field->Name)}})); });
							bSaved = true;
							break;
						}
						catch (const FError& Refused) // finished, as the goods a transfer moved: the next one
						{
							Why = Refused.what();
						}
					}
					Env.Commit();
				});
				Hold(bSaved, Model.Name, "refuses to have any of the records of the list saved as they are: " + Why);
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
			Hold(World.Walled.contains("sale.order") && World.Walled.contains("res.partner") && World.Walled.size() >= 3, "the wall", "too little is behind it: " + std::to_string(World.Walled.size()) + " models");
			for (const std::string& Why : World.Left)
			{
				Hold(false, "the wall", "no record of South alone could be made: " + Why);
			}
			FAtTheWall Wall(World);
			// The mark is there to be found: who works in both companies reads it.
			const FRemote Duos = On(World.People.at(2).Who, "sale.order", "search_read", {{"context", {{"allowed_company_ids", {World.Company, World.South}}}}});
			Hold(World.People.at(2).Name == "duo" && Strata::HasPart(Duos.Body.dump(), FWalledWorld::Mark), "duo", "does not find the marked order: the test would notice nothing");
			for (const FWhoAsks& One : World.People)
			{
				if (One.Name != "sal" && One.Name != "nia")
				{
					continue; // the two who work in the first company alone: with a role, and with none
				}
				for (const FModelFacts& Model : Models)
				{
					Wall.AskEveryWay(One, Model);
				}
				Wall.AskBesides(One);
			}
			CHECK(Wall.Asked > 2000);
		});
	}

	// What `Env` is refused, of every field of every model that is worked out, because its method reads what the field does not
	// say it depends on. Rights and an app's own refusals say something else.
	std::set<std::string> UndeclaredReads(const FEnv& Env, size_t& Read)
	{
		std::set<std::string> Out;
		for (const FModelFacts& Model : EveryModel())
		{
			for (const FModelFacts::FFieldFacts& Field : Model.Fields)
			{
				if (!Field.bComputed)
				{
					continue;
				}
				try
				{
					for (const FRecordset&& One : Base::Search(Env[Model.Name], FDomain().WithArchived()))
					{
						Field.bMany ? static_cast<void>(One.Related(Field.Name).Num()) : static_cast<void>(One.Get(Field.Name).IsNull());
						++Read;
					}
				}
				catch (const FError& Refusal)
				{
					if (Has(Refusal.what(), "does not say it depends on"))
					{
						Out.insert(Model.Name + "." + Field.Name + ": " + Refusal.what());
					}
				}
			}
		}
		return Out;
	}

	// The check of what a method reads does not look at who asks: a name left out stays unseen when nobody reads the field where
	// there is something to read, as two of Inventory's packages did (744). So every one is read, on records that are linked to
	// each other, and then once more with every switch of the settings on: behind one of them a contact's price list read its
	// country unnamed, which only the walk through every screen noticed.
	void DependsTests()
	{
		Run("every model: what is worked out reads only what it says it depends on, for the system and for people, on records that hold something (744)", []
		{
			const FWalledWorld World;
			const auto Ask = [](const Host::FEnvPtr& Handle, const std::string& Who)
			{
				size_t Read = 0;
				for (const std::string& Undeclared : UndeclaredReads(FEnv(Handle.get()), Read))
				{
					Hold(false, Who, Undeclared);
				}
				Hold(Read > 100, Who, "only " + std::to_string(Read) + " values were read: the test would notice little");
			};
			const auto AskEverybody = [&](const std::string& When)
			{
				Ask(Host::NewEnv(), "the system" + When);
				for (const char* Login : {"admin", "duo"})
				{
					st_id Id = 0;
					AsSystem([&](FEnv& Env)
					{ Id = Base::Search(Env["res.users"], FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = Login}}).Id(); });
					Ask(Host::NewEnvAs(Id), Login + When);
				}
			};
			AskEverybody("");
			SwitchEverythingOn();
			AskEverybody(", with every switch on");
		});
	}

	// A role is no way over the wall either, whichever it is (583). For each there are two people, one on each side: what the one in
	// South reads there is what the role could show, and none of it may be told to the other.
	void RoleWallTests()
	{
		Run("company wall: somebody of each role is told nothing of another company's records that the same role reads there (583)", []
		{
			const FWalledWorld World;
			std::vector<FHolder> Here;
			std::vector<FHolder> There;
			AsSystem([&](FEnv& Env)
			{
				Here = OneOfEachRole(Env, World.Company, "here ");
				There = OneOfEachRole(Env, World.South, "there ");
			});
			std::map<std::string, FModelFacts> Models;
			for (FModelFacts& Model : EveryModel())
			{
				Models[Model.Name] = std::move(Model);
			}
			// Whoever sets the server up reads these of every company, by a rule that says so or for want of one. Whether that is to
			// stay is the owner's to say; asked here to be so still, or this list would hide a wall that has been closed since.
			const std::set<std::string> OpenToSettings{"ir.filters", "ir.sequence", "mail.alias"};
			std::map<std::string, size_t> Readers;
			FAtTheWall Wall(World);
			for (size_t Index = 0; Index < Here.size(); ++Index)
			{
				const FWhoAsks Mine{.Name = Here.at(Index).Login, .Who = LogIn(Here.at(Index).Login, SalPw)};
				const FWhoAsks Theirs{.Name = There.at(Index).Login, .Who = LogIn(There.at(Index).Login, SalPw)};
				CHECK(!Mine.Who.empty() && !Theirs.Who.empty());
				for (const auto& [Name, Ids] : World.Walled)
				{
					if (!Wall.Shows(Theirs, Name))
					{
						continue; // the role reads none of it anywhere
					}
					const bool bOpen = Here.at(Index).Role == "base.group_system" && OpenToSettings.contains(Name);
					Hold(Wall.Shows(Mine, Name) == bOpen, Mine.Name + " " + Name, bOpen ? "is kept from them now: take it off the list" : "a search shows them South's");
					const bool bEveryWay = Readers[Name]++ < 2; // the ways are the same for all roles; the rules are not
					for (const char* Part : {"", ".message", ".activity"})
					{
						const auto Model = Models.find(Name + Part);
						if (bOpen || Model == Models.end())
						{
							continue;
						}
						if (bEveryWay)
						{
							Wall.AskEveryWay(Mine, Model->second);
							continue;
						}
						Wall.AskIn({{"search_read", {{"limit", 0}, {"context", {{"active_test", false}}}}}, {"read", {{"ids", Ids}}}, {"name_search", {{"name", ""}, {"limit", 0}}}}, Mine, Model->first);
					}
				}
				Wall.AskBesides(Mine);
			}
			for (const auto& [Name, Ids] : World.Walled)
			{
				Hold(Readers[Name] > 0, Name, "no role reads South's of it in South: nothing is known of its wall");
			}
			CHECK(Wall.Asked > 2000);
		});
	}

	// What a screen's view says its buttons call: the methods of the record's model.
	std::set<std::string> ButtonsIn(const std::string& Arch)
	{
		std::set<std::string> Out;
		const std::string Names = " name=\"";
		for (size_t At = Arch.find("<button "); At != std::string::npos; At = Arch.find("<button ", At + 1))
		{
			const std::string Button = Arch.substr(At, Arch.find('>', At) - At);
			const size_t Name = Button.find(Names);
			if (Name != std::string::npos && Has(Button, " type=\"object\""))
			{
				const size_t From = Name + Names.size();
				Out.insert(Button.substr(From, Button.find('"', From) - From));
			}
		}
		return Out;
	}

	// Somebody who asks for each change of a record twice with the stamp it was read with, as a form does that heard nothing.
	struct FAsksTwice
	{
		Server::FHeaders Who;
		std::set<std::string> Done{};    // what changed something the first time, as "sale.order/copy"
		std::set<std::string> Nothing{}; // and what did not
		std::set<std::string> Refused{};

		// The value of one plain field of the record, to be saved as it is.
		[[nodiscard]] FJsonDoc OneValue(const std::string& Model, st_id Id) const
		{
			const FJsonDoc Told = AskAs(Who, "GET", "/api/models/" + Model).Body;
			for (const FJsonDoc& Field : Told.value("fields", FJsonDoc::array()))
			{
				static constexpr auto Plain = FixedSet<std::string_view>({"boolean", "char", "float", "integer", "text"});
				const std::string Name = Field.at("name").get<std::string>();
				if (Name != "id" && Plain.contains(Field.at("type").get<std::string>()) && !Field.value("readonly", false) && !Field.value("computed", false))
				{
					const FRemote Got = On(Who, Model, "read", {{"ids", {Id}}, {"fields", {Name}}});
					return Got.Status == 200 && !Got.Body.at("records").empty() ? FJsonDoc{{Name, Got.Body.at("records").at(0).at(Name)}} : FJsonDoc();
				}
			}
			return {};
		}
		// Every change a form offers for this record but its deletion: what is asked, and with what.
		[[nodiscard]] std::vector<std::pair<std::string, FJsonDoc>> ChangesOf(const std::string& Model, st_id Id) const
		{
			std::vector<std::pair<std::string, FJsonDoc>> Out;
			Out.emplace_back("copy", FJsonDoc::object());
			if (const FJsonDoc Value = OneValue(Model, Id); !Value.is_null())
			{
				Out.emplace_back("write", FJsonDoc{{"values", Value}});
			}
			const FRemote Views = On(Who, Model, "get_views", ParseJson(R"({"views": [[false, "form"], [false, "list"]]})"));
			if (Views.Status != 200)
			{
				return Out;
			}
			for (const char* Kind : {"form", "list"})
			{
				for (const std::string& Method : ButtonsIn(Views.Body.at("views").at(Kind).at("arch").get<std::string>()))
				{
					Out.emplace_back("call/" + Method, FJsonDoc::object());
				}
			}
			for (const FJsonDoc& Bound : Views.Body.at("actions"))
			{
				Out.emplace_back("run_action", FJsonDoc{{"action", Bound.at("id")}});
			}
			return Out;
		}
		// The stamp of the record as an answer gives it, in a list; of one that is gone none.
		[[nodiscard]] FRemote ReadStamp(const std::string& Model, st_id Id)
		{
			const FJsonDoc Body{{"ids", {Id}}, {"fields", FJsonDoc::array()}, {"stamps", true}};
			FRemote Out = On(Who, Model, "read", Body);
			if (Out.Status == 401)
			{ // their own login was among what was changed
				Who = LogIn("admin", AdminPw);
				Out = On(Who, Model, "read", Body);
			}
			return Out;
		}
		void Twice(const std::string& Model, st_id Id, const std::string& Action, FJsonDoc Body)
		{
			const std::string Where = Model + "/" + Action;
			const FRemote Read = ReadStamp(Model, Id);
			if (Read.Status != 200 || Read.Body.at("stamps").at(0) == 0)
			{
				return; // it went with another
			}
			Body["ids"] = FJsonDoc::array({Id});
			Body["stamps"] = Read.Body.at("stamps");
			const FRemote First = On(Who, Model, Action, Body);
			Hold(First.Status < 500 && First.Status != 400, Where, "the first time: " + First.Body.dump());
			if (First.Status != 200)
			{
				Refused.insert(Where);
				return;
			}
			const FRemote Second = On(Who, Model, Action, Body);
			if (Second.Status != 200)
			{ // it ended before anything was done
				Hold(Second.Status == 401 || (Second.Status == 409 && Second.Body.at("error").at("name") == "OutOfDate"), Where, "the same once more: " + Second.Body.dump());
				Done.insert(Where);
				return;
			}
			const std::map<std::string, std::string> Before = WholeDatabase();
			CHECK_EQ(On(Who, Model, Action, Body).Status, 200);
			const std::string Changed = Differences(Before, WholeDatabase());
			Hold(Changed.empty(), Where, "it did something each time it was asked with the same stamp: " + Changed);
			Nothing.insert(Where);
		}
		// A button on a copy of the record where it can be copied: as it was before any other button.
		void TwiceOnCopy(const std::string& Model, st_id Id, const std::string& Action, const FJsonDoc& Body)
		{
			const FRemote Copy = Action == "copy" ? FRemote{} : On(Who, Model, "copy", {{"ids", {Id}}});
			Twice(Model, Copy.Status == 200 ? Copy.Body.at("ids").at(0).get<st_id>() : Id, Action, Body);
		}
	};

	void SentTwiceTests()
	{
		Run("every model: each change a form offers, sent twice with the stamp the record was read with, is done once", []
		{
			const FEveryWorld World;
			// Other machines are reached by these, and not waited for here; the last makes ten thousand records.
			static constexpr auto Outside = FixedSet<std::string_view>({"call/test_smtp_connection", "call/test_connection", "call/send_test_letter", "call/fill_ten_thousand"});
			CHECK_EQ(World.People.back().Name, std::string("admin"));
			FAsksTwice Asks{.Who = World.People.back().Who};
			const std::vector<FModelFacts> Models = EveryModel();
			for (const bool bDeletes : {false, true}) // last, as the others need what is deleted
			{
				for (const FModelFacts& Model : Models)
				{
					const FRemote Found = On(Asks.Who, Model.Name, "search", {{"active_test", false}, {"limit", 2}, {"order", "id desc"}});
					for (const st_id Id : Found.Status == 200 ? IdsOf(Found.Body.at("ids")) : std::set<st_id>())
					{
						if (bDeletes)
						{
							Asks.Twice(Model.Name, Id, "unlink", FJsonDoc::object());
							continue;
						}
						for (const auto& [Action, Body] : Asks.ChangesOf(Model.Name, Id))
						{
							if (!Outside.contains(Action))
							{
								Asks.TwiceOnCopy(Model.Name, Id, Action, Body);
							}
						}
					}
				}
			}
			for (const char* Named : {"res.partner/write", "res.partner/copy", "res.partner/unlink", "sale.order/call/confirm", "sale.order/copy", "stock.picking/call/action_confirm"})
			{ // a few by name: a world or a view that lost them would be walked past
				Hold(Asks.Done.contains(Named), Named, "changed nothing the first time");
			}
			Hold(Asks.Done.size() > 200, "sent twice", std::to_string(Asks.Done.size()) + " did something, " + std::to_string(Asks.Nothing.size()) + " nothing, " + std::to_string(Asks.Refused.size()) + " were refused");
		});
	}

	void WholeEveryModelTestsEach()
	{
		EveryPathTests();
		EveryModelTests();
		CompanyWallTests();
		DependsTests();
		RoleWallTests();
		SentTwiceTests();
	}
} // namespace

extern const FArea WholeEveryModelTests;
constinit const FArea WholeEveryModelTests("every", {}, WholeEveryModelTestsEach);
