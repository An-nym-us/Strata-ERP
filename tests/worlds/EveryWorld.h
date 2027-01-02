// What the tests that ask everything of everybody share: the models there are, a world with at least two records of
// each, people of every kind, and records of another company behind a wall.
#pragma once

#include "access/Access.h"
#include "worlds/LoginWorld.h"

#include <base/models/ir_attachment.h>

#include <algorithm>
#include <deque>

// The models there are, records made of them, and the worlds of EveryModelTests.cpp and SecretTests.cpp.
namespace Everything
{

	using namespace Strata;

	// Someone who asks, and what they answered to so far is checked against.
	struct FWhoAsks
	{
		std::string Name;
		Server::FHeaders Who;
	};

	// What the registry says of the installed models, kept for the length of a test.
	struct FModelFacts
	{
		std::string Name{};
		bool bTransient = false;
		bool bThroughAnother = false;       // whether a record may be read or changed goes by the one it is reached through
		std::vector<std::string> Methods{}; // those a request may name
		struct FFieldFacts
		{
			std::string Name, Comodel;
			uint32_t Type = 0;
			bool bStored = false, bRequired = false, bMany = false;
			bool bPart = false;       // the record is a part of the one it links to, and goes with it
			bool bComputed = false;   // worked out from other fields
			std::string Inverse = {}; // of a list of lines: the link on the line that leads back
		};
		std::vector<FFieldFacts> Fields{};
	};
	inline std::vector<FModelFacts> EveryModel()
	{
		std::vector<FModelFacts> Out;
		auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
		{
			if (Model->bAbstract)
			{
				continue;
			}
			FModelFacts Facts;
			Facts.Name = Model->NameText;
			Facts.bTransient = Model->bTransient;
			Facts.bThroughAnother = Model->ThroughLink() != nullptr;
			for (const Core::FField& Field : Model->Fields)
			{
				Facts.Fields.push_back({.Name = Core::NameToText(Field.Name), .Comodel = (Field.Comodel != 0) ? Core::NameToText(Field.Comodel) : "", .Type = Field.Type, .bStored = Field.Stored() && !Field.bInherited, .bRequired = Field.Required(), .bMany = Field.Type == ST_F_ONE2MANY || Field.Type == ST_F_MANY2MANY,
				                        // a model that is reached through one record (a message, an activity) is a part of that one alone
				                        .bPart = Field.Type == ST_F_MANY2ONE && Field.Required() && Field.Ondelete == ST_OD_CASCADE && !Field.bInherited && ((Model->Through == 0U) || Field.Name == Model->Through),
				                        .bComputed = Field.Computed(),
				                        .Inverse = (Field.Inverse != 0) ? Core::NameToText(Field.Inverse) : ""});
			}
			Out.push_back(std::move(Facts));
		}
		return Out;
	}

	// Everything the database holds, as text: the same before and after means nothing was changed.
	inline std::map<std::string, std::string> WholeDatabase()
	{
		std::map<std::string, std::string> Out;
		auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		Core::FEnv* Host = Core::Owner(Env.Raw());
		for (const auto& Model : Host->ModelRegistry->AllModels())
		{
			if (Model->bAbstract)
			{
				continue;
			}
			std::vector<std::string> Columns;
			for (const Core::FField& Field : Model->Fields)
			{
				const bool bColumn = !Field.Column.empty() && Field.Type != ST_F_ONE2MANY && Field.Type != ST_F_MANY2MANY && Field.Stored() && !Field.bInherited;
				// Sessions and keys note when they were last used, and a login then lasts longer: that is not a change anyone asked for.
				const bool bMomentOfUse = Model->NameText == "res.users.session" && Field.Column == "write_date";
				if (bColumn && !bMomentOfUse && Field.Column != "last_use" && Field.Column != "last_seen")
				{
					Columns.push_back(Field.Column);
				}
			}
			const std::vector<st_id> Ids = Host->Store().Search(Model->Table, {}, {});
			std::vector<std::vector<Core::FVal>> Rows = Host->Store().Read(Model->Table, Ids, Columns);
			if (Model->NameText == "res.users.session")
			{ // how long after its last use a login ends
				const std::vector<std::vector<Core::FVal>> Seen = Host->Store().Read(Model->Table, Ids, {"last_seen"});
				const auto Ends = NumberAs<size_t>(std::ranges::find(Columns, "expires") - Columns.begin());
				for (size_t Row = 0; Row < Ids.size(); ++Row)
				{
					Rows.at(Row).at(Ends) = Core::FVal::OfInt(Rows.at(Row).at(Ends).IntValue - Seen.at(Row).at(0).IntValue);
				}
			}
			for (size_t Row = 0; Row < Ids.size(); ++Row)
			{
				std::string& Text = Out[Model->NameText + "(" + std::to_string(Ids.at(Row)) + ")"];
				for (size_t At = 0; At < Columns.size(); ++At)
				{
					Text += Columns.at(At) + "=" + (Rows.at(Row).at(At).IsNull() ? "-" : Rows.at(Row).at(At).Text()) + ";";
				}
			}
			for (const Core::FField& Field : Model->Fields)
			{
				if (Field.Type != ST_F_MANY2MANY || Field.Computed() || Field.bInherited)
				{
					continue;
				}
				for (const auto& [One, Other] : Host->Store().RelRead({.Table = Field.RelationTableName, .HolderColumn = Field.RelationColumn1, .LinkedColumn = Field.RelationColumn2}, Ids))
				{
					Out[Model->NameText + "(" + std::to_string(One) + ")"] += Core::NameToText(Field.Name) + "+" + std::to_string(Other) + ";";
				}
			}
		}
		return Out;
	}
	// The first few records that differ between two of the above.
	inline std::string Differences(const std::map<std::string, std::string>& Before, const std::map<std::string, std::string>& After)
	{
		std::string Out;
		int Left = 4;
		for (const auto& [Record, Text] : After)
		{
			const auto Was = Before.find(Record);
			if ((Was == Before.end() || Was->second != Text) && Left-- > 0)
			{
				Out += Record;
				Out += Was == Before.end() ? " is new: " + Text : " was " + Was->second + " is " + Text;
				Out += "\n";
			}
		}
		for (const auto& [Record, Text] : Before)
		{
			if ((!After.contains(Record)) && Left-- > 0)
			{
				Out += Record + " is gone\n";
			}
		}
		return Out;
	}

	// Makes one record of a model as the system, from what its fields need; `Nth` makes texts
	// that must differ differ. Throws when the model wants more than that.
	// With `Company`, a model that says which company a record is of makes it of that one.
	st_id MakeOne(const FEnv& Env, const std::string& Model, int Nth, int Depth = 0, st_id Company = 0);

	// Whether no record of a model can be: it has to name a kind of record, and no app there is brings one of those.
	inline bool WantsMissingApp(const FEnv& Env, const std::string& Model)
	{
		const std::vector<Core::FField>& Fields = RequirePointed(Core::Owner(Env.Raw())->ModelRegistry->Get(Core::MakePermanentName(Model))).Fields;
		return std::ranges::any_of(Fields, [](const Core::FField& Field) noexcept
		{ return Field.ModelsWith && Field.Required() && Field.Selection.empty(); });
	}

	// The id of one in an answer's list: of a record, of a link with its name behind it, or the id itself.
	inline st_id IdOf(const FJsonDoc& One)
	{
		if (One.is_object())
		{
			return One["id"].get<st_id>();
		}
		return One.is_array() ? One[0].get<st_id>() : One.get<st_id>();
	}
	// The ids in an answer's list of records or ids.
	inline std::set<st_id> IdsOf(const FJsonDoc& List)
	{
		std::set<st_id> Out;
		for (const FJsonDoc& One : List)
		{
			Out.insert(IdOf(One));
		}
		return Out;
	}
	inline std::string Shorten(const std::string& Text)
	{
		return Text.size() > 300 ? Text.substr(0, 300) + "..." : Text;
	}

	// Every switch of the Settings screen on: what is off is described to nobody.
	void SwitchEverythingOn();

	// A check whose place is the model, user and way in, not the line.
	inline void Hold(bool bHolds, const std::string& Where, const std::string& What)
	{
		++GChecks;
		if (!bHolds)
		{
			Fail(__FILE__, __LINE__, Where + ": " + Shorten(What));
		}
	}

	// A login world with every app there is installed, a second company with a salesperson of its
	// own, someone who works in both, and at least two records of every model.
	struct FEveryWorld : FLoginWorld
	{
		const FKeptFiles Files{}; // for models that look into the files they are given
		std::vector<FWhoAsks> People{};
		st_id South = 0;

		FEveryWorld() noexcept(false)
		{
			FStrings Apps = Program().Mounted;
			Apps.emplace_back("tvault");
			CHECK(Install(Apps));
			AsSystem([&](FEnv& Env)
			{
				South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				const st_id Salesman = Env.Ref("sale.group_sale_salesman").Id();
				const auto User = [&](const char* Login, st_id Role, st_id Home, std::initializer_list<st_id> Companies)
				{
					return Base::Create(Env["res.users"], Env.Vals({{"name", Login}, {"login", Login}, {"password", SalPw}, {"group_ids", FValue::Ids({Role})}, {"company_id", FValue::Ref(Home)}, {"company_ids", FValue::Ids(Companies)}})).Id();
				};
				const st_id Bob = User("bob", Salesman, South, {South});
				User("duo", Env.Ref("sale.group_sale_manager").Id(), Company, {Company, South});
				const st_id Theirs = Base::Create(Env["res.partner"], Env.Vals({{"name", "South only"}, {"company_ids", FValue::Ids({South})}})).Id();
				Base::Create(Env["sale.order"], Env.Vals({{"name", "O-south"}, {"partner_id", FValue::Ref(Theirs)}, {"user_id", FValue::Ref(Bob)}, {"company_id", FValue::Ref(South)}}));
				Base::Create(Env["res.partner"], Env.Vals({{"name", "Archived"}, {"active", false}}));
				Env.Commit();
			});
			for (const FModelFacts& Model : EveryModel())
			{
				AsSystem([&](FEnv& Env)
				{
					for (int Nth = 0; Nth < 2; ++Nth)
					{
						try
						{
							MakeOne(Env, Model.Name, Nth);
							Env.Commit();
						}
						catch (const FError& Problem)
						{
							Env.Rollback();
							const bool bEnough = Base::SearchCount(Env[Model.Name], FDomain().WithArchived()) > 1 || WantsMissingApp(Env, Model.Name);
							Hold(bEnough, Model.Name, std::string("no record of it could be made, so nothing is known of it; tell MakeOne() what it needs: ") + Problem.what());
							break;
						}
					}
				});
			}
			for (const auto& [Login, Password] : std::vector<std::pair<const char*, const char*>>{{"sal", SalPw}, {"bob", SalPw}, {"duo", SalPw}, {"nia", NiaPw}, {"eva", EvaPw}, {"admin", AdminPw}})
			{
				People.push_back({.Name = Login, .Who = LogIn(Login, Password)});
				CHECK(!People.back().Who.empty());
			}
		}
		FEveryWorld(const FEveryWorld&) = delete;
		FEveryWorld& operator=(const FEveryWorld&) = delete;
		FEveryWorld(FEveryWorld&&) = delete;
		FEveryWorld& operator=(FEveryWorld&&) = delete;
		~FEveryWorld() = default;
	};

	const TMethod<int64_t(std::string_view, std::string_view, FValue)> PostMessage{"message_post"};

	// The wall's world: beside everything else, of every model that belongs to a company a record
	// of South alone, marked in its texts, with a comment, something to do and a change of its name.
	struct FWalledWorld : FEveryWorld
	{
		static constexpr const char* Mark = "zqxwall";
		std::map<std::string, std::vector<st_id>> Walled{}; // by model
		FStrings Left{};                                    // models no such record could be made of, and why
		std::deque<std::string> Texts{};

		static bool Belongs(const FModelFacts& Model)
		{
			const bool bCompany = std::ranges::any_of(Model.Fields, [](const FModelFacts::FFieldFacts& Field)
			{ return Field.Name == "company_id" && Field.bStored && Field.Comodel == "res.company"; });
			// Users and companies are told of by rules of their own (ROADMAP, "Several companies").
			static constexpr auto Apart = FixedSet<std::string_view>({"res.users", "res.company"});
			return !Model.bTransient && !Apart.contains(Model.Name) && (bCompany || Model.Name == "res.partner");
		}
		// Puts the record `Id` behind the wall, with what is said and planned on it.
		void Wall(const FEnv& Env, const FModelFacts& Model, st_id Id)
		{
			static constexpr auto Marked = FixedSet<std::string_view>({"name", "note", "description", "summary", "comment", "ref", "street", "city"});
			// What makes its links itself, or may not have them all: MakeOne gave it South's.
			static constexpr auto KeepsItsLinks = FixedSet<std::string_view>({"stock.warehouse", "stock.move.line", "stock.storage.category.capacity"});
			const FRecordset One = Env[Model.Name].Browse({Id});
			FVals Vals = Env.Vals({});
			bool bChatter = false;
			bool bActivities = false;
			for (const FModelFacts::FFieldFacts& Field : Model.Fields)
			{
				bChatter = bChatter || Field.Name == "message_ids";
				bActivities = bActivities || Field.Name == "activity_ids";
				if (Field.Name == (Model.Name == "res.partner" ? "company_ids" : "company_id") && !Field.bComputed)
				{
					Vals.Set(Field.Name, Field.bMany ? FValue::Ids({South}) : FValue::Ref(South));
				}
				else if (Field.Type == ST_F_MANY2ONE && Field.bStored && !Field.bComputed && (Walled.contains(Field.Comodel)) && !KeepsItsLinks.contains(Model.Name))
				{ // what is behind the wall links to what is behind it: a task to its project, which gives it its company
					Vals.Set(Field.Name, FValue::Ref(Walled[Field.Comodel].back()));
				}
				if (Field.bStored && (Field.Type == ST_F_CHAR || Field.Type == ST_F_TEXT) && Marked.contains(Field.Name))
				{
					Vals.Set(Field.Name, FValue(std::string_view(Texts.emplace_back(std::string(Mark) + " " + Field.Name))));
				}
			}
			Base::Write(One, Vals);
			if (Model.Name != "res.partner" && One.Get("company_id").AsInt() != South)
			{
				throw FError("it is not South's");
			}
			if (bChatter)
			{
				PostMessage(One, Texts.emplace_back(std::string(Mark) + " said"), "comment", FValue::Ids(std::vector<st_id>{}));
				if (bActivities)
				{
					Base::Create(Env[Model.Name + ".activity"], Env.Vals({{"res_id", FValue::Ref(Id)}, {"summary", std::string_view(Texts.emplace_back(std::string(Mark) + " to do"))}, {"date_deadline", "2026-12-20"}}));
				}
				Base::Create(Env["mail.notification"], Env.Vals({{"user_id", FValue::Ref(Sal)}, {"res_model", Model.Name}, {"res_id", FValue::Ref(Id)}, {"reason", "mention"}}));
			}
		}
		FWalledWorld() noexcept(false)
		{
			MultiCompany(true);
			for (const FModelFacts& Model : EveryModel())
			{
				if (!Belongs(Model))
				{
					continue;
				}
				AsSystem([&](FEnv& Env)
				{
					try
					{
						const st_id Id = MakeOne(Env, Model.Name, 7, 0, South);
						Wall(Env, Model, Id);
						Env.Commit();
						Walled[Model.Name].push_back(Id);
					}
					catch (const FError& Why)
					{
						Env.Rollback();
						if (!WantsMissingApp(Env, Model.Name))
						{
							Left.push_back(Model.Name + ": " + Why.what());
						}
					}
				});
			}
		}
		FWalledWorld(const FWalledWorld&) = delete;
		FWalledWorld& operator=(const FWalledWorld&) = delete;
		FWalledWorld(FWalledWorld&&) = delete;
		FWalledWorld& operator=(FWalledWorld&&) = delete;
		~FWalledWorld() = default;
	};

	// Somebody with one role and no other, who works in one company.
	struct FHolder
	{
		std::string Role, Login;
		st_id User = 0;
	};
	// One for each role that an app brings; `Before` tells their logins from those of another company's.
	inline std::vector<FHolder> OneOfEachRole(const FEnv& Env, st_id Company, const std::string& Before = "only ")
	{
		std::vector<FHolder> Out;
		const st_id Export = Env.Ref("base.group_allow_export").Id(); // it gives no right to any model, and what is exported is to be asked too
		for (const FRecordset&& Role : Base::Search(Env["res.groups"], FDomain().WithArchived().OrderBy("id")))
		{
			const FRecordset Row = Base::Search(Env["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "res.groups"}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Role.Id()}}.Limit(1));
			if (Row.IsEmpty())
			{
				continue; // made by hand
			}
			const std::string Name = std::string(Row.Get("module").AsStr()) + "." + std::string(Row.Get("name").AsStr());
			const std::string Login = Before + Name;
			const st_id User = Base::Create(Env["res.users"], Env.Vals({{"name", Login}, {"login", Login}, {"password", SalPw}, {"group_ids", FValue::Ids({Role.Id(), Export})}, {"company_id", FValue::Ref(Company)}, {"company_ids", FValue::Ids({Company})}})).Id();
			Base::Write(Env["res.users"].Browse({User}), Env.Vals({{"must_change_password", false}}));
			Out.push_back({.Role = Name, .Login = Login, .User = User});
		}
		Env.Commit();
		return Out;
	}

	// What is asked of a model to read it, each way with each body that way takes.
	inline std::vector<std::pair<std::string, FJsonDoc>> WaysToRead(const FModelFacts& Model, const std::vector<st_id>& Walled)
	{
		const FJsonDoc Ids = Walled.empty() ? FJsonDoc::array({1}) : FJsonDoc(Walled);
		const FJsonDoc Named = FJsonDoc::array({FJsonDoc::array({"name", "ilike", "qxwal"})}); // not the mark itself: a refusal may repeat what was asked
		std::vector<std::pair<std::string, FJsonDoc>> Out;
		const auto Add = [&](const char* Way, FJsonDoc Body)
		{ Out.emplace_back(Way, std::move(Body)); };
		Add("search", FJsonDoc::object());
		Add("search", {{"domain", Named}});
		Add("count", {{"domain", Named}});
		Add("read", {{"ids", Ids}});
		Add("exists", {{"ids", Ids}});
		Add("search_read", {{"limit", 0}, {"context", {{"active_test", false}}}});
		Add("search_read", {{"domain", Named}});
		Add("name_search", {{"name", "qxwal"}});
		Add("name_search", {{"name", ""}, {"limit", 0}});
		Add("default_get", FJsonDoc::object());
		Add("fields_get", FJsonDoc::object());
		Add("get_views", ParseJson(R"({"views": [[false, "form"], [false, "list"], [false, "search"]]})"));
		Add("export", {{"fields", {"id"}}, {"format", "csv"}});
		Add("read_group", {{"groupby", FJsonDoc::array()}, {"aggregates", {"__count"}}});
		Add("call/display_name", {{"ids", Ids}});
		for (const FModelFacts::FFieldFacts& Field : Model.Fields)
		{
			if (Field.bStored && (Field.Type == ST_F_MANY2ONE || Field.Type == ST_F_CHAR))
			{
				Out.push_back({"read_group", {{"groupby", FJsonDoc::array({Field.Name})}, {"aggregates", {"__count"}}, {"context", {{"active_test", false}}}}});
				Out.push_back({"export", {{"fields", {Field.Name}}, {"format", "csv"}}});
			}
		}
		for (const std::string& Method : Model.Methods)
		{ // on the walled records themselves: a method is no way round the wall
			if (Method != "unlink" && Method != "write" && Method != "create" && Method != "copy")
			{
				Out.push_back({"call/" + Method, {{"ids", Ids}}});
			}
		}
		return Out;
	}

	// Asks, as somebody who does not work in South, for what is South's alone: no answer may hold the mark.
	class FAtTheWall
	{
	public:
		explicit FAtTheWall(const FWalledWorld& InWorld) noexcept
			: World(InWorld)
		{
		}
		FAtTheWall(const FAtTheWall&) = delete;
		FAtTheWall& operator=(const FAtTheWall&) = delete;
		FAtTheWall(FAtTheWall&&) = delete;
		FAtTheWall& operator=(FAtTheWall&&) = delete;
		~FAtTheWall() = default;
		// Whether a search shows them any of the walled records of this model.
		[[nodiscard]] bool Shows(const FWhoAsks& One, const std::string& Model) const
		{
			const FRemote Got = On(One.Who, Model, "search", {{"domain", FJsonDoc::array({FJsonDoc::array({"id", "in", World.Walled.at(Model)})})}, {"fields", {"id"}}, {"active_test", false}, {"limit", 0}});
			return Got.Status == 200 && !Got.Body["records"].empty();
		}
		// In these ways, each once as they are and once said to be working where they do not work.
		void AskIn(const std::vector<std::pair<std::string, FJsonDoc>>& Ways, const FWhoAsks& One, const std::string& Model)
		{
			for (const auto& [Action, Body] : Ways)
			{
				const std::string Request = std::string(One.Name).append(" ").append(Model).append("/").append(Action);
				Clean(On(One.Who, Model, Action, Body), Request + " " + Shorten(Body.dump()));
				FJsonDoc There = Body;
				There["context"]["allowed_company_ids"] = {World.South};
				Clean(On(One.Who, Model, Action, There), Request + " as if in South");
			}
		}
		void AskEveryWay(const FWhoAsks& One, const FModelFacts& Model)
		{
			const auto Found = World.Walled.find(Model.Name);
			AskIn(WaysToRead(Model, Found == World.Walled.end() ? std::vector<st_id>() : Found->second), One, Model.Name);
			Clean(AskAs(One.Who, "GET", "/api/models/" + Model.Name), One.Name + " GET " + Model.Name);
		}
		// What is told besides the models: the menus, the session, the actions, the inbox and the tray.
		void AskBesides(const FWhoAsks& One)
		{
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
		size_t Asked = 0;

	private:
		void Clean(const FRemote& Got, const std::string& Where)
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
		}

		const FWalledWorld& World;
	};

} // namespace Everything
