// What the tests that ask everything of everybody share: the models there are, a world with at least two records of
// each, people of every kind, and records of another company behind a wall.
#pragma once

#include "access/Access.h"
#include "worlds/LoginWorld.h"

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
		std::string Name;
		bool bTransient = false;
		std::vector<std::string> Methods; // those a request may name
		struct FFieldFacts
		{
			std::string Name, Comodel;
			uint32_t Type = 0;
			bool bStored = false, bRequired = false, bMany = false;
			bool bPart = false;     // the record is a part of the one it links to, and goes with it
			bool bComputed = false; // worked out from other fields
			std::string Inverse;    // of a list of lines: the link on the line that leads back
		};
		std::vector<FFieldFacts> Fields;
	};
	inline std::vector<FModelFacts> EveryModel()
	{
		std::vector<FModelFacts> Out;
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
		{
			if (Model->bAbstract)
			{
				continue;
			}
			FModelFacts Facts;
			Facts.Name = Model->NameText;
			Facts.bTransient = Model->bTransient;
			for (const Core::FField& Field : Model->Fields)
			{
				Facts.Fields.push_back({Core::NameToText(Field.Name), Field.Comodel ? Core::NameToText(Field.Comodel) : "", Field.Type, Field.Stored() && !Field.bInherited, Field.Required(),
				                        Field.Type == ST_F_ONE2MANY || Field.Type == ST_F_MANY2MANY,
				                        // a model that is reached through one record (a message, an activity) is a part of that one alone
				                        Field.Type == ST_F_MANY2ONE && Field.Required() && Field.Ondelete == ST_OD_CASCADE && !Field.bInherited && (!Model->Through || Field.Name == Model->Through),
				                        Field.Computed(), Field.Inverse ? Core::NameToText(Field.Inverse) : ""});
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
		FEnv Env(Handle.get());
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
				const size_t Ends = static_cast<size_t>(std::find(Columns.begin(), Columns.end(), "expires") - Columns.begin());
				for (size_t Row = 0; Row < Ids.size(); ++Row)
				{
					Rows[Row][Ends] = Core::FVal::OfInt(Rows[Row][Ends].IntValue - Seen[Row][0].IntValue);
				}
			}
			for (size_t Row = 0; Row < Ids.size(); ++Row)
			{
				std::string& Text = Out[Model->NameText + "(" + std::to_string(Ids[Row]) + ")"];
				for (size_t At = 0; At < Columns.size(); ++At)
				{
					Text += Columns[At] + "=" + (Rows[Row][At].IsNull() ? "-" : Rows[Row][At].Text()) + ";";
				}
			}
			for (const Core::FField& Field : Model->Fields)
			{
				if (Field.Type != ST_F_MANY2MANY || Field.Computed() || Field.bInherited)
				{
					continue;
				}
				for (const auto& [One, Other] : Host->Store().RelRead({Field.RelationTableName, Field.RelationColumn1, Field.RelationColumn2}, Ids))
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
				Out += Record + (Was == Before.end() ? " is new: " + Text : " was " + Was->second + " is " + Text) + "\n";
			}
		}
		for (const auto& [Record, Text] : Before)
		{
			if (!After.count(Record) && Left-- > 0)
			{
				Out += Record + " is gone\n";
			}
		}
		return Out;
	}

	// Makes one record of a model as the system, from what its fields need; `Nth` makes texts
	// that must differ differ. Throws when the model wants more than that.
	// With `Company`, a model that says which company a record is of makes it of that one.
	inline st_id MakeOne(FEnv& Env, const std::string& Model, int Nth, int Depth = 0, st_id Company = 0);

	// A value for a field that must have one.
	inline FValue Needed(FEnv& Env, const FModelFacts::FFieldFacts& Field, const std::vector<std::pair<std::string, std::string>>& Choices, int Nth, int Depth)
	{
		static std::deque<std::string> Texts; // a value only points at its text
		static int Later = 0;                 // of two moments the one asked for second is the later, as from and until
		switch (Field.Type)
		{
			case ST_F_BOOL:
				return FValue(true);
			case ST_F_INT:
				return FValue(int64_t(Nth + 1));
			case ST_F_FLOAT:
			case ST_F_MONETARY:
				return FValue(Nth + 1.5);
			case ST_F_SELECTION:
				Texts.push_back(Choices.empty() ? "" : Choices.front().first);
				return FValue(std::string_view(Texts.back()));
			case ST_F_DATE:
				return FValue(Today());
			case ST_F_DATETIME:
				return FValue(Now().AddSeconds(++Later));
			case ST_F_MANY2ONE:
			{
				if (Field.Comodel == std::string_view("ir.attachment")) // a file is one record's alone: a new one each time
				{
					return FValue::Ref(Base::Create(Env["ir.attachment"], Env.Vals({{"name", "every.png"}, {"ready", true}})).Id());
				}
				const FRecordset There = Base::Search(Env[Field.Comodel], FDomain().Limit(1).OrderBy("id desc"));
				return FValue::Ref(There.IsEmpty() ? MakeOne(Env, Field.Comodel, Nth, Depth + 1) : There.Id());
			}
			default:
				Texts.push_back("every " + Field.Name + " " + std::to_string(Nth));
				return FValue(std::string_view(Texts.back()));
		}
	}

	inline st_id MakeOne(FEnv& Env, const std::string& Model, int Nth, int Depth, st_id Company)
	{
		if (Depth > 4)
		{
			throw FError("the models it needs need each other");
		}
		FVals Vals = Env.Vals({});
		// What a model asks beyond its fields' own declarations. Add a line when a new model needs one.
		static const std::map<std::string, std::vector<std::pair<std::string, std::string>>> Special = {
			{"ir.ui.view", {{"arch", "<list><field name=\"name\"/></list>"}, {"type", "list"}, {"model", "res.partner"}}},
			{"ir.actions.act_window", {{"res_model", "res.partner"}}},
			{"ir.actions.act_url", {{"url", "https://strata.example"}}},
			{"ir.actions.server", {{"update_path", "create_date"}, {"value", "null"}}}, // a field every model has
			{"ir.ui.menu", {}},
		};
		if (Model == "res.users.twofactor" || Model == "res.groups.limit" || Model == "mail.mailbox") // one for each user: it needs somebody who has none
		{
			const st_id Person = MakeOne(Env, "res.users", (Model == "res.groups.limit" ? 200 : Model == "mail.mailbox" ? 300
			                                                                                                            : 100) +
			                                                   Nth,
			                             Depth + 1);
			Vals.Set("user_id", FValue::Ref(Person));
			if (Model == "res.groups.limit") // and who was given the role
			{
				Base::Write(Env["res.users"].Browse({Person}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_partner_manager").Id()})}}));
			}
		}
		if (Model == "res.groups.limit")
		{
			Vals.Set("group_id", FValue::Ref(Env.Ref("base.group_partner_manager").Id()));
			Vals.Set("company_ids", FValue::Ids({Company ? Company : Env.Ref("base.main_company").Id()}));
		}
		// One for each pair: it needs a partner of its own.
		static const std::map<std::string, std::pair<std::string, std::string>> Paired = {
			{"helpdesk.tag.assignment", {"tag_id", "helpdesk.tag"}},
			{"helpdesk.sla.status", {"ticket_id", "helpdesk.ticket"}},
		};
		if (const auto Pair = Paired.find(Model); Pair != Paired.end())
		{
			Vals.Set(Pair->second.first, FValue::Ref(MakeOne(Env, Pair->second.second, Nth, Depth + 1)));
		}
		const std::string Address = "every" + std::to_string(Nth) + "@example.com";
		if (Model == "ir.actions.server") // of a model that is installed
		{
			Vals.Set("model_id", FValue::Ref(Env.Ref("base.model_res_partner").Id()));
		}
		if (Model == "mail.alias")
		{
			Vals.Set("alias_name", FValue(std::string_view(Address)));
		}
		if (Model == "ir.printer" && Company) // its account works in its company
		{
			Vals.Set("station_user_id", FValue::Ref(Base::Search(Env["res.users"], FDomain{{"company_ids", ST_IN, FValue::Ids({Company})}}).Ids().front()));
		}
		if (Model == "res.currency.rate") // a rate for each day, so each record is another one
		{
			Vals.Set("name", FValue(Today() + Nth));
		}
		const auto Known = Special.find(Model);
		if (Known != Special.end())
		{
			for (const auto& [Name, Text] : Known->second)
			{
				Vals.Set(Name, FValue(std::string_view(Text)));
			}
		}
		Core::FEnv* Host = Core::Owner(Env.Raw());
		const Core::FModelClass* Class = Host->ModelRegistry->Get(Core::MakePermanentName(Model));
		for (const Core::FField& Field : Class->Fields)
		{
			const std::string Name = Core::NameToText(Field.Name);
			if (Company && Name == "company_id" && !Field.Computed() && Field.Type == ST_F_MANY2ONE)
			{
				Vals.Set(Name, FValue::Ref(Company));
			}
			const bool bWrites = !Field.Computed() && Field.Type != ST_F_ONE2MANY && Field.Type != ST_F_MANY2MANY;
			const bool bName = Name == "name" || Name == "login";
			if (!bWrites || Vals.Has(Name) || !((Field.Required() && !Field.bHasDefault && Field.DefaultMethod.empty()) || bName))
			{
				continue;
			}
			if (Field.bInherited && !Field.Required())
			{
				continue;
			}
			Vals.Set(Name, Needed(Env, {Name, Field.Comodel ? Core::NameToText(Field.Comodel) : "", Field.Type}, Field.Selection, Nth, Depth));
		}
		const Core::FMakingKeysToLogIn AsTheLoginCode; // a login or a key is there as its flow would make it, to be asked of
		return Base::Create(Env[Model], Vals).Id();
	}

	// Whether no record of a model can be: it has to name a kind of record, and no app there is brings one of those.
	inline bool WantsMissingApp(FEnv& Env, const std::string& Model)
	{
		const std::vector<Core::FField>& Fields = Core::Owner(Env.Raw())->ModelRegistry->Get(Core::MakePermanentName(Model))->Fields;
		return std::any_of(Fields.begin(), Fields.end(), [](const Core::FField& Field)
		{ return Field.ModelsWith && Field.Required() && Field.Selection.empty(); });
	}

	// The ids in an answer's list of records or ids.
	inline std::set<st_id> IdsOf(const FJsonDoc& List)
	{
		std::set<st_id> Out;
		for (const FJsonDoc& One : List)
		{
			Out.insert(One.is_object() ? One["id"].get<st_id>() : One.is_array() ? One[0].get<st_id>()
			                                                                     : One.get<st_id>());
		}
		return Out;
	}
	inline std::string Shorten(const std::string& Text)
	{
		return Text.size() > 300 ? Text.substr(0, 300) + "..." : Text;
	}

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
		std::vector<FWhoAsks> People;
		st_id South = 0;

		FEveryWorld()
		{
			FStrings Apps = GMounted;
			Apps.push_back("tvault");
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
				People.push_back({Login, LogIn(Login, Password)});
				CHECK(!People.back().Who.empty());
			}
		}
	};

	const TMethod<int64_t(std::string_view, std::string_view, FValue)> PostMessage{"message_post"};

	// The wall's world: beside everything else, of every model that belongs to a company a record
	// of South alone, marked in its texts, with a comment, something to do and a change of its name.
	struct FWalledWorld : FEveryWorld
	{
		static constexpr const char* Mark = "zqxwall";
		std::map<std::string, std::vector<st_id>> Walled; // by model
		FStrings Left;                                    // models no such record could be made of, and why
		std::deque<std::string> Texts;

		static bool Belongs(const FModelFacts& Model)
		{
			const bool bCompany = std::any_of(Model.Fields.begin(), Model.Fields.end(), [](const FModelFacts::FFieldFacts& Field)
			{ return Field.Name == "company_id" && Field.bStored && Field.Comodel == "res.company"; });
			// Users and companies are told of by rules of their own (ROADMAP, "Several companies").
			static const std::set<std::string> Apart{"res.users", "res.company"};
			return !Model.bTransient && !Apart.count(Model.Name) && (bCompany || Model.Name == "res.partner");
		}
		// Puts the record `Id` behind the wall, with what is said and planned on it.
		void Wall(FEnv& Env, const FModelFacts& Model, st_id Id)
		{
			static const std::set<std::string> Marked{"name", "note", "description", "summary", "comment", "ref", "street", "city"};
			const FRecordset One = Env[Model.Name].Browse({Id});
			FVals Vals = Env.Vals({});
			bool bChatter = false, bActivities = false;
			for (const FModelFacts::FFieldFacts& Field : Model.Fields)
			{
				bChatter = bChatter || Field.Name == "message_ids";
				bActivities = bActivities || Field.Name == "activity_ids";
				if (Field.Name == (Model.Name == "res.partner" ? "company_ids" : "company_id") && !Field.bComputed)
				{
					Vals.Set(Field.Name, Field.bMany ? FValue::Ids({South}) : FValue::Ref(South));
				}
				else if (Field.Type == ST_F_MANY2ONE && Field.bStored && !Field.bComputed && Walled.count(Field.Comodel))
				{ // what is behind the wall links to what is behind it: a task to its project, which gives it its company
					Vals.Set(Field.Name, FValue::Ref(Walled[Field.Comodel].back()));
				}
				if (Field.bStored && (Field.Type == ST_F_CHAR || Field.Type == ST_F_TEXT) && Marked.count(Field.Name))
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
		FWalledWorld()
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
	};

	// What is asked of a model to read it, each way with each body that way takes.
	inline std::vector<std::pair<std::string, FJsonDoc>> WaysToRead(const FModelFacts& Model, const std::vector<st_id>& Walled)
	{
		const FJsonDoc Ids = Walled.empty() ? FJsonDoc::array({1}) : FJsonDoc(Walled);
		const FJsonDoc Named = FJsonDoc::array({FJsonDoc::array({"name", "ilike", "qxwal"})}); // not the mark itself: a refusal may repeat what was asked
		std::vector<std::pair<std::string, FJsonDoc>> Out{
			{"search", FJsonDoc::object()}, {"search", {{"domain", Named}}}, {"count", {{"domain", Named}}}, {"read", {{"ids", Ids}}}, {"exists", {{"ids", Ids}}}, {"search_read", {{"limit", 0}, {"context", {{"active_test", false}}}}}, {"search_read", {{"domain", Named}}}, {"name_search", {{"name", "qxwal"}}}, {"name_search", {{"name", ""}, {"limit", 0}}}, {"default_get", FJsonDoc::object()}, {"fields_get", FJsonDoc::object()}, {"get_views", ParseJson(R"({"views": [[false, "form"], [false, "list"], [false, "search"]]})")}, {"export", {{"fields", {"id"}}, {"format", "csv"}}}, {"read_group", {{"groupby", FJsonDoc::array()}, {"aggregates", {"__count"}}}}, {"call/display_name", {{"ids", Ids}}}};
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

} // namespace Everything
