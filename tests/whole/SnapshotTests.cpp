// Two pictures of the product, kept as text in tests/snapshots and compared with what the code and
// the apps' files say now: who may do what, and what the database keeps. Both are things a change can
// alter without meaning to, and where that hurts: a right given away, a column whose values are lost.
// A change that is meant is accepted with `tools\test.ps1 -Accept`, and then shows
// as changed lines in the commit, to be read there.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "basics/Values.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"

#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <utility>

#include <Strata/TextPatterns.h>

using namespace Strata;

namespace
{
	// The apps that are shipped; the snapshots are of a database that has them all.
	constexpr std::array<const char*, 11> Shipped{{"contacts", "sale", "loyalty", "project", "resource", "helpdesk", "stock", "purchase", "purchase_requisition", "studio", "website"}};

	// The external id of a record, or its name in quotes where it has none.
	std::string IdOf(const FEnv& Env, const FRecordset& Record)
	{
		const FRecordset Row = Base::Search(Env["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Record.Model()}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = NumberAs<int64_t>(Record.Id())}}.Limit(1));
		return Row.IsEmpty() ? "\"" + std::string(Base::DisplayName(Record)) + "\"" : std::string(Row.Get("module").AsStr()) + "." + std::string(Row.Get("name").AsStr());
	}
	std::string IdsText(const FEnv& Env, const FRecordset& Records)
	{
		std::set<std::string> Names;
		for (const FRecordset&& Record : Records)
		{
			Names.insert(IdOf(Env, Record));
		}
		std::string Out;
		for (const std::string& Name : Names)
		{
			Out += (Out.empty() ? "" : ", ") + Name;
		}
		return Out;
	}
	std::string Perms(const FRecordset& Row)
	{
		std::string Out;
		for (const char* Name : {"read", "write", "create", "unlink"})
		{
			Out += Row.Get("perm_" + std::string(Name)).AsBool() ? std::string(Out.empty() ? "" : " ") + Name : "";
		}
		return Out.empty() ? "nothing" : Out;
	}
	FRecordset Every(const FEnv& Env, const char* Model)
	{
		return Base::Search(Env[Model], FDomain().WithArchived());
	}

	// What is answered to somebody who is not logged in, one line each: every path of the server that says something else
	// than 401 to one of the methods, and every route of an app that is installed.
	std::string AnsweredToAnyone()
	{
		std::set<std::string> Lines;
		for (const std::string& Path : Server::Paths())
		{
			std::string Answers;
			for (const char* Method : {"GET", "POST", "PUT", "DELETE"})
			{
				const int Status = Server::Handle(Method, Path, *Method == 'P' ? "{}" : "").Status;
				Answers += Status == 401 ? "" : " " + std::string(Method) + " " + std::to_string(Status);
			}
			// Nothing else is told how it is asked before it is known who asks (382).
			const bool bMay = Path == "/api/mcp" || Path.starts_with("/api/session");
			CHECK_EQ(bMay || Answers.empty() ? std::string() : Path + Answers, std::string());
			if (!Answers.empty())
			{
				Lines.insert("anyone  " + Path + " answers" + Answers);
			}
		}
		std::set<std::string> Installed;
		{
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			for (const FRecordset&& App : Base::Search(Env["ir.module.module"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "installed"}}))
			{
				Installed.insert(std::string(App.Get("name").AsStr()));
			}
		}
		for (const Core::FAppDef* App : Core::TheRuntime().Apps.Mounted())
		{
			if (!Installed.contains(App->Name))
			{ // an app of the tests
				continue;
			}
			for (const Core::FRouteDef& Route : App->Routes)
			{
				Lines.insert(std::string(Route.Access == ST_ROUTE_PUBLIC ? "anyone  " : "login   ") + Route.Prefix + " is a route of " + App->Name);
			}
		}
		std::string Out;
		for (const std::string& Line : Lines)
		{
			Out += Line + "\n";
		}
		return Out;
	}

	// Everything that decides who may do what, one line each.
	std::string AccessText(const FEnv& Env)
	{
		std::set<std::string> Lines;
		const auto Off = [](const FRecordset& Row)
		{ return std::string(Row.Get("active").AsBool() ? "" : " (off)"); };
		for (const FRecordset&& Role : Every(Env, "res.groups"))
		{
			Lines.insert("role    " + IdOf(Env, Role) + " includes [" + IdsText(Env, Role.Related("implied_ids")) + "] held by [" + IdsText(Env, Role.Related("user_ids")) + "]");
		}
		// The roles of the public user, archived and so held by nobody above: what every stranger may do. A role an app gives
		// it is taken away at the end of the sync that gave it (KeepPublicUserAsShipped, ROADMAP 458); the snapshot world
		// fails on the notice that says so, so that it is seen.
		Lines.insert("public  whoever is not logged in holds [" + IdsText(Env, Env.Ref("base.user_public").Related("group_ids")) + "]");
		for (const FRecordset&& Row : Every(Env, "ir.model.access"))
		{
			const FRecordset Role = Row.Related("group_id");
			Lines.insert("right   " + std::string(Row.Related("model_id").Get("model").AsStr()) + ": " + (Role.IsEmpty() ? "everyone" : IdOf(Env, Role)) + " " + std::string(Row.Get("mode").AsStr()) + " " + Perms(Row) + Off(Row));
		}
		for (const FRecordset&& Rule : Every(Env, "ir.rule"))
		{ // a rule a role forbids or removes says so: shown as "for []" alone it would read as one for everybody
			std::string Switched;
			for (const auto& [Field, Words] : {std::pair{"forbid_rule_ids", " forbidden for ["}, std::pair{"remove_rule_ids", " removed for ["}})
			{
				const FRecordset Roles = Base::Search(Env["res.groups"], FDomain{{.Field = Field, .OperatorCode = ST_EQ, .Value = FValue::Ref(Rule.Id())}});
				Switched += Roles.IsEmpty() ? "" : Words + IdsText(Env, Roles) + "]";
			}
			Lines.insert("rule    " + std::string(Rule.Related("model_id").Get("model").AsStr()) + ": " + IdOf(Env, Rule) + " for [" + IdsText(Env, Rule.Related("groups")) + "]" + Switched + " " + Perms(Rule) + " where " +
			             std::string(Rule.Get("domain_force").AsStr()) + Off(Rule));
		}
		for (const FRecordset&& View : Every(Env, "ir.ui.view"))
		{
			const std::string Arch(View.Get("arch").AsStr());
			const std::regex Named("groups=\"([^\"]*)\"");
			for (std::sregex_iterator At(Arch.begin(), Arch.end(), Named), End; At != End; ++At)
			{
				Lines.insert("shown   a part of " + IdOf(Env, View) + " to [" + At->str(1) + "]");
			}
		}
		std::set<std::string> WithRows; // models that rows of ir.model.access speak of
		for (const FRecordset&& Row : Every(Env, "ir.model.access"))
		{
			WithRows.insert(std::string(Row.Related("model_id").Get("model").AsStr()));
		}
		for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
		{
			if (!Model->bAbstract && !Model->bByCode && (Model->Through == 0U) && !WithRows.contains(Model->NameText))
			{
				Lines.insert("model   " + Model->NameText + " has no rows of rights: Settings may do everything on it");
			}
			for (const Core::FField& Field : Model->Fields)
			{ // whatever else is kept for roles: menus now, any model that gets such a field later
				if (Model->bAbstract || Model->NameText == "res.groups" || Model->NameText == "res.users" || Model->NameText == "ir.rule" || Field.Type != ST_F_MANY2MANY || Field.bInherited || Core::NameToText(Field.Comodel) != "res.groups")
				{
					continue;
				}
				for (const FRecordset&& Row : Every(Env, Model->NameText.c_str()))
				{
					const FRecordset Roles = Row.Related(Core::NameToText(Field.Name));
					if (!Roles.IsEmpty())
					{
						Lines.insert("shown   " + IdOf(Env, Row) + " to [" + IdsText(Env, Roles) + "]");
					}
				}
			}
			if (Core::IsKeyToLogIn(Model.get()))
			{
				Lines.insert("model   " + Model->NameText + " is made and changed by the login code alone, sudo and the system included");
			}
			if (!Model->bAbstract && Model->bByCode)
			{
				Lines.insert("model   " + Model->NameText + " is written by its own methods alone, whatever the rights say");
			}
			if (!Model->bAbstract && (Model->Through != 0U))
			{
				Lines.insert("model   " + Model->NameText + " is for whoever may open, or change, the record in its " + Core::NameToText(Model->Through));
			}
			for (const Core::FField& Field : Model->Fields)
			{
				std::string Roles;
				for (const std::string& Role : Field.Groups)
				{
					Roles += (Roles.empty() ? "" : ", ") + Role;
				}
				const bool bSecret = (Field.Flags & static_cast<uint32_t>(ST_FF_SECRET)) != 0;
				if ((bSecret || !Roles.empty()) && !Field.bInherited)
				{
					Lines.insert("field   " + Model->NameText + "." + Core::NameToText(Field.Name) + (bSecret ? " is never sent" : " for [" + Roles + "]"));
				}
			}
		}
		std::string Out;
		for (const std::string& Line : Lines)
		{
			Out += Line + "\n";
		}
		return Out;
	}

	// Every column and relation table the database keeps: a line that goes or changes is data that
	// a database in use would lose.
	std::string StoredText(const FEnv& Env)
	{
		static constexpr auto Types = FixedMap<uint32_t, std::string_view>({{ST_F_BOOL, "boolean"}, {ST_F_INT, "integer"}, {ST_F_FLOAT, "float"}, {ST_F_CHAR, "char"}, {ST_F_TEXT, "text"}, {ST_F_SELECTION, "selection"}, {ST_F_MANY2ONE, "link"}, {ST_F_MANY2MANY, "links"}, {ST_F_DATE, "date"}, {ST_F_DATETIME, "datetime"}, {ST_F_MONETARY, "monetary"}, {ST_F_HTML, "html"}, {ST_F_BINARY, "binary"}, {ST_F_JSON, "json"}, {ST_F_REFERENCE, "reference"}});
		static constexpr auto Gone = FixedMap<uint32_t, std::string_view>({{ST_OD_CASCADE, "goes with it"}, {ST_OD_RESTRICT, "keeps it from being deleted"}, {ST_OD_SET_NULL, "is cleared"}});
		std::set<std::string> Lines;
		for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
		{
			for (const Core::FField& Field : Model->Fields)
			{
				const bool bKept = Field.Type == ST_F_MANY2MANY ? !Field.Computed() : Field.Stored() && Field.Type != ST_F_ONE2MANY; // links have a table of their own
				if (Model->bAbstract || Field.bInherited || !bKept)
				{
					continue;
				}
				std::string Line = Model->NameText + "." + Core::NameToText(Field.Name) + " " + std::string(Types.at(Field.Type));
				if (Field.Type == ST_F_MANY2MANY)
				{
					Line += " to " + Core::NameToText(Field.Comodel) + " in " + Field.RelationTableName + "(" + Field.RelationColumn1 + ", " + Field.RelationColumn2 + ")";
				}
				else
				{
					Line += Field.Type == ST_F_MANY2ONE ? " to " + Core::NameToText(Field.Comodel) + ", " + std::string(Gone.at(Field.Ondelete)) : "";
					Line += (Field.Size != 0U) ? " of " + std::to_string(Field.Size) : "";
					Line += Field.Required() ? ", required" : "";
					Line += Field.bIndex ? ", indexed" : "";
					Line += Field.bTextIndex ? ", any part of it indexed" : "";
				}
				for (const auto& [Value, Label] : Field.Selection)
				{
					Line += (Value == Field.Selection.front().first ? ": " : ", ") + Value;
				}
				Lines.insert(Line);
			}
			for (const Core::FModelClass::FRule& Rule : Model->Rules)
			{
				Lines.insert(Model->NameText + " keeps the rule " + Rule.Store.Name);
			}
		}
		std::string Out;
		for (const std::string& Line : Lines)
		{
			Out += Line + "\n";
		}
		return Out;
	}

	void WholeSnapshotTestsEach()
	{
		Run("snapshot: who may do what is what was last reviewed", [&]
		{
			Begin({Shipped.begin(), Shipped.end()});
			const std::string Answered = AnsweredToAnyone();
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CompareSnapshot("access", Answered + AccessText(Env));
			// The shipped apps give the public user nothing that the sync had to take away (its line above cannot show it).
			CHECK(Base::Search(Env["ir.notice"], FDomain{{"key", ST_EQ, "base.user_public"}}).IsEmpty());
		});
		Run("snapshot: what the database keeps is what was last reviewed", [&]
		{
			Begin({Shipped.begin(), Shipped.end()});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CompareSnapshot("stored", StoredText(Env));
		});
	}
} // namespace

extern const FArea WholeSnapshotTests;
constinit const FArea WholeSnapshotTests("snapshots", {}, WholeSnapshotTestsEach);
