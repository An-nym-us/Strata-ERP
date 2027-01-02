// Studio: arranging printed documents. What each change does to the paper a salesperson prints, that what is typed stays words,
// what is refused because it would not be printed, the conditions of a part, and documents made here from first to last.
#include "StudioWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "worlds/EveryWorld.h"
#include "worlds/LoginWorld.h"

#include <documents/Document.h>
#include <documents/Print.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StudioTests;

namespace
{
	// ---- changes of paper, as the editor writes them ----

	FJsonDoc InDocument()
	{
		return ElementAt("document");
	}
	FJsonDoc NewWords(const std::string& Text, const char* Where = "inside", const FJsonDoc& At = InDocument())
	{
		FJsonDoc Out = AddTo("p", "studio_words", Where, At);
		Out["new"]["text"] = Text;
		return Out;
	}
	FJsonDoc NewTable(const FStrings& Columns, const char* Where = "inside", const FJsonDoc& At = InDocument())
	{
		FJsonDoc Out = AddTo("field", "line_ids", Where, At);
		Out["new"]["columns"] = Columns;
		return Out;
	}
	FJsonDoc NewGroup(const char* Kind, const std::string& Name = "studio_group", const char* Where = "inside", const FJsonDoc& At = InDocument())
	{
		FJsonDoc Out = AddTo("group", Name, Where, At);
		Out["new"]["kind"] = Kind;
		return Out;
	}
	FJsonDoc Say(const FJsonDoc& What, const std::string& Text, const FJsonDoc& Rules = FJsonDoc::array())
	{
		return FJsonDoc{{"do", "say"}, {"what", What}, {"text", Text}, {"rules", Rules}};
	}
	FJsonDoc When(const FJsonDoc& What, const FJsonDoc& Rules)
	{
		return FJsonDoc{{"do", "when"}, {"what", What}, {"rules", Rules}};
	}
	FJsonDoc Rule(const char* Field, const char* Way, const FJsonDoc& Value)
	{
		return FJsonDoc::array({FJsonDoc::array({Field, Way, Value})});
	}
	FJsonDoc TakenOff(const FJsonDoc& What)
	{
		return FJsonDoc{{"do", "remove"}, {"what", What}};
	}

	// ---- paper, as it is read ----

	std::string Joined(const std::vector<std::string>& Cells)
	{
		std::string Out;
		for (const std::string& Cell : Cells)
		{
			Out += (Out.empty() ? "" : " | ") + Cell;
		}
		return Out + "\n";
	}

	// A paragraph, a heading ("##Terms") or a point of a list, what is bold in it between stars.
	std::string WrittenAs(const Documents::FBlock& Block)
	{
		std::string Out = std::string(Block.Heading, '#') + Block.Mark;
		for (const Documents::FRun& Run : Block.Words.Runs)
		{
			Out += Run.bBold ? "*" + Run.Text + "*" : Run.Text;
		}
		return Out + "\n";
	}

	// A filled document line by line, each ending with a line feed: what is in none of them is not printed.
	std::string LinesOf(const Documents::FDocument& Filled)
	{
		std::string Out = Filled.Title + "\n";
		for (const std::string& Line : Filled.Addressee)
		{
			Out += "to " + Line + "\n";
		}
		for (const Documents::FPart& Part : Filled.Parts)
		{
			if (!Part.Text.empty())
			{
				Out += (Part.Heading.empty() ? "" : Part.Heading + ": ") + Part.Text + "\n";
			}
			for (const Documents::FFact& Fact : Part.Facts)
			{
				Out += (Part.Kind == Documents::FPart::EKind::Totals ? "sum " : "") + Fact.Label + ": " + Fact.Value + "\n";
			}
			std::vector<std::string> Heads;
			for (const Documents::FColumn& Column : Part.Columns)
			{
				Heads.push_back(Column.Label);
			}
			Out += Heads.empty() ? "" : Joined(Heads);
			for (const std::vector<std::string>& Row : Part.Rows)
			{
				Out += Joined(Row);
			}
			for (const Documents::FBlocks& Blocks : Part.Beside)
			{
				for (const Documents::FBlock& Block : Blocks)
				{
					Out += WrittenAs(Block);
				}
			}
		}
		return Out;
	}

	// A company whose orders are printed. `Paper`: the sale app's document. Sal's order has a line, five more to pay, and terms.
	struct FPaperWorld : FStudioWorld
	{
		st_id Paper = 0;

		explicit FPaperWorld(const FStrings& Apps = {"sale", "studio"}) noexcept(false)
			: FStudioWorld(Apps), Paper(ViewCalled("sale.document_order"))
		{
			ChangeOrder({{"note", "Net 30 days"}, {"amount", 5.0}});
		}
		FPaperWorld(const FPaperWorld&) = delete;
		FPaperWorld& operator=(const FPaperWorld&) = delete;
		FPaperWorld(FPaperWorld&&) = delete;
		FPaperWorld& operator=(FPaperWorld&&) = delete;
		~FPaperWorld() = default;
		void ChangeOrder(std::initializer_list<std::pair<const char*, FValue>> Values) const
		{
			AsSystem([&](FEnv& Env)
			{
				for (const auto& [Name, Value] : Values)
				{
					Base::Write(Env["sale.order"].Browse({Own}), Env.Vals({{Name, Value}}));
				}
				Env.Commit();
			});
		}
		// A document of orders as an app ships it, or, `Changing` another, a view that changes that one.
		static st_id Shipped(const std::string& Arch, st_id Changing = 0)
		{
			st_id Made = 0;
			AsSystem([&](FEnv& Env)
			{
				Made = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "an app's"}, {"model", "sale.order"}, {"type", "document"}, {"inherit_id", (Changing != 0) ? FValue::Ref(Changing) : FValue()}, {"arch_db", Arch}})).Id();
				Env.Commit();
			});
			return Made;
		}
		// Sal's order on a document, as this user gets it.
		[[nodiscard]] std::string Printed(st_id View, st_id User = 0) const
		{
			const Host::FEnvPtr Handle = Host::NewEnvAs((User != 0) ? User : Sal);
			const FEnv Env(Handle.get());
			const FRecordset Order = Env["sale.order"].Browse({Own});
			return LinesOf(Documents::Fill(Order, std::string(Base::GetView(Order, View, "document").Get("arch").AsStr())));
		}
		// Sal's order on a document of the app's that is empty but for these changes.
		[[nodiscard]] std::string PrintedWith(const FJsonDoc& Changes, const std::string& Inside = "") const
		{
			const st_id View = Shipped("<document string=\"Slip\">" + Inside + "</document>");
			CHECK_EQ(Publish(Admin, Changes, 0, "", View), 1);
			return Printed(View);
		}
		// Why these changes of a document are neither kept nor shown, "" where they are.
		[[nodiscard]] std::string Refusal(const FJsonDoc& Changes, st_id View = 0) const
		{
			const st_id Arranged = (View != 0) ? View : Paper;
			const FJsonDoc Asked = FJsonDoc::array({Arranged, Changes.dump()});
			const FRemote Kept = Keep(Admin, Changes.dump(), 0, Arranged);
			CHECK_EQ(Kept.Status, Ask(Admin, "look", Asked).Status);
			if (Kept.Status == 422)
			{
				return Kept.Error();
			}
			return (Kept.Status == 200) ? std::string() : "answered " + std::to_string(Kept.Status);
		}
		// The documents Studio names, "Quotation / Order, Note (own, unpublished)".
		[[nodiscard]] std::string Listed(const Server::FHeaders& Who, const char* Model = "sale.order") const
		{
			const FRemote Got = Ask(Who, "printed_documents", FJsonDoc::array({Model}));
			CHECK_EQ(Got.Error(), std::string());
			std::string Out;
			for (const FJsonDoc& One : FJsonDoc::parse(Got.Body["result"].get<std::string>()))
			{
				Out += (Out.empty() ? "" : ", ") + One["name"].get<std::string>() + (One["own"] == true ? " (own" : " (app") + (One["published"] == true ? ")" : ", unpublished)");
			}
			return Out;
		}
		// The documents the Print menu offers, by their names.
		static std::string Offered(const Server::FHeaders& Who, const char* Model = "sale.order")
		{
			const FRemote Got = On(Who, Model, "get_views");
			CHECK_EQ(Got.Error(), std::string());
			std::string Out;
			for (const FJsonDoc& One : Got.Body["documents"])
			{
				Out += (Out.empty() ? "" : ", ") + One["name"].get<std::string>();
			}
			return Out;
		}
		// `Sheet`: the labels of a new sheet, as the window asks for them, "" for a letter.
		FRemote Make(const std::string& Name, const char* Model = "sale.order", const std::string& Sheet = "") const
		{
			return Ask(Admin, "make_printed_document", FJsonDoc::array({Model, Name, Sheet}));
		}
		[[nodiscard]] st_id Made(const std::string& Name) const
		{
			const FRemote Got = Make(Name);
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? Got.Body["result"].get<st_id>() : 0;
		}
		[[nodiscard]] st_id Copied(st_id View, const std::string& Name) const
		{
			const FRemote Got = Ask(Admin, "copy_printed_document", FJsonDoc::array({View, Name}));
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? Got.Body["result"].get<st_id>() : 0;
		}
		// The XML a view has of its own.
		static std::string ArchOf(st_id View)
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{ Out = std::string(Env["ir.ui.view"].Browse({View}).Get("arch_db").AsStr()); });
			return Out;
		}
	};

	constexpr const char* NoChange = "This is no change Studio can make.";
	constexpr const char* Unprinted = "A part stands where it would not be printed.";

	void ArrangingTests()
	{
		Run("studio paper: a shipped document is printed as arranged once that is published, and as before when all is put back", []
		{
			const FPaperWorld World;
			const std::string Before = World.Printed(World.Paper);
			CHECK(Before.starts_with("Quotation O-own\nto Customer\nDate: ") && Has(Before, "\nSalesperson: sal\n") && Has(Before, "\nDescription | Quantity | Unit | Unit Price | Subtotal\nline | ") && Has(Before, "\nTerms and conditions: Net 30 days\n"));
			const FJsonDoc Changes = FJsonDoc::array({SetAttribute(ElementAt("title"), "string", "Offer"),
			                                          TakenOff(FieldAt("user_id")),
			                                          MoveTo(FieldAt("note"), "before", FieldAt("line_ids")),
			                                          SetAttribute(FieldAt("note"), "nolabel", "1"),
			                                          SetAttribute(FieldAt("price"), "string", "Each"),
			                                          MoveTo(FieldAt("price"), "before", ElementAt("field", "name", 4)),
			                                          AddTo("field", "order_id", "after", FieldAt("price")),
			                                          SetAttribute(FieldAt("order_id"), "string", "Of"),
			                                          NewWords("Thank you.")});
			CHECK_EQ(World.Keep(World.Admin, Changes.dump(), 0, World.Paper).Error(), std::string());
			CHECK_EQ(World.Printed(World.Paper), Before); // a draft is on nobody's paper
			CHECK_EQ(World.PublishDraft(World.Admin, 0, "", World.Paper).Body["result"], 1);
			const std::string After = World.Printed(World.Paper);
			CHECK(After.starts_with("Offer O-own\nto Customer\nDate: ") && After.ends_with("\nThank you.\n"));
			CHECK(Has(After, "\nNet 30 days\nEach | Of | Description | Quantity | Unit | Subtotal\n") && Has(After, " | O-own | line | "));
			CHECK(!Has(After, "Salesperson") && !Has(After, "Terms and conditions"));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 1, "", World.Paper), 2);
			CHECK_EQ(World.Printed(World.Paper), Before);
		});

		Run("studio paper: a fact, facts, totals, a table and words are printed where they are put", []
		{
			const FPaperWorld World;
			const FJsonDoc Facts = ElementAt("group", "studio_facts");
			const FJsonDoc Totals = ElementAt("group", "studio_totals");
			const FJsonDoc Parts = FJsonDoc::array({NewGroup("totals", "studio_totals"), NewGroup("facts", "studio_facts", "before", Totals), AddTo("field", "state", "inside", Facts), SetAttribute(FieldAt("state"), "string", "Now"),
			                                        AddTo("field", "amount", "inside", Totals), NewWords("Between", "after", Facts), NewTable({"name", "order_id"}, "before", Totals), SetAttribute(FieldAt("order_id"), "string", "Of"),
			                                        AddTo("field", "note", "inside", InDocument())});
			CHECK_EQ(World.PrintedWith(Parts), std::string("Slip\nNow: Quotation\nBetween\nDescription | Of\nline | O-own\nsum Extra Amount: 5\nTerms and conditions: Net 30 days\n"));
		});

		Run("studio paper: an amount is written as money and a moment as a day, where the person says so", []
		{
			const FPaperWorld World;
			const std::string Inside = R"(<group><field name="amount"/><field name="date_order"/></group>)";
			const auto DayOf = [](const std::string& Printed)
			{ return Printed.substr(Printed.find("Order Date: ")); };
			const std::string Plain = World.PrintedWith(FJsonDoc::array(), Inside);
			const std::string Written = World.PrintedWith(FJsonDoc::array({SetAttribute(FieldAt("amount"), "widget", "monetary"), SetAttribute(FieldAt("date_order"), "widget", "date")}), Inside);
			CHECK(Has(Plain, "\nExtra Amount: 5\nOrder Date: "));
			CHECK(Has(Written, "5.00") && Has(Written, "\nOrder Date: "));
			CHECK(DayOf(Plain).size() > DayOf(Written).size()); // the time of the day is gone
		});

		Run("studio paper: a document is written to the contact that is chosen, or to nobody", []
		{
			const FPaperWorld World;
			const auto To = [](const std::string& Field)
			{ return FJsonDoc::array({SetAttribute(InDocument(), "address", Field)}); };
			CHECK_EQ(World.PrintedWith(To("partner_id")), std::string("Slip\nto Customer\n"));
			CHECK_EQ(World.Publish(World.Admin, To(""), 0, "", World.Paper), 1);
			CHECK(!Has(World.Printed(World.Paper), "to Customer"));
			// Somebody who is no contact has no address, and neither has a text.
			for (const char* Nobody : {"user_id", "company_id", "name", "line_ids"})
			{
				CHECK(Has(World.Refusal(To(Nobody)), "names no link of 'sale.order' to a contact"));
			}
			CHECK_EQ(World.Refusal(To("partner_id\"")), std::string(NoChange));
		});
	}

	void WordsTests()
	{
		Run("studio paper: what a person types is printed as it was typed, and never becomes a part", []
		{
			const FPaperWorld World;
			const st_id View = FPaperWorld::Shipped("<document string=\"Slip\"><p>Shipped</p></document>");
			int64_t Version = 0;
			for (const std::string Text : {"<b>5 & 6</b>", "\"so\" and 'so'", "]]>", "$0", "<!-- unseen -->", "&amp; &lt;", R"("/><field name="note"/>)", "</p><field name=\"note\"/>", "<?php x ?>", "{{ note }}", "\xC3\xA9\xE2\x82\xAC"})
			{
				const FJsonDoc Changes = FJsonDoc::array({Say(ElementAt("p"), Text), NewWords(Text), SetAttribute(InDocument(), "string", Text)});
				Version = World.Publish(World.Admin, Changes, Version, "", View);
				const std::string Space = Text == "$0" ? " " : ""; // which nobody sees: alone it is a sign of the engine's
				CHECK_EQ(World.Printed(View), Text + "\n" + Text + Space + "\n" + Text + Space + "\n");
			}
		});

		Run("studio paper: a paragraph has five thousand characters at the most, and one that can be seen", []
		{
			const FPaperWorld World;
			std::string Longest; // of letters that take two bytes each: characters are counted
			for (int Letter = 0; Letter < 5000; ++Letter)
			{
				Longest += "\xC3\xA9";
			}
			const st_id View = FPaperWorld::Shipped("<document><p>Shipped</p></document>");
			CHECK_EQ(World.Refusal(FJsonDoc::array({NewWords(Longest), Say(ElementAt("p"), Longest)}), View), std::string());
			for (const std::string& Text : {Longest + "x", std::string(), std::string("  "), std::string("\n\t"), std::string("\xC2\xA0\r\n\xE2\x80\xA8")})
			{
				CHECK_EQ(World.Refusal(FJsonDoc::array({NewWords(Text)}), View), std::string(NoChange));
				CHECK_EQ(World.Refusal(FJsonDoc::array({Say(ElementAt("p"), Text)}), View), std::string(NoChange));
			}
		});

		Run("studio paper: other words are printed when and for whom the first were", []
		{
			const FPaperWorld World;
			const st_id View = FPaperWorld::Shipped(R"(<document string="Slip"><p name="thanks" domain="[('state', '=', 'sale')]">Thank you</p><p groups="base.group_system">Inside</p></document>)");
			const FJsonDoc Sold = Rule("state", "=", "sale");
			const FJsonDoc Changes = FJsonDoc::array({Say(ElementAt("p", "thanks"), "Many thanks", Sold), Say(ElementAt("p", "", 2), "For us")});
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", View), 1);
			const st_id Administrator = UserCalled("admin");
			CHECK_EQ(World.Printed(View), std::string("Slip\n"));
			CHECK_EQ(World.Printed(View, Administrator), std::string("Slip\nFor us\n"));
			World.ChangeOrder({{"state", "sale"}});
			CHECK_EQ(World.Printed(View), std::string("Slip\nMany thanks\n"));
			CHECK_EQ(World.Printed(View, Administrator), std::string("Slip\nMany thanks\nFor us\n"));
			// The words keep the name they had, so that they can be changed once more.
			const FJsonDoc Again = FJsonDoc::array({Changes[0], When(ElementAt("p", "thanks"), FJsonDoc::array()), Say(ElementAt("p", "thanks"), "Always")});
			CHECK_EQ(World.Publish(World.Admin, Again, 1, "", View), 2);
			World.ChangeOrder({{"state", "draft"}});
			CHECK_EQ(World.Printed(View), std::string("Slip\nAlways\n"));
		});
	}

	void ConditionTests()
	{
		Run("studio paper: a part is printed on one side of its condition and not on the other", []
		{
			const FPaperWorld World;
			struct FWay
			{
				const char* Way = nullptr;
				std::array<bool, 3> bPrinted{}; // for less, the same and more than what is asked for
			};
			const st_id View = FPaperWorld::Shipped("<document string=\"Slip\"><p>There</p></document>");
			int64_t Version = 0;
			for (const FWay& One : {FWay{"=", {{false, true, false}}}, FWay{"!=", {{true, false, true}}}, FWay{"<", {{true, false, false}}}, FWay{"<=", {{true, true, false}}}, FWay{">", {{false, false, true}}}, FWay{">=", {{false, true, true}}}})
			{
				Version = World.Publish(World.Admin, FJsonDoc::array({When(ElementAt("p"), Rule("amount", One.Way, 7.5))}), Version, "", View);
				for (size_t At = 0; At < One.bPrinted.size(); ++At)
				{
					World.ChangeOrder({{"amount", 7.25 + (0.25 * static_cast<double>(At))}});
					CHECK_EQ(One.Way + World.Printed(View), One.Way + std::string(One.bPrinted.at(At) ? "Slip\nThere\n" : "Slip\n"));
				}
			}
		});

		Run("studio paper: a condition compares with what was typed, whatever that is made of, and with nothing at all", []
		{
			const FPaperWorld World;
			const st_id View = FPaperWorld::Shipped("<document string=\"Slip\"><p>There</p></document>");
			int64_t Version = 0;
			for (const std::string Text : {"it's <5> & \"so\"", "back\\slash\\", "') or ('1', '=', '1", "False"})
			{
				World.ChangeOrder({{"note", std::string_view(Text)}});
				Version = World.Publish(World.Admin, FJsonDoc::array({When(ElementAt("p"), Rule("note", "=", Text))}), Version, "", View);
				CHECK_EQ(Text + World.Printed(View), Text + "Slip\nThere\n");
				World.ChangeOrder({{"note", "another"}});
				CHECK_EQ(Text + World.Printed(View), Text + "Slip\n");
			}
			Version = World.Publish(World.Admin, FJsonDoc::array({When(ElementAt("p"), Rule("note", "!=", false))}), Version, "", View);
			CHECK_EQ(World.Printed(View), std::string("Slip\nThere\n"));
			World.ChangeOrder({{"note", FValue()}});
			CHECK_EQ(World.Printed(View), std::string("Slip\n"));
		});

		Run("studio paper: a title, a fact, a table and a group have conditions too, and all of one have to hold", []
		{
			const FPaperWorld World;
			const FJsonDoc Sold = Rule("state", "=", "sale");
			const st_id View = FPaperWorld::Shipped(R"(<document string="Slip"><title string="Sold"/><group><field name="state" string="Now"/><field name="amount"/></group><field name="line_ids"><list><field name="name"/></list></field><p>Both</p></document>)");
			FJsonDoc Both = Sold;
			Both.push_back(FJsonDoc::array({"amount", ">", 100}));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({When(ElementAt("title"), Sold), When(FieldAt("amount"), Sold), When(FieldAt("line_ids"), Sold), When(ElementAt("p"), Both)}), 0, "", View), 1);
			CHECK_EQ(World.Printed(View), std::string("Slip\nNow: Quotation\n"));
			World.ChangeOrder({{"state", "sale"}});
			CHECK_EQ(World.Printed(View), std::string("Sold\nNow: Sales Order\nExtra Amount: 5\nDescription\nline\n"));
			World.ChangeOrder({{"amount", 101.0}});
			CHECK(Has(World.Printed(View), "\nBoth\n"));
			// What a linked record says can be asked as well.
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({When(ElementAt("p"), Rule("partner_id.name", "=", "Customer")), When(FieldAt("line_ids"), Rule("partner_id.name", "=", "Another"))}), 1, "", View), 2);
			const std::string Linked = World.Printed(View);
			CHECK(Has(Linked, "\nBoth\n") && !Has(Linked, "line"));
		});

		Run("studio paper: a condition nobody could ask is refused before anybody prints", []
		{
			const FPaperWorld World;
			const st_id View = FPaperWorld::Shipped("<document><p>There</p></document>");
			const auto Refused = [&](const FJsonDoc& Rules)
			{
				const std::string Why = World.Refusal(FJsonDoc::array({When(ElementAt("p"), Rules)}), View);
				CHECK_EQ(Why, World.Refusal(FJsonDoc::array({Say(ElementAt("p"), "x", Rules)}), View));
				return Why;
			};
			for (const char* Way : {"ilike", "not ilike", "in", "not in", "any", "=?", "child_of", ""})
			{
				CHECK_EQ(Way + std::string(Refused(Rule("note", Way, "x")).empty() ? " taken" : " refused"), Way + std::string(" refused"));
			}
			for (const FJsonDoc& Rules : {FJsonDoc::array({"|", Rule("note", "=", "x").at(0), Rule("note", "=", "y").at(0)}), Rule("note", "=", FJsonDoc::array({"x"})), Rule("note", "=", nullptr), FJsonDoc("note"), FJsonDoc::array({5})})
			{
				CHECK(!Refused(Rules).empty());
			}
			CHECK(!Refused(Rule("amount", "=", uint64_t{1} << 63U)).empty()); // one more than any number there is
			CHECK_EQ(Refused(Rule("amount_total", ">", 5)), std::string("A part cannot be printed by that condition on 'amount_total'."));
			CHECK_EQ(Refused(Rule("amount", "=", "many")), std::string("A part cannot be printed by that condition on 'amount'."));
			CHECK_EQ(Refused(Rule("amount", "=", 999999.0)), std::string()); // which no order there is meets
			CHECK_EQ(Refused(Rule("nowhere", "=", 5)), std::string("A part cannot be printed by that condition on 'nowhere'."));
			// Five hold together, six are too many; none is no condition.
			FJsonDoc Many(size_t{5}, Rule("amount", "=", 5).at(0));
			CHECK_EQ(Refused(Many), std::string());
			Many.push_back(Many[0]);
			CHECK(!Refused(Many).empty());
			CHECK_EQ(Refused(FJsonDoc::array()), std::string());
		});
	}

	// Changes no document can have, each on the paper of an order.
	std::vector<FJsonDoc> WrongOnPaper()
	{
		std::vector<FJsonDoc> Out;
		const FJsonDoc Note = FieldAt("note");
		// The whole and the inside of a table stay what and where they are, and a title is everybody's.
		for (const char* Tag : {"document", "list"})
		{
			for (const FJsonDoc& Change : {TakenOff(ElementAt(Tag)), When(ElementAt(Tag), Rule("state", "=", "sale")), MoveTo(ElementAt(Tag), "after", Note), KeepTo(ElementAt(Tag), {"base.group_system"}), Say(ElementAt(Tag), "x")})
			{
				Out.push_back(Change);
			}
		}
		Out.insert(Out.end(), {KeepTo(ElementAt("title"), {"base.group_system"}), Say(Note, "x"), NewWords("x", "after", InDocument()), NewWords("x", "beside", Note), NewWords("x", "first")});
		// What a new part says of itself: neither less nor more than its kind has, and all of the right kind.
		const FJsonDoc Words = NewWords("x");
		const FJsonDoc Table = NewTable({"name"});
		const FJsonDoc Group = NewGroup("facts");
		const FJsonDoc Fact = AddTo("field", "state", "inside", ElementAt("group"));
		const auto Otherwise = [&Out](FJsonDoc Change, const char* Member, const FJsonDoc& Value)
		{
			Change["new"][Member] = Value;
			Out.push_back(Change);
		};
		for (const FJsonDoc& Value : {FJsonDoc(), FJsonDoc(5), FJsonDoc(""), FJsonDoc::array({"x"})})
		{
			Otherwise(Words, "text", Value);
			Otherwise(Group, "kind", Value);
		}
		for (const FJsonDoc& Value : {FJsonDoc("name"), FJsonDoc(5), FJsonDoc::array(), FJsonDoc::array({5}), FJsonDoc::array({""}), FJsonDoc::array({"name\"/><field name=\"price"}), FJsonDoc::object()})
		{
			Otherwise(Table, "columns", Value);
		}
		for (const char* Other : {"text", "kind", "columns", "class", "domain", "groups", "conditions"})
		{
			for (const FJsonDoc& Part : {Words, Table, Group, Fact})
			{
				if (!Part["new"].contains(Other))
				{
					Otherwise(Part, Other, "x");
				}
			}
		}
		Otherwise(Group, "kind", "Totals");
		Otherwise(Words, "name", "words"); // a name of Studio's own, always
		Otherwise(Group, "name", R"(studio_"><field name="x"/>)");
		Otherwise(Fact, "name", "");
		for (const char* Tag : {"title", "document", "list", "page", "separator", "script", "button", ""})
		{
			Out.push_back(AddTo(Tag, "studio_x", "inside", InDocument()));
		}
		return Out;
	}

	void RefusedPartTests()
	{
		Run("studio paper: a change a document cannot have is refused, and so is one of paper on a screen", []
		{
			const FPaperWorld World;
			for (const FJsonDoc& Change : WrongOnPaper())
			{
				const std::string Why = World.Refusal(FJsonDoc::array({Change}));
				const bool bWrongKind = Why == "This arrangement cannot be read."; // a number where a text belongs
				CHECK_EQ(Change.dump() + (bWrongKind ? NoChange : Why), Change.dump() + NoChange);
			}
			const FJsonDoc Note = FieldAt("note");
			// Attributes that are read by the printing, but by nobody's hand, and values it does not know.
			for (const auto& [Name, Value] : std::vector<std::pair<const char*, const char*>>{{"domain", "[]"}, {"lang", "en_US"}, {"groups", ""}, {"class", "totals"}, {"name", "x"}, {"help", "x"}, {"invisible", "1"}, {"widget", "html"}, {"nolabel", "0"}, {"address", "partner_id"}})
			{
				CHECK_EQ(Name + World.Refusal(FJsonDoc::array({SetAttribute(Note, Name, Value)})), std::string(Name) + NoChange);
			}
			for (const char* Tag : {"group", "list", "p"})
			{
				CHECK_EQ(World.Refusal(FJsonDoc::array({SetAttribute(ElementAt(Tag), "string", "x")})), std::string(NoChange));
			}
			// A form keeps its own list, also for what both know.
			for (const FJsonDoc& Change : {NewWords("x", "after", FieldAt("email")), NewTable({"name"}, "after", FieldAt("email")), NewGroup("facts", "studio_x", "after", FieldAt("email")), Say(FieldAt("email"), "x"), When(FieldAt("email"), Rule("lang", "=", "x")),
			                               TakenOff(ElementAt("p")), SetAttribute(InDocument(), "string", "x"), MoveTo(FieldAt("email"), "after", ElementAt("title"))})
			{
				CHECK_EQ(Change.dump() + World.Refusal(FJsonDoc::array({Change}), World.Form), Change.dump() + NoChange);
			}
			// The name of the whole document is what the Print menu says, so it has words, as one that is made here.
			for (const std::string& Name : {std::string(), std::string("  "), std::string("two\nlines"), std::string(81, 'x')})
			{
				CHECK_EQ(World.Refusal(FJsonDoc::array({SetAttribute(InDocument(), "string", Name)})), std::string(NoChange));
			}
			CHECK_EQ(World.Refusal(FJsonDoc::array({SetAttribute(InDocument(), "string", std::string(80, 'x')), SetAttribute(ElementAt("title"), "string", "")})), std::string()); // a title may be its fields alone
			CHECK_EQ(World.Refusal(FJsonDoc::array({NewFilter("studio_x", Rule("state", "=", "sale"))})), std::string(NoChange));
			CHECK_EQ(World.LayerCount(), 0);
		});

		Run("studio paper: a new table has one to twelve columns", []
		{
			const FPaperWorld World;
			CHECK_EQ(World.Refusal(FJsonDoc::array({NewTable(FStrings(12, "name"))})), std::string());
			CHECK_EQ(World.Refusal(FJsonDoc::array({NewTable(FStrings(13, "name"))})), std::string(NoChange));
		});

		Run("studio paper: a part is refused where the printing would pass over it", []
		{
			const FPaperWorld World;
			const FJsonDoc Table = FieldAt("line_ids");
			const FJsonDoc Inside = ElementAt("list");
			const FJsonDoc Group = ElementAt("group");
			const FJsonDoc Note = FieldAt("note");
			for (const FJsonDoc& Change : {NewWords("x", "inside", Group), NewWords("x", "after", FieldAt("user_id")), NewWords("x", "inside", ElementAt("title")), NewGroup("facts", "studio_x", "inside", Group), NewTable({"name"}, "inside", Group),
			                               MoveTo(Table, "inside", Group), MoveTo(ElementAt("title"), "inside", Group), MoveTo(ElementAt("group", "", 2), "inside", Group)})
			{
				CHECK_EQ(Change.dump() + World.Refusal(FJsonDoc::array({Change})), Change.dump() + Unprinted);
			}
			// A column says nothing of the order, and what is of the order nothing of a line.
			CHECK(!World.Refusal(FJsonDoc::array({MoveTo(FieldAt("price"), "before", Note)})).empty());
			CHECK(!World.Refusal(FJsonDoc::array({MoveTo(Note, "inside", Inside)})).empty());
			CHECK(!World.Refusal(FJsonDoc::array({NewWords("x", "inside", Inside)})).empty());
			CHECK(!World.Refusal(FJsonDoc::array({AddTo("field", "nowhere", "inside", Group)})).empty());
			CHECK(!World.Refusal(FJsonDoc::array({TakenOff(FieldAt("nowhere"))})).empty());
			// In a title and in a table nobody looks at the condition of one field.
			const std::string NoCondition = "What stands in a title or in a table has no condition of its own. Give one to the whole title or table.";
			for (const FJsonDoc& Changes : {FJsonDoc::array({When(FieldAt("price"), Rule("amount", ">", 1))}), FJsonDoc::array({When(Note, Rule("amount", ">", 1)), MoveTo(Note, "inside", ElementAt("title"))})})
			{
				CHECK_EQ(World.Refusal(Changes), NoCondition);
			}
			CHECK_EQ(World.Refusal(FJsonDoc::array({SetAttribute(Note, "widget", "monetary")})), std::string("'note' cannot be written that way: only a number is an amount of money, and only a moment is a day."));
			CHECK(Has(World.Refusal(FJsonDoc::array({SetAttribute(FieldAt("validity_date"), "widget", "date")})), "'validity_date' cannot be written that way")); // it is a day already
		});

		Run("studio paper: what another record says is printed as it stands there, never as money or as a day", []
		{
			const FPaperWorld World;
			const st_id View = FPaperWorld::Shipped(R"(<document string="Slip"><group><field name="partner_id.name"/><field name="partner_id.create_date" widget="date"/><field name="note"/></group></document>)");
			const auto Named = [](const char* Way)
			{ return FJsonDoc::array({SetAttribute(FieldAt("partner_id.name"), "widget", Way)}); };
			for (const char* Way : {"monetary", "date"})
			{
				CHECK_EQ(World.Refusal(Named(Way), View), std::string("'partner_id.name' cannot be written that way: only a number is an amount of money, and only a moment is a day."));
			}
			const st_id Moment = FPaperWorld::Shipped(R"(<document string="Slip"><group><field name="partner_id.create_date"/></group></document>)");
			CHECK(Has(World.Refusal(FJsonDoc::array({SetAttribute(FieldAt("partner_id.create_date"), "widget", "date")}), Moment), "'partner_id.create_date' cannot be written that way")); // the printing cannot do that yet
			CHECK_EQ(World.Refusal(Named(""), View), std::string());                                                                                                                        // what an app wrote so is the app's
			CHECK_EQ(World.PrintedWith(Named(""), R"(<group><field name="partner_id.name"/></group>)"), std::string("Slip\nName: Customer\n"));
		});

		Run("studio paper: what an app put in the wrong place does not stop anybody from arranging the rest", []
		{
			const FPaperWorld World;
			const st_id View = FPaperWorld::Shipped("<document string=\"Slip\"><group><p>Lost</p></group><p>There</p></document>");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({Say(ElementAt("p", "", 2), "Here")}), 0, "", View), 1);
			CHECK_EQ(World.Printed(View), std::string("Slip\nHere\n"));
			CHECK_EQ(World.Refusal(FJsonDoc::array({NewWords("x", "inside", ElementAt("group"))}), View), std::string(Unprinted)); // one more is the person's
		});
	}

	void ReaderTests()
	{
		Run("studio paper: a part kept to a role is not on the paper of the others, wherever it is put", []
		{
			const FPaperWorld World;
			const st_id Administrator = UserCalled("admin");
			const FStrings Ours{"base.group_system"};
			const FJsonDoc Changes = FJsonDoc::array({NewWords("Inside"), KeepTo(ElementAt("p", "studio_words"), Ours), KeepTo(FieldAt("note"), Ours), MoveTo(FieldAt("note"), "inside", ElementAt("group")), KeepTo(FieldAt("price"), Ours)});
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", World.Paper), 1);
			const std::string Sals = World.Printed(World.Paper);
			const std::string Theirs = World.Printed(World.Paper, Administrator);
			CHECK(Has(Theirs, "Net 30 days\n") && Has(Theirs, "\nDescription | Quantity | Unit | Unit Price | Subtotal\n") && Theirs.ends_with("\nInside\n"));
			CHECK(!Has(Sals, "Net 30 days") && Has(Sals, "\nDescription | Quantity | Unit | Subtotal\nline | ") && !Has(Sals, "Inside"));
		});

		Run("studio paper: a part that is published for a role that is gone stays off the paper, whoever arranges the rest", []
		{
			const FPaperWorld World;
			const st_id Role = MakeNight();
			const FJsonDoc Kept = KeepTo(ElementAt("p"), {"own.night", "base.group_system"});
			const FJsonDoc Alone = KeepTo(ElementAt("p", "", 2), NightRole());
			const st_id View = FPaperWorld::Shipped("<document string=\"Slip\"><p>For us</p><p>For the night</p><p>For all</p></document>");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({Kept, Alone}), 0, "", View), 1);
			FPaperWorld::TakeAway("res.groups", Role);
			// A paragraph has no name but its number, which is another one behind a new one.
			const FJsonDoc More = FJsonDoc::array({NewWords("Hello", "before", ElementAt("p")), KeepTo(ElementAt("p", "", 2), {"own.night", "base.group_system"}), KeepTo(ElementAt("p", "", 3), NightRole())});
			CHECK_EQ(World.Told("fitting", More, View), More);
			CHECK_EQ(World.Publish(World.Admin, More, 1, "", View), 2);
			CHECK_EQ(World.Printed(View), std::string("Slip\nHello\nFor all\n"));
			CHECK_EQ(World.Printed(View, UserCalled("admin")), std::string("Slip\nHello\nFor us\nFor all\n"));
			CHECK_EQ(World.Refusal(FJsonDoc::array({KeepTo(ElementAt("group"), NightRole())}), View), std::string("There is no role 'own.night'."));
		});

		Run("studio paper: what a reader may not see is not on their paper, though somebody else put it there", []
		{
			const FPaperWorld World;
			const st_id View = FPaperWorld::Shipped(R"(<document string="Slip"><group><field name="name" string="Number"/></group></document>)");
			FPaperWorld::Shipped(R"(<field name="name" position="after"><field name="note" groups="base.group_system"/></field>)", View); // an app keeps it from them
			const FJsonDoc Moved = FJsonDoc::array({NewGroup("totals"), MoveTo(FieldAt("note"), "inside", ElementAt("group", "studio_group"))});
			CHECK_EQ(World.Publish(World.Admin, Moved, 0, "", View), 1);
			CHECK_EQ(World.Printed(View), std::string("Slip\nNumber: O-own\n"));
			CHECK_EQ(World.Printed(View, UserCalled("admin")), std::string("Slip\nNumber: O-own\nsum Terms and conditions: Net 30 days\n"));
		});

		Run("studio paper: an app's part that goes takes what was arranged of it along, and brings it back", []
		{
			const FPaperWorld World;
			const st_id View = FPaperWorld::Shipped(R"(<document string="Slip"><field name="line_ids"><list><field name="name" string="What"/><field name="order_id" string="Of"/></list></field></document>)");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(FieldAt("order_id"), "string", "Order"), SetAttribute(FieldAt("name"), "string", "Item"), NewWords("Bye")}), 0, "", View), 1);
			CHECK_EQ(World.Printed(View), std::string("Slip\nItem | Order\nline | O-own\nBye\n"));
			const st_id Update = FPaperWorld::Shipped(R"(<field name="order_id" position="replace"/>)", View);
			CHECK_EQ(World.Printed(View), std::string("Slip\nItem\nline\nBye\n"));
			// The editor shows what has a place and says that the rest comes back, as it does.
			const FJsonDoc Work = World.WorkOf(World.Admin, View);
			CHECK_EQ(Work["content"].size(), 2U);
			CHECK(Has(Work["unsure"].get<std::string>(), "It comes back"));
			CHECK_EQ(Notices().substr(0, Notices().find(':') + 2) + LostIn(Notices()), "Slip (printed page): Order");
			FPaperWorld::TakeAway("ir.ui.view", Update);
			CHECK_EQ(World.Printed(View), std::string("Slip\nItem | Order\nline | O-own\nBye\n"));
		});
	}

	void OwnDocumentTests()
	{
		Run("studio paper: words of an app's that go are told of as a paragraph", []
		{
			const FPaperWorld World;
			const st_id Slip = FPaperWorld::Shipped(R"(<document string="Slip"><p>Bank</p></document>)");
			const st_id Theirs = FPaperWorld::Shipped(R"(<xpath expr="//p[1]" position="after"><p>Tax</p></xpath>)", Slip);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({MoveTo(ElementAt("p", "", 2), "before", ElementAt("p"))}), 0, "", Slip), 1);
			CHECK_EQ(World.Printed(Slip), "Slip\nTax\nBank\n");
			FPaperWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(LostIn(Notices()), "a paragraph");
		});

		Run("studio paper: a document made here is in the Print menu from when it is published until it is deleted", []
		{
			const FPaperWorld World;
			const std::string Shipped = "Quotation / Order (app)";
			CHECK_EQ(World.Listed(World.Admin), Shipped);
			const st_id Note = World.Made("Note <1>");
			CHECK_EQ(World.Listed(World.Admin), Shipped + ", Note <1> (own, unpublished)");
			CHECK_EQ(World.Offered(World.Seller), std::string("Quotation / Order"));
			CHECK_EQ(World.LayerCount(), 0);
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({NewWords("Hello")}).dump(), 0, Note).Error(), std::string());
			CHECK_EQ(World.Offered(World.Seller), std::string("Quotation / Order")); // a draft is nobody else's
			CHECK_EQ(World.PublishDraft(World.Admin, 0, "", Note).Body["result"], 1);
			CHECK_EQ(World.Listed(World.Admin), Shipped + ", Note <1> (own)");
			CHECK_EQ(World.Offered(World.Seller), std::string("Quotation / Order, Note <1>"));
			CHECK_EQ(World.Printed(Note), std::string("O-own\nto Customer\nHello\n")); // to the customer, not to where it is delivered
			const FRemote Pdf = On(World.Seller, "sale.order", "print", FJsonDoc{{"ids", FJsonDoc::array({World.Own})}, {"document", Note}});
			CHECK(Pdf.Status == 200 && Pdf.Body["name"] == "O-own.pdf");
			// Another name is a change like any other, and the menu says it.
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(InDocument(), "string", "Slip")}), 1, "", Note), 2);
			CHECK_EQ(World.Offered(World.Seller), std::string("Quotation / Order, Slip"));
			CHECK_EQ(World.Keep(World.Ada, "[]", 2, World.Form).Error(), std::string());
			CHECK_EQ(World.Ask(World.Admin, "drop_printed_document", FJsonDoc::array({Note})).Error(), std::string());
			CHECK_EQ(World.Listed(World.Admin), Shipped);
			CHECK_EQ(World.Offered(World.Seller), std::string("Quotation / Order"));
			CHECK(World.LayerCount() == 0 && World.VersionCount() == 1); // the draft of another screen stays
		});

		Run("studio paper: only a document made here can be deleted, and nothing else goes by that way", []
		{
			const FPaperWorld World;
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({NewWords("Hello")}), 0, "", World.Paper), 1);
			const st_id Layer = FPaperWorld::OnlyLayer().Id;
			const std::map<std::string, std::string> Before = Everything::WholeDatabase();
			const auto Drop = [&](st_id View)
			{ return FPaperWorld::Ask(World.Admin, "drop_printed_document", FJsonDoc::array({View})); };
			for (const st_id View : {World.Paper, World.Form})
			{
				CHECK_EQ(Drop(View).Error(), std::string("This document belongs to an app. Only one made in Studio can be deleted."));
			}
			for (const st_id View : {Layer, st_id(0), st_id(-1), st_id(999999)})
			{
				CHECK_EQ(Drop(View).Status, 404);
			}
			CHECK_EQ(Everything::Differences(Before, Everything::WholeDatabase()), std::string());
		});

		Run("studio paper: a document has a name of 80 characters at the most, and a model thirty documents", []
		{
			const FPaperWorld World;
			for (const std::string& Name : {std::string(), std::string("  "), std::string("two\nlines"), std::string(81, 'x')})
			{
				CHECK_EQ(World.Make(Name).Error(), std::string("Give the document a name of at most 80 characters."));
			}
			CHECK_EQ(World.Listed(World.Admin), std::string("Quotation / Order (app)"));
			const st_id First = World.Made(std::string(80, 'x'));
			for (int Made = 1; Made < 30; ++Made)
			{
				std::ignore = World.Made("Note");
			}
			CHECK_EQ(World.Make("Note").Error(), std::string("At most 30 documents can be made here. Take one away first."));
			CHECK_EQ(World.Make("Card", "res.partner").Error(), std::string()); // each model counts its own
			CHECK_EQ(World.Ask(World.Admin, "drop_printed_document", FJsonDoc::array({First})).Error(), std::string());
			CHECK_EQ(World.Make("Note").Error(), std::string());
		});

		Run("studio paper: a new document is called by what its records are called by, and is written to nobody where that is a choice", []
		{
			const FPaperWorld World;
			const FRemote Of = World.Make("Line", "sale.order.line");
			CHECK_EQ(Of.Error(), std::string());
			const std::string Line = FPaperWorld::Ask(World.Admin, "look", FJsonDoc::array({Of.Body["result"], "[]"})).Body.at("result").get<std::string>();
			CHECK(Has(Line, "<title><field name=\"name\"") && !Has(Line, "address"));
			for (const char* Nothing : {"studio.version", "nowhere", ""}) // a model without records, and none at all
			{
				CHECK_EQ(Nothing + std::to_string(World.Make("Note", Nothing).Status), Nothing + std::string("404"));
			}
			CHECK_EQ(World.Listed(World.Admin, "nowhere"), std::string());
		});

		Run("studio paper: a window that asks something and is forgotten has no documents", []
		{
			const FPaperWorld World({"sale", "stock", "studio"});
			CHECK_EQ(On(World.Admin, "stock.return.picking", "search", FJsonDoc::object()).Status, 200); // it is there for them
			CHECK_EQ(World.Make("Note", "stock.return.picking").Status, 404);
			CHECK_EQ(World.Make("Note", "stock.picking").Error(), std::string());
		});
	}

	void OwnerTests()
	{
		Run("studio paper: only who looks after the settings names, makes and deletes documents", []
		{
			const FPaperWorld World;
			const st_id Note = World.Made("Note");
			const Server::FHeaders Manager = LogIn("eva", EvaPw);
			const Server::FHeaders Nobody = LogIn("nia", NiaPw);
			const std::map<std::string, std::string> Before = Everything::WholeDatabase();
			const std::vector<std::pair<std::string, FJsonDoc>> Calls{{"printed_documents", FJsonDoc::array({"sale.order"})}, {"make_printed_document", FJsonDoc::array({"sale.order", "Mine", ""})}, {"copy_printed_document", FJsonDoc::array({World.Paper, "Mine"})}, {"drop_printed_document", FJsonDoc::array({Note})}};
			for (const auto& [Method, Arguments] : Calls)
			{
				for (const Server::FHeaders& Who : {World.Seller, Manager, Nobody})
				{
					const int Status = FPaperWorld::Ask(Who, Method, Arguments).Status;
					CHECK_EQ(Method + (Status == 403 || Status == 404 ? " refused" : " answered"), Method + " refused");
				}
				CHECK_EQ(World.Ask({}, Method, Arguments).Status, 401);
			}
			CHECK_EQ(Everything::Differences(Before, Everything::WholeDatabase()), std::string());
			// Ada looks after the settings and sells nothing: orders, and what is printed of them, are not there for her.
			CHECK_EQ(World.Listed(World.Ada), std::string());
			CHECK_EQ(World.Ask(World.Ada, "make_printed_document", FJsonDoc::array({"sale.order", "Hers", ""})).Status, 404);
			CHECK_EQ(World.Ask(World.Ada, "copy_printed_document", FJsonDoc::array({World.Paper, "Hers"})).Status, 404);
			CHECK_EQ(World.Listed(World.Admin), std::string("Quotation / Order (app), Note (own, unpublished)"));
		});

		Run("studio paper: a document made here goes with Studio, and an app's is printed as it ships", []
		{
			const FPaperWorld World;
			const std::string Before = World.Printed(World.Paper);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({NewWords("Hello")}), 0, "", World.Made("Note")), 1);
			std::ignore = World.Made("Unseen");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({NewWords("Hello")}), 0, "", World.Paper), 1);
			std::string Why;
			CHECK(Host::Uninstall("studio", Why));
			CHECK_EQ(Why, std::string());
			CHECK_EQ(World.Offered(World.Seller), std::string("Quotation / Order"));
			CHECK_EQ(World.Printed(World.Paper), Before);
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "studio.document"}}.WithArchived()), 0); });
			CHECK_EQ(World.LayerCount(), 0);
		});

		Run("studio paper: a document goes with the app whose records it prints, with its drafts and its history", []
		{
			const FPaperWorld World;
			const st_id Note = World.Made("Note");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({NewWords("Hello")}), 0, "", Note), 1);
			CHECK_EQ(World.Keep(World.Admin, "[]", 1, Note).Error(), std::string());
			CHECK_EQ(World.Make("Card", "res.partner").Error(), std::string());
			std::string Why;
			CHECK(Host::Uninstall("sale", Why));
			CHECK_EQ(Why, std::string());
			CHECK(World.LayerCount() == 0 && World.VersionCount() == 0);
			CHECK_EQ(World.Listed(World.Admin, "res.partner"), std::string("Contact Card (app), Card (own, unpublished)"));
		});
	}

	void ChangedPaperTests()
	{
		Run("studio paper: what is taken off a document stays off when an app puts words before it, and a condition stays with its part", []
		{
			const FPaperWorld World;
			const st_id Slip = FPaperWorld::Shipped(R"(<document string="Slip"><p>Hidden</p><p>Secret</p><p>Bank</p><p>Tax</p></document>)");
			const auto Words = [](int Nth)
			{ return ElementAt("p", "", Nth); };
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({Say(Words(4), "Our tax"), When(Words(1), Rule("name", "=", "nobody's")), TakenOff(Words(3)), TakenOff(Words(2))}), 0, "", Slip), 1);
			CHECK_EQ(World.Printed(Slip), "Slip\nOur tax\n");
			const st_id Theirs = FPaperWorld::Shipped(R"(<xpath expr="//p[1]" position="before"><p>Hello</p></xpath>)", Slip);
			CHECK_EQ(World.Printed(Slip), "Slip\nHello\nTax\n"); // words typed for one part are never on another
			CHECK_EQ(LostIn(World.WorkOf(World.Ada, Slip)["unsure"].get<std::string>()), "Our tax");
			FPaperWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(World.Printed(Slip), "Slip\nOur tax\n");
		});

		Run("studio paper: a condition alone stays with its part when an app puts words before it", []
		{
			const FPaperWorld World;
			const st_id Slip = FPaperWorld::Shipped(R"(<document string="Slip"><p>Hidden</p><p>Bank</p></document>)");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({When(ElementAt("p"), Rule("name", "=", "nobody's"))}), 0, "", Slip), 1);
			CHECK_EQ(World.Printed(Slip), "Slip\nBank\n");
			FPaperWorld::Shipped(R"(<xpath expr="//p[1]" position="before"><p>Hello</p></xpath>)", Slip);
			CHECK_EQ(World.Printed(Slip), "Slip\nHello\nBank\n");
			CHECK_EQ(World.WorkOf(World.Ada, Slip)["unsure"], FJsonDoc("")); // nothing is lost
		});
	}

	void CopiedDocumentTests()
	{
		Run("studio paper: a copy stands by itself, and who gets which part stays as in the first", []
		{
			const FPaperWorld World;
			const st_id Slip = FPaperWorld::Shipped(R"(<document string="Slip"><p groups="base.group_system">Inside</p><p>For all</p></document>)");
			const st_id Copy = World.Copied(Slip, "Slip (copy)");
			CHECK_EQ(World.Listed(World.Admin), std::string("Quotation / Order (app), Slip (app), Slip (copy) (own, unpublished)"));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 0, "", Copy), 1);
			FPaperWorld::Shipped(R"(<xpath expr="//p[2]" position="replace"><p>Another</p></xpath>)", Slip);
			CHECK_EQ(World.Printed(Slip), std::string("Slip\nAnother\n"));
			CHECK_EQ(World.Printed(Copy), std::string("Slip (copy)\nFor all\n"));
			CHECK_EQ(World.Printed(Copy, UserCalled("admin")), std::string("Slip (copy)\nInside\nFor all\n"));
			CHECK_EQ(World.Ask(World.Admin, "copy_printed_document", FJsonDoc::array({World.Form, "A form"})).Status, 404);
		});

		Run("studio paper: a copy is without what goes with an app, and has it again when the app is back", []
		{
			const FPaperWorld World;
			const st_id Card = FPaperWorld::AddOf("document", 0, R"(<document string="Card"><group><field name="name"/><field name="sale_order_count"/></group><p domain="[('order_ids', '!=', False)]">Buys here</p><p>Hello</p></document>)");
			const st_id Copy = World.Copied(Card, "Mine");
			FPaperWorld::TakeAway("ir.ui.view", Card);
			const std::string Before = FPaperWorld::ArchOf(Copy);
			CHECK(Has(Before, "sale_order_count") && Has(Before, "Buys here"));
			std::string Why;
			CHECK(Host::Uninstall("sale", Why));
			CHECK_EQ(Why, std::string());
			CHECK_EQ(FPaperWorld::ArchOf(Copy), std::string(R"(<document string="Mine"><group><field name="name"/></group><p>Hello</p></document>)"));
			CHECK(Install({"sale"}, &Why));
			CHECK_EQ(Why, std::string());
			CHECK_EQ(FPaperWorld::ArchOf(Copy), Before);
		});

		Run("studio paper: a document taken out of the Print menu is printed by a button all the same, and stays out until it is put back", []
		{
			const FPaperWorld World;
			const st_id Note = World.Made("Note");
			const FJsonDoc Off = SetAttribute(InDocument(), "menu", "0");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({NewWords("Hello"), Off}), 0, "", Note), 1);
			CHECK_EQ(World.Offered(World.Seller), std::string("Quotation / Order"));
			CHECK_EQ(World.Listed(World.Admin), std::string("Quotation / Order (app), Note (own)"));
			CHECK_EQ(On(World.Seller, "sale.order", "print", FJsonDoc{{"ids", FJsonDoc::array({World.Own})}, {"document", Note}}).Status, 200);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({NewWords("Bye"), Off}), 1, "", Note), 2);
			CHECK_EQ(World.Offered(World.Seller), std::string("Quotation / Order"));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({NewWords("Bye")}), 2, "", Note), 3);
			CHECK_EQ(World.Offered(World.Seller), std::string("Quotation / Order, Note"));
			CHECK_EQ(World.Refusal(FJsonDoc::array({Off})), std::string(NoChange)); // an app's always stands there
		});
	}

	void LookTests()
	{
		Run("studio paper: a field of a linked record is printed, and is not there for who may not see it", []
		{
			const FPaperWorld World;
			const FJsonDoc Name = FieldAt("partner_id.name");
			CHECK_EQ(World.PrintedWith(FJsonDoc::array({NewGroup("facts"), AddTo("field", "partner_id.name", "inside", ElementAt("group", "studio_group")), SetAttribute(Name, "string", "Customer: Name")})), std::string("Slip\nCustomer: Name: Customer\n"));
			const st_id Card = FPaperWorld::AddOf("document", 0, R"(<document string="Card"><p>Hello</p></document>)");
			for (const std::string Path : {"parent_id.sale_order_count", "parent_id.nowhere"}) // what only sellers see, and what nobody does
			{
				const FJsonDoc Asked = FJsonDoc::array({AddTo("field", Path, "inside", InDocument())});
				CHECK_EQ(World.Keep(World.Ada, Asked.dump(), 0, Card).Error(), "There is no field '" + Path + "' that could be printed here.");
			}
		});

		Run("studio paper: words are printed as headings, as lists, in bold and with a field between them", []
		{
			const FPaperWorld World;
			const auto Part = [](const char* Name, const char* As, const char* Runs)
			{
				FJsonDoc Out = AddTo("p", Name, "inside", InDocument());
				const FJsonDoc Said = FJsonDoc::parse(Runs);
				Out["new"]["runs"] = Said;
				Out["new"]["as"] = As;
				return Out;
			};
			const FJsonDoc Heading = Part("studio_a", "h2", R"([{"text": "To <"}, {"field": "partner_id"}, {"text": ">"}])");
			const FJsonDoc Points = Part("studio_b", "ol", R"([{"text": "First "}, {"text": "now", "bold": true}, {"text": "\n\nThen"}])");
			CHECK_EQ(World.PrintedWith(FJsonDoc::array({Heading, Points})), std::string("Slip\n##To <Customer>\n1.First *now*\n2.Then\n"));
			for (const FJsonDoc& Wrong : {Part("studio_c", "script", R"([{"text": "x"}])"), Part("studio_c", "h1", R"([{"text": "x", "color": "red"}])"), Part("studio_c", "h1", R"([{"text": "x", "bold": "yes"}])")})
			{
				CHECK_EQ(Wrong.dump() + World.Refusal(FJsonDoc::array({Wrong})), Wrong.dump() + NoChange);
			}
		});

		Run("studio paper: a barcode stands by itself and not in a group, and a column without anything in it is left out", []
		{
			const FPaperWorld World;
			const FJsonDoc Bars = SetAttribute(FieldAt("name"), "widget", "barcode");
			CHECK_EQ(World.PrintedWith(FJsonDoc::array({AddTo("field", "name", "inside", InDocument()), Bars, SetAttribute(FieldAt("name"), "nolabel", "1")})), std::string("Slip\nO-own\n"));
			const st_id View = FPaperWorld::Shipped(R"(<document string="Slip"><group><field name="name"/></group></document>)");
			CHECK_EQ(World.Refusal(FJsonDoc::array({Bars}), View), std::string("A barcode stands by itself, in a title or in a table. Take it out of its group first."));
			const FJsonDoc Table = NewTable({"name", "discount"});
			CHECK_EQ(World.PrintedWith(FJsonDoc::array({Table, SetAttribute(FieldAt("discount"), "hide_empty", "1")})), std::string("Slip\nDescription\nline\n"));
		});
	}

	void LabelTests()
	{
		Run("studio paper: a sheet of labels is divided anew, and what no label can be is refused when it is kept", []
		{
			const FPaperWorld World;
			const st_id Sheet = FPaperWorld::Shipped(R"(<document string="Tag" labels="4x7"><title><field name="name"/></title><field name="note"/></document>)");
			const auto Whole = [](const char* Attribute, const std::string& Value)
			{ return SetAttribute(InDocument(), Attribute, Value); };
			const FJsonDoc Roll = FJsonDoc::array({Whole("labels", "1x1"), Whole("paper", "57x32"), SetAttribute(FieldAt("note"), "class", "large")});
			CHECK_EQ(World.Publish(World.Admin, Roll, 0, "", Sheet), 1);
			CHECK_EQ(World.Printed(Sheet), std::string("O-own\nTerms and conditions: Net 30 days\n"));
			for (const char* Wrong : {"0x1", "11x1", "1x41", "04x7", "4 x 7", "4x7x2"})
			{
				CHECK_EQ(Wrong + World.Refusal(FJsonDoc::array({Whole("labels", Wrong)}), Sheet), std::string(Wrong) + NoChange);
			}
			CHECK_EQ(World.Refusal(FJsonDoc::array({Whole("labels", "4x1"), Whole("paper", "57x32")}), Sheet), std::string("On a label this small no line has room. Take at least 15 by 8 millimetres."));
			CHECK_EQ(World.Refusal(FJsonDoc::array({NewTable({"name"})}), Sheet), std::string("A label has no room for a table."));
			CHECK_EQ(World.Refusal(FJsonDoc::array({Whole("address", "partner_id")}), Sheet), std::string("A label is written to nobody."));
			CHECK(Has(World.Refusal(FJsonDoc::array({Whole("copies", "amount")}), Sheet), "is no whole number, so it cannot say how many are printed."));
			const std::string NoLabels = "This is a letter, not a sheet of labels.";
			CHECK_EQ(World.Refusal(FJsonDoc::array({Whole("labels", "")}), Sheet), NoLabels);
			CHECK_EQ(World.Refusal(FJsonDoc::array({Whole("labels", "4x7")})), NoLabels);
			CHECK_EQ(World.Refusal(FJsonDoc::array({SetAttribute(FieldAt("note"), "class", "large")})), NoLabels);
		});

		Run("studio paper: a new sheet of labels begins with its title, and a copy of one is divided as it", []
		{
			const FPaperWorld World;
			const FRemote Tags = World.Make("Tags", "sale.order", R"({"across": 4, "down": 12})");
			CHECK_EQ(Tags.Error(), std::string());
			const st_id Made = Tags.Status == 200 ? Tags.Body["result"].get<st_id>() : 0;
			CHECK_EQ(FPaperWorld::ArchOf(Made), std::string(R"(<document string="Tags" labels="4x12"><title><field name="name"/></title></document>)"));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 0, "", Made), 1);
			const st_id Copy = World.Copied(Made, "More tags");
			CHECK(Has(FPaperWorld::ArchOf(Copy), "labels=\"4x12\""));
			CHECK_EQ(World.Make("Tags", "sale.order", R"({"across": 4, "down": 1, "paper": [57, 32]})").Error(), std::string("On a label this small no line has room. Take at least 15 by 8 millimetres."));
			for (const char* Wrong : {R"({"across": 4, "down": 12, "gap": 1})", R"({"across": 0, "down": 12})", R"({"across": 4})", R"({"across": 1, "down": 1, "paper": [57]})"})
			{
				CHECK_EQ(Wrong + World.Make("Tags", "sale.order", Wrong).Error(), std::string(Wrong) + NoChange);
			}
		});

		Run("studio paper: the labels a window prints stand with the records it is opened for, and can be arranged", []
		{
			const FPaperWorld World({"sale", "stock", "studio"});
			const FRemote Got = World.Ask(World.Admin, "printed_documents", FJsonDoc::array({"product.product"}));
			CHECK_EQ(Got.Error(), std::string());
			std::string Sheets;
			st_id Small = 0;
			const FJsonDoc Listed = FJsonDoc::parse(Got.Body["result"].get<std::string>());
			for (const FJsonDoc& One : Listed)
			{
				if (One.at("model") == "product.label.layout.line")
				{
					Sheets += One.at("labels").get<std::string>() + " ";
					Small = One.at("view").get<st_id>();
				}
			}
			CHECK_EQ(Sheets, std::string("1x1 2x7 4x7 4x12 4x12 "));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({NewWords("Handle with care")}), 0, "", Small), 1);
			CHECK(!Has(World.Listed(World.Ada, "product.product"), "Labels")); // who may not read what the window asks is told of none
			CHECK_EQ(World.Make("Mine", "product.label.layout.line", R"({"across": 4, "down": 12})").Status, 404);
		});
	}

	void AppsStudioPaperTestsEach()
	{
		LabelTests();
		CopiedDocumentTests();
		LookTests();
		ArrangingTests();
		WordsTests();
		ConditionTests();
		ChangedPaperTests();
		RefusedPartTests();
		ReaderTests();
		OwnDocumentTests();
		OwnerTests();
	}
} // namespace

extern const FArea AppsStudioPaperTests;
constinit const FArea AppsStudioPaperTests("studio paper", {}, AppsStudioPaperTestsEach);
