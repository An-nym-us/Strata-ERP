// What a printed layout may say beyond plain parts (docs/DOCUMENTS.md), as it is filled: values at the end of a link and how they are
// written, words of every look, notes, columns, pictures, tables with sums and groups, the sheet; and that no place where a field can
// be named shows one that whoever prints may not see.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "documents/Document.h"
#include "documents/Print.h"
#include "documents/StoredPictures.h"
#include "documents/ValueWords.h"
#include "worlds/LoginWorld.h"
#include "worlds/NotedPaper.h"
#include "worlds/Pictures.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <base/models/ir_attachment.h>

using namespace Strata;
using Documents::FBlock;
using Documents::FColor;
using Documents::FDocument;
using Documents::FPart;

struct FWritingLine;

struct FWritingWare : TModel<FWritingWare>
{
	STRATA_MODEL_CLASS(FWritingWare)
	static constexpr auto _name = "twriting.ware";
	static constexpr auto _description = "Ware";

	FChar Name = Char("name");
	FMany2one CurrencyId = Many2one("currency_id", "res.currency");
	FMonetary ListPrice = Monetary("list_price").String("List price");
	FMonetary Cost = Monetary("cost").Groups("base.group_system");
	FDate Since = Date("since");
	FFloat Weight = Float("weight");
	FMany2one CompanyId = Many2one("company_id", "res.company").Groups("base.group_system");
	FMany2one Picture = Image("picture");
	FRecordRule Seen = Rule("seen", FLocText("Tests", "Seen", "Not what is kept back"), FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "kept back"}}).OnFor({"base.group_user"});
};

// Nobody but the system has a right to these, though the links to them are for all to see.
struct FWritingVault : TModel<FWritingVault>
{
	STRATA_MODEL_CLASS(FWritingVault)
	static constexpr auto _name = "twriting.vault";
	static constexpr auto _description = "Vault";

	FChar Name = Char("name").String("Vault name");
	FFloat Weight = Float("weight").String("Vault weight");
};

struct FWritingSheet : TModel<FWritingSheet>
{
	STRATA_MODEL_CLASS(FWritingSheet)
	static constexpr auto _name = "twriting.sheet";
	static constexpr auto _description = "Sheet";

	FChar Name = Char("name");
	FText Note = Text("note");
	FChar Inside = Char("inside").Groups("base.group_system");
	FChar Sealed = Char("sealed").Secret();
	FDate Day = Date("day");
	FDatetime Moment = Datetime("moment");
	FFloat Ratio = Float("ratio");
	FInteger Count = Integer("count");
	FInteger SealedCount = Integer("sealed_count").Secret();
	FMonetary Amount = Monetary("amount");
	FMany2one CurrencyId = Many2one("currency_id", "res.currency");
	TMany2one<FWritingWare> Ware = Many2one("ware_id", "twriting.ware");
	TMany2one<FWritingWare> InsideWare = Many2one("inside_ware_id", "twriting.ware").Groups("base.group_system");
	FMany2one Picture = Image("picture");
	FMany2one InsidePicture = Image("inside_picture").Groups("base.group_system");
	TMany2one<FWritingVault> Vault = Many2one("vault_id", "twriting.vault");
	FHtml Body = Html("body");
	TOne2many<FWritingLine> Lines = One2many("line_ids", "twriting.line", "sheet_id");
};

struct FWritingLine : TModel<FWritingLine>
{
	STRATA_MODEL_CLASS(FWritingLine)
	static constexpr auto _name = "twriting.line";
	static constexpr auto _description = "Line";

	FChar Name = Char("name").String("What");
	FChar Kind = Char("kind").String("Kind");
	FChar Inside = Char("inside").Groups("base.group_system");
	FChar Sealed = Char("sealed").Secret();
	FFloat Weight = Float("weight").Digits(2);
	FFloat Tiny = Float("tiny");
	FFloat Cost = Float("cost").Groups("base.group_system");
	FMany2one CurrencyId = Many2one("currency_id", "res.currency");
	FMonetary Amount = Monetary("amount");
	TMany2one<FWritingWare> Ware = Many2one("ware_id", "twriting.ware").String("Ware");
	TMany2one<FWritingSheet> Sheet = Many2one("sheet_id", "twriting.sheet");
	TMany2one<FWritingVault> Vault = Many2one("vault_id", "twriting.vault");
};

STRATA_STATIC_APP(AppTwriting, "twriting", "1.0", "base")
{
	App.Register<FWritingWare>();
	App.Register<FWritingVault>();
	App.Register<FWritingSheet>();
	App.Register<FWritingLine>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\nware,Wares,model_twriting_ware,base.group_user,1,0,0,0\nsheet,Sheets,model_twriting_sheet,base.group_user,1,0,0,0\nline,Lines,model_twriting_line,base.group_user,1,0,0,0\n");
}

namespace
{
	std::string ColorTold(const std::optional<FColor>& Color, const char* What)
	{
		return Color ? What + std::format("{:02x}{:02x}{:02x} ", std::lround(Color->Red * 255), std::lround(Color->Green * 255), std::lround(Color->Blue * 255)) : std::string();
	}

	// A sentence as one text: what sets each of its runs apart in front of the words, "[bi 12 #ff0000 words]"; plain ones as they are.
	std::string SentenceTold(const Documents::FSentence& Sentence)
	{
		std::string Out = Sentence.Align == Documents::EAlign::Left ? "" : (Sentence.Align == Documents::EAlign::Middle ? "middle " : "right ");
		Out += (Sentence.Size > 0 ? std::format("{} ", Sentence.Size) : "") + ColorTold(Sentence.Color, "#") + ColorTold(Sentence.Ground, "on ");
		for (const Documents::FRun& Run : Sentence.Runs)
		{
			const std::string Look = std::string(Run.bBold ? "b" : "") + (Run.bItalic ? "i" : "") + (Run.bUnderlined ? "u" : "");
			const std::string Whole = Look + (Look.empty() ? "" : " ") + (Run.Size > 0 ? std::format("{} ", Run.Size) : "") + ColorTold(Run.Color, "#") + ColorTold(Run.Ground, "on ");
			Out += Whole.empty() ? Run.Text : "[" + Whole + Run.Text + "]";
		}
		return Out;
	}

	std::string BlockTold(const FBlock& Block)
	{
		std::string Out = (Block.Note ? "note " + ColorTold(Block.Note->Edge, "#") + ColorTold(Block.Note->Ground, "on ") : "") + std::string(Block.Deep, '>') + Block.Mark + (Block.Deep > 0 ? " " : "") + (Block.Heading > 0 ? "h" + std::to_string(Block.Heading) + " " : "");
		Out += Block.Kind == FBlock::EKind::Rule ? "rule " + ColorTold(Block.Color, "#") : "";
		Out += Block.Kind == FBlock::EKind::Signature ? "sign " : "";
		Out += Block.Kind == FBlock::EKind::Square ? "square " : "";
		Out += Block.Picture ? "picture " + std::to_string(Block.Picture->Width) + "x" + std::to_string(Block.Picture->Height) + " " : "";
		Out += Block.Width > 0 || Block.Height > 0 ? std::format("{:.0f}x{:.0f} ", Block.Width, Block.Height) : "";
		return Out + SentenceTold(Block.Words);
	}

	// The parts of a document as one text, a line each.
	std::string Told(const FDocument& Document)
	{
		std::string Out;
		for (const FPart& Part : Document.Parts)
		{
			Out += (Out.empty() ? "" : "\n") + (Part.Heading.empty() ? "" : Part.Heading + ": ") + Part.Text;
			for (const Documents::FFact& Fact : Part.Facts)
			{
				Out += Fact.Label + "=" + Fact.Value + ";";
			}
			for (size_t Column = 0; Column < Part.Beside.size(); ++Column)
			{
				Out += Column == 0 ? "" : " || ";
				for (const FBlock& Block : Part.Beside.at(Column))
				{
					Out += "{" + BlockTold(Block) + "}";
				}
			}
			for (const Documents::FColumn& Column : Part.Columns)
			{
				Out += Column.Label + (Column.Share > 0 ? std::format("({})", Column.Share) : "") + "|";
			}
			for (size_t Row = 0; Row <= Part.Rows.size(); ++Row)
			{
				for (const Documents::FBand& Band : Part.Bands)
				{
					Out += Band.Before == Row ? " <" + Band.Heading : "";
					for (const std::string& Cell : Band.Before == Row ? Band.Cells : std::vector<std::string>())
					{
						Out += Cell + "|";
					}
					Out += Band.Before == Row ? ">" : "";
				}
				if (Row < Part.Rows.size())
				{
					Out += " [";
					for (const std::string& Cell : Part.Rows.at(Row))
					{
						Out += Cell + "|";
					}
					Out += "]";
				}
			}
			for (const std::vector<Documents::FCell>& Cells : Part.Grid.Rows)
			{
				Out += "(";
				for (const Documents::FCell& Cell : Cells)
				{
					Out += (Cell.bHeading ? "!" : "") + SentenceTold(Cell.Words) + "|";
				}
				Out += ")";
			}
			Out += Part.Kind == FPart::EKind::Break ? "---" : "";
		}
		return Out;
	}

	// A sheet with three lines, of wares of three currencies, and one of each thing Sal may not see.
	struct FWritingWorld : FLoginWorld
	{
		const FKeptFiles Files{};
		st_id Sheet = 0, Picture = 0, InsidePicture = 0, PictureOfNone = 0, KeptBackPicture = 0;

		FWritingWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "twriting"})
		{
			AsSystem([&](FEnv& Env)
			{
				Picture = Base::AddFile(Env, "a.jpg", FMadeJpeg{.Height = 20, .Width = 40}.File()).Id();
				InsidePicture = Base::AddFile(Env, "b.jpg", FMadeJpeg{}.File()).Id();
				PictureOfNone = Base::AddFile(Env, "c.jpg", FMadeJpeg{}.File()).Id();
				KeptBackPicture = Base::AddFile(Env, "d.jpg", FMadeJpeg{}.File()).Id();
				const FValue Euro = FValue::Ref(Env.Ref("base.EUR").Id());
				const FValue Dollar = FValue::Ref(Env.Ref("base.USD").Id());
				const st_id Boat = Base::Create(Env["twriting.ware"], Env.Vals({{"name", "Boat"}, {"list_price", 1234.5}, {"cost", 9.0}, {"weight", 2.5}, {"currency_id", Euro}, {"since", FDateValue::Of(2026, 3, 1)}})).Id();
				const st_id Oar = Base::Create(Env["twriting.ware"], Env.Vals({{"name", "Oar"}, {"list_price", 5.0}, {"cost", 1.0}, {"currency_id", Dollar}})).Id();
				const st_id KeptBack = Base::Create(Env["twriting.ware"], Env.Vals({{"name", "kept back"}, {"list_price", 777.0}, {"currency_id", Dollar}, {"picture", FValue::Ref(KeptBackPicture)}})).Id();
				const FValue Vault = FValue::Ref(Base::Create(Env["twriting.vault"], Env.Vals({{"name", "Deep"}, {"weight", 7.5}})).Id());
				Sheet = Base::Create(Env["twriting.sheet"], Env.Vals({{"name", "S1"}, {"inside", "secret"}, {"sealed", "word"}, {"vault_id", Vault}, {"day", FDateValue::Of(2026, 12, 31)}, {"moment", FDatetimeValue::Of(2026, 1, 2, 15, 4)}, {"ratio", 0.1525}, {"count", 1234}, {"amount", 12.5}, {"currency_id", Dollar}, {"ware_id", FValue::Ref(Boat)}, {"inside_ware_id", FValue::Ref(Boat)}, {"picture", FValue::Ref(Picture)}, {"inside_picture", FValue::Ref(InsidePicture)}})).Id();
				const auto Line = [&](const char* Name, const char* Kind, double Amount, const FValue& Currency, st_id Ware)
				{ Base::Create(Env["twriting.line"], Env.Vals({{"name", Name}, {"kind", Kind}, {"inside", Name}, {"weight", Amount / 10}, {"tiny", 0.1}, {"cost", 1.0}, {"amount", Amount}, {"currency_id", Currency}, {"sealed", "word"}, {"vault_id", Vault}, {"ware_id", FValue::Ref(Ware)}, {"sheet_id", FValue::Ref(Sheet)}})); };
				Line("one", "x", 10.1, Dollar, Oar);
				Line("two", "y", 20.2, Dollar, Boat);
				Line("three", "x", 0.7, Dollar, KeptBack);
				Env.Commit();
			});
		}
		FWritingWorld(const FWritingWorld&) = delete;
		FWritingWorld& operator=(const FWritingWorld&) = delete;
		FWritingWorld(FWritingWorld&&) = delete;
		FWritingWorld& operator=(FWritingWorld&&) = delete;
		~FWritingWorld() = default;

		// What Sal's paper says of a layout with this inside, read as it is written: not cleaned for them first.
		[[nodiscard]] std::string ForSal(const std::string& Inside) const
		{
			const auto Handle = Host::NewEnvAs(Sal);
			const FEnv Env(Handle.get());
			return Told(Documents::Fill(Env["twriting.sheet"].Browse({Sheet}), "<document>" + Inside + "</document>"));
		}
		// The same as whoever may see everything.
		[[nodiscard]] std::string ForAll(const std::string& Inside) const
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{ Out = Told(Documents::Fill(Env["twriting.sheet"].Browse({Sheet}), "<document>" + Inside + "</document>")); });
			return Out;
		}
		// What is drawn of it for Sal, on a sheet of nothing else, 400 by 420 points.
		[[nodiscard]] std::string DrawnForSal(const std::string& Inside) const
		{
			const auto Handle = Host::NewEnvAs(Sal);
			const FEnv Env(Handle.get());
			FNotedPaper Paper(400, 420);
			Documents::Draw(Paper, Documents::Fill(Env["twriting.sheet"].Browse({Sheet}), "<document bare=\"1\" margins=\"0x0\">" + Inside + "</document>"), {}, {}, "");
			return Paper.Notes;
		}
		// Writes values into the sheet, or into all of its lines.
		void Change(bool bLines, std::initializer_list<std::pair<std::string_view, FValue>> Named) const
		{
			AsSystem([&](FEnv& Env)
			{
				const FRecordset On = Env["twriting.sheet"].Browse({Sheet});
				Base::Write(bLines ? On.Related("line_ids") : On, Env.Vals(Named));
				Env.Commit();
			});
		}
	};

	std::string Often(const std::string& Text, size_t Times)
	{
		std::string Out;
		for (size_t At = 0; At < Times; ++At)
		{
			Out += Text;
		}
		return Out;
	}

	std::string Lines(const std::string& Attributes, const std::string& Fields)
	{
		return "<field name=\"line_ids\"><list " + Attributes + ">" + Fields + "</list></field>";
	}

	void ValueTests()
	{
		Run("documents: a value at the end of a link is written as its own record has it, an amount in the currency of that", []
		{
			const FWritingWorld World;
			CHECK_EQ(World.ForSal(R"(<group><field name="ware_id.list_price" widget="monetary"/><field name="ware_id.list_price" string="Plain"/><field name="ware_id.since" widget="date" string="Since"/></group>)"), std::string("List price=€1,234.50;Plain=€1,234.50;Since=Mar 1, 2026;"));
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="name"/><field name="ware_id.list_price" widget="monetary"/>)")), std::string("What|List price| [one|$5.00|] [two|€1,234.50|] [three||]"));
			// The amount of the record itself is in the document's currency, as before.
			CHECK_EQ(World.ForSal(R"(<field name="amount" widget="monetary" nolabel="1"/>)"), std::string("$12.50"));
			// Another number is said in the currency of the company alone for whoever may see which company that is.
			CHECK_EQ(World.ForSal(R"(<field name="ware_id.weight" widget="monetary" nolabel="1"/>)"), std::string("2.5"));
			CHECK_EQ(World.ForAll(R"(<field name="ware_id.weight" widget="monetary" nolabel="1"/>)"), std::string("\xE2\x82\xAC") + "2.50");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["twriting.ware"].Browse({Env["twriting.sheet"].Browse({World.Sheet}).Related("ware_id").Id()}), Env.Vals({{"currency_id", FValue()}}));
				Env.Commit();
			});
			CHECK_EQ(World.ForSal(R"(<field name="ware_id.list_price" widget="monetary" nolabel="1"/>)"), std::string("$1,234.50")); // of its company
		});
		Run("documents: a value is written as its widget, format and digits say, in the language of the document", []
		{
			const FWritingWorld World;
			const auto Said = [&](const std::string& Attributes)
			{ return World.ForSal("<field nolabel=\"1\" " + Attributes + "/>"); };
			CHECK_EQ(Said(R"(name="day" widget="date")"), std::string("Dec 31, 2026"));
			CHECK_EQ(Said(R"(name="day" widget="date" format="short")"), std::string("12/31/26"));
			CHECK_EQ(Said(R"(name="day" widget="date" format="medium")"), std::string("Dec 31, 2026"));
			CHECK_EQ(Said(R"(name="day" widget="date" format="long")"), std::string("December 31, 2026"));
			CHECK_EQ(Said(R"(name="moment" widget="date" format="full")"), std::string("Friday, January 2, 2026"));
			CHECK_ERROR("takes short, medium, long or full", Said(R"(name="day" widget="date" format="d/m")"));
			const std::string Time = Said(R"(name="moment" widget="time")");
			CHECK(Time == "3:04\xE2\x80\xAFPM" || Time == "3:04 PM");                   // which blank stands before PM is as new as the system's ICU
			CHECK_EQ(Said(R"(name="day" widget="time")"), std::string("Dec 31, 2026")); // a day has none
			CHECK_EQ(Said(R"(name="ratio" widget="percentage")"), std::string("15.25%"));
			CHECK_EQ(Said(R"(name="ratio" widget="percentage" digits="0")"), std::string("15%"));
			CHECK_EQ(Said(R"(name="ratio" digits="6")"), std::string("0.152500"));
			CHECK_EQ(Said(R"(name="ratio" digits="1")"), std::string("0.2"));
			CHECK_EQ(Said(R"(name="count" digits="0")"), std::string("1,234"));
			CHECK_EQ(Said(R"(name="count" digits="2")"), std::string("1,234.00"));
			CHECK_ERROR("takes a whole number from 0 to 6", Said(R"(name="ratio" digits="7")"));
			CHECK_ERROR("takes a whole number from 0 to 6", Said(R"(name="ratio" digits="-1")"));
			CHECK_ERROR("takes a whole number from 0 to 6", Said(R"(name="ratio" digits="99999999999999999999")"));
			CHECK_EQ(Said(R"(name="name" widget="monetary")"), std::string("S1")); // what does not go with the field changes nothing
			CHECK_EQ(Said(R"(name="name" widget="date" digits="2")"), std::string("S1"));
			AsSystem([&](FEnv& Env)
			{
				const FContextScope German = Env.WithContext({{"lang", "de"}, {"tz", "America/New_York"}});
				const auto Theirs = [&](const std::string& Attributes)
				{ return Told(Documents::Fill(Env["twriting.sheet"].Browse({World.Sheet}), "<document><field nolabel=\"1\" " + Attributes + "/></document>")); };
				CHECK_EQ(Theirs(R"(name="day" widget="date" format="long")"), std::string("31. Dezember 2026")); // a day is the same on every clock
				CHECK_EQ(Theirs(R"(name="day" widget="date")"), std::string("31.12.2026"));
				CHECK_EQ(Theirs(R"(name="moment" widget="time")"), std::string("10:04"));
				CHECK_EQ(Theirs(R"(name="count" digits="1")"), std::string("1.234,0"));
			});
		});
		Run("documents: a half is rounded away from 0, and what is below 0 is written as what is above, with its sign", []
		{
			const FWritingWorld World;
			const auto Said = [&](double Ratio, const std::string& Attributes)
			{
				World.Change(false, {{"ratio", Ratio}, {"count", -7}, {"amount", -12.5}});
				return World.ForSal("<field nolabel=\"1\" " + Attributes + "/>");
			};
			CHECK_EQ(Said(0.125, R"(name="ratio" digits="2")"), std::string("0.13"));
			CHECK_EQ(Said(-0.125, R"(name="ratio" digits="2")"), std::string("-0.13"));
			CHECK_EQ(Said(2.5, R"(name="ratio" digits="0")"), std::string("3"));
			CHECK_EQ(Said(-2.5, R"(name="ratio" digits="0")"), std::string("-3"));
			CHECK_EQ(Said(-1234.5, R"(name="ratio" digits="1")"), std::string("-1,234.5"));
			CHECK_EQ(Said(-0.125, R"(name="ratio" widget="percentage" digits="0")"), std::string("-13%"));
			CHECK_EQ(Said(0, R"(name="count" digits="1")"), std::string("-7.0"));
			CHECK_EQ(Said(0, R"(name="amount" widget="monetary")"), std::string("-$12.50"));
		});
		Run("documents: what stands for an empty field is printed as words, never as the code its value would be", []
		{
			const FWritingWorld World;
			for (const char* Widget : {"qrcode", "barcode"})
			{
				const std::string Field = std::string("<field name=\"note\" nolabel=\"1\" empty=\"none\" widget=\"") + Widget + "\"/>";
				const std::string Drawn = World.DrawnForSal(Field);
				CHECK(!HasPart(Drawn, "fill") && CountOf(Drawn, "\"none\"") == 1);
			}
			CHECK(HasPart(World.DrawnForSal(R"(<field name="name" widget="qrcode" empty="none"/>)"), "fill") && HasPart(World.DrawnForSal(R"(<field name="name" widget="barcode" empty="none"/>)"), "fill"));
			const std::string Titled = World.DrawnForSal(R"(<title string="T"><field name="note" widget="barcode" empty="none"/></title>)");
			CHECK(!HasPart(Titled, "fill") && HasPart(Titled, "\"T none\""));
			const std::string Pictured = R"(<field name="picture" widget="picture" empty="none"/><field name="inside_picture" widget="picture" empty="none"/>)";
			CHECK_EQ(World.ForSal(Pictured), std::string("{picture 40x20 }"));
			World.Change(false, {{"picture", FValue()}, {"inside_picture", FValue()}});
			CHECK_EQ(World.ForSal(Pictured), std::string("{none}")); // of the one they may not see nothing is said
			World.Change(true, {{"kind", FValue()}});
			const std::string Listed = World.DrawnForSal(Lines("", R"(<field name="name"/><field name="kind" widget="barcode" empty="none"/>)"));
			CHECK(!HasPart(Listed, "fill") && CountOf(Listed, "\"none\"") == 3);
			CHECK(HasPart(World.DrawnForSal(Lines("", R"(<field name="kind" widget="barcode" empty="none"/><field name="name" widget="barcode" empty="none"/>)")), "fill"));
		});
		Run("documents: what stands for an empty field is said of an empty one alone, not of one that is hidden", []
		{
			const FWritingWorld World;
			CHECK_EQ(World.ForSal(R"(<field name="note" empty="nothing" nolabel="1"/><group><field name="note" empty="-"/></group><field name="name" empty="nothing" nolabel="1"/>)"), std::string("nothing\nNote=-;\nS1"));
			CHECK_EQ(World.ForSal(R"(<field name="inside" empty="nothing"/><field name="inside_ware_id" empty="nothing"/><field name="ware_id.cost" empty="nothing"/><field name="inside_ware_id.name" empty="nothing"/><field name="gone" empty="nothing"/>)"), std::string());
			// A record they may not see is no empty link.
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="ware_id" empty="none"/><field name="ware_id.name" string="Name" empty="none"/>)")), std::string("Ware|Name| [Oar|Oar|] [Boat|Boat|] [||]"));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["twriting.sheet"].Browse({World.Sheet}), Env.Vals({{"ware_id", FValue()}, {"inside", FValue()}}));
				Env.Commit();
			});
			CHECK_EQ(World.ForSal(R"(<field name="ware_id" empty="none" nolabel="1"/><field name="ware_id.name" empty="no name" nolabel="1"/><field name="inside" empty="nothing"/><field name="ware_id.cost" empty="nothing"/>)"), std::string("none\nno name"));
			// A text with a look of its own is not printed, and not said to be empty either.
			CHECK_EQ(World.ForSal(R"(<field name="body" empty="nothing" nolabel="1"/>)"), std::string("nothing"));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["twriting.sheet"].Browse({World.Sheet}), Env.Vals({{"body", "<p>words</p>"}}));
				Env.Commit();
			});
			CHECK_EQ(World.ForSal(R"(<field name="body" empty="nothing" nolabel="1"/>)"), std::string());
		});
		Run("documents: sums are those of the decimals written, and none is said that is too large to be exact", []
		{
			const auto Added = [](const std::vector<double>& Amounts)
			{
				Documents::FExactSum Sum;
				for (const double Amount : Amounts)
				{
					CHECK(Sum.Add(Amount));
				}
				return Sum.Total();
			};
			CHECK(IsSame(Added({}), 0.0) && IsSame(Added({0.1, 0.2}), 0.3) && IsSame(Added(std::vector<double>(10, 0.1)), 1.0) && IsSame(Added({1.1, 2.2, 3.3}), 6.6));
			CHECK(IsSame(Added({5, -0.01}), 4.99) && IsSame(Added({-5, 0.01}), -4.99) && IsSame(Added({0.3, -0.5}), -0.2) && IsSame(Added({-0.3, 0.3}), 0.0) && IsSame(Added({0.75, 0.75}), 1.5) && IsSame(Added({-0.75, -0.75}), -1.5));
			CHECK(IsSame(Added({9'999'999'999'998.99, 0.01}), 9'999'999'999'999.0) && IsSame(Added({1e-300, 5e-324}), 0.0));
			Documents::FExactSum Sum;
			CHECK(!Sum.Add(1e13) && !Sum.Add(-1e13) && !Sum.Add(std::numeric_limits<double>::infinity()) && !Sum.Add(std::numeric_limits<double>::quiet_NaN()) && IsSame(Sum.Total(), 0.0));
			CHECK(Sum.Add(9'999'999'999'999.0) && !Sum.Add(1.0));
		});
	}

	void WordsTests()
	{
		Run("documents: words of a sentence have looks of their own, inside each other, and values between them", []
		{
			const FWritingWorld World;
			CHECK_EQ(World.ForSal(R"(<p>Dear <b>Mrs <i>Ada</i></b>, <u>pay</u> <field name="amount" widget="monetary"/>.</p>)"), std::string("{Dear [b Mrs ][bi Ada], [u pay]$12.50.}"));
			CHECK_EQ(World.ForSal(R"(<p align="middle" size="large" color="#ff0000" ground="#00ff00">a<span size="small" color="#0000ff" ground="#010203">b<b>c</b></span></p>)"), std::string("{middle 12 #ff0000 on 00ff00 a[8 #0000ff on 010203 b][b 8 #0000ff on 010203 c]}"));
			CHECK_EQ(World.ForSal(R"(<h1>One</h1><h2 align="right">Two</h2><h3 color="#ff0000">Three <field name="name"/></h3><p>a<br/>b</p>)"), std::string("{h1 One}\n{h2 right Two}\n{h3 #ff0000 Three S1}\n{a\nb}"));
			CHECK_EQ(World.ForSal("<p>\n  <b>in lines</b>\n  </p><p><b/></p><h1> \n </h1><p><!-- said by nobody --><b>x<!-- nor this --></b></p>"), std::string("{[b in lines]}\n{[b x]}"));
			CHECK_EQ(World.ForSal(R"(<p><b domain="[('name', '=', 'S2')]">no</b><i domain="[('name', '=', 'S1')]">yes</i><field name="name" domain="[('count', '=', 0)]"/><blink>never</blink></p>)"), std::string("{[i yes]}"));
			CHECK_EQ(World.ForSal(R"(<p>plain</p>)"), std::string("plain")); // as it always was
			// Of a tag nobody knows its own words alone are not printed.
			CHECK_EQ(World.ForSal("<p>Hello <strong>big</strong> world</p><p>a<![CDATA[b]]></p><p>a<!-- not this -->b</p>"), std::string("Hello  world\nab\nab"));
			for (const char* Wrong : {R"(<p align="center">x</p>)", R"(<p size="12">x</p>)", R"(<p color="red">x</p>)", R"(<p ground="#ff00000">x</p>)", "<p><span color=\"url(x)\">x</span></p>", R"(<h1 align="">x</h1>)"})
			{
				CHECK_ERROR("of a document takes", World.ForSal(Wrong));
			}
			CHECK_EQ(World.ForSal("<p>" + Often("<b>", 8) + "x" + Often("</b>", 8) + "</p>"), std::string("{[b x]}"));
			CHECK_ERROR("in at most 8 others", World.ForSal("<p>" + Often("<b>", 9) + "x" + Often("</b>", 9) + "</p>"));
		});
		Run("documents: lists, notes, lines, places to sign and columns", []
		{
			const FWritingWorld World;
			CHECK_EQ(World.ForSal("<ul><li>a</li><li>b<ol><li>c</li><li domain=\"[('name', '=', 'S2')]\">no</li><li></li><li>d</li></ol></li></ul>"), std::string("{>\xE2\x80\xA2 a}{>\xE2\x80\xA2 b}{>>1. c}{>>2. d}"));
			CHECK_EQ(World.ForSal(Often("<ul><li>x", 4) + Often("</li></ul>", 4)).size(), World.ForSal(Often("<ul><li>x", 3) + Often("</li></ul>", 3)).size() + std::string("{>>>>\xE2\x80\xA2 x}").size());
			CHECK_ERROR("at most 4 deep", World.ForSal(Often("<ul><li>x", 5) + Often("</li></ul>", 5)));
			CHECK_EQ(World.ForSal(R"(<hr/><hr color="#ff0000"/><sign align="right">For <b>us</b></sign><sign/><pagebreak/>)"), std::string("{rule }\n{rule #ff0000 }\n{sign right For [b us]}\n{sign }\n---"));
			CHECK_EQ(World.ForSal(R"(<note color="#ff0000" ground="#00ff00"><p>a</p><note>never</note><hr/><ul><li>b</li></ul></note><note>just <b>words</b></note><note><p domain="[('count', '=', 0)]">no</p></note><note/>)"), std::string("{note #ff0000 on 00ff00 a}{note #ff0000 on 00ff00 rule }{note #ff0000 on 00ff00 >\xE2\x80\xA2 b}\n{note #8c99ab on f2f5f7 just [b words]}"));
			CHECK_EQ(World.ForSal(R"(<columns><column><p>a</p><note>b</note></column><column domain="[('count', '=', 0)]"><p>no</p></column><column/><column><h1>c</h1><columns/></column></columns>)"), std::string("{a}{note #8c99ab on f2f5f7 b} ||  || {h1 c}"));
			CHECK_EQ(World.ForSal("<columns><column/><column/></columns>"), std::string());
			// The other one is for a role, and gone before this is read.
			CHECK_EQ(World.ForSal("<columns><column><p>a</p></column></columns>"), std::string("{a}"));
			CHECK_ERROR("holds at most 4 <column>", World.ForSal("<columns>" + Often("<column/>", 5) + "</columns>"));
		});
		Run("documents: a document of too many parts is refused", []
		{
			const FWritingWorld World;
			CHECK_EQ(World.ForSal(Often("<pagebreak/>", 2000)).size(), size_t{7999});
			CHECK_ERROR("a document has at most 2000 parts", World.ForSal(Often("<pagebreak/>", 2001)));
			CHECK_ERROR("a document has at most 2000 parts", World.ForSal("<ul>" + Often("<li>x</li>", 2001) + "</ul>"));
			CHECK(!World.ForSal("<ul>" + Often("<li>x</li>", 2000) + "</ul>").empty());
		});
		Run("documents: a field in a sentence, a note, a heading or a place to sign shows nobody what they may not see", []
		{
			const FWritingWorld World;
			for (const char* Around : {"<p>x%</p>", "<h1>x%</h1>", "<ul><li>x%</li></ul>", "<sign>x%</sign>", "<note>x%</note>", "<note><p>x%</p></note>", "<columns><column><p>x%</p></column><column/></columns>", "<table><tr><td>x%</td></tr></table>", "<p>x<b><i>%</i></b></p>"})
			{
				for (const char* Name : {"inside", "ware_id.cost", "inside_ware_id.name", "inside_ware_id", "vault_id.name"})
				{
					std::string Layout = Around;
					Layout.replace(Layout.find('%'), 1, std::string("<field name=\"") + Name + "\" empty=\"none\"/>");
					std::string Bare = Around;
					Bare.erase(Bare.find('%'), 1);
					CHECK_EQ(World.ForSal(Layout), World.ForSal(Bare == "<p>x</p>" ? "<p>x<b/></p>" : Bare));
					CHECK(World.ForAll(Layout) != World.ForAll(Bare == "<p>x</p>" ? "<p>x<b/></p>" : Bare));
				}
			}
			// Nor is a condition on one met, wherever it stands; an empty name is what the view leaves of one.
			for (const char* Name : {"inside", "ware_id.cost", "inside_ware_id.name", "vault_id.name", ""})
			{
				const std::string When = std::string("domain=\"[('") + Name + "', '!=', 'x')]\"";
				for (const std::string& Layout : {"<p>x<b " + When + ">y</b></p>", "<p>x<field name=\"name\" " + When + "/></p>"})
				{
					CHECK_EQ(World.ForSal(Layout), std::string("{x}"));
				}
				CHECK_EQ(World.ForSal("<note " + When + ">y</note><ul><li " + When + ">y</li></ul><note><p " + When + ">y</p></note><columns><column " + When + "><p>y</p></column><column><p " + When + ">y</p></column></columns><table><tr " + When + "><td>y</td></tr></table>"), std::string());
			}
			// What is behind a link to records they have no right to is not said to be empty either, though the link is theirs to see.
			CHECK_EQ(World.ForAll("<p>x<field name=\"vault_id.name\" empty=\"none\"/></p>"), std::string("{xDeep}"));
			World.Change(false, {{"vault_id", FValue()}});
			CHECK_EQ(World.ForSal("<p>x<field name=\"vault_id.name\" empty=\"none\"/></p>"), std::string("{x}"));
			CHECK_EQ(World.ForAll("<p>x<field name=\"vault_id.name\" empty=\"none\"/></p>"), std::string("{xnone}"));
		});
		Run("documents: secrets are not asked about, whoever prints", []
		{
			const FWritingWorld World;
			for (const char* When : {"[('sealed', '!=', 'x')]", "[('sealed', '=', 'word')]", "[('sealed', '=', False)]"})
			{
				const std::string Layout = std::string("<p domain=\"") + When + "\">y</p>" + Lines(std::string("domain=\"") + When + "\"", "<field name=\"name\"/>");
				CHECK_EQ(World.ForSal(Layout), std::string());
				CHECK_EQ(World.ForAll(Layout), std::string());
			}
			AsSystem([&](FEnv& Env)
			{
				// An order by it would be another one.
				const FRecordset Sheet = Env["twriting.sheet"].Browse({World.Sheet});
				Base::Write(Sheet, Env.Vals({{"sealed_count", 7}}));
				Base::Write(Sheet.Related("line_ids")[2], Env.Vals({{"sealed", "a word before"}}));
				Env.Commit();
				CHECK_EQ(Documents::Fill(Sheet, R"(<document labels="1x1" copies="sealed_count"/>)").Copies, 1U);
				CHECK_EQ(Documents::Fill(Sheet, R"(<document labels="1x1" copies="count"/>)").Copies, 1234U);
			});
			for (const char* Attribute : {"default_order", "default_group_by"})
			{
				CHECK_EQ(World.ForAll(Lines(std::string(Attribute) + "=\"sealed\"", "<field name=\"name\"/>")), std::string("What| [one|] [two|] [three|]"));
			}
			CHECK_EQ(World.ForAll(Lines("", R"(<field name="name"/><field name="sealed"/>)")), std::string("What| [one|] [two|] [three|]"));
		});
	}

	void PictureTests()
	{
		Run("documents: a picture field and a stored picture are printed, as large as asked for", []
		{
			const FWritingWorld World;
			const std::string Number = std::to_string(World.Picture);
			// Beside the check: cl 19.44 misreads such a text within one.
			const std::string Pictures = R"(<field name="picture" widget="picture" width="10" height="20" align="middle"/><picture file=")" + Number + R"("/><columns><column><picture file=")" + Number + "\"/></column><column/></columns>";
			CHECK_EQ(World.ForSal(Pictures), std::string("{picture 40x20 28x57 middle }\n{picture 40x20 }\n{picture 40x20 } || "));
			for (const char* Wrong : {R"(width="0")", R"(width="1201")", R"(height="60000")", R"(height="1.5")", R"(width="-3")"})
			{
				CHECK_ERROR("takes a whole number from 1 to 1200", World.ForSal(std::string("<field name=\"picture\" widget=\"picture\" ") + Wrong + "/>"));
			}
			// No address is one, of a file or of a server.
			CHECK_ERROR("takes a whole number from 1", World.ForSal("<picture file=\"https://example.com/a.png\"/>"));
			CHECK_ERROR("takes a whole number from 1", World.ForSal("<picture file=\"0\"/>"));
			CHECK_EQ(World.ForSal(R"(<picture/><picture src="https://example.com/a.png"/><picture file="999999"/><field name="name" widget="picture"/><field name="ware_id" widget="picture"/><field name="ware_id.picture" widget="picture"/><field name="gone" widget="picture"/>)"), std::string());
		});
		Run("documents: a picture is printed only for whoever may see the field of the record it is on", []
		{
			const FWritingWorld World;
			const std::string Layout = R"(<field name="inside_picture" widget="picture"/><field name="inside_ware_id.picture" widget="picture"/><picture file=")" + std::to_string(World.InsidePicture) + "\"/><picture file=\"" + std::to_string(World.PictureOfNone) + "\"/><picture file=\"" + std::to_string(World.KeptBackPicture) + "\"/>";
			CHECK_EQ(World.ForSal(Layout), std::string());
			CHECK_EQ(World.ForAll(Layout), std::string("{picture 8x8 }\n{picture 8x8 }\n{picture 8x8 }")); // but the one that is on no record
		});
		Run("documents: a file of documents holds fifty pictures at the most, those that cannot be printed not counted", []
		{
			const FWritingWorld World;
			AsSystem([&](FEnv& Env)
			{
				Documents::FPictureShelf Shelf;
				const FRecordset Ware = Env["twriting.ware"];
				const auto On = [&](const std::string& Bytes)
				{
					const FValue Picture = FValue::Ref(Base::AddFile(Env, "w", Bytes).Id());
					return Base::Create(Ware, Env.Vals({{"name", "w"}, {"picture", Picture}})).Related("picture");
				};
				const FRecordset Broken = On("no picture");
				CHECK(Shelf.PictureOf(Broken) == nullptr && Shelf.PictureOf(Broken) == nullptr && Shelf.PictureOf(Ware.Env()["ir.attachment"]) == nullptr);
				for (int Count = 0; Count < 51; ++Count)
				{
					CHECK(Shelf.PictureOf(On("no picture either")) == nullptr);
				}
				const FRecordset First = On(FMadeJpeg{}.File());
				for (int Count = 1; Count < 50; ++Count)
				{
					CHECK(Shelf.PictureOf(On(FMadeJpeg{}.File())) != nullptr);
				}
				CHECK(Shelf.PictureOf(First) != nullptr && Shelf.PictureOf(First) == Shelf.PictureOf(First));
				CHECK_ERROR("at most 50 different pictures", (void)Shelf.PictureOf(On(FMadeJpeg{}.File())));
				CHECK(Shelf.PictureOf(On("nor this")) == nullptr && Shelf.PictureOf(First) != nullptr);
			});
		});
		Run("documents: a picture of 4 MB is printed, and none that is a byte larger", []
		{
			const FWritingWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto IsPrinted = [&](size_t Size)
				{
					FMadeJpeg Made;
					for (int Count = 0; Count < 64; ++Count) // words of whoever made it, which no program draws
					{
						Made.Before += JpegPart(0xFFFE, std::string(65000, 'w'));
					}
					const size_t Others = Made.File().size() + 4;
					Made.Before += JpegPart(0xFFFE, std::string(Size, 'w').substr(Others));
					const std::string Bytes = Made.File();
					CHECK_EQ(Bytes.size(), Size);
					Documents::FPictureShelf Shelf;
					const FValue Picture = FValue::Ref(Base::AddFile(Env, "w", Bytes).Id());
					return Shelf.PictureOf(Base::Create(Env["twriting.ware"], Env.Vals({{"name", "w"}, {"picture", Picture}})).Related("picture")) != nullptr;
				};
				constexpr size_t Largest = size_t{4} * 1024 * 1024;
				CHECK(IsPrinted(Largest));
				CHECK(!IsPrinted(Largest + 1));
			});
		});
		Run("documents: a square code holds what its field says, for whoever may see it", []
		{
			const FWritingWorld World;
			CHECK_EQ(World.ForSal(R"(<field name="name" widget="qrcode"/><field name="name" widget="qrcode" width="10" align="right"/><field name="note" widget="qrcode"/>)"), std::string("{square 71x0 S1}\n{square 28x0 right S1}"));
			CHECK_ERROR("takes a whole number from 10 to 100", World.ForSal(R"(<field name="name" widget="qrcode" width="9"/>)"));
			CHECK_EQ(World.ForSal(R"(<field name="inside" widget="qrcode" empty="x"/><field name="ware_id.cost" widget="qrcode"/><field name="inside_ware_id.name" widget="qrcode"/>)"), std::string());
		});
	}

	void TableTests()
	{
		Run("documents: a table holds the lines that meet its condition, in the order it asks for", []
		{
			const FWritingWorld World;
			const std::string Name = "<field name=\"name\"/>";
			CHECK_EQ(World.ForSal(Lines("", Name)), std::string("What| [one|] [two|] [three|]"));
			CHECK_EQ(World.ForSal(Lines("default_order=\"amount desc\"", Name)), std::string("What| [two|] [one|] [three|]"));
			CHECK_EQ(World.ForSal(Lines("default_order=\"kind, amount\"", Name)), std::string("What| [three|] [one|] [two|]"));
			CHECK_EQ(World.ForSal(Lines("domain=\"[('amount', '&gt;', 1)]\"", Name)), std::string("What| [one|] [two|]"));
			CHECK_EQ(World.ForSal(Lines("domain=\"[('ware_id.name', '=', 'Boat')]\"", Name)), std::string("What| [two|]"));
			CHECK_EQ(World.ForSal(Lines("domain=\"[('amount', '&gt;', 100)]\"", Name)), std::string());
			CHECK_ERROR("at most 3 fields", World.ForSal(Lines("default_order=\"name, kind, amount, id\"", Name)));
			CHECK_ERROR("is not understood", World.ForSal(Lines("default_order=\"name sideways\"", Name)));
			CHECK_ERROR("is a list of conditions", World.ForSal(Lines("domain=\"[('name', 'like', 'x')]\"", Name)));
			for (const char* Several : {"['x', 'y']", "('x', 'y')", "[]", "{'x': 'y'}"})
			{
				CHECK_ERROR("is a list of conditions", World.ForSal(Lines(std::string("domain=\"[('kind', '=', ") + Several + ")]\"", Name)));
			}
			for (const char* None : {"False", "None"})
			{
				CHECK_EQ(World.ForSal(Lines(std::string("domain=\"[('kind', '=', ") + None + ")]\"", Name)), std::string());
				CHECK_EQ(World.ForSal(Lines(std::string("domain=\"[('kind', '!=', ") + None + ")]\"", Name)), std::string("What| [one|] [two|] [three|]"));
			}
		});
		Run("documents: a sum of nothing is not written, and one of hundredths is no amount of money", []
		{
			const FWritingWorld World;
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="name"/><field name="amount" widget="percentage" sum="Total"/>)")), std::string("What|Amount| [one|1,010%|] [two|2,020%|] [three|70%|] <Total|3,100%|>"));
			World.Change(true, {{"amount", FValue()}});
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="name"/><field name="amount" sum="Total"/><field name="weight" sum="Total"/>)")), std::string("What|Amount|Weight| [one||1.01|] [two||2.02|] [three||0.07|] <Total||3.10|>"));
			World.Change(true, {{"amount", 0.0}});
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="name"/><field name="amount" sum="Total"/>)")), std::string("What|Amount| [one|$0.00|] [two|$0.00|] [three|$0.00|] <Total|$0.00|>"));
		});
		Run("documents: a column with nothing but what stands for nothing is left out, and one whose numbers are all 0", []
		{
			const FWritingWorld World;
			const std::string Kinds = R"(<field name="name"/><field name="kind" hide_empty="1" empty="-"/>)";
			const std::string Weights = R"(<field name="name"/><field name="ware_id.weight" string="Of one" hide_empty="1"/>)";
			CHECK_EQ(World.ForSal(Lines("", Weights)), std::string("What|Of one| [one||] [two|2.5|] [three||]"));
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rows = Env["twriting.sheet"].Browse({World.Sheet}).Related("line_ids");
				Base::Write(Rows[0], Env.Vals({{"kind", FValue()}}));
				Base::Write(Rows[0].Related("ware_id"), Env.Vals({{"weight", 0.0}}));
				Env.Commit();
			});
			CHECK_EQ(World.ForSal(Lines("", Kinds)), std::string("What|Kind| [one|-|] [two|y|] [three|x|]"));
			CHECK_EQ(World.ForSal(Lines("", Weights)), std::string("What|Of one| [one||] [two|2.5|] [three||]"));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["twriting.sheet"].Browse({World.Sheet}).Related("ware_id"), Env.Vals({{"weight", 0.0}}));
				Env.Commit();
			});
			World.Change(true, {{"kind", FValue()}});
			CHECK_EQ(World.ForSal(Lines("", Kinds)), std::string("What| [one|] [two|] [three|]"));
			CHECK_EQ(World.ForSal(Lines("", Weights)), std::string("What| [one|] [two|] [three|]"));
		});
		Run("documents: columns have widths, and sums below them that are exact", []
		{
			const FWritingWorld World;
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="name" width="60"/><field name="amount" sum="Total"/><field name="weight" sum="Total"/>)")), std::string("What(60)|Amount|Weight| [one|$10.10|1.01|] [two|$20.20|2.02|] [three|$0.70|0.07|] <Total|$31.00|3.10|>"));
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="tiny" sum="All"/><field name="name" sum="never"/>)")), std::string("Tiny|What| [0.1|one|] [0.1|two|] [0.1|three|] <All 0.3||>"));
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="name"/><field name="amount" sum="A"/><field name="weight" sum="W" digits="3"/>)")), std::string("What|Amount|Weight| [one|$10.10|1.010|] [two|$20.20|2.020|] [three|$0.70|0.070|] <A|$31.00|W 3.100|>"));
			// Several currencies have no sum; what they may not see is in none.
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="name"/><field name="ware_id.list_price" sum="Total"/>)")), std::string("What|List price| [one|$5.00|] [two|€1,234.50|] [three||] <Total||>"));
			CHECK_EQ(World.ForSal(Lines("domain=\"[('kind', '=', 'x')]\"", R"(<field name="name"/><field name="ware_id.list_price" sum="Total"/>)")), std::string("What|List price| [one|$5.00|] [three||] <Total|$5.00|>"));
			CHECK_EQ(World.ForAll(Lines("domain=\"[('kind', '=', 'x')]\"", R"(<field name="name"/><field name="ware_id.list_price" sum="Total"/>)")), std::string("What|List price| [one|$5.00|] [three|$777.00|] <Total|$782.00|>"));
			CHECK_ERROR("takes a whole number from 1 to 100", World.ForSal(Lines("", "<field name=\"name\" width=\"101\"/>")));
			CHECK_ERROR("takes a whole number from 1 to 100", World.ForSal(Lines("", "<field name=\"name\" width=\"0\"/>")));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["twriting.sheet"].Browse({World.Sheet}).Related("line_ids")[1], Env.Vals({{"currency_id", FValue::Ref(Env.Ref("base.EUR").Id())}}));
				Env.Commit();
			});
			// Said to be money, amounts are in the currency of the document, as before; what is kept in several is not added up.
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="name"/><field name="amount" widget="monetary" sum="Total"/>)")), std::string("What|Amount| [one|$10.10|] [two|$20.20|] [three|$0.70|] <Total||>"));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["twriting.sheet"].Browse({World.Sheet}).Related("line_ids"), Env.Vals({{"kind", FValue()}, {"amount", 0.0}, {"weight", 1e13}}));
				Env.Commit();
			});
			// The words of a sum are in the first column that is there, and no sum is left of a column that is not.
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="kind" hide_empty="1"/><field name="name"/><field name="tiny" sum="T"/>)")), std::string("What|Tiny| [one|0.1|] [two|0.1|] [three|0.1|] <T|0.3|>"));
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="name"/><field name="amount" sum="T" hide_empty="1"/>)")), std::string("What| [one|] [two|] [three|]"));
			CHECK_ERROR("at most 100 columns", World.ForSal(Lines("", Often("<field name=\"name\"/>", 101))));
			CHECK(!World.ForSal(Lines("", Often("<field name=\"name\"/>", 100))).empty());
			// A column that is left out takes its sum with it, and one too large to add up has none.
			CHECK_EQ(World.ForSal(Lines("", R"(<field name="name"/><field name="amount" sum="T" hide_empty="1"/><field name="weight" sum="T"/>)")), std::string("What|Weight| [one|10,000,000,000,000.00|] [two|10,000,000,000,000.00|] [three|10,000,000,000,000.00|] <T||>"));
		});
		Run("documents: lines stand in groups, in the order those come first, with sums of their own", []
		{
			const FWritingWorld World;
			CHECK_EQ(World.ForSal(Lines("default_group_by=\"kind\"", "<field name=\"name\"/>")), std::string("What| <Kind: x> [one|] [three|] <Kind: y> [two|]"));
			CHECK_EQ(World.ForSal(Lines("default_group_by=\"kind\" default_order=\"amount desc\"", R"(<field name="name"/><field name="amount" sum="Sum"/>)")), std::string("What|Amount| <Kind: y> [two|$20.20|] <Sum|$20.20|> <Kind: x> [one|$10.10|] [three|$0.70|] <Sum|$10.80|> <Sum|$31.00|>"));
			// Along a link, too; each group's sum is said in its own currency, and that of them all not at all.
			CHECK_EQ(World.ForSal(Lines("default_group_by=\"ware_id.name\"", "<field name=\"name\"/>")), std::string("What| <Name: Oar> [one|] <Name: Boat> [two|] <Name: \xE2\x80\x93> [three|]"));
			CHECK_EQ(World.ForSal(Lines("default_group_by=\"kind\"", R"(<field name="name"/><field name="ware_id.list_price" sum="Sum"/>)")), std::string("What|List price| <Kind: x> [one|$5.00|] [three||] <Sum|$5.00|> <Kind: y> [two|€1,234.50|] <Sum|€1,234.50|> <Sum||>"));
			// Two that are called the same are two.
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Sheet = Env["twriting.sheet"].Browse({World.Sheet});
				Base::Write(Sheet.Related("line_ids")[0].Related("ware_id"), Env.Vals({{"name", "Boat"}}));
				Base::Write(Sheet.Related("line_ids")[2], Env.Vals({{"ware_id", FValue()}}));
				Env.Commit();
			});
			CHECK_EQ(World.ForSal(Lines("default_group_by=\"ware_id\"", "<field name=\"name\"/>")), std::string("What| <Ware: Boat> [one|] <Ware: Boat> [two|] <Ware: \xE2\x80\x93> [three|]"));
		});
		Run("documents: a table shows nobody what they may not see, by its columns, sums, order, groups or conditions", []
		{
			const FWritingWorld World;
			const std::string Name = "<field name=\"name\"/>";
			const std::string Plain = "What| [one|] [two|] [three|]";
			for (const std::string& Hidden : FStrings{"inside", "cost", "ware_id.cost", "", "gone"})
			{
				CHECK_EQ(World.ForSal(Lines(std::string("default_order=\"") + Hidden + (Hidden.empty() ? "" : " desc") + "\"", Name)), Plain);
				CHECK_EQ(World.ForSal(Lines(std::string("default_group_by=\"") + Hidden + "\"", Name)), Plain);
			}
			CHECK_EQ(World.ForSal(Lines("default_group_by=\"vault_id.name\"", Name + "<field name=\"vault_id.weight\" sum=\"Total\"/>")), Plain);
			CHECK(World.ForAll(Lines("default_order=\"inside\"", Name)) != Plain && World.ForAll(Lines("default_group_by=\"inside\"", Name)) != Plain);
			for (const char* Hidden : {"inside", "ware_id.cost", "vault_id.name", ""})
			{
				CHECK_EQ(World.ForSal(Lines(std::string("domain=\"[('") + Hidden + "', '!=', 'x')]\"", Name)), std::string());
			}
			// One step away its name is not said either, nor is it added up.
			CHECK_EQ(World.ForSal(Lines("", Name + "<field name=\"ware_id.cost\" sum=\"Total\"/>")), Plain);
			CHECK_EQ(World.ForAll(Lines("", Name + "<field name=\"ware_id.cost\" sum=\"Total\" digits=\"1\" string=\"Cost\"/>")).substr(0, 10), std::string("What|Cost|"));
			CHECK_EQ(World.ForSal(Lines("", Name + "<field name=\"cost\" sum=\"Total\"/>")), std::string("What|Cost| [one||] [two||] [three||]"));
		});
		Run("documents: a table of the layout's own has as many cells in each row, and bounds", []
		{
			const FWritingWorld World;
			CHECK_EQ(World.ForSal(R"(<table><col width="30"/><col/><col width="5"/><tr><th>a</th><td align="right" color="#ff0000" ground="#00ff00"><b>b</b></td></tr><tr><td><field name="name"/></td></tr><tr domain="[('count', '=', 0)]"><td>no</td></tr><tr><td domain="[('count', '=', 0)]">no</td><td>c</td></tr><p>never</p></table>)"), std::string("(!a|right #ff0000 on 00ff00 [b b]|)(S1||)(|c|)"));
			AsSystem([&](FEnv& Env)
			{
				const FDocument Filled = Documents::Fill(Env["twriting.sheet"].Browse({World.Sheet}), R"(<document><table><col width="30"/><tr><td>a</td><td>b</td></tr></table></document>)");
				CHECK(Filled.Parts.at(0).Grid.Shares.size() == 2 && IsSame(Filled.Parts.at(0).Grid.Shares.at(0), 30.0) && IsSame(Filled.Parts.at(0).Grid.Shares.at(1), 0.0));
			});
			CHECK_EQ(World.ForSal("<table/><table><tr/></table><table><col/></table>"), std::string());
			// A row whose cells are all for roles they do not hold is gone with them; one with nothing in its cells keeps its place.
			CHECK_EQ(World.ForSal("<table><tr><td>a</td></tr><tr/><tr><td/></tr><tr>words</tr><tr><td>b</td></tr></table>"), std::string("(a|)(|)(b|)"));
			CHECK(!World.ForSal("<table><tr>" + Often("<td>x</td>", 12) + "</tr></table>").empty() && !World.ForSal("<table>" + Often("<tr><td>x</td></tr>", 500) + "</table>").empty());
			// A number goes to the next line whole, and marks say where it has no room at all; 36 points hold seven letters.
			const std::string Amount = R"(<field name="amount" widget="monetary"/>)";
			const std::string Whole = World.DrawnForSal("<table><col width=\"12\"/><col/><tr><td>much" + Amount + "</td><td>x</td></tr></table>");
			CHECK(CountOf(Whole, "\"much\"") == 1 && CountOf(Whole, "\"$12.50\"") == 1 && !HasPart(Whole, "#\""));
			const std::string Marked = World.DrawnForSal("<table><col width=\"8\"/><col/><tr><td>a " + Amount + "</td><td><field name=\"note\" empty=\"none at all\"/></td></tr></table>");
			CHECK(CountOf(Marked, "\"a\"") == 1 && CountOf(Marked, "\"###\"") == 1 && !HasPart(Marked, "$") && HasPart(Marked, "\"none at all\""));
			CHECK_ERROR("at most 12 columns", World.ForSal("<table><tr>" + Often("<td/>", 13) + "</tr></table>"));
			CHECK_ERROR("at most 500 rows", World.ForSal("<table>" + Often("<tr><td/></tr>", 501) + "</table>"));
			CHECK_ERROR("takes a whole number from 1 to 100", World.ForSal("<table><col width=\"0\"/><tr><td>x</td></tr></table>"));
		});
	}

	void SheetTests()
	{
		Run("documents: a layout says how large its paper is, which way it lies, its margins, and whether the company is on it", []
		{
			const FWritingWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env.Ref("base.main_company"), Env.Vals({{"paper_format", "a4"}}));
				const auto Printed = [&](const std::string& Attributes)
				{
					const st_id Layout = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "t"}, {"model", "twriting.sheet"}, {"type", "document"}, {"arch", Env.Hold("<document string=\"T\" " + Attributes + "><p>x<b>y</b></p><picture file=\"" + std::to_string(World.Picture) + "\"/></document>")}})).Id();
					const std::string Pdf = Documents::Print(Env["twriting.sheet"].Browse({World.Sheet}), Layout).Bytes;
					const size_t At = Pdf.find("/MediaBox [ 0 0 ");
					return Pdf.substr(At + 16, Pdf.find(']', At) - At - 17);
				};
				const auto Whole = [&](const std::string& Attributes)
				{
					const std::string Said = Printed(Attributes);
					return std::to_string(std::lround(std::stod(Said))) + "x" + std::to_string(std::lround(std::stod(Said.substr(Said.find(' ')))));
				};
				CHECK_EQ(Whole(""), std::string("595x842"));
				CHECK_EQ(Whole("orientation=\"landscape\""), std::string("842x595"));
				CHECK_EQ(Whole("orientation=\"portrait\""), std::string("595x842"));
				CHECK_EQ(Whole("paper=\"100x50\""), std::string("283x142"));
				CHECK_EQ(Whole("paper=\"100x50\" orientation=\"portrait\""), std::string("142x283"));
				CHECK_EQ(Whole("paper=\"50x1200\" orientation=\"landscape\" margins=\"100x100\" bare=\"1\""), std::string("3402x142"));
				for (const char* Wrong : {"paper=\"49x50\"", "paper=\"50x1201\"", "paper=\"a4\"", "orientation=\"sideways\"", "margins=\"101x0\"", "margins=\"-1x0\"", "margins=\"10\""})
				{
					CHECK_ERROR("of a document takes", Printed(Wrong));
				}
				const auto Sheet = [&](const std::string& Attributes)
				{ return Documents::Fill(Env["twriting.sheet"].Browse({World.Sheet}), "<document " + Attributes + "/>").Sheet; };
				CHECK(!Sheet("").Paper && !Sheet("").Margins && !Sheet("").bWide && !Sheet("").bBare && Sheet("bare=\"1\"").bBare);
				const std::pair<double, double> Margins = MustBeThere(Sheet("margins=\"0x100\"").Margins);
				CHECK(IsSame(Margins.first, 0.0) && IsSame(Margins.second, 100.0));
				CHECK(!Sheet(R"(labels="1x1" paper="57x32")").Paper); // read with how it is divided
				const FDocument Titled = Documents::Fill(Env["twriting.sheet"].Browse({World.Sheet}), R"(<document><title string="T"><field name="name"/><field name="count" domain="[('count', '=', 0)]"/></title></document>)");
				CHECK_EQ(Titled.Title, std::string("T S1"));
			});
		});
		Run("documents: the language of a paper tells nobody what they may not see", []
		{
			const FWritingWorld World;
			st_id Hidden = 0;
			st_id Seen = 0;
			AsSystem([&](FEnv& Env)
			{
				const auto Layout = [&](const char* Path)
				{ return Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "t"}, {"model", "twriting.sheet"}, {"type", "document"}, {"arch", Env.Hold(std::string("<document lang=\"") + Path + R"("><title><field name="day" widget="date" format="long"/></title></document>)")}})).Id(); };
				Hidden = Layout("inside");
				Seen = Layout("note");
				Base::Write(Env["twriting.sheet"].Browse({World.Sheet}), Env.Vals({{"inside", "de"}, {"note", "de"}}));
				Env.Commit();
				CHECK_EQ(Documents::Print(Env["twriting.sheet"].Browse({World.Sheet}), Hidden).Name, std::string("31. Dezember 2026.pdf"));
			});
			const auto Handle = Host::NewEnvAs(World.Sal);
			const FEnv Env(Handle.get());
			CHECK_EQ(Documents::Print(Env["twriting.sheet"].Browse({World.Sheet}), Hidden).Name, std::string("December 31, 2026.pdf"));
			CHECK_EQ(Documents::Print(Env["twriting.sheet"].Browse({World.Sheet}), Seen).Name, std::string("31. Dezember 2026.pdf"));
		});
	}

	void WritingTestsEach()
	{
		ValueTests();
		WordsTests();
		PictureTests();
		TableTests();
		SheetTests();
	}
} // namespace

extern const FArea DocumentsWritingTests;
constinit const FArea DocumentsWritingTests("documents", {&AppTwriting}, WritingTestsEach);
