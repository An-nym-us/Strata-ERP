// Printed documents (src/documents/Print.h): filling a layout with a record's values, as whoever asks may see them and in
// the language of whoever gets it; the company's paper; and asking for one over the wire. Addresses and countries too.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "basics/MemoryLimits.h"
#include "documents/Document.h"
#include "worlds/LoginWorld.h"
#include "worlds/Pictures.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <base/models/ir_attachment.h>
#include <base/models/res_partner.h>

#include <basics/Crypto.h>
#include <basics/WorkMeasure.h>
#include <basics/XmlMemory.h>
#include <documents/CompanyPaper.h>
#include <documents/Print.h>
#include <records/Environment.h>

using namespace Strata;
using Documents::FDocument;
using Documents::FPart;

struct FSlipLine;

struct FSlip : TModel<FSlip>
{
	STRATA_MODEL_CLASS(FSlip)
	static constexpr auto _name = "tprint.slip";
	static constexpr auto _description = "Slip";

	FChar Name = Char("name");
	FChar Inside = Char("inside").Groups("base.group_system");
	FText Words = Text("words");
	FDatetime Moment = Datetime("moment");
	FBoolean Ready = Boolean("ready");
	FInteger Count = Integer("count");
	FMany2one Contact = Many2one("contact_id", "res.partner");
	FMany2one InsideContact = Many2one("inside_contact_id", "res.partner").Groups("base.group_system");
	TOne2many<FSlipLine> InsideLines = One2many("inside_line_ids", "tprint.line", "slip_id").Groups("base.group_system");
	FMany2one CurrencyId = Many2one("currency_id", "res.currency");
	FMonetary Price = Monetary("price");
	TOne2many<FSlipLine> Lines = One2many("line_ids", "tprint.line", "slip_id");
};

struct FSlipLine : TModel<FSlipLine>
{
	STRATA_MODEL_CLASS(FSlipLine)
	static constexpr auto _name = "tprint.line";
	static constexpr auto _description = "Slip line";

	FChar Name = Char("name").String("What");
	FChar Inside = Char("inside").Groups("base.group_system");
	FFloat Weight = Float("weight").Digits(2);
	FInteger Count = Integer("count");
	TMany2one<FSlip> Slip = Many2one("slip_id", "tprint.slip");
	FRecordRule Seen = Rule("seen", FLocText("Tests", "Seen", "Not what is kept back"), FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "kept back"}}).OnFor({"base.group_user"});
};

namespace
{
	// A document as one text: the title, whom it is to, and its parts.
	std::string Told(const FDocument& Document)
	{
		std::string Out = Document.Title + (Document.Barcode.empty() ? "" : " |" + Document.Barcode + "|") + " to";
		for (const std::string& Line : Document.Addressee)
		{
			Out += " / " + Line;
		}
		for (const FPart& Part : Document.Parts)
		{
			Out += std::string(" # ") + std::string_view("FTSWB").at(static_cast<size_t>(Part.Kind)) + " " + Part.Heading + (Part.Heading.empty() ? "" : ": ") + Part.Text;
			for (const Documents::FFact& Fact : Part.Facts)
			{
				Out += Fact.Label + "=" + Fact.Value + ";";
			}
			for (const Documents::FColumn& Column : Part.Columns)
			{
				Out += Column.Label + (Column.bRight ? ">" : "") + (Column.bBarcode ? "*" : "") + "|";
			}
			for (const std::vector<std::string>& Row : Part.Rows)
			{
				Out += " [";
				for (const std::string& Cell : Row)
				{
					Out += Cell + "|";
				}
				Out += "]";
			}
		}
		return Out;
	}

	st_id MakeLayout(const FEnv& Env, const char* Arch, const char* Type = "document", st_id Inherits = 0)
	{
		return Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "t"}, {"model", "tprint.slip"}, {"type", Type}, {"arch", Arch}, {"inherit_id", (Inherits != 0) ? FValue::Ref(Inherits) : FValue()}})).Id();
	}

	// Every page's paper in a PDF, as "612x792", in whole points.
	std::vector<std::string> PapersOf(const std::string& Pdf)
	{
		std::vector<std::string> Out;
		for (size_t At = Pdf.find("/MediaBox [ 0 0 "); At != std::string::npos; At = Pdf.find("/MediaBox [ 0 0 ", At + 1))
		{
			std::istringstream In(Pdf.substr(At + 16));
			double Width = 0;
			double Height = 0;
			In >> Width >> Height;
			Out.push_back(std::to_string(std::lround(Width)) + "x" + std::to_string(std::lround(Height)));
		}
		return Out;
	}

	// The first page's paper in a PDF, as "612x792", in whole points.
	std::string PaperOf(const std::string& Pdf)
	{
		return PapersOf(Pdf).front();
	}

	// The title a PDF's information carries, as libHaru writes an ASCII one: UTF-16BE in hex after a byte order mark.
	std::string PdfTitle(const std::string& Title)
	{
		std::string Out("/Title <FEFF");
		for (const char Letter : Title)
		{
			const auto One = NumberCutTo<unsigned char>(Letter);
			Out += std::format("00{:02X}", One);
		}
		return Out + ">";
	}

	struct FPrintWorld : FLoginWorld
	{
		const FKeptFiles Files{};
		st_id Slip = 0;

		FPrintWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "tprint"})
		{
			AsSystem([&](FEnv& Env)
			{
				Slip = Base::Create(Env["tprint.slip"], Env.Vals({{"name", "S1"}, {"inside", "secret"}, {"contact_id", FValue::Ref(Partner)}, {"inside_contact_id", FValue::Ref(Partner)}, {"count", 3}, {"price", 12.5}, {"moment", FDatetimeValue{1'767'312'000'000'000}}})).Id();
				for (const char* Name : {"first", "kept back", "last"})
				{
					Base::Create(Env["tprint.line"], Env.Vals({{"name", Name}, {"inside", "secret"}, {"weight", 1.5}, {"count", 2}, {"slip_id", FValue::Ref(Slip)}}));
				}
				Env.Commit();
			});
		}
		FPrintWorld(const FPrintWorld&) = delete;
		FPrintWorld& operator=(const FPrintWorld&) = delete;
		FPrintWorld(FPrintWorld&&) = delete;
		FPrintWorld& operator=(FPrintWorld&&) = delete;
		~FPrintWorld() = default;
	};

	// The project, Help Desk and contacts apps with a task, a ticket and a contact Sal may print, and one of each he
	// may not read: a task of a project he is not invited to, a ticket of a team he is not in, a contact of another company.
	struct FDocumentWorld : FLoginWorld
	{
		st_id Task = 0, HiddenTask = 0;
		st_id Ticket = 0, PlainTicket = 0, HiddenTicket = 0;
		st_id Card = 0, HiddenCard = 0;
		std::string TicketRef{};

		FDocumentWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "project", "helpdesk", "contacts"})
		{
			MultiCompany(true);
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Roles{Env.Ref("project.group_project_user").Id(), Env.Ref("helpdesk.group_helpdesk_user").Id()};
				Base::Write(Env["res.users"].Browse({Sal}), Env.Vals({{"group_ids", FValue::Ids(Roles.data(), NumberAs<uint32_t>(Roles.size()), ST_IDS_ADD)}}));
				const st_id Project = Base::Create(Env["project.project"], Env.Vals({{"name", "Assembly"}})).Id();
				const st_id Stage = Base::Create(Env["project.task.type"], Env.Vals({{"name", "On the floor"}, {"project_ids", FValue::Ids({Project})}})).Id();
				const st_id Tag = Base::Create(Env["project.tags"], Env.Vals({{"name", "Floor"}})).Id();
				Task = Base::Create(Env["project.task"], Env.Vals({{"name", "Fix the pump"}, {"project_id", FValue::Ref(Project)}, {"user_ids", FValue::Ids({Sal})}, {"stage_id", FValue::Ref(Stage)}, {"date_deadline", FDatetimeValue::Of(2026, 12, 20, 17, 0)}, {"tag_ids", FValue::Ids({Tag})}, {"description", "<p>Check the seal.</p>"}})).Id();
				const st_id ClosedProject = Base::Create(Env["project.project"], Env.Vals({{"name", "Closed"}, {"privacy_visibility", "followers"}})).Id();
				HiddenTask = Base::Create(Env["project.task"], Env.Vals({{"name", "Not yours"}, {"project_id", FValue::Ref(ClosedProject)}})).Id();
				const st_id Team = Base::Create(Env["helpdesk.team"], Env.Vals({{"name", "Front desk"}, {"company_id", FValue::Ref(Company)}})).Id();
				const auto NewTicket = [&](const char* Name, st_id OfTeam)
				{
					return Base::Create(Env["helpdesk.ticket"], Env.Vals({{"name", Name}, {"partner_id", FValue::Ref(Partner)}, {"team_id", FValue::Ref(OfTeam)}, {"user_id", FValue::Ref(Sal)}, {"priority", "3"}, {"description", "<p>Smoke comes out.</p>"}})).Id();
				};
				Ticket = NewTicket("Printer smokes", Team);
				TicketRef = std::string(Env["helpdesk.ticket"].Browse({Ticket}).Get("ticket_ref").AsStr());
				PlainTicket = NewTicket("No promise", Team);
				const st_id PrivateTeam = Base::Create(Env["helpdesk.team"], Env.Vals({{"name", "Private team"}, {"company_id", FValue::Ref(Company)}, {"privacy_visibility", "invited_internal"}})).Id();
				HiddenTicket = Base::Create(Env["helpdesk.ticket"], Env.Vals({{"name", "Private matter"}, {"team_id", FValue::Ref(PrivateTeam)}})).Id();
				const st_id Country = Env.Ref("base.de").Id();
				const st_id State = Base::Create(Env["res.country.state"], Env.Vals({{"name", "Bavaria"}, {"code", "BY"}, {"country_id", FValue::Ref(Country)}})).Id();
				const st_id Employer = Base::Create(Env["res.partner"], Env.Vals({{"name", "Acme Ltd"}, {"kind", "company"}})).Id();
				const st_id Vip = Base::Create(Env["res.partner.tag"], Env.Vals({{"name", "VIP"}})).Id();
				Card = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada Lovelace"}, {"street", "1 Main Street"}, {"street2", "Floor 2"}, {"zip", "80331"}, {"city", "Munich"}, {"state_id", FValue::Ref(State)}, {"country_id", FValue::Ref(Country)}, {"email", "ada@example.com"}, {"phone", "+49 89 1234"}, {"parent_id", FValue::Ref(Employer)}, {"tag_ids", FValue::Ids({Vip})}})).Id();
				const st_id South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				HiddenCard = Base::Create(Env["res.partner"], Env.Vals({{"name", "South only"}, {"company_ids", FValue::Ids({South})}})).Id();
				Env.Commit();
			});
			PutRaw("helpdesk_ticket", Ticket, "sla_deadline", FValue(FDatetimeValue::Of(2026, 12, 21, 12, 0)));
		}
		FDocumentWorld(const FDocumentWorld&) = delete;
		FDocumentWorld& operator=(const FDocumentWorld&) = delete;
		FDocumentWorld(FDocumentWorld&&) = delete;
		FDocumentWorld& operator=(FDocumentWorld&&) = delete;
		~FDocumentWorld() = default;
	};

	// The only document get_views offers for a model, checked by its name.
	st_id OfferedDocument(const Server::FHeaders& Who, const char* Model, const char* Name)
	{
		const FRemote Views = On(Who, Model, "get_views");
		CHECK_EQ(Views.Body["documents"].size(), size_t{1});
		CHECK_EQ(Views.Body["documents"][0]["name"], FJsonDoc(Name));
		return Views.Body["documents"][0].value("id", st_id{0});
	}
} // namespace

STRATA_STATIC_APP(AppTprint, "tprint", "1.0", "base")
{
	App.Register<FSlip>();
	App.Register<FSlipLine>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\nslip,Slips,model_tprint_slip,base.group_user,1,0,0,0\nline,Lines,model_tprint_line,base.group_user,1,0,0,0\n");
	App.Data("views/slip.xml", R"(<odoo><record id="paper" model="ir.ui.view"><field name="name">slip</field><field name="model">tprint.slip</field><field name="arch" type="xml"><document string="Slip" address="contact_id" lang="contact_id.lang"><title string="Slip"><field name="name"/></title><field name="inside"/></document></field></record></odoo>)");
}

namespace
{
	void FillTests()
	{
		Run("print: a layout is filled with what a record holds, and what is empty is left out", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Slip = Env["tprint.slip"].Browse({World.Slip});
				const auto Filled = [&](const std::string& Inside)
				{ return Told(Documents::Fill(Slip, "<document string=\"Paper\">" + Inside + "</document>")); };
				CHECK_EQ(Filled(""), std::string("Paper to"));
				CHECK_EQ(Filled("<title string=\"Slip\"><field name=\"name\"/><field name=\"count\"/></title>"), std::string("Slip S1 3 to"));
				CHECK_EQ(Filled("<title><field name=\"name\"/></title>"), std::string("S1 to"));
				CHECK_EQ(Filled("<group><field name=\"name\" string=\"Number\"/><field name=\"words\"/><field name=\"count\"/><field name=\"moment\" widget=\"date\"/></group><group><field name=\"words\"/></group>"), std::string("Paper to # F Number=S1;Count=3;Moment=Jan 2, 2026;"));
				CHECK_EQ(Filled("<group class=\"totals\"><field name=\"price\" widget=\"monetary\"/></group>"), std::string("Paper to # S Price=$12.50;"));
				CHECK_EQ(Filled("<field name=\"name\"/><field name=\"name\" nolabel=\"1\"/><p>Thank you.</p><p></p><field name=\"words\"/><something/><!-- said by nobody -->"), std::string("Paper to # W Name: S1 # W S1 # W Thank you."));
				CHECK_EQ(Filled("<p>Words<list><field name=\"name\"/></list></p>"), std::string("Paper to # W Words")); // only a field holds a table
				CHECK_EQ(Filled("<field name=\"line_ids\"><list><field name=\"name\"/><field name=\"weight\"/><field name=\"count\" string=\"Pieces\"/></list></field>"), std::string("Paper to # T What|Weight>|Pieces>| [first|1.50|2|] [kept back|1.50|2|] [last|1.50|2|]"));
				// A column that is left out where nothing stands in it is there with its first number, and the rows without one stay blank
				const auto Sparing = [&]
				{ return Filled(R"(<field name="line_ids"><list><field name="count" hide_empty="1"/><field name="name" hide_empty="1"/><field name="weight" hide_empty="1"/></list></field>)"); };
				const FRecordset Lines = Slip.Related("line_ids");
				Base::Write(Lines, Env.Vals({{"count", int64_t{0}}, {"weight", 0.0}}));
				CHECK_EQ(Sparing(), std::string("Paper to # T What| [first|] [kept back|] [last|]"));
				Base::Write(Lines[1], Env.Vals({{"weight", 2.5}}));
				CHECK_EQ(Sparing(), std::string("Paper to # T What|Weight>| [first||] [kept back|2.50|] [last||]"));
				CHECK_EQ(Filled("<field name=\"line_ids\"><list><field name=\"weight\"/></list></field>"), std::string("Paper to # T Weight>| [0.00|] [2.50|] [0.00|]"));
				// What went away with its app is left out, and nothing else
				CHECK_EQ(Filled("<title><field name=\"gone\"/><field name=\"name\"/></title><field name=\"gone\"/><group><field name=\"gone\"/><field name=\"count\"/></group><field name=\"gone_ids\"><list><field name=\"name\"/></list></field><field name=\"line_ids\"><list><field name=\"gone\"/><field name=\"name\"/></list></field>"),
				         std::string("S1 to # F Count=3; # T What| [first|] [kept back|] [last|]"));
				CHECK_EQ(Told(Documents::Fill(Slip, "<document address=\"contact_id\"/>")), std::string(" to / Customer"));
				// A table of very many lines is refused before it is read: 10,000 at most, three are there
				const std::vector<FVals> More(9997, Env.Vals({{"name", "more"}, {"slip_id", FValue::Ref(Slip.Id())}}));
				const FRecordset Added = Env["tprint.line"].CreateMany(More);
				CHECK_EQ(Filled("<field name=\"line_ids\"><list><field name=\"name\"/></list></field>").size() > 10000, true);
				Base::Unlink(Env["tprint.line"].Browse({Added.Ids().front()}));
				const FRecordset Over = Env["tprint.line"].CreateMany({Env.Vals({{"name", "more"}, {"slip_id", FValue::Ref(Slip.Id())}}), Env.Vals({{"name", "more"}, {"slip_id", FValue::Ref(Slip.Id())}})});
				CHECK_ERROR("a table of more than 10000 lines is not printed, and 'line_ids' has 10001", Filled("<field name=\"line_ids\"><list><field name=\"name\"/></list></field>"));
				Base::Unlink(Added);
				Base::Unlink(Over);
				Base::Write(Slip, Env.Vals({{"contact_id", FValue()}}));
				CHECK_EQ(Told(Documents::Fill(Slip, "<document address=\"contact_id\"/>")), std::string(" to")); // to nobody
				Base::Write(Slip, Env.Vals({{"line_ids", FValue()}, {"currency_id", FValue::Ref(Env.Ref("base.EUR").Id())}}));
				Base::Unlink(Slip.Related("line_ids"));
				CHECK_EQ(Filled("<field name=\"line_ids\"><list><field name=\"name\"/></list></field><group><field name=\"price\" widget=\"monetary\"/></group>"), std::string("Paper to # F Price=€12.50;"));
			});
		});
		Run("print: what fills a layout is counted before it is copied, and reading the layout for as long as it lasts", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Slip = Env["tprint.slip"].Browse({World.Slip});
				Base::Write(Slip, Env.Vals({{"words", Env.Hold(std::string(100000, 'w'))}}));
				const auto Refused = [&](const std::string& Inside)
				{
					const Core::FWorkMeasure Measure;
					CHECK_ERROR("more than 2 MB of", Documents::Fill(Slip, "<document>" + Inside + "</document>"));
				};
				const auto Often = [](std::string_view Text, size_t Times)
				{
					std::string Out;
					for (size_t At = 0; At < Times; ++At)
					{
						Out += Text;
					}
					return Out;
				};
				Core::GMemoryLimit = size_t{2} << 20U;
				Refused(Often("<field name=\"words\"/>", 15)); // 1.5 MB twice: held, and in its part
				Refused(Often("<b/>", 40000));                 // 160 KB of text, and an element for each four letters
				{
					const Core::FWorkMeasure Measure;
					Documents::Fill(Slip, "<document>" + Often("<b/>", 10000) + "</document>");
					CHECK(Core::FWorkMeasure::Answer() >= 40000 && Core::FWorkMeasure::Answer() < 100000);
				}
				{
					const Core::FWorkMeasure Measure;
					Documents::Fill(Slip, "<document>" + Often("<field name=\"gone\"/>", 1000) + "</document>");
					CHECK(Core::FWorkMeasure::Answer() >= 1000 * sizeof(std::string)); // one with nothing in it takes its place, too
				}
				Core::GMemoryLimit = 0;
			});
		});
		Run("print: the names a paper is written to are counted, of a contact and of whom they belong to", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Slip = Env["tprint.slip"].Browse({World.Slip});
				const auto Counted = [&]
				{
					const Core::FWorkMeasure Measure;
					Documents::Fill(Slip, "<document address=\"contact_id\"/>");
					return Core::FWorkMeasure::Answer();
				};
				CHECK(Counted() < 1000);
				const FRecordset Employer = Base::Create(Env["res.partner"], Env.Vals({{"name", Env.Hold(std::string(2000, 'e'))}}));
				const FRecordset Person = Base::Create(Env["res.partner"], Env.Vals({{"name", Env.Hold(std::string(1000, 'p'))}}));
				Base::Write(Slip, Env.Vals({{"contact_id", FValue::Ref(Person.Id())}}));
				const size_t Alone = Counted();
				CHECK(Alone >= 2000 && Alone < 4000); // twice its letters
				Base::Write(Person, Env.Vals({{"parent_id", FValue::Ref(Employer.Id())}}));
				CHECK(Counted() >= Alone + 4000);
			});
		});
		Run("print: a layout is counted for as long as it is read: for its name, and beside the document that is filled", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const std::string Arch = "<document string=\"" + std::string(200000, '=') + R"("><title><field name="name"/></title></document>)";
				const size_t Read = Core::BytesOfReadXml(Arch); // much more than its letters: each could stand for an attribute
				CHECK(Read > 40 * Arch.size());
				const st_id Layout = MakeLayout(Env, Arch.c_str());
				const FRecordset Slip = Env["tprint.slip"].Browse({World.Slip});
				const auto Counted = [&](size_t Limit, const std::function<void()>& Work)
				{
					const Core::FWorkMeasure Measure;
					Core::GMemoryLimit = Limit;
					Work();
					Core::GMemoryLimit = 0;
					return Core::FWorkMeasure::Answer();
				};
				const auto Names = [&]
				{ (void)Documents::LayoutsOf(Env["tprint.slip"]); };
				const auto Print = [&](st_id With)
				{ (void)Documents::Print(Slip, With); };
				Counted(Read / 2, [&]
				{ CHECK_ERROR("MB of memory", Names()); });
				CHECK(Counted(0, Names) < Read / 4);
				const size_t Small = Counted(0, [&]
				{ Print(Env.Ref("tprint.paper").Id()); });
				Counted(Small + Read + (Read / 2), [&]
				{ CHECK_ERROR("MB of memory", Print(Layout)); }); // it is read twice: for all records, and for each
				CHECK(Counted(Small + (3 * Read), [&]
				{ Print(Layout); }) < Small + Read);
			});
		});
		Run("print: lines said in one text are counted before each is made, those with nothing in them too", []
		{
			const Core::FWorkMeasure Measure;
			CHECK_EQ(Documents::LinesIn(std::string(1000, '\n')).size(), size_t{1000});
			CHECK(Core::FWorkMeasure::Answer() >= 1000 * sizeof(std::string));
		});
		Run("print: an element is on the paper when the record meets its conditions", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Slip = Env["tprint.slip"].Browse({World.Slip});
				const auto Meets = [&](const std::string& Domain)
				{ return !Documents::Fill(Slip, "<document><p domain=\"" + Domain + "\">x</p></document>").Parts.empty(); };
				for (const char* Held : {"[]", "[('name', '=', 'S1')]", "[('count', '&gt;', 2)]", "[('count', '&gt;=', 3)]", "[('count', '&lt;', 4)]", "[('count', '&lt;=', 3)]", "[('price', '=', 12.5)]", "[('words', '=', False)]", "[('ready', '!=', True)]", "[('name', '!=', 'S2'), ('count', '=', 3)]"})
				{
					CHECK_EQ(Meets(Held) ? std::string() : Held, std::string());
				}
				for (const char* Not : {"[('name', '=', 'S2')]", "[('count', '&gt;', 3)]", "[('ready', '=', True)]", "[('words', '!=', False)]", "[('name', '=', 'S1'), ('count', '=', 4)]"})
				{
					CHECK_EQ(Meets(Not) ? Not : std::string(), std::string());
				}
				CHECK_ERROR("is a list of conditions", Meets("['|', ('name', '=', 'S1')]"));
				CHECK_ERROR("is a list of conditions", Meets("[('name', 'like', 'S1')]"));
				// Eight fields one behind the other are searched, and not one more: a layout is not a request, which is asked before.
				std::string Way = "contact_id";
				for (int Step = 0; Step < 6; ++Step)
				{
					Way += ".parent_id";
				}
				CHECK(!Meets("[('" + Way + ".name', '=', 'x')]"));
				CHECK_ERROR("a search path goes through at most 8 fields", Meets("[('" + Way + ".parent_id.name', '=', 'x')]"));
				const std::string Within = Told(Documents::Fill(Slip, R"(<document string="P"><group><field name="name" domain="[('count', '=', 4)]"/><field name="count" domain="[('count', '=', 3)]"/></group></document>)"));
				CHECK_EQ(Within, std::string("P to # F Count=3;"));
			});
		});
		Run("print: a paper shows its reader only what they may see", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Layout = MakeLayout(Env, R"(<document string="P" address="contact_id"><title><field name="name"/><field name="inside"/></title><group><field name="inside"/></group><field name="line_ids"><list><field name="name"/><field name="inside"/></list></field><p domain="[('inside', '=', 'secret')]">said to everybody</p></document>)");
				const FRecordset Slip = Env["tprint.slip"].Browse({World.Slip});
				const std::string Arch(Env["ir.ui.view"].Browse({Layout}).Get("arch").AsStr());
				Env.Commit();
				const auto Handle = Host::NewEnvAs(World.Sal);
				const FEnv Theirs(Handle.get());
				const FRecordset Same = Theirs["tprint.slip"].Browse({World.Slip});
				// A condition on what they may not see is not met: whether it is printed would tell them the value (S23), here or
				// through a link
				CHECK_EQ(Told(Documents::Fill(Same, Arch)), std::string("S1 to / Customer # T What|Inside| [first||] [last||]"));
				const std::string Through = R"(<document><p domain="[('name', '=', 'S1')]">plain</p><p domain="[('contact_id.name', '!=', 'x')]">linked</p><p domain="[('inside_contact_id.name', '!=', 'x')]">hidden link</p></document>)";
				CHECK_EQ(Told(Documents::Fill(Same, Through)), std::string(" to # W plain # W linked"));
				CHECK_EQ(Told(Documents::Fill(Slip, Through)), std::string(" to # W plain # W linked # W hidden link"));
				CHECK_EQ(Told(Documents::Fill(Slip, Arch)), std::string("S1 secret to / Customer # F Inside=secret; # T What|Inside| [first|secret|] [kept back|secret|] [last|secret|] # W said to everybody"));
				// A link they may not see is not followed, as an address or as a list
				const std::string Hidden = R"(<document address="inside_contact_id"><field name="inside_line_ids"><list><field name="name"/></list></field></document>)";
				CHECK_EQ(Told(Documents::Fill(Same, Hidden)), std::string(" to"));
				CHECK_EQ(Told(Documents::Fill(Slip, Hidden)), std::string(" to / Customer # T What| [first|] [kept back|] [last|]"));
				// As printed, a column of a field they may not see is not there at all; for whoever reads as the system all is.
				const auto Sent = [&](const FRecordset& Records)
				{ return std::string(Base::GetView(Records, Layout, "document").Get("arch").AsStr()); };
				CHECK(!Strata::HasPart(Sent(Same), "\"inside\""));
				CHECK(Strata::HasPart(Sent(Same.Sudo()), "\"inside\""));
				{ // inside the system's own work, their records are still as they see them (414)
					const Core::FEntry Systems = Core::Enter(Theirs.Sudo().Raw());
					CHECK_EQ(Told(Documents::Fill(Same, Arch)), std::string("S1 to / Customer # T What|Inside| [first||] [last||]"));
					CHECK_EQ(Told(Documents::Fill(Same, Hidden)), std::string(" to"));
					CHECK(!Strata::HasPart(Sent(Same), "\"inside\""));
				}
			});
		});
		Run("print: a part, a column or a table kept for some roles is on the paper of those who hold them alone (649)", []
		{
			const FPrintWorld World;
			st_id Layout = 0;
			AsSystem([&](FEnv& Env)
			{
				Layout = MakeLayout(Env, "<document string=\"P\"><title><field name=\"name\"/></title>"
				                         "<p groups=\"base.group_system\">for administrators</p><p groups=\"!base.group_system\">for the others</p><p groups=\"sale.group_sale_salesman\">for sales</p>"
				                         "<field name=\"line_ids\"><list><field name=\"name\"/><field name=\"weight\" groups=\"base.group_system\"/></list></field>"
				                         "<field name=\"line_ids\" groups=\"base.group_system\"><list><field name=\"count\"/></list></field></document>");
				CHECK_ERROR("groups on the outermost <document> would keep it from nobody", MakeLayout(Env, "<document groups=\"base.group_system\"/>"));
				Env.Commit();
			});
			// The paper as it is filled for whoever asks, from the layout as the printer gets it.
			const auto Paper = [&](const Host::FEnvPtr& Handle)
			{
				const FEnv Env(Handle.get());
				const FRecordset Slip = Env["tprint.slip"].Browse({World.Slip});
				return Told(Documents::Fill(Slip, std::string(Base::GetView(Slip, Layout, "document").Get("arch").AsStr())));
			};
			CHECK_EQ(Paper(Host::NewEnvAs(World.Sal)), std::string("S1 to # W for the others # W for sales # T What| [first|] [last|]"));
			CHECK_EQ(Paper(Host::NewEnvAs(Administrator())), std::string("S1 to # W for administrators # W for sales # T What|Weight>| [first|1.50|] [last|1.50|] # T Count>| [2|] [2|]"));
			// Over the wire nothing says there is more: neither the parts nor whose they are.
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const std::string Sent = On(Sal, "tprint.slip", "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({Layout, "document"})})}}).Body.at("views").dump();
			CHECK(Has(Sent, "for sales") && !Has(Sent, "administrators") && !Has(Sent, "group") && !Has(Sent, "weight"));
			CHECK_EQ(On(Sal, "tprint.slip", "print", {{"ids", {World.Slip}}, {"document", Layout}}).Status, 200);
		});
	}

	void AddressTests()
	{
		Run("addresses: written as the post of the country has it", []
		{
			const FLoginWorld World(false);
			AsSystem([&](FEnv& Env)
			{
				const auto Written = [&](const char* City, const char* Zip, const char* Country, const char* State, const char* Street = "1 Road", const char* More = nullptr)
				{
					const auto Text = [](const char* Said)
					{ return Said ? FValue(Said) : FValue(); };
					const FRecordset One = Env["res.partner"].Browse({World.Partner});
					Base::Write(One, Env.Vals({{"street", Text(Street)}, {"street2", Text(More)}, {"zip", Text(Zip)}, {"city", Text(City)}, {"country_id", Country ? FValue::Ref(Env.Ref(Country).Id()) : FValue()}, {"state_id", State ? FValue::Ref(Env.Ref(State).Id()) : FValue()}}));
					return std::string(Base::AddressOf(One, Env.Ref("base.us").Id()));
				};
				CHECK_EQ(Written("Portland", "97201", "base.us", "base.state_us_or"), std::string("1 Road\nPortland, OR 97201"));
				CHECK_EQ(Written(nullptr, "97201", "base.us", "base.state_us_or"), std::string("1 Road\nOR 97201"));
				CHECK_EQ(Written("Portland", nullptr, "base.us", nullptr), std::string("1 Road\nPortland"));
				CHECK_EQ(Written("Toronto", "M5V 2T6", "base.ca", "base.state_ca_on", "1 Road", "Floor 2"), std::string("1 Road\nFloor 2\nToronto, ON M5V 2T6\nCanada"));
				CHECK_EQ(Written("Paris", "75002", "base.fr", nullptr), std::string("1 Road\n75002 Paris\nFrance"));
				CHECK_EQ(Written("Paris", "75002", nullptr, nullptr), std::string("1 Road\n75002 Paris"));
				CHECK_EQ(Written(nullptr, nullptr, nullptr, nullptr, nullptr), std::string());
				CHECK_EQ(Written(nullptr, nullptr, "base.de", nullptr, nullptr), std::string("Germany"));
				const FContextScope French = Env.WithContext({{"lang", "fr"}});
				CHECK_EQ(Written(nullptr, nullptr, "base.de", nullptr, nullptr), std::string("Allemagne"));
			});
		});
		Run("addresses: every country is there once, with the states of those that write them", []
		{
			const FLoginWorld World(false);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset All = Base::Search(Env["res.country"], FDomain());
				CHECK(All.Num() > 240 && All.Num() < 260);
				for (const FRecordset&& One : All)
				{
					CHECK_EQ(One.Get("code").AsStr().size(), size_t{2});
					CHECK_EQ(std::string(One.Get("name").AsStr().size() > 2 ? "" : One.Get("code").AsStr()), std::string());
				}
				const auto States = [&](const char* Country)
				{ return Env.Ref(Country).Related("state_ids").Num(); };
				CHECK(States("base.us") >= 51 && States("base.ca") == 13 && States("base.fr") == 0);
				CHECK_EQ(std::string(Env.Ref("base.us").Get("zip_place").AsStr()), std::string("after"));
				CHECK_EQ(std::string(Env.Ref("base.de").Get("zip_place").AsStr()), std::string("before"));
				CHECK_ERROR("must be unique", Base::Create(Env["res.country"], Env.Vals({{"name", "Again"}, {"code", "US"}})));
			});
		});
	}

	void PaperTests()
	{
		Run("print: on the paper the company uses", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Company = Env.Ref("base.main_company");
				const FRecordset Slip = Env["tprint.slip"].Browse({World.Slip});
				const auto On = [&](const char* Format, const char* Country = nullptr)
				{
					Base::Write(Company, Env.Vals({{"paper_format", Format}, {"country_id", Country ? FValue::Ref(Env.Ref(Country).Id()) : FValue()}}));
					return PaperOf(Documents::Print(Slip, Env.Ref("tprint.paper").Id()).Bytes);
				};
				CHECK_EQ(On("a4"), std::string("595x842"));
				CHECK_EQ(On("letter"), std::string("612x792"));
				CHECK_EQ(On("legal"), std::string("612x1008"));
				CHECK_EQ(On("a5"), std::string("420x595"));
				CHECK_EQ(On("local"), std::string("595x842"));
				CHECK_EQ(On("local", "base.us"), std::string("612x792"));
				CHECK_EQ(On("local", "base.de"), std::string("595x842"));
				Base::Write(Company, Env.Vals({{"paper_width", 100.0}, {"paper_height", 50.0}}));
				CHECK_EQ(On("custom"), std::string("283x142"));
				CHECK_ERROR("between 50 and 1200", Base::Write(Company, Env.Vals({{"paper_width", 49.0}})));
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK_ERROR("between 50 and 1200", Base::Write(Env.Ref("base.main_company"), Env.Vals({{"paper_format", "custom"}, {"paper_height", FValue()}})));
			});
		});
		Run("print: each record is on the paper and letters of its own company", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Main = Env.Ref("base.main_company");
				Base::Write(Main, Env.Vals({{"paper_format", "a4"}, {"font", "sans"}}));
				const FRecordset South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"paper_format", "a5"}, {"font", "serif"}, {"currency_id", FValue::Ref(Env.Ref("base.EUR").Id())}}));
				const FRecordset Order = Base::Create(Env["sale.order"], Env.Vals({{"name", "O-south"}, {"partner_id", FValue::Ref(World.Partner)}, {"user_id", FValue::Ref(World.Sal)}, {"company_id", FValue::Ref(South.Id())}}));
				const Documents::FPrinted Printed = Documents::Print(Env["sale.order"].Browse({World.Own, Order.Id()}), Env.Ref("sale.document_order").Id());
				CHECK_EQ(PapersOf(Printed.Bytes), (std::vector<std::string>{"595x842", "420x595"}));
				CHECK(Strata::HasPart(Printed.Bytes, "NotoSans") && Strata::HasPart(Printed.Bytes, "NotoSerif"));
			});
		});
		Run("print: in the language of whoever gets it, and named after what it is", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Slips = Env["tprint.slip"].Browse({World.Slip});
				const st_id Layout = MakeLayout(Env, R"(<document string="Slips" lang="contact_id.lang"><title string="Slip"><field name="name"/></title></document>)");
				CHECK_EQ(Documents::Print(Slips, Layout).Name, std::string("Slip S1.pdf"));
				Base::Write(Slips, Env.Vals({{"name", "a/b\\c:d*e?f\"g<h>i|j\tk"}}));
				CHECK_EQ(Documents::Print(Slips, Layout).Name, std::string("Slip a-b-c-d-e-f-g-h-i-j-k.pdf"));
				const FRecordset Two = Slips | Base::Create(Slips, Env.Vals({{"name", "S2"}}));
				const Documents::FPrinted Both = Documents::Print(Two, Layout);
				CHECK_EQ(Both.Name, std::string("Slips (2).pdf"));
				CHECK(Strata::HasPart(Both.Bytes, "/Count 2"));
				// A French customer's quotation is in French, whoever prints it.
				AddFrench("sale.order,view.Quotation", "Quotation", "Devis");
				Base::Write(Env["res.partner"].Browse({World.Partner}), Env.Vals({{"lang", "fr"}}));
				CHECK_EQ(Documents::Print(Env["sale.order"].Browse({World.Own}), Env.Ref("sale.document_order").Id()).Name, std::string("Devis O-own.pdf"));
				CHECK_ERROR("between 1 and 200", Documents::Print(Env["tprint.slip"], Layout));
				std::vector<FVals> const Many(199, Env.Vals({{"name", "x"}}));
				const FRecordset Most = Slips | Env["tprint.slip"].CreateMany(Many);
				CHECK_EQ(Documents::Print(Most, Layout).Name, std::string("Slips (200).pdf"));
				CHECK_ERROR("between 1 and 200", Documents::Print(Most | Two, Layout));
				const st_id Screen = MakeLayout(Env, "<form><field name=\"name\"/></form>", "form");
				CHECK_ERROR("is a screen, not a document", Documents::Print(Slips, Screen));
			});
		});
	}

	void LabelTests()
	{
		Run("print: a barcode is asked for in a title, on its own and in a column", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Slip = Env["tprint.slip"].Browse({World.Slip});
				CHECK_EQ(Told(Documents::Fill(Slip, R"(<document><title string="Slip"><field name="name"/><field name="name" widget="barcode"/></title><field name="name" widget="barcode" string="No"/><field name="words" widget="barcode"/><field name="line_ids"><list><field name="name" widget="barcode"/><field name="count"/></list></field></document>)")), std::string("Slip S1 |S1| to # B No: S1 # T What*|Count>| [first|2|] [kept back|2|] [last|2|]"));
				CHECK_EQ(Told(Documents::Fill(Slip, R"(<document><title string="A"><field name="name" widget="barcode"/></title><title string="B"/></document>)")), std::string("B to")); // the last title is the one
				CHECK(Documents::Fill(Slip, R"(<document><field name="name" class="large" nolabel="1"/></document>)").Parts.at(0).bLarge);
				CHECK(!Documents::Fill(Slip, R"(<document><field name="name" class="larger" nolabel="1"/></document>)").Parts.at(0).bLarge);
			});
			const auto Handle = Host::NewEnvAs(World.Sal); // whose role does not show it
			const FEnv Env(Handle.get());
			CHECK_EQ(Told(Documents::Fill(Env["tprint.slip"].Browse({World.Slip}), R"(<document><title string="S"><field name="inside" widget="barcode"/></title><field name="inside" widget="barcode"/></document>)")), std::string("S to"));
		});
		Run("labels: as many as a number of the record says, on the paper the layout names", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Slip = Env["tprint.slip"].Browse({World.Slip});
				const auto Sheets = [&](const char* Attributes, const FRecordset& Of)
				{
					const std::string Arch = std::string(R"(<document string="Labels" )") + Attributes + R"(><title><field name="name"/></title><field name="name" widget="barcode"/></document>)";
					return Documents::Print(Of, MakeLayout(Env, Arch.c_str()));
				};
				Base::Write(Env.Ref("base.main_company"), Env.Vals({{"paper_format", "a4"}}));
				const Documents::FPrinted Three = Sheets(R"(labels="1x2" copies="count")", Slip);
				CHECK_EQ(Three.Name, std::string("Labels.pdf"));
				CHECK_EQ(PapersOf(Three.Bytes), (std::vector<std::string>{"595x842", "595x842"}));
				CHECK_EQ(PapersOf(Sheets(R"(labels="1x1" paper="57x32" copies="count")", Slip).Bytes), (std::vector<std::string>{"162x91", "162x91", "162x91"}));
				CHECK_EQ(PapersOf(Sheets(R"(labels="1x1")", Slip).Bytes).size(), size_t{1});
				CHECK_ERROR("names no whole number", Sheets(R"(labels="1x1" copies="name")", Slip));
				CHECK_ERROR("names no whole number", Sheets(R"(labels="1x1" copies="nothing_there")", Slip));
				for (const int Count : {0, -1, 5001})
				{
					Base::Write(Slip, Env.Vals({{"count", Count}}));
					CHECK_ERROR("Between 1 and 5000 labels are printed at once", Sheets(R"(labels="4x12" copies="count")", Slip));
				}
				Base::Write(Slip, Env.Vals({{"count", 5000}}));
				CHECK_EQ(PapersOf(Sheets(R"(labels="10x40" copies="count")", Slip).Bytes).size(), size_t{13});
				// More records than of other documents: a shelf each.
				const std::vector<FVals> Many(200, Env.Vals({{"name", "x"}}));
				CHECK_EQ(PapersOf(Sheets(R"(labels="4x12")", Slip | Slip.CreateMany(Many)).Bytes).size(), size_t{5});
			});
		});
	}

	void CompanyTests()
	{
		Run("print: what the company says about its documents is on them", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Company = Env.Ref("base.main_company");
				const FRecordset Slip = Env["tprint.slip"].Browse({World.Slip});
				const auto Printed = [&]
				{ return Documents::Print(Slip, Env.Ref("tprint.paper").Id()).Bytes; };
				std::string Before = Printed();
				CHECK(Before == Printed()); // the same record twice is the same file
				for (const auto& [Field, Value] : std::vector<std::pair<const char*, const char*>>{{"name", "Northwind"}, {"report_look", "striped"}, {"primary_color", "#aa0000"}, {"report_footer", "Bank"}, {"report_header", "Since 1904"}, {"phone", "+1 555"}, {"email", "a@b.example"}, {"vat", "US 1"}, {"street", "1 Road"}, {"font", "serif"}})
				{
					Base::Write(Company, Env.Vals({{Field, Value}}));
					const std::string After = Printed();
					CHECK_EQ(std::string(After == Before ? Field : ""), std::string());
					Before = After;
				}
				Base::Write(Company, Env.Vals({{"report_look", "light"}}));
				Before = Printed();
				Base::Write(Company, Env.Vals({{"secondary_color", "#00aa00"}}));
				CHECK(Printed() != Before);
				Base::Write(Company, Env.Vals({{"primary_color", "no colour"}})); // as if there were none
				CHECK(Printed().starts_with("%PDF-"));
				CHECK(!Strata::HasPart(Printed(), "/Subtype /Image"));
				const std::string Dot = "\x89PNG\r\n\x1a\n" + std::string("\0\0\0\x0DIHDR\0\0\0\1\0\0\0\1\x08\0\0\0\0sum.\0\0\0\x0DIDATx\x01\x01\2\0\xFD\xFF\0\x07\0\x09\0\x08sum.", 25 + 25) + std::string("\0\0\0\0IENDsum.", 12);
				const FRecordset Logo = Base::AddFile(Env, "logo.png", Dot);
				Base::Write(Company, Env.Vals({{"logo", FValue::Ref(Logo.Id())}}));
				CHECK(Strata::HasPart(Printed(), "/Subtype /Image"));
				// A JPEG of 4 MB is a logo; one larger is a photograph, and left out.
				const std::string Head = FMadeJpeg{.After = ""}.File();
				for (const size_t Bytes : {size_t{4} * 1024 * 1024, (size_t{4} * 1024 * 1024) + 1})
				{
					const FRecordset Large = Base::AddFile(Env, "logo.jpg", Head + std::string(Bytes - Head.size(), '\0'));
					Base::Write(Company, Env.Vals({{"logo", FValue::Ref(Large.Id())}}));
					CHECK_EQ(Strata::HasPart(Printed(), "/DCTDecode"), Bytes == size_t{4} * 1024 * 1024);
				}
				// The lines of its address are those the company has.
				Base::Write(Company, Env.Vals({{"phone", FValue()}, {"email", FValue()}, {"vat", FValue()}}));
				const std::vector<std::string> Lines = Documents::SenderOf(Company).Lines;
				CHECK(!Lines.empty() && std::ranges::find(Lines, std::string()) == Lines.end());
			});
		});
		Run("print: somebody at a company is written to there, and each company prints as its own", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Person = Env["res.partner"].Browse({World.Partner});
				const FRecordset Firm = Base::Create(Person, Env.Vals({{"name", "Firm"}, {"city", "Berlin"}, {"country_id", FValue::Ref(Env.Ref("base.de").Id())}}));
				const FRecordset Order = Env["sale.order"].Browse({World.Own});
				const auto To = [&]
				{ const std::string Out = Told(Documents::Fill(Order, "<document address=\"partner_id\"/>")); return Out; };
				CHECK_EQ(To(), std::string(" to / Customer"));
				Base::Write(Person, Env.Vals({{"parent_id", FValue::Ref(Firm.Id())}}));
				const std::string Whole = To();
				CHECK(Strata::HasPart(Whole, "/ Firm / Berlin / Germany"));
				Base::Write(Env.Ref("base.main_company"), Env.Vals({{"country_id", FValue::Ref(Env.Ref("base.de").Id())}}));
				CHECK(To().ends_with("/ Firm / Berlin")); // letters within the country do not name it
				Base::Write(Person, Env.Vals({{"city", "Hamburg"}}));
				CHECK(To().ends_with("/ Firm / Hamburg"));
				// Printed by somebody who works in another company: the order's company sends it, in its currency.
				const FRecordset South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"paper_format", "a5"}, {"currency_id", FValue::Ref(Env.Ref("base.EUR").Id())}, {"country_id", FValue::Ref(Env.Ref("base.us").Id())}}));
				Base::Write(Order, Env.Vals({{"company_id", FValue::Ref(South.Id())}}));
				CHECK_EQ(PaperOf(Documents::Print(Order, Env.Ref("sale.document_order").Id()).Bytes), std::string("420x595"));
				CHECK(To().ends_with("/ Firm / Hamburg"));
				CHECK_EQ(Told(Documents::Fill(Order, "<document><group><field name=\"total_amount\" string=\"T\" widget=\"monetary\"/></group></document>")), std::string(" to # F T=€10.00;"));
			});
		});
	}

	void WireTests()
	{
		Run("print: asked for over the wire, saved or kept for a message, by whoever may read the record", []
		{
			const FPrintWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const FRemote Views = On(Sal, "sale.order", "get_views");
			CHECK_EQ(Views.Body["documents"].size(), size_t{1});
			CHECK_EQ(Views.Body["documents"][0]["name"], FJsonDoc("Quotation / Order"));
			CHECK_EQ(On(Sal, "sale.order.line", "get_views").Body.at("documents"), FJsonDoc::array());
			const st_id Layout = Views.Body["documents"][0]["id"];
			const FRemote Got = On(Sal, "sale.order", "print", {{"ids", {World.Own}}, {"document", Layout}});
			CHECK_EQ(Got.Status, 200);
			CHECK_EQ(Got.Body["name"], FJsonDoc("Quotation O-own.pdf"));
			CHECK(Got.Body["data"].get<std::string>().starts_with("JVBERi0")); // "%PDF-" in base64
			const FRemote Kept = On(Sal, "sale.order", "print", {{"ids", {World.Own}}, {"document", Layout}, {"keep", true}});
			CHECK_EQ(Kept.Body["name"], FJsonDoc("Quotation O-own.pdf"));
			CHECK(!Kept.Body.contains("data"));
			const std::string Address = "/api/files/" + std::to_string(Kept.Body["id"].get<st_id>());
			CHECK_EQ(Server::Handle("GET", Address, "", Sal).Status, 200);
			CHECK_EQ(Server::Handle("GET", Address, "", Nia).Status, 404); // it is nobody else's yet
			CHECK(!On(Sal, "sale.order", "print", {{"ids", {World.Own}}, {"document", Layout}, {"keep", false}}).Body.at("data").is_null());
			// What is printed to keep counts towards what one person may hold unsaved; only then.
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("unsaved_files_mb", int64_t{1});
				Env.Commit();
			});
			{
				const auto Handle = Host::NewEnvAs(World.Sal);
				const FEnv Theirs(Handle.get());
				Base::AddFile(Theirs, "nearly a megabyte.bin", std::string((1024 * 1024) - 2048, 'x'));
				Theirs.Commit();
			}
			CHECK_EQ(On(Sal, "sale.order", "print", {{"ids", {World.Own}}, {"document", Layout}, {"keep", true}}).Status, 429);
			CHECK_EQ(On(Sal, "sale.order", "print", {{"ids", {World.Own}}, {"document", Layout}}).Status, 200);
			const auto Refused = [&](const Server::FHeaders& Who, const FJsonDoc& Body)
			{ return On(Who, "sale.order", "print", Body).Status; };
			CHECK_EQ(Refused(Sal, {{"ids", {World.Other}}, {"document", Layout}}), On(Sal, "sale.order", "read", {{"ids", {World.Other}}}).Status);
			CHECK(Refused(Sal, {{"ids", {World.Own, World.Other}}, {"document", Layout}}) >= 400);
			CHECK_EQ(Refused(Nia, {{"ids", {World.Own}}, {"document", Layout}}), 404);
			for (const FJsonDoc& Unsaid : {FJsonDoc{{"ids", {World.Own}}}, FJsonDoc{{"ids", {World.Own}}, {"document", "1"}}})
			{
				const FRemote Told = On(Sal, "sale.order", "print", Unsaid);
				CHECK(Told.Status == 400 && Has(Told.Error(), "\"document\" is missing: the id of one of the \"documents\" get_views gives"));
			}
			CHECK_EQ(Refused(Sal, {{"ids", FJsonDoc::array()}, {"document", Layout}}), 422);
			CHECK_EQ(Refused(Sal, {{"ids", {World.Own}}, {"document", Layout}, {"else", 1}}), 400);
			const Host::FEnvPtr AsSal = Host::NewEnvAs(World.Sal);
			const FRecordset NotHis = FEnv(AsSal.get())["sale.order"].Browse({World.Other});
			std::string Refusal = "(not refused)";
			try
			{
				NotHis.CheckAccess(EPerm::Read);
			}
			catch (const FError& Problem)
			{
				Refusal = Problem.what();
			}
			CHECK_ERROR(Refusal, Documents::Print(NotHis, Layout)); // asked in C++ as well, before anything of it is read
			CHECK_EQ(Refused(Sal, {{"ids", {World.Own}}, {"document", 999999}}), 422);
		});
		Run("print: another app adds to a document, and it is listed once, in the reader's language", []
		{
			const FPrintWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Slips = Env["tprint.slip"];
				const st_id Own = Env.Ref("tprint.paper").Id();
				MakeLayout(Env, R"(<xpath expr="//title" position="after"><p>And more.</p></xpath>)", "document", Own);
				const std::vector<Documents::FLayout> Two = [&]
				{ MakeLayout(Env, "<document string=\"Other\"/>"); return Documents::LayoutsOf(Slips); }();
				CHECK_EQ(Two.size(), size_t{2});
				CHECK(Two.at(0).Id == Own && Two.at(0).Name == "Slip" && Two.at(1).Name == "Other");
				const std::string Whole(Base::GetView(Slips, Own, "document").Get("arch").AsStr());
				CHECK(Strata::HasPart(Told(Documents::Fill(Slips.Browse({World.Slip}), Whole)), "W And more."));
				CHECK_ERROR("names no link of 'tprint.slip' to a contact", MakeLayout(Env, "<document address=\"name\"/>"));
				CHECK_ERROR("names no link of 'tprint.slip' to a contact", MakeLayout(Env, "<document address=\"currency_id\"/>"));
				CHECK_ERROR("names no link of 'tprint.slip' to a contact", MakeLayout(Env, "<document address=\"nothing_such\"/>"));
				CHECK_ERROR("has no field 'nothing_such'", MakeLayout(Env, "<document><field name=\"line_ids\"><list><field name=\"nothing_such\"/></list></field></document>"));
				// A document shows a linked record's field too, along links to one record; a screen does not.
				CHECK(MakeLayout(Env, "<document><field name=\"contact_id.country_id.code\"/></document>") != 0);
				CHECK_ERROR("has no field 'contact_id.nothing_such'", MakeLayout(Env, "<document><field name=\"contact_id.nothing_such\"/></document>"));
				CHECK_ERROR("has no field 'line_ids.name'", MakeLayout(Env, "<document><field name=\"line_ids.name\"/></document>"));
				CHECK_ERROR("has no field 'nothing_such.name'", MakeLayout(Env, "<document><field name=\"nothing_such.name\"/></document>"));
				CHECK_ERROR("has no field 'contact_id.name'", MakeLayout(Env, "<form><field name=\"contact_id.name\"/></form>", "form"));
			});
		});
		Run("print: a task is offered as a task sheet, and is not printed for whoever may not read it", []
		{
			const FDocumentWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const st_id Layout = OfferedDocument(Sal, "project.task", "Task Sheet");
			const FRemote Got = On(Sal, "project.task", "print", {{"ids", {World.Task}}, {"document", Layout}});
			CHECK_EQ(Got.Status, 200);
			CHECK_EQ(Got.Body["name"], FJsonDoc("Task Sheet Fix the pump.pdf"));
			std::string Pdf;
			CHECK(Core::Crypto::FromBase64(Got.Body["data"].get<std::string>(), Core::Crypto::EBase64::Standard, Pdf));
			CHECK(Pdf.starts_with("%PDF-"));
			CHECK(Pdf.find(PdfTitle("Task Sheet Fix the pump")) != std::string::npos);
			const Host::FEnvPtr AsSal = Host::NewEnvAs(World.Sal);
			const FEnv Env(AsSal.get());
			const FRecordset Task = Env["project.task"].Browse({World.Task});
			const std::string Arch(Base::GetView(Task, Layout, "document").Get("arch").AsStr());
			const std::string Sheet = Told(Documents::Fill(Task, Arch));
			CHECK(Has(Sheet, "Task Sheet Fix the pump to # F "));
			CHECK(Has(Sheet, "Project=Assembly;"));
			CHECK(Has(Sheet, "Assignees=sal;"));
			CHECK(Has(Sheet, "Deadline=Dec 20, 2026"));
			CHECK(Has(Sheet, "Stage=On the floor;"));
			CHECK(Has(Sheet, "Tags=Floor;"));
			CHECK(Has(Arch, "description"));
			const auto Printed = [&](const Server::FHeaders& Who, st_id Record)
			{ return On(Who, "project.task", "print", {{"ids", {Record}}, {"document", Layout}}); };
			const FRemote Read = On(Sal, "project.task", "read", {{"ids", {World.HiddenTask}}});
			CHECK(Read.Status >= 400);
			CHECK_EQ(Printed(Sal, World.HiddenTask).Status, Read.Status);
			CHECK(On(Sal, "project.task", "print", {{"ids", {World.Task, World.HiddenTask}}, {"document", Layout}}).Status >= 400);
			CHECK_EQ(Printed(Nia, World.Task).Status, 404);
		});
		Run("print: a ticket is offered as a ticket, in the customer's language, and is not printed for whoever may not read it", []
		{
			const FDocumentWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const st_id Layout = OfferedDocument(Sal, "helpdesk.ticket", "Ticket");
			const std::string Title = "Ticket " + World.TicketRef + " Printer smokes";
			const FRemote Got = On(Sal, "helpdesk.ticket", "print", {{"ids", {World.Ticket}}, {"document", Layout}});
			CHECK_EQ(Got.Status, 200);
			CHECK_EQ(Got.Body["name"], FJsonDoc(Title + ".pdf"));
			std::string Pdf;
			CHECK(Core::Crypto::FromBase64(Got.Body["data"].get<std::string>(), Core::Crypto::EBase64::Standard, Pdf));
			CHECK(Pdf.starts_with("%PDF-"));
			CHECK(Pdf.find(PdfTitle(Title)) != std::string::npos);
			const Host::FEnvPtr AsSal = Host::NewEnvAs(World.Sal);
			const FEnv Env(AsSal.get());
			const FRecordset Ticket = Env["helpdesk.ticket"].Browse({World.Ticket});
			const std::string Arch(Base::GetView(Ticket, Layout, "document").Get("arch").AsStr());
			const std::string Paper = Told(Documents::Fill(Ticket, Arch));
			CHECK(Has(Paper, Title + " to / Customer # F "));
			CHECK(Has(Paper, "Helpdesk Team=Front desk;"));
			CHECK(Has(Paper, "Assigned to=sal;"));
			CHECK(Has(Paper, "Priority=Urgent;"));
			CHECK(Has(Paper, "Stage=New;"));
			CHECK(Has(Paper, "Promised until=Dec 21, 2026"));
			CHECK(Has(Arch, "description"));
			CHECK(!Has(Told(Documents::Fill(Env["helpdesk.ticket"].Browse({World.PlainTicket}), Arch)), "Promised until"));
			// A French customer's ticket is in French, whoever prints it.
			AddFrench("helpdesk.ticket,view.Ticket", "Ticket", "Billet");
			AsSystem([&](FEnv& System)
			{
				Base::Write(System["res.partner"].Browse({World.Partner}), System.Vals({{"lang", "fr"}}));
				System.Commit();
			});
			AsSystem([&](FEnv& System)
			{ CHECK_EQ(Documents::Print(System["helpdesk.ticket"].Browse({World.Ticket}), Layout).Name, "Billet " + World.TicketRef + " Printer smokes.pdf"); });
			const auto Printed = [&](const Server::FHeaders& Who, st_id Record)
			{ return On(Who, "helpdesk.ticket", "print", {{"ids", {Record}}, {"document", Layout}}); };
			const FRemote Read = On(Sal, "helpdesk.ticket", "read", {{"ids", {World.HiddenTicket}}});
			CHECK(Read.Status >= 400);
			CHECK_EQ(Printed(Sal, World.HiddenTicket).Status, Read.Status);
			CHECK(On(Sal, "helpdesk.ticket", "print", {{"ids", {World.Ticket, World.HiddenTicket}}, {"document", Layout}}).Status >= 400);
			CHECK_EQ(Printed(Nia, World.Ticket).Status, 404);
		});
		Run("print: a contact is offered as a contact card, and is not printed for whoever may not read it", []
		{
			const FDocumentWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const st_id Layout = OfferedDocument(Sal, "res.partner", "Contact Card");
			const FRemote Got = On(Sal, "res.partner", "print", {{"ids", {World.Card}}, {"document", Layout}});
			CHECK_EQ(Got.Status, 200);
			CHECK_EQ(Got.Body["name"], FJsonDoc("Contact Card Ada Lovelace.pdf"));
			std::string Pdf;
			CHECK(Core::Crypto::FromBase64(Got.Body["data"].get<std::string>(), Core::Crypto::EBase64::Standard, Pdf));
			CHECK(Pdf.starts_with("%PDF-"));
			CHECK(Pdf.find(PdfTitle("Contact Card Ada Lovelace")) != std::string::npos);
			const Host::FEnvPtr AsSal = Host::NewEnvAs(World.Sal);
			const FEnv Env(AsSal.get());
			const FRecordset Card = Env["res.partner"].Browse({World.Card});
			const std::string Sheet = Told(Documents::Fill(Card, std::string(Base::GetView(Card, Layout, "document").Get("arch").AsStr())));
			CHECK(Has(Sheet, "Contact Card Ada Lovelace to # F "));
			for (const char* Fact : {"Address=1 Main Street;", "Address line 2=Floor 2;", "Zip=80331;", "City=Munich;", "State=Bavaria;", "Country=Germany;", "Email=ada@example.com;", "Phone=+49 89 1234;", "Company=Acme Ltd;", "Tags=VIP;"})
			{
				CHECK(Has(Sheet, Fact));
			}
			const auto Printed = [&](const Server::FHeaders& Who, st_id Record)
			{ return On(Who, "res.partner", "print", {{"ids", {Record}}, {"document", Layout}}); };
			const FRemote Read = On(Sal, "res.partner", "read", {{"ids", {World.HiddenCard}}});
			CHECK(Read.Status >= 400);
			CHECK_EQ(Printed(Sal, World.HiddenCard).Status, Read.Status);
			CHECK(On(Sal, "res.partner", "print", {{"ids", {World.Card, World.HiddenCard}}, {"document", Layout}}).Status >= 400);
			CHECK_EQ(Printed(Nia, World.Card).Status, 404);
		});
	}

	void DocumentsPrintTestsEach()
	{
		FillTests();
		AddressTests();
		PaperTests();
		LabelTests();
		CompanyTests();
		WireTests();
	}
} // namespace

extern const FArea DocumentsPrintTests;
constinit const FArea DocumentsPrintTests("print", {&AppTprint}, DocumentsPrintTestsEach);
