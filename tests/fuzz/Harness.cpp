// The fuzz harness (see Fuzz.h): the database the targets work on, the environment each
// input gets and gives back, and what happens with a find. Built into every fuzz program
// and into strata_tests.
#include "Fuzz.h"
#include "Strata/Host.h"
#include "worlds/OfTest.h"

#include <Strata/Base.h>
#include <Strata/BaseModels.h>
#include <Strata/Model.h>
#include <Strata/Server.h>

#include <basics/PythonText.h>
#include <basics/WithoutThrowing.h>
#include <json.hpp>
#include <login/FirstLogin.h>
#include <pugixml.hpp>
#include <records/Files.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <string>
#include <vector>

using namespace Strata;

// ---- the harness's own app: a model with every kind of field, and its screens ----------

namespace
{
	// Whether what is being saved is to be refused at its end (Fuzz::FTakenBack).
	bool GTakeBack = false;
	void RefuseTakenBack()
	{
		if (GTakeBack)
		{
			throw FError("taken back");
		}
	}
} // namespace

struct FFuzzLine : TModel<FFuzzLine>
{
	STRATA_MODEL_CLASS(FFuzzLine)
	static constexpr auto _name = "fuzz.line";

	FChar Name = Char("name").Required();
	FInteger Qty = Integer("qty");
	FMany2one ThingId = Many2one("thing_id", "fuzz.thing").OnDelete(Cascade);

	STRATA_CONSTRAINS("_check_taken_back", CheckTakenBack, "name", "qty", "thing_id")
	void CheckTakenBack_Implementation()
	{
		RefuseTakenBack();
	}
};

struct FFuzzThing : TModel<FFuzzThing>
{
	STRATA_MODEL_CLASS(FFuzzThing)
	static constexpr auto _name = "fuzz.thing";
	static constexpr auto _description = "Thing";

	FChar Name = Char("name").Required().String("Name");
	FChar Code = Char("code").Size(8);
	FText Note = Text("note");
	FHtml Body = Html("body");
	FInteger Count = Integer("count").Default(1);
	FFloat Ratio = Float("ratio").Digits(2);
	FMonetary Price = Monetary("price");
	FBoolean Done = Boolean("done");
	FDate Day = Date("day");
	FDatetime Moment = Datetime("moment");
	FSelection Kind = Selection("kind", {{"one", "One"}, {"two", "Two"}}).Default("one");
	FJson Extra = Json("extra");
	FBinary Blob = Binary("blob");
	FMany2one CurrencyId = Many2one("currency_id", "res.currency");
	FMany2one PartnerId = Many2one("partner_id", "res.partner");
	FMany2one ParentId = Many2one("parent_id", "fuzz.thing");
	FOne2many LineIds = One2many("line_ids", "fuzz.line", "thing_id");
	FMany2many TagIds = Many2many("tag_ids", "res.partner.tag");

	STRATA_CONSTRAINS("_check_taken_back", CheckTakenBack, "name", "code", "note", "body", "count", "ratio", "price", "done", "day", "moment", "kind", "extra", "blob", "currency_id", "partner_id", "parent_id", "line_ids", "tag_ids")
	void CheckTakenBack_Implementation()
	{
		RefuseTakenBack();
	}
};

// Records and screens to start from: the form is the fixed parent the view targets change.
static constexpr std::string_view FuzzData = R"xml(<odoo>
	<record id="partner_ada" model="res.partner"><field name="name">Ada</field><field name="email">ada@example.com</field></record>
	<record id="thing_one" model="fuzz.thing">
		<field name="name">One</field>
		<field name="partner_id" ref="partner_ada"/>
		<field name="line_ids" eval="[Command.create({'name': 'First', 'qty': 2})]"/>
	</record>
	<record id="thing_form" model="ir.ui.view">
		<field name="name">fuzz.thing.form</field>
		<field name="model">fuzz.thing</field>
		<field name="arch" type="xml">
			<form string="Thing">
				<header><button name="confirm" string="Confirm" invisible="done"/><field name="kind" widget="statusbar"/></header>
				<sheet>
					<group name="main">
						<field name="name" placeholder="Name"/>
						<field name="code"/>
						<field name="partner_id" domain="[('kind', '=', 'person')]" context="{'default_kind': 'person'}"/>
					</group>
					<notebook>
						<page string="Lines" name="lines">
							<field name="line_ids"><list editable="bottom"><field name="name"/><field name="qty"/></list></field>
						</page>
						<page string="Notes" name="notes"><field name="note"/><field name="body"/></page>
					</notebook>
				</sheet>
			</form>
		</field>
	</record>
	<record id="thing_search" model="ir.ui.view">
		<field name="name">fuzz.thing.search</field>
		<field name="model">fuzz.thing</field>
		<field name="arch" type="xml">
			<search><field name="name"/><filter name="done" string="Done" domain="[('done', '=', True)]"/><filter name="by_kind" string="Kind" context="{'group_by': 'kind'}"/></search>
		</field>
	</record>
	<record id="action_things" model="ir.actions.act_window">
		<field name="name">Things</field>
		<field name="res_model">fuzz.thing</field>
		<field name="view_mode">list,form</field>
	</record>
	<menuitem id="menu_things" name="Things" action="action_things"/>
</odoo>)xml";

static constexpr std::string_view FuzzFrench = R"po(msgctxt "fuzz.thing,view.Lines"
msgid "Lines"
msgstr "Lignes"
)po";

STRATA_STATIC_APP(AppFuzz, "fuzz", "1.0", "sale")
{
	App.Register<FFuzzLine, FFuzzThing>();
	App.Data("data/fuzz.xml", FuzzData);
	App.Data("static/note.html", "<p>Note</p>").Data("static/form.xml", "<form><field name=\"name\"/></form>"); // for file="..."
	App.Texts("fr", FuzzFrench);
}

#ifdef STRATA_FUZZING
// A fuzz program has no test that ends: it is over when libFuzzer calls exit().
void AtTestEnd(std::function<void()> Work)
{
	static constinit std::vector<std::function<void()>>* All = nullptr;
	if (!All)
	{
		All = std::make_unique<std::vector<std::function<void()>>>().release();
		static_cast<void>(std::atexit([]() noexcept // a piece that throws ends the program there, which libFuzzer reports
		{
			const std::unique_ptr<std::vector<std::function<void()>>> Ending(All);
			while (!Ending->empty())
			{
				const std::function<void()> Last = std::move(Ending->back());
				Ending->pop_back();
				Last();
			}
		}));
	}
	All->push_back(std::move(Work));
}
#endif

namespace Strata::Fuzz
{
	const char* FFound::what() const noexcept
	{
		return What.c_str();
	}

	void Found(const std::string& What)
	{
#ifdef STRATA_FUZZING
		std::cerr << "\nstrata fuzz: FOUND " << What << "\n"
				  << std::flush;
		std::abort(); // libFuzzer keeps the input that got here
#else
		throw FFound{What};
#endif
	}

	void RunOne(const FEntry& Target, std::string_view Input)
	{
		Setup();
		try
		{
			Target.FunctionPointer(Input);
		}
		catch (const FFault& Fault)
		{ // another exception, turned into an error on its way out of a model method: a bug all the same
			Found(std::string("an exception that is not the reader's refusal, through a model method: ") + Fault.what());
		}
		catch (const FError&)
		{ // the reader refused the input: that is allowed
			return;
		}
		catch (const FFound&)
		{
			throw;
		}
		catch (const std::exception& Exception)
		{
			Found(std::string("an exception that is not the reader's refusal: ") + Exception.what());
		}
		catch (...)
		{
			Found("an exception of an unknown kind");
		}
	}

	void Setup(const std::string& Storage)
	{
		static std::once_flag Once;
		std::call_once(Once, [&Storage]
		{
			bool bSale = false;
			bool bFuzz = false;
			for (const Host::FAppInfo& App : Host::Apps())
			{
				bSale = bSale || App.Name == "sale";
				bFuzz = bFuzz || App.Name == "fuzz";
			}
			std::string ErrorText;
			if (!bSale)
			{ // a fuzz program mounts the sample apps from its build; strata_tests has them already
				std::vector<std::string> Errors;
				Host::MountDir(STRATA_APPS_DIR, Errors);
			}
			if (!bFuzz && !Host::RegisterStatic(&AppFuzz, ErrorText))
			{
				std::cerr << "strata fuzz: the harness app was refused: " << ErrorText << "\n";
				std::abort();
			}
			Host::Close(ErrorText); // a database may be open already (strata_tests)
			ErrorText.clear();
			if (!Host::Open(Storage, ErrorText) || !Host::Install({"fuzz"}, ErrorText))
			{
				std::cerr << "strata fuzz: the database could not be set up: " << ErrorText << "\n";
				std::abort();
			}
		});
	}

	void KeepFiles()
	{
		if (!Core::FileStore())
		{
			Core::SetFileStore(Core::OpenFolderStore((std::filesystem::temp_directory_path() / "strata-fuzz-files").string()));
		}
	}

	FScope::FScope() noexcept(false)
		: Handle(Host::NewEnv())
	{
	}

	FScope::~FScope()
	{
		const auto Undo = [this]
		{ Strata::FEnv(Handle.get()).Rollback(); };
		if (!Core::EndsWell("undoing what an input did", Undo, Core::EAfterTrouble::Ends))
		{
			std::terminate(); // the next input would not find the store as this one did
		}
	}

	// The first password must be changed before anything else is answered.
	const std::string& AdministratorsCookie()
	{
		static constinit TOfTest<std::string> Cookie;
		const auto LoggedIn = []
		{
			const auto Post = [](const char* Path, const nlohmann::json& Body, const Server::FHeaders& In)
			{
				for (const auto& [Name, Value] : Server::Handle("POST", Path, Body.dump(), In).Headers)
				{
					if (Name == "Set-Cookie")
					{
						return Value.substr(0, Value.find(';'));
					}
				}
				return std::string();
			};
			const std::string First = Post("/api/session/login", {{"login", "admin"}, {"password", Core::Auth::FirstLoginCode()}}, {});
			const std::string Next = Post("/api/session/password", {{"new", Password}}, {{"Cookie", First}});
			return Next.empty() ? First : Next;
		};
		if (Cookie->empty())
		{
			*Cookie = LoggedIn();
		}
		return *Cookie;
	}

	FTakenBack::FTakenBack() noexcept
	{
		GTakeBack = true;
	}

	FTakenBack::~FTakenBack()
	{
		GTakeBack = false;
	}

	FWrittenRequest ReadRequest(std::string_view Input)
	{
		const auto NextLine = [&Input]
		{
			const size_t End = std::min(Input.find('\n'), Input.size());
			const std::string_view Line = Input.substr(0, End);
			Input.remove_prefix(std::min(End + 1, Input.size()));
			return Line.ends_with('\r') ? Line.substr(0, Line.size() - 1) : Line;
		};
		FWrittenRequest Out;
		const std::string_view First = NextLine();
		const size_t Space = std::min(First.find(' '), First.size());
		Out.Method = First.substr(0, Space);
		Out.Path = First.substr(std::min(Space + 1, First.size()));
		for (std::string_view Line = NextLine(); !Line.empty(); Line = NextLine())
		{
			const size_t Colon = std::min(Line.find(':'), Line.size());
			const std::string_view Value = Line.substr(std::min(Colon + 1, Line.size()));
			Out.Headers.emplace_back(std::string(Line.substr(0, Colon)), std::string(Value.starts_with(' ') ? Value.substr(1) : Value));
		}
		Out.Body = Input;
		return Out;
	}

	std::vector<std::string_view> Parts(std::string_view Input, size_t Most)
	{
		std::vector<std::string_view> Out;
		constexpr std::string_view Separator = "\n====\n";
		while (Out.size() + 1 < Most)
		{
			const size_t At = Input.find(Separator);
			if (At == std::string_view::npos)
			{
				break;
			}
			Out.push_back(Input.substr(0, At));
			Input.remove_prefix(At + Separator.size());
		}
		Out.push_back(Input);
		return Out;
	}

	void ShowView(const Strata::FEnv& Env, const char* Model, int64_t ViewId)
	{
		for (const char* Lang : {"", "fr"})
		{
			const auto Context = Env.WithContext({{"lang", Lang}});
			const std::string Arch(Base::GetView(Env[Model], ViewId, "").Get("arch").AsStr());
			pugi::xml_document Doc;
			Expect(static_cast<bool>(Doc.load_buffer(Arch.data(), Arch.size())), "get_view gave XML that is not well-formed");
			struct FJsonAttributes : pugi::xml_tree_walker
			{
				bool for_each(pugi::xml_node& Node) override
				{
					for (const char* Name : {"domain", "context", "filter_domain"})
					{
						const pugi::xml_attribute Twin = Node.attribute((std::string(Name) + "-json").c_str());
						std::string Json;
						if (Twin != nullptr)
						{ // the host's own: what it made of the attribute beside it, and nothing a view's author wrote
							Expect(Core::PythonToJson(Node.attribute(Name).value(), Json) && Json == Twin.value(), "get_view gave a -json twin the host did not make");
							Expect(!nlohmann::json::parse(Twin.value(), nullptr, false).is_discarded(), "get_view gave a condition as JSON that is not JSON");
						}
					}
					return true;
				}
			} Walker;
			Doc.traverse(Walker);
		}
	}
} // namespace Strata::Fuzz

#ifdef STRATA_FUZZING
// What libFuzzer calls before the first input: the time the database takes to be made is none of that input's, and nor is
// what a target makes once for all of its inputs (a sign-in at a pretend provider takes seconds): the target is run once
// on nothing first. Nothing is the first input libFuzzer tries anyway, and the replay of the finds tries it in the tests.
extern "C" int LLVMFuzzerInitialize(int*, char***)
{
	static constinit TOfTest<Strata::Host::FProgramRun> Run; // ends when libFuzzer ends the program
	*Run;
	Strata::Fuzz::Setup();
	const auto& All = Strata::Fuzz::Targets();
	if (All.size() == 1)
	{
		Strata::Fuzz::RunOne(*All.at(0), std::string_view());
	}
	return 0;
}

// What libFuzzer calls for each input. A fuzz program is built with exactly one target.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* Data, size_t Size)
{
	const auto& All = Strata::Fuzz::Targets();
	if (All.size() != 1)
	{
		std::cerr << "strata fuzz: a fuzz program needs exactly one target, it has " << All.size() << "\n"
				  << std::flush;
		std::abort();
	}
	Strata::Fuzz::RunOne(*All.at(0), Strata::Detail::TextFrom(Data, Size));
	return 0;
}
#endif
