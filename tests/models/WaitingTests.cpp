// What waits in memory gives way to the database: a write that was put off, a value still to be worked out and a change
// still to be told of are sent before the database is asked about them, and a step that is refused is taken back
// whole, in one piece of work, in batches, or in records made together.
#include "records/Environment.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "worlds/LoginWorld.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using namespace Strata;

static constexpr TMethod<void()> RefuseState{"_t_refuse_state"}, RefuseName{"_t_refuse_name"}, MakeWaitTotal{"_t_make_wait_total"}, CountPieces{"_t_count_pieces"}, MakeWaitCode{"_t_make_wait_code"}, MakeBest{"_t_make_best"}, MakeMood{"_t_make_mood"}, CountLetters{"_t_count_letters"}, KeepLetters{"_t_keep_letters"}, MakeLoad{"_t_make_load"};
namespace
{
	int GTwinsRefused = 0;    // how often making an order found its twin's name taken
	int GPiecesWorkedOut = 0; // how often the pieces of orders were counted
	int GLettersKept = 0;     // how often the letters of visits were kept

	// What making an order does besides, by the order's name: each is something an app's own create may do.
	void BesidesMaking(const FEnv& Env, const std::string& Name)
	{
		if (Name == "with twin")
		{ // a record of its own step, which the database may refuse
			try
			{
				Env.Atomic([&]
				{ Base::Create(Env["t.w_tag"], Env.Vals({{"name", "A"}})); });
			}
			catch (const FError&)
			{
				++GTwinsRefused;
			}
		}
		if (Name == "tries")
		{ // a record that is taken back
			try
			{
				Env.Atomic([&]
				{
					Base::Create(Env["t.w_order"], Env.Vals({{"name", "undone"}}));
					throw FError("not after all");
				});
			}
			catch (const FError& Undone)
			{
				CHECK_EQ(std::string(Undone.what()), "not after all");
			}
		}
		if (Name == "hides the first")
		{ // whether user 2 may read it is asked again once it changed, though it was asked in the same batch
			const FRecordset First = Base::Search(Env["t.w_order"].Sudo(), FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "first"}});
			CHECK_EQ(First.AllowedFor(2, EPerm::Create).Num(), 1U);
			CHECK_EQ(First.AllowedFor(2, EPerm::Create).Num(), 1U);
			Base::Write(First, Env.Vals({{"name", "forbidden"}}));
			CHECK_EQ(First.AllowedFor(2, EPerm::Create).Num(), 0U);
			Base::Write(First, Env.Vals({{"name", "first"}}));
			CHECK_EQ(First.AllowedFor(2, EPerm::Create).Num(), 1U);
			Base::Write(First, Env.Vals({{"amount", 657}})); // its total, which a rule looks at, is worked out later
			CHECK_EQ(First.AllowedFor(2, EPerm::Create).Num(), 0U);
		}
		if (Name == "deletes the first")
		{ // whether a record is there is asked again once one of its model went or came, though it was asked in the same batch
			const FRecordset Orders = Env["t.w_order"].Sudo();
			const FRecordset First = Base::Search(Orders, FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "first"}});
			const FRecordset Next = Orders.Browse({First.Id() + 1000});
			for (int Time = 0; Time < 2; ++Time) // the second time from what is remembered
			{
				CHECK_EQ(First.Exists().Num(), 1U);
				CHECK(Next.Exists().IsEmpty());
			}
			Base::Unlink(First);
			CHECK(First.Exists().IsEmpty());
			const FRecordset Made = Base::Create(Orders, Env.Vals({{"name", "made beside"}}));
			CHECK_EQ(Made.Exists().Num(), 1U);
		}
		if (Name == "brief")
		{
			Base::Unlink(Base::Create(Env["t.w_order"], Env.Vals({{"name", "gone again"}})));
		}
		if (Name == "with a brief line")
		{
			Base::Unlink(Base::Create(Env["t.w_line"], Env.Vals({{"name", "gone again"}})));
		}
		if (Name == "commits")
		{
			Env.Commit();
		}
		if (Name == "gives up")
		{
			Env.Rollback();
		}
		if (Name == "host commits") // the host's own code, not through the interface apps use (319)
		{
			Core::HostEnv(Env["t.w_order"])->Commit();
		}
		if (Name == "host gives up")
		{
			Core::HostEnv(Env["t.w_order"])->Rollback();
		}
	}
} // namespace

STRATA_STATIC_APP(AppTwait, "twait", "1.0", "")
{
	App.Model("t.w_ledger") // lines kept by key (AddByKey), of which the rule hides some, and some are archived
		.Field("name", Char())
		.Field("amount", Integer())
		.Field("weight", Float().Digits(2))
		.Field("active", Boolean().Default(true))
		.Rule("not_hidden", NSLOCTEXT("twait", "NotHidden", "None that is hidden"), FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "hidden"}}, EPerm::Read, true);
	App.Model("t.w_order")
		.Field("name", Char())
		.Field("state", Char().Default("draft"))
		.Field("amount", Integer())
		.Field("weight", Float().Digits(2))
		.Field("ratio", Float())
		.Field("total", Integer().Compute(MakeWaitTotal).Depends({"amount"}).Stored())
		.Field("stage", Char().Default("draft"))                    // what visits keep; "state" is what no other record keeps
		.Field("mood", Char().Compute(MakeMood).Depends({"stage"})) // not stored
		.Method(MakeMood, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Order : Self)
		{
			Order.Set("mood", Order.Get("stage").AsStr() == "done" ? "glad" : "eager");
		}
	}).Field("parent_id", Many2one("t.w_order"))
		.Field("child_ids", One2many("t.w_order", "parent_id"))
		.Field("line_ids", One2many("t.w_line", "order_id"))
		.Field("part_ids", One2many("t.w_part", "order_id"))
		.Field("pieces", Integer().Compute(CountPieces).Depends({"line_ids", "part_ids"}).Stored())
		.Rule("not_forbidden", NSLOCTEXT("twait", "NotForbidden", "None that is forbidden"), FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "forbidden"}}, EPerm::Create, true)
		.Rule("not_too_much", NSLOCTEXT("twait", "NotTooMuch", "None of this very total"), FDomain{{.Field = "total", .OperatorCode = ST_NE, .Value = 1314}}, EPerm::Create, true)
		.AfterChange("_t_refuse_state", {"state"})
		.Method(RefuseState, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Order : Self)
		{
			if (Order.Get("state").AsStr() == "refused")
			{
				throw FError("no order is ever refused");
			}
			if (Order.Get("state").AsStr() == "renamed")
			{
				Order.Set("name", "bad"); // which the other method is told of
			}
		}
	}).AfterChange("_t_refuse_name", {"name"})
		.Method(RefuseName, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Order : Self)
		{
			if (Order.Get("name").AsStr() == "bad")
			{
				throw FError("no order is called bad");
			}
		}
	}).Method(MakeWaitTotal, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Order : Self)
		{
			if (Order.Get("amount").AsInt() == 13)
			{
				throw FError("no total of 13");
			}
			Order.Set("total", Order.Get("amount").AsInt() * 2);
		}
	}).Method(CountPieces, [](TCall<void()>& Self)
	{
		++GPiecesWorkedOut;
		for (const FRecordset&& Order : Self)
		{
			const int64_t Lines = Order.Related("line_ids").Num();
			const int64_t Parts = Order.Related("part_ids").Num();
			Order.Set("pieces", Lines + Parts);
		}
	}).Method(Base::Create, [](TCall<FRecordset(FVals)>& Self, FVals Vals)
	{
		const std::string Name = Vals.Has("name") ? std::string(Vals.Get("name").AsStr()) : std::string();
		if (Name == "one more")
		{
			Vals.Set("amount", FValue(Vals.Get("amount").AsInt() + 1));
		}
		BesidesMaking(Self.Env(), Name);
		return Self.Super(Vals);
	});
	// A line goes with its order, and hands the parts that are to be kept over to a spare line before it goes.
	App.Model("t.w_line").Field("name", Char()).Field("order_id", Many2one("t.w_order").OnDelete(Cascade)).Method(Base::Unlink, [](TCall<bool()>& Self)
	{
		const FEnv Env = Self.Env();
		const FRecordset Kept = Base::Search(Env["t.w_part"], FDomain{{.Field = "line_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Self.Ids())}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "kept"}});
		if (!Kept.IsEmpty())
		{
			const FRecordset Spare = Base::Create(Env["t.w_line"], Env.Vals({{"name", "spare"}}));
			for (const FRecordset&& Part : Kept)
			{
				Base::Write(Part, Env.Vals({{"line_id", FValue::Ref(Spare.Id())}})); // one record at a time: each waits
			}
		}
		return Self.Super();
	});
	App.Model("t.w_part").Field("name", Char()).Field("order_id", Many2one("t.w_order").OnDelete(Cascade)).Field("line_id", Many2one("t.w_line").OnDelete(Cascade));
	// Stands in the way of deleting its order, also by a link that is worked out from the first.
	App.Model("t.w_hold")
		.Field("order_id", Many2one("t.w_order").OnDelete(Restrict))
		.Field("best_id", Many2one("t.w_order").OnDelete(Restrict).Compute(MakeBest).Depends({"order_id"}).Stored())
		.Method(MakeBest, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Hold : Self)
		{
			Hold.Set("best_id", Hold.Get("order_id"));
		}
	});
	App.Model("t.w_note").Field("order_id", Many2one("t.w_order"));
	// What is on a shelf is in boxes, which are moved from one shelf to another.
	App.Model("t.w_item").Field("weight", Integer()).Field("box_id", Many2one("t.w_box").OnDelete(Cascade));
	App.Model("t.w_box").Field("shelf_id", Many2one("t.w_shelf").OnDelete(Cascade)).Field("item_ids", One2many("t.w_item", "box_id"));
	App.Model("t.w_shelf").Field("box_ids", One2many("t.w_box", "shelf_id")).Field("load", Integer().Compute(MakeLoad).Depends({"box_ids.item_ids.weight"}).Stored()).Method(MakeLoad, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Shelf : Self)
		{
			int64_t Load = 0;
			for (const FRecordset&& Item : Shelf.Mapped("box_ids.item_ids"))
			{
				Load += Item.Get("weight").AsInt();
			}
			Shelf.Set("load", Load);
		}
	});
	// Keeps what it is told by the order it is linked to, and by its labels.
	App.Model("t.w_visit")
		.Field("name", Char())
		.Field("order_id", Many2one("t.w_order"))
		.Field("label_ids", Many2many("t.w_label"))
		.Field("order_stage", Related("order_id.stage").Stored())
		.Field("order_mood", Related("order_id.mood").Stored())
		.Field("letters", Integer().Compute(CountLetters).Depends({"label_ids.name"})) // not stored, as many share a label
		.Field("letters_kept", Integer().Compute(KeepLetters).Depends({"letters"}).Stored())
		.Method(KeepLetters, [](TCall<void()>& Self)
	{
		++GLettersKept;
		for (const FRecordset&& Visit : Self)
		{
			Visit.Set("letters_kept", Visit.Get("letters"));
		}
	}).Method(CountLetters, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Visit : Self)
		{
			int64_t Letters = 0;
			for (const FRecordset&& Label : Visit.Related("label_ids"))
			{
				Letters += NumberAs<int64_t>(Label.Get("name").AsStr().size());
			}
			Visit.Set("letters", Letters);
		}
	});
	App.Model("t.w_label").Field("name", Char());
	App.Model("t.w_tag").Field("name", Char()).Unique("name_uniq", {"name"}, "That name is taken");
	App.Model("t.w_code").Field("name", Char()).Field("code", Char().Compute(MakeWaitCode).Depends({"name"}).Stored()).Unique("code_uniq", {"code"}, "That code is taken").Method(MakeWaitCode, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Code : Self)
		{
			Code.Set("code", Code.Get("name"));
		}
	});
}

// A field that starts as a text no database could hold.
STRATA_STATIC_APP(AppTwaitzero, "twaitzero", "1.0", "")
{
	App.Model("t.w_zero").Field("name", Char().Default(FValue(std::string_view("a\0b", 3))));
}

// A table whose column keeps a day, and the same table of another app, where it keeps a moment.
STRATA_STATIC_APP(AppTwaitday, "twaitday", "1.0", "")
{
	App.Model("t.w_day").Field("name", Char()).Field("at", Date());
}
STRATA_STATIC_APP(AppTwaitmoment, "twaitmoment", "1.0", "")
{
	App.Model("t.w_day").Field("name", Char()).Field("at", Datetime());
}

namespace
{
	// Writes `Values` to each of the records in a step of its own, as a loop that goes on after a refusal does. Gives the
	// names of the records whose step was refused, each with the reason.
	FStrings WriteEachInItsStep(const FEnv& Env, const FRecordset& Records, const std::vector<FVals>& Values)
	{
		FStrings Refused;
		for (uint32_t At = 0; At < Records.Num(); ++At)
		{
			try
			{
				Env.Atomic([&]
				{ Base::Write(Records[At], Values.at(At)); });
			}
			catch (const FError& Refusal)
			{
				Refused.push_back(std::string(Records[At].Get("name").AsStr()) + ": " + Refusal.what());
			}
		}
		return Refused;
	}

	// How many records of a model meet the conditions, asked by somebody else: what is committed.
	int64_t Saved(const char* Model, const FDomain& Conditions)
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Other)
		{ Count = Base::SearchCount(Other[Model], Conditions); });
		return Count;
	}
	// What a text field of a model's records holds, in the order they were made, read by somebody else.
	FStrings SavedTexts(const char* Model, const char* Field = "name")
	{
		FStrings Texts;
		AsSystem([&](FEnv& Other)
		{
			for (const FRecordset&& Record : Base::Search(Other[Model], FDomain().OrderBy("id")))
			{
				Texts.emplace_back(Record.Get(Field).AsStr());
			}
		});
		return Texts;
	}

	void DeletingTests()
	{
		Run("deleting: who points at a record is asked of the database once every write that waited is there", []
		{
			Begin({"twait"});
			AsSystem([&](FEnv& Env)
			{
				const auto Order = [&](const char* Name)
				{ return Base::Create(Env["t.w_order"], Env.Vals({{"name", Name}})); };
				const auto MoveTo = [&](const FRecordset& Record, const FRecordset& To)
				{ Base::Write(Record, Env.Vals({{"order_id", FValue::Ref(To.Id())}})); };
				const FRecordset Old = Order("old");
				const FVals AtOld = Env.Vals({{"order_id", FValue::Ref(Old.Id())}});
				const FRecordset Line = Base::Create(Env["t.w_line"], AtOld);
				const FRecordset Hold = Base::Create(Env["t.w_hold"], AtOld);
				const FRecordset Note = Base::Create(Env["t.w_note"], AtOld);
				Env.Commit();
				// What was moved away from a record does not go with it, does not stand in its way, and keeps its new place.
				const FRecordset New = Order("new");
				for (const FRecordset& Moved : {Line, Hold, Note})
				{
					MoveTo(Moved, New); // each waits
				}
				CHECK(Base::Unlink(Old));
				CHECK_EQ(Note.Related("order_id").Ids(), New.Ids());
				Env.Commit();
				for (const char* Model : {"t.w_line", "t.w_hold", "t.w_note"})
				{
					CHECK_EQ(Saved(Model, FDomain{{"order_id", ST_EQ, New.Id()}}), 1);
				}
				// What was moved to a record is its own when that one is deleted: it stands in the way, ...
				const FRecordset Held = Order("held");
				MoveTo(Hold, Held);
				CHECK_ERROR("1 t.w_hold record still refers to it", Base::Unlink(Held));
				Env.Rollback();
				// ... goes with it, or lets go of it.
				const FRecordset Doomed = Order("doomed");
				MoveTo(Line, Doomed);
				MoveTo(Note, Doomed);
				CHECK(Base::Unlink(Doomed));
				CHECK(Line.Exists().IsEmpty() && Note.Related("order_id").IsEmpty());
				Env.Commit();
				CHECK_EQ(Saved("t.w_line", FDomain()), 0);
				CHECK_EQ(Saved("t.w_note", FDomain{{"order_id", ST_EQ, false}}), 1);
			});
		});

		Run("deleting: what a record's own unlink moved away just before stays, and nothing is worked out for a record on its way out", []
		{
			Begin({"twait"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = Base::Create(Env["t.w_order"], Env.Vals({{"name", "going"}}));
				const FVals OfOrder = Env.Vals({{"order_id", FValue::Ref(Order.Id())}});
				const FRecordset Line = Base::Create(Env["t.w_line"], OfOrder);
				Base::Create(Env["t.w_part"], OfOrder);
				const FRecordset Kept = Base::Create(Env["t.w_part"], Env.Vals({{"name", "kept"}, {"line_id", FValue::Ref(Line.Id())}}));
				const FRecordset Lost = Base::Create(Env["t.w_part"], Env.Vals({{"name", "lost"}, {"line_id", FValue::Ref(Line.Id())}}));
				Env.Commit();
				CHECK_EQ(Order.Get("pieces").AsInt(), 2);
				const int Counted = GPiecesWorkedOut;
				CHECK(Base::Unlink(Order)); // its line goes with it, then its part
				Env.Commit();
				CHECK_EQ(GPiecesWorkedOut, Counted);
				CHECK(Lost.Exists().IsEmpty());
				CHECK_EQ(Saved("t.w_part", FDomain{{"line_id.name", ST_EQ, "spare"}, {"id", ST_EQ, Kept.Id()}}), 1);
				CHECK_EQ(Saved("t.w_part", FDomain()), 1);
			});
		});
	}

	void SearchingTests()
	{
		Run("searching: a record just put under another is found below it, counted there and in its totals", []
		{
			Begin({"twait"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Orders = Env["t.w_order"];
				const FRecordset Child = Base::Create(Orders, Env.Vals({{"name", "child"}}));
				Env.Commit();
				const auto Below = [&](const FRecordset& Top)
				{ return FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = Top.Id()}}; };
				const auto Under = [&](const FRecordset& Top)
				{
					const FRecordset Parent = Base::Create(Orders, Env.Vals({{"name", "parent"}}));
					Base::Write(Parent, Env.Vals({{"parent_id", FValue::Ref(Top.Id())}}));
					Base::Write(Child, Env.Vals({{"parent_id", FValue::Ref(Parent.Id())}})); // waits
					return Parent;
				};
				const FRecordset Top = Base::Create(Orders, Env.Vals({{"name", "top"}}));
				CHECK_EQ(Base::Search(Orders, Below(Top)).Num(), 1U);
				const FRecordset First = Under(Top);
				CHECK_EQ(Base::Search(Orders, Below(Top).OrderBy("id")).Ids(), Sorted({Child.Id(), Top.Id(), First.Id()}));
				const FRecordset Second = Under(First);
				CHECK_EQ(Base::SearchCount(Orders, Below(Top)), 4);
				Under(Second);
				CHECK_EQ(Orders.ReadGroup(Below(Top), {}, {"__count"}).at(0).at(0).AsInt(), 5);
			});
		});
	}

	void StepTests()
	{
		Run("steps: a change that a method refuses is taken back with its own step, which is the one that fails", []
		{
			Begin({"twait"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Orders = Env["t.w_order"];
				const FRecordset Three = Orders.CreateMany({Env.Vals({{"name", "one"}}), Env.Vals({{"name", "two"}}), Env.Vals({{"name", "three"}})});
				Env.Commit();
				// Told of afterwards: the first one's new state is refused.
				CHECK_EQ(WriteEachInItsStep(Env, Three, {Env.Vals({{"state", "refused"}}), Env.Vals({{"state", "fine"}}), Env.Vals({{"state", "fine"}})}), FStrings{"one: no order is ever refused"});
				Env.Commit();
				CHECK_EQ(Saved("t.w_order", FDomain{{"state", ST_EQ, "refused"}}), 0);
				CHECK_EQ(Saved("t.w_order", FDomain{{"state", ST_EQ, "fine"}}), 2);
				// Worked out afterwards: the second one's total cannot be.
				CHECK_EQ(WriteEachInItsStep(Env, Three, {Env.Vals({{"amount", 1}}), Env.Vals({{"amount", 13}}), Env.Vals({{"amount", 3}})}), FStrings{"two: no total of 13"});
				Env.Commit();
				CHECK_EQ(Saved("t.w_order", FDomain{{"amount", ST_EQ, 13}}), 0);
				CHECK_EQ(Saved("t.w_order", FDomain{{"total", ST_GT, 0}}), 2);
				// Without a step around it the refusal comes with whatever sends the change, and again with the commit.
				Base::Write(Three[0], Env.Vals({{"state", "refused"}}));
				CHECK_ERROR("no order is ever refused", Base::SearchCount(Orders, FDomain()));
				CHECK_ERROR("no order is ever refused", Env.Commit());
				Base::Write(Three[0], Env.Vals({{"state", "fine"}}));
				Env.Commit();
				CHECK_EQ(Saved("t.w_order", FDomain{{"state", ST_EQ, "fine"}}), 3);
				// What a method changed before another refused waits with the rest, as what it was before all of it.
				Base::Write(Three[0], Env.Vals({{"state", "renamed"}}));
				Base::Write(Three[1], Env.Vals({{"state", "refused"}}));
				CHECK_ERROR("no order is ever refused", Env.Commit());
				Base::Write(Three[1], Env.Vals({{"state", "fine"}}));
				CHECK_ERROR("no order is called bad", Env.Commit());
				Env.Rollback();
				CHECK_EQ(SavedTexts("t.w_order"), (FStrings{"one", "two", "three"}));
			});
		});

		Run("steps: what the database refuses of a worked-out value is refused to the step that made it", []
		{
			Begin({"twait"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Codes = Env["t.w_code"];
				Base::Create(Codes, Env.Vals({{"name", "A"}}));
				const FRecordset Three = Codes.CreateMany({Env.Vals({{"name", "one"}}), Env.Vals({{"name", "two"}}), Env.Vals({{"name", "three"}})});
				Env.Commit();
				const FStrings Refused = WriteEachInItsStep(Env, Three, {Env.Vals({{"name", "B"}}), Env.Vals({{"name", "A"}}), Env.Vals({{"name", "C"}})});
				CHECK(Refused.size() == 1 && Has(Refused.at(0), "two: ") && Has(Refused.at(0), "That code is taken"));
				Env.Commit();
				CHECK_EQ(SavedTexts("t.w_code", "code"), (FStrings{"A", "B", "two", "C"}));
				// Made with others, in a step of its own inside their making: only that step is refused.
				Base::Create(Env["t.w_tag"], Env.Vals({{"name", "A"}}));
				const FRecordset Made = Env["t.w_order"].CreateMany({Env.Vals({{"name", "plain"}}), Env.Vals({{"name", "with twin"}}), Env.Vals({{"name", "plain"}})});
				Env.Commit();
				CHECK(Made.Num() == 3 && GTwinsRefused >= 1); // once more where the records are made anew, each step by itself
				CHECK_EQ(Saved("t.w_order", FDomain()), 3);
				CHECK_EQ(Saved("t.w_tag", FDomain()), 1);
			});
		});
	}

	void BatchTests()
	{
		Run("batches: when one fails, what all of them did is taken back, in the database and in what the work around them holds", []
		{
			Begin({"twait"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Orders = Env["t.w_order"];
				const FRecordset Three = Orders.CreateMany({Env.Vals({{"name", "one"}, {"amount", 1}}), Env.Vals({{"name", "two"}, {"amount", 1}}), Env.Vals({{"name", "three"}, {"amount", 1}})});
				Env.Commit();
				Base::Write(Three[0], Env.Vals({{"state", "before"}})); // the work around the batches stays
				int Batches = 0;
				const auto ChangeAndFail = [&](const FRecordset& Batch)
				{
					Base::Write(Batch, Batch.Env().Vals({{"name", "changed"}})); // one record: it waits
					if (++Batches == 2)
					{
						Base::Write(Batch.Env()["t.w_order"].Browse(Three.Ids()), Batch.Env().Vals({{"amount", 5}})); // several: their totals wait
						throw FError("stop here");
					}
				};
				CHECK_ERROR("stop here", Orders.ForEachBatch(FDomain(), 1, ChangeAndFail));
				CHECK_EQ(Batches, 2);
				CHECK_EQ(NamesOf(Three), (FStrings{"one", "two", "three"}));
				CHECK(Three[0].Get("amount").AsInt() == 1 && Three[0].Get("state").AsStr() == "before");
				Env.Commit();
				CHECK_EQ(SavedTexts("t.w_order"), (FStrings{"one", "two", "three"}));
				CHECK_EQ(Saved("t.w_order", FDomain{{"amount", ST_EQ, 1}, {"total", ST_EQ, 2}}), 3);
				CHECK_EQ(Saved("t.w_order", FDomain{{"state", ST_EQ, "before"}}), 1);
				// The same for work lent the transaction in one piece.
				Core::FEnv* Mine = Core::Owner(Env.Raw());
				Core::FEnv Other(Mine->OwningDatabase);
				const FEnv Theirs(&Other.Abi);
				CHECK_ERROR("stop there", Core::WorkInTransactionOf(*Mine, Other, [&]
				{
					Base::Write(Theirs["t.w_order"].Browse(Three.Ids()), Theirs.Vals({{"amount", 7}}));
					throw FError("stop there");
				}));
				CHECK_EQ(Three[1].Get("amount").AsInt(), 1);
				Env.Commit();
				CHECK_EQ(Saved("t.w_order", FDomain{{"amount", ST_EQ, 1}, {"total", ST_EQ, 2}}), 3);
			});
		});

		Run("batches: after them the work around them asks again what it may do, also when it had changed rights itself", []
		{
			Begin({"twait"});
			const auto Handle = Host::NewEnvAs(2);
			const FEnv Env(Handle.get());
			Base::Create(Env.Sudo()["t.w_order"], Env.Vals({{"name", "one"}}));
			const auto MayReadNotes = [](const FEnv& In)
			{
				try
				{
					return Base::SearchCount(In["t.w_note"], FDomain()) == 0;
				}
				catch (const FAccessError&)
				{
					return false;
				}
			};
			const FRecordset Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "No notes"}})); // rights changed by the work itself
			CHECK(MayReadNotes(Env));
			Env["t.w_order"].ForEachBatch(FDomain(), 10, [&](const FRecordset& Batch)
			{
				const FEnv In = Batch.Env();
				Base::Create(In["ir.model.access"], In.Vals({{"name", "notes"}, {"model_id", FValue::Ref(In.Ref("twait.model_t_w_note").Id())}, {"group_id", FValue::Ref(Role.Id())}, {"mode", "forbid"}, {"perm_read", true}}));
				Base::Write(In["res.users"].Browse({2}), In.Vals({{"group_ids", FValue::Ids({In.Ref("base.group_system").Id(), Role.Id()})}}));
			});
			CHECK(!MayReadNotes(Env));
		});
	}

	void MadeTogetherTests()
	{
		Run("records made together: one that was taken back or deleted again meanwhile is not asked for at the end", []
		{
			Begin({"twait"});
			const auto Handle = Host::NewEnvAs(2);
			const FEnv Env(Handle.get());
			const FRecordset Orders = Env["t.w_order"];
			// One the rule does not let through is refused whatever else is deleted or taken back meanwhile: another order, or the
			// first line there ever was, which has the number of the first order.
			CHECK_ACCESS("", Orders.CreateMany({Env.Vals({{"name", "forbidden"}}), Env.Vals({{"name", "with a brief line"}})}));
			CHECK_ACCESS("", Orders.CreateMany({Env.Vals({{"name", "forbidden"}}), Env.Vals({{"name", "brief"}})}));
			CHECK_ACCESS("", Orders.CreateMany({Env.Vals({{"name", "forbidden"}}), Env.Vals({{"name", "tries"}})}));
			CHECK_EQ(Orders.CreateMany({Env.Vals({{"name", "plain"}}), Env.Vals({{"name", "tries"}}), Env.Vals({{"name", "brief"}})}).Num(), 3U);
			Env.Commit();
			CHECK_EQ(SavedTexts("t.w_order"), (FStrings{"plain", "tries", "brief"}));
			// What the rule does not let through is still refused, and the others with it.
			CHECK_ACCESS("", Orders.CreateMany({Env.Vals({{"name", "plain"}}), Env.Vals({{"name", "forbidden"}})}));
			Env.Commit();
			CHECK_EQ(Saved("t.w_order", FDomain()), 3);
		});

		Run("records made together: a step that is refused is taken back alone, and what the others were given counts once", []
		{
			Begin({"twait"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Orders = Env["t.w_order"];
				GTwinsRefused = 0;
				// The first makes the tag; the second's step is refused by the database, and the third takes back a step itself.
				const FRecordset Made = Orders.CreateMany({Env.Vals({{"name", "one more"}, {"amount", 1}}), Env.Vals({{"name", "with twin"}}), Env.Vals({{"name", "with twin"}}), Env.Vals({{"name", "tries"}})});
				CHECK_EQ(NamesOf(Made), (FStrings{"one more", "with twin", "with twin", "tries"}));
				CHECK_EQ(Made[0].Get("amount").AsInt(), 2);
				CHECK_EQ(Made[0].Get("total").AsInt(), 4);
				CHECK(GTwinsRefused >= 1); // once more where they are made anew, each step by itself
				Env.Commit();
				CHECK_EQ(SavedTexts("t.w_tag"), FStrings{"A"});
				CHECK_EQ(SavedTexts("t.w_order"), (FStrings{"one more", "with twin", "with twin", "tries"}));
				CHECK_EQ(Saved("t.w_order", FDomain{{"amount", ST_EQ, 2}}), 1);
			});
		});

		Run("records made together: whether a record may be read is asked again once it changed", []
		{
			Begin({"twait"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Orders = Env["t.w_order"];
				Base::Create(Orders, Env.Vals({{"name", "first"}}));
				CHECK_EQ(Orders.CreateMany({Env.Vals({{"name", "plain"}}), Env.Vals({{"name", "hides the first"}})}).Num(), 2U);
			});
		});

		Run("records made together: whether a record is there is asked again once one was deleted or made", []
		{
			Begin({"twait"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Before = Env["t.w_order"].CreateMany({Env.Vals({{"name", "first"}}), Env.Vals({{"name", "other"}})});
				Env["t.w_order"].CreateMany({Env.Vals({{"name", "deletes the first"}}), Env.Vals({{"name", "below"}, {"parent_id", FValue::Ref(Before[1].Id())}})});
				Env.Commit();
			});
			CHECK_EQ(Saved("t.w_order", FDomain{{"name", ST_EQ, "first"}}), 0);
			CHECK_EQ(Saved("t.w_order", FDomain{{"name", ST_NE, "first"}}), 4);
		});

		Run("records made together: the work is neither committed nor given up in the middle of them", []
		{
			Begin({"twait"});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Orders = Env["t.w_order"];
				Base::Create(Orders, Env.Vals({{"name", "before"}}));
				for (const char* Ending : {"commits", "gives up", "host commits", "host gives up"})
				{
					CHECK_ERROR("not from inside it", Orders.CreateMany({Env.Vals({{"name", "plain"}}), Env.Vals({{"name", Ending}})}));
					CHECK_EQ(NamesOf(Base::Search(Orders, FDomain())), FStrings{"before"});
				}
				Env.Rollback();
				CHECK_EQ(Saved("t.w_order", FDomain()), 0);
				// One made by itself may: nothing is open around it.
				Base::Create(Orders, Env.Vals({{"name", "kept"}}));
				Base::Create(Orders, Env.Vals({{"name", "commits"}}));
				Env.Rollback();
				CHECK_EQ(SavedTexts("t.w_order"), FStrings{"kept"});
				Base::Create(Orders, Env.Vals({{"name", "dropped"}}));
				Base::Create(Orders, Env.Vals({{"name", "gives up"}}));
				Env.Commit();
				CHECK_EQ(SavedTexts("t.w_order"), (FStrings{"kept", "gives up"}));
			});
		});
	}

	void KeptCopyTests()
	{
		Run("saving: a text with a zero byte is refused as a field's own default too", []
		{
			Begin({});
			std::string Why;
			CHECK(!Install({"twaitzero"}, &Why) && Has(Why, "takes UTF-8 text without zero bytes"));
		});

		Run("connections: none keeps what it knew of a table that went and came back with another kind of column, waiting or at work meanwhile", []
		{
			for (const bool bAtWork : {false, true})
			{
				Begin({"twaitday"});
				{ // two connections learn the kind of the column, and wait: whoever uninstalls takes one, and the other is left
					const std::array<Host::FEnvPtr, 2> Learners{{Host::NewEnv(), Host::NewEnv()}};
					for (const Host::FEnvPtr& Learner : Learners)
					{
						const FEnv Env(Learner.get());
						Base::Create(Env["t.w_day"], Env.Vals({{"name", "a day"}, {"at", "2026-01-02"}}));
					}
					for (const Host::FEnvPtr& Learner : Learners)
					{
						FEnv(Learner.get()).Commit();
					}
				}
				{
					const auto Handle = Host::NewEnv();
					const FEnv AtWork(Handle.get());
					if (bAtWork)
					{
						CHECK_EQ(Base::SearchCount(AtWork["res.groups"], FDomain{{"id", ST_EQ, 0}}), 0); // the same connection, on something else
					}
					std::string Why;
					CHECK(Host::Uninstall("twaitday", Why));
					CHECK(Install({"twaitmoment"}));
				}
				// Every connection that waits is put to work at once: whichever knew the table is among them.
				std::vector<Host::FEnvPtr> Handles;
				for (int Count = 0; Count < 8; ++Count)
				{
					Handles.push_back(Host::NewEnv());
					const FEnv Env(Handles.back().get());
					Base::Create(Env["t.w_day"], Env.Vals({{"name", "a moment"}, {"at", "2026-01-02 10:20:30"}}));
				}
				for (const Host::FEnvPtr& Handle : Handles)
				{
					FEnv(Handle.get()).Commit();
				}
				CHECK_EQ(Saved("t.w_day", FDomain{{"at", ST_EQ, "2026-01-02 10:20:30"}}), 8);
			}
		});
	}

	// What an environment holds of a record is a copy of the version it read, and goes back to storage only while the record
	// still is that version.
	void ClashTests()
	{
		const char* const Clash = "Somebody else changed the same records at the same time: try again";
		Run("clashes: a record somebody else changed or deleted since it was read is not changed from the old copy; one never read is", [=]
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			std::vector<int64_t> Ids;
			for (const char* Name : {"changed", "deleted", "unread", "as it was", "changed, to delete"})
			{
				Ids.push_back(Base::Create(Mine["t.w_order"], Mine.Vals({{"name", Name}})).Id());
			}
			Mine.Commit();
			const auto Of = [&](const FEnv& Env, size_t Which)
			{ return Env["t.w_order"].Browse({Ids.at(Which)}); };
			// Each time: read here, changed there, and then changed here from what was read. A clash takes this work's step back,
			// and with it every copy it held: it starts again from what is stored.
			std::vector<size_t> AreRead{0, 1, 3, 4};
			const auto ReadThenTheirs = [&](const std::function<void()>& TheirChange)
			{
				for (const size_t Read : AreRead)
				{
					CHECK(!Of(Mine, Read).Get("name").AsStr().empty());
				}
				TheirChange();
				Theirs.Commit();
			};
			ReadThenTheirs([&]
			{
				Base::Write(Of(Theirs, 0), Theirs.Vals({{"amount", 5}}));
				Base::Write(Of(Theirs, 2), Theirs.Vals({{"amount", 5}}));
			});
			// One record's change may wait in memory: the clash is then found when it is sent, with the commit at the latest.
			const auto WriteAndKeep = [&](size_t Which)
			{
				Base::Write(Of(Mine, Which), Mine.Vals({{"name", "mine"}}));
				Mine.Commit();
			};
			CHECK_ERROR(Clash, WriteAndKeep(0));
			Mine.Rollback();
			ReadThenTheirs([&]
			{ Base::Write(Of(Theirs, 0), Theirs.Vals({{"amount", 6}})); });
			CHECK_ERROR(Clash, Base::Write(Mine["t.w_order"].Browse({Ids.at(3), Ids.at(0)}), Mine.Vals({{"name", "both"}}))); // one of several
			Mine.Rollback();
			ReadThenTheirs([&]
			{ Base::Write(Of(Theirs, 4), Theirs.Vals({{"state", "done"}})); });
			CHECK_ERROR(Clash, Base::Unlink(Of(Mine, 4))); // read as a draft: it is one no longer
			Mine.Rollback();
			ReadThenTheirs([&]
			{ Base::Unlink(Of(Theirs, 1)); });
			CHECK_ERROR(Clash, WriteAndKeep(1));
			Mine.Rollback();
			std::erase(AreRead, size_t{1}); // it is gone
			Base::Write(Of(Mine, 2), Mine.Vals({{"name", "never read"}})); // nothing was read of it: changed as it is
			Base::Write(Of(Mine, 3), Mine.Vals({{"name", "still it"}}));
			Base::Write(Of(Mine, 3), Mine.Vals({{"amount", 2}})); // its own change left it the version it read
			// Done again from what is stored now, the same work goes through.
			CHECK_EQ(Of(Mine, 0).Get("amount").AsInt(), int64_t(6));
			Base::Write(Of(Mine, 0), Mine.Vals({{"name", "mine"}}));
			Mine.Commit();
			CHECK_EQ(SavedTexts("t.w_order"), (FStrings{"mine", "never read", "still it", "changed, to delete"}));
			CHECK_EQ(Saved("t.w_order", FDomain{{"amount", ST_EQ, 5}}) + Saved("t.w_order", FDomain{{"amount", ST_EQ, 6}}), 2);
			CHECK_EQ(Saved("t.w_order", FDomain{{"amount", ST_EQ, 2}, {"name", ST_EQ, "still it"}}), 1);
			// A step taken back for a reason of its own lets nobody go on from an old copy read before it (623).
			ReadThenTheirs([&]
			{ Base::Write(Of(Theirs, 0), Theirs.Vals({{"amount", 11}})); });
			CHECK_ERROR("not this", Mine.Atomic([&]
			{
				Base::Write(Of(Mine, 3), Mine.Vals({{"name", "in the step"}}));
				throw FError("not this");
			}));
			CHECK_ERROR(Clash, WriteAndKeep(0));
			Mine.Rollback();
			CHECK_EQ(Of(Mine, 0).Get("amount").AsInt(), int64_t(11));
			// Caught by whoever met it, the clash is there still: the work is not saved, or it is taken back as far as it goes (758).
			ReadThenTheirs([&]
			{ Base::Write(Of(Theirs, 3), Theirs.Vals({{"state", "done"}})); });
			const auto GoOnAfterAll = [&](bool bInStep)
			{
				Base::Write(Of(Mine, 4), Mine.Vals({{"amount", bInStep ? 8 : 7}}));
				if (bInStep)
				{
					CHECK_ERROR(Clash, Mine.Atomic([&]
					{ Base::Unlink(Of(Mine, 3)); }));
				}
				else
				{
					CHECK_ERROR(Clash, Base::Unlink(Of(Mine, 3)));
				}
				Mine.Atomic([&]
				{ Base::Write(Of(Mine, 2), Mine.Vals({{"amount", 9}})); }); // a step after it, kept or not, changes nothing about that
				Mine.Commit();
			};
			CHECK_ERROR(Clash, GoOnAfterAll(false));
			Mine.Rollback();
			CHECK_EQ(Of(Mine, 4).Get("amount").AsInt() + Of(Mine, 2).Get("amount").AsInt(), int64_t(5));
			ReadThenTheirs([&]
			{ Base::Write(Of(Theirs, 3), Theirs.Vals({{"state", "draft"}})); });
			GoOnAfterAll(true); // the step was taken back: what was read before it is read again
			CHECK_EQ(Of(Mine, 4).Get("amount").AsInt() + Of(Mine, 2).Get("amount").AsInt(), int64_t(17));
		});

		Run("clashes: records taken before they are looked at are read as they are then, and changed without a clash", []
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			const int64_t First = Base::Create(Mine["t.w_order"], Mine.Vals({{"name", "a"}})).Id();
			const int64_t Second = Base::Create(Mine["t.w_order"], Mine.Vals({{"name", "b"}})).Id();
			const FRecordset Made = Mine["t.w_order"].Browse({Second, First}); // not in the order of their ids: they are taken in it all the same
			Mine.Commit();
			CHECK(Made[0].Get("name").AsStr() == "b" && Made[1].Get("name").AsStr() == "a"); // read, as work that decides from them does
			Base::Write(Theirs["t.w_order"].Browse(Made.Ids()), Theirs.Vals({{"amount", 3}}));
			Theirs.Commit();
			Base::Write(Made[0], Mine.Vals({{"state", "waits"}})); // what waits in memory is sent before they are taken: refused, as it came from the old copy
			CHECK_ERROR("Somebody else changed the same records at the same time: try again", Made.LockForChange());
			Mine.Rollback();
			Made.LockForChange();
			CHECK(Made[0].Get("amount").AsInt() == 3 && Made[1].Get("amount").AsInt() == 3); // as the one before left them
			Base::Write(Made, Mine.Vals({{"amount", 2}}));
			Mine.Commit();
			CHECK_EQ(Saved("t.w_order", FDomain{{"amount", ST_EQ, 2}}), 2);
		});

		Run("clashes: a record taken once more is not read again itself, but who is in its lists is", []
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			const FRecordset Order = Base::Create(Mine["t.w_order"], Mine.Vals({{"name", "taken"}}));
			Mine.Commit();
			Order.LockForChange();
			Base::Write(Order, Mine.Vals({{"amount", 4}}));
			CHECK(Order.Related("child_ids").IsEmpty());
			Base::Create(Theirs["t.w_order"], Theirs.Vals({{"name", "below"}, {"parent_id", FValue::Ref(Order.Id())}}));
			Theirs.Commit();
			Order.LockForChange();
			CHECK_EQ(Order.Related("child_ids").Num(), 1U);
			CHECK_EQ(Order.Get("amount").AsInt(), 4);
			Mine.Commit();
			CHECK_EQ(Saved("t.w_order", FDomain{{"total", ST_EQ, 8}}), 1);
		});

		Run("clashes: a change is counted where somebody else has moved the record meanwhile, not where it was read", []
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			// Made by the other, so that the shelf the box goes to is one this side has read nothing of: else it would be a clash.
			const st_id After = Base::Create(Theirs["t.w_shelf"], Theirs.Vals({})).Id();
			const FRecordset Before = Mine["t.w_shelf"].Browse({Base::Create(Theirs["t.w_shelf"], Theirs.Vals({})).Id()});
			const FRecordset Box = Mine["t.w_box"].Browse({Base::Create(Theirs["t.w_box"], Theirs.Vals({{"shelf_id", FValue::Ref(Before.Id())}})).Id()});
			const FRecordset Item = Mine["t.w_item"].Browse({Base::Create(Theirs["t.w_item"], Theirs.Vals({{"box_id", FValue::Ref(Box.Id())}, {"weight", 5}})).Id()});
			Theirs.Commit();
			CHECK(Box.Related("shelf_id").Id() == Before.Id() && Before.Get("load").AsInt() == 5 && Item.Get("weight").AsInt() == 5);
			Base::Write(Theirs["t.w_box"].Browse({Box.Id()}), Theirs.Vals({{"shelf_id", FValue::Ref(After)}}));
			Theirs.Commit();
			Base::Write(Item, Mine.Vals({{"weight", 7}}));
			Mine.Commit();
			CHECK_EQ(Saved("t.w_shelf", FDomain{{"load", ST_EQ, 7}, {"id", ST_EQ, FValue::Ref(After)}}), 1);
			CHECK_EQ(Saved("t.w_shelf", FDomain{{"load", ST_EQ, 0}, {"id", ST_EQ, FValue::Ref(Before.Id())}}), 1);
		});

		Run("clashes: a record taken after somebody else changed it is read as they left it and changed without a clash; who comes then waits", []
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const Host::FEnvPtr LateHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			const FEnv Late(LateHandle.get());
			const int64_t Id = Base::Create(Mine["t.w_order"], Mine.Vals({{"name", "taken"}})).Id();
			Mine.Commit();
			const FRecordset Order = Mine["t.w_order"].Browse({Id});
			CHECK_EQ(Order.Get("amount").AsInt(), int64_t(0)); // a copy of the version read
			Base::Write(Theirs["t.w_order"].Browse({Id}), Theirs.Vals({{"amount", 3}}));
			Theirs.Commit();
			Order.LockForChange();
			CHECK_EQ(Order.Get("amount").AsInt(), int64_t(3)); // read again, as they left it
			// Who adds to the number now waits until this work ends, and adds to what it left.
			std::thread Adding([&]
			{
				Late["t.w_order"].Browse({Id}).Increment("amount", 1);
				Late.Commit();
			});
			std::this_thread::sleep_for(std::chrono::milliseconds(200)); // whether it waits by now or comes later, the answer is the same
			Base::Write(Order, Mine.Vals({{"amount", Order.Get("amount").AsInt() * 10}}));
			Mine.Commit(); // taken as it is now: no clash with the version read before
			Adding.join();
			CHECK_EQ(Saved("t.w_order", FDomain{{"amount", ST_EQ, 31}}), 1);
		});

		Run("clashes: records read a batch at a time are copies of the version read too", [=]
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			for (const char* Name : {"first", "second"})
			{
				Base::Create(Mine["t.w_order"], Mine.Vals({{"name", Name}}));
			}
			Mine.Commit();
			Mine["t.w_order"].ForEachBatch(FDomain(), 10, [&](const FRecordset& Batch)
			{
				CHECK_EQ(Batch.Num(), uint32_t(2));
				Base::Write(Theirs["t.w_order"].Browse(Batch.Ids()), Theirs.Vals({{"amount", 7}}));
				Theirs.Commit();
				CHECK_ERROR(Clash, Base::Write(Batch, Mine.Vals({{"name", "mine"}})));
			});
			Mine.Rollback();
			CHECK_EQ(Saved("t.w_order", FDomain{{"amount", ST_EQ, 7}}), 2);
			CHECK_EQ(Saved("t.w_order", FDomain{{"name", ST_EQ, "mine"}}), 0);
		});

		Run("clashes: after a commit, and of a record a number was added to, what was read before is read again", []
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			const int64_t Id = Base::Create(Mine["t.w_order"], Mine.Vals({{"name", "first"}})).Id();
			const FRecordset Order = Mine["t.w_order"].Browse({Id});
			const FRecordset TheirOrder = Theirs["t.w_order"].Browse({Id});
			CHECK_EQ(Order.Get("name").AsStr(), "first");
			Mine.Commit();
			Base::Write(TheirOrder, Theirs.Vals({{"name", "second"}}));
			Theirs.Commit();
			CHECK_EQ(Order.Get("name").AsStr(), "second"); // not the copy from before its own commit
			Base::Write(TheirOrder, Theirs.Vals({{"name", "third"}}));
			Theirs.Commit();
			CHECK_EQ(Order.Increment("amount", 4), int64_t(0)); // adding clashes with nobody: each waits for the one before
			CHECK_EQ(Order.Get("name").AsStr(), "third");       // and the record is this work's own from there, read as it is now
			Base::Write(Order, Mine.Vals({{"state", "counted"}}));
			Mine.Commit();
			CHECK_EQ(Saved("t.w_order", FDomain{{"name", ST_EQ, "third"}, {"amount", ST_EQ, 4}, {"state", ST_EQ, "counted"}}), 1);
		});
	}

	void AddingTests()
	{
		Run("adding: amounts are added to many records in one step, each its own, a record twice gets both, kept to the field's digits", []
		{
			Begin({"twait"});
			const Host::FEnvPtr Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const st_id First = Base::Create(Env["t.w_order"], Env.Vals({{"name", "first"}, {"weight", 1.0}})).Id();
			const st_id Second = Base::Create(Env["t.w_order"], Env.Vals({{"name", "second"}})).Id();
			Env.Commit();
			const FRecordset Both = Env["t.w_order"].Browse({Second, First});
			Both.AddTo("weight", {1.125, 0.5}); // the second's amount first, as the records are given
			CHECK_EQ(Env["t.w_order"].Browse({First}).Get("weight").AsFloat(), 1.5);
			CHECK_EQ(Env["t.w_order"].Browse({Second}).Get("weight").AsFloat(), 1.13); // halves away from zero, on both storages
			Env["t.w_order"].Browse({First, First}).AddTo("weight", {1, 2});
			Env["t.w_order"].Browse({First}).AddTo("ratio", {0.1});
			Env.Commit();
			CHECK_EQ(Saved("t.w_order", FDomain{{"weight", ST_EQ, 4.5}, {"ratio", ST_EQ, 0.1}}), 1);
			CHECK_ERROR("one amount for each record", Both.AddTo("weight", {1}));
			CHECK_ERROR("a stored decimal field", Both.AddTo("amount", {1, 1}));
			CHECK_ERROR("a stored decimal field", Both.AddTo("total", {1, 1}));
			CHECK_ERROR("not a number", Both.AddTo("weight", {1, std::nan("")}));
			Env["t.w_order"].Browse({}).AddTo("weight", {}); // none: nothing
			// One that is gone: nothing is added to the others either.
			const Host::FEnvPtr OtherHandle = Host::NewEnv();
			const FEnv Other(OtherHandle.get());
			Base::Unlink(Other["t.w_order"].Browse({Second}));
			Other.Commit();
			CHECK_ERROR("does not exist", Env["t.w_order"].Browse({First, Second}).AddTo("weight", {1, 1}));
			Env.Rollback();
			CHECK_EQ(Saved("t.w_order", FDomain{{"weight", ST_EQ, 4.5}}), 1);
		});

		Run("adding: two who add to the same records at once, in either order, both count and neither waits for the other in a circle", []
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			const st_id A = Base::Create(Mine["t.w_order"], Mine.Vals({{"name", "a"}})).Id();
			const st_id B = Base::Create(Mine["t.w_order"], Mine.Vals({{"name", "b"}})).Id();
			Mine.Commit();
			Mine["t.w_order"].Browse({A, B}).AddTo("weight", {1, 2});
			std::thread Adding([&]
			{
				Theirs["t.w_order"].Browse({B, A}).AddTo("weight", {10, 20});
				Theirs.Commit();
			});
			std::this_thread::sleep_for(std::chrono::milliseconds(200)); // whether it waits by now or comes later, the answer is the same
			Mine["t.w_order"].Browse({B}).AddTo("weight", {100});
			Mine.Commit();
			Adding.join();
			CHECK_EQ(Saved("t.w_order", FDomain{{"weight", ST_EQ, 21.0}}), 1);
			CHECK_EQ(Saved("t.w_order", FDomain{{"weight", ST_EQ, 112.0}}), 1);
		});
	}

	constexpr const char* AnswerToClash = "Somebody else changed the same records at the same time: try again";

	// Values that are stored and come from other records, while two change those records at once (502, 504).
	void StoredFromOthersTests()
	{
		// Two at work on one order.
		struct FBoth
		{
			Host::FEnvPtr MineHandle{};
			Host::FEnvPtr TheirsHandle{};
			FEnv Mine;
			FEnv Theirs;
			st_id Order = 0, Other = 0;
			explicit FBoth(const char* App)
				: MineHandle(Started(App)), TheirsHandle(Host::NewEnv()), Mine(MineHandle.get()), Theirs(TheirsHandle.get())
			{
				Order = Base::Create(Mine["t.w_order"], Mine.Vals({{"name", "both"}})).Id();
				Other = Base::Create(Mine["t.w_order"], Mine.Vals({{"name", "other"}, {"stage", "open"}})).Id();
				Mine.Commit();
			}
			FBoth(const FBoth&) = delete;
			FBoth& operator=(const FBoth&) = delete;
			FBoth(FBoth&&) = delete;
			FBoth& operator=(FBoth&&) = delete;
			~FBoth() = default;
			static Host::FEnvPtr Started(const char* App)
			{
				Begin({App});
				return Host::NewEnv();
			}
			// Another record of `Model` that is linked to the order.
			FRecordset Add(const FEnv& Env, const char* Model) const
			{
				return Base::Create(Env[Model], Env.Vals({{"order_id", FValue::Ref(Order)}}));
			}
			static void Change(const FEnv& Env, st_id Id, const char* Field, const FValue& Value)
			{
				Base::Write(Env["t.w_order"].Browse({Id}), Env.Vals({{Field, Value}}));
			}
			// A visit to the order, or to another one, with what it keeps of it worked out.
			static void WorkOut(const FRecordset& Visit)
			{
				CHECK(!Visit.Get("order_stage").IsNull() && !Visit.Get("order_mood").IsNull());
			}
			FRecordset Visit(const FEnv& Env) const
			{
				const FRecordset Made = Add(Env, "t.w_visit");
				WorkOut(Made);
				return Made;
			}
			void TheyChange(const char* Field, const FValue& Value) const
			{
				Change(Theirs, Order, Field, Value);
				Theirs.Commit();
			}
			int64_t Pieces() const
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Env["t.w_order"].Browse({Order}).Get("pieces").AsInt(); });
				return Count;
			}
		};

		Run("stored values: of two who each add a line to one order at once, both lines are counted", []
		{
			const FBoth Both("twait");
			Both.Add(Both.Mine, "t.w_line");
			CHECK_EQ(Both.Mine["t.w_order"].Browse({Both.Order}).Get("pieces").AsInt(), 1); // worked out, and the order is kept from here
			std::string Problem;
			std::thread Adding([&]
			{
				try
				{
					Both.Add(Both.Theirs, "t.w_part");
					Both.Theirs.Commit();
				}
				catch (const std::exception& Error)
				{
					Problem = Error.what();
					Both.Theirs.Rollback();
				}
			});
			std::this_thread::sleep_for(std::chrono::milliseconds(200)); // whether it waits by now or comes later, the answer is the same
			Both.Mine.Commit();
			Adding.join();
			CHECK_EQ(Problem, std::string());
			CHECK_EQ(Both.Pieces(), 2);
		});

		Run("stored values: who adds to a list somebody else added to since it was read counts both; with the record itself read before, the work is done again", []
		{
			const FBoth Both("twait");
			const FRecordset Order = Both.Mine["t.w_order"].Browse({Both.Order});
			const auto TheyAdd = [&]
			{
				Both.Add(Both.Theirs, "t.w_line");
				Both.Theirs.Commit();
			};
			const auto AddsToo = [&]
			{
				Both.Add(Both.Mine, "t.w_part");
				Both.Mine.Commit();
			};
			CHECK_EQ(Order.Related("line_ids").Num(), 0U);
			TheyAdd();
			AddsToo();
			CHECK_EQ(Both.Pieces(), 2);
			CHECK(Order.Get("name").AsStr() == "both" && Order.Related("line_ids").Num() == 1);
			TheyAdd();
			CHECK_ERROR(AnswerToClash, AddsToo());
			Both.Mine.Rollback();
			AddsToo();
			CHECK_EQ(Both.Pieces(), 4);
		});

		Run("stored values: what a new record keeps of another is asked for again before it is saved, and the work is done again when it changed", []
		{
			if (!OnPostgres())
			{
				Skip("memory lets others read what is not saved yet, so they find the new record and wait for it");
				return;
			}
			const FBoth Both("twait");
			const FEnv& Mine = Both.Mine;
			const auto Kept = [](const char* State, const char* Mood)
			{ return Saved("t.w_visit", FDomain{{.Field = "order_stage", .OperatorCode = ST_EQ, .Value = State}, {.Field = "order_mood", .OperatorCode = ST_EQ, .Value = Mood}}); };
			Both.Visit(Mine);
			Both.TheyChange("stage", "done"); // they cannot find the visit
			CHECK_ERROR(AnswerToClash, Mine.Commit());
			Mine.Rollback();
			CHECK_EQ(Saved("t.w_visit", FDomain()), 0);
			const FRecordset Visit = Both.Visit(Mine);
			Both.TheyChange("amount", 5); // nothing the visit keeps
			Mine.Commit();
			CHECK_EQ(Kept("done", "glad"), 1);
			Both.TheyChange("stage", "draft"); // saved, it is found
			CHECK_EQ(Kept("draft", "eager"), 1);
			// A record that is there already and gets another link.
			Base::Write(Visit, Mine.Vals({{"order_id", FValue::Ref(Both.Other)}}));
			FBoth::WorkOut(Visit);
			FBoth::Change(Both.Theirs, Both.Other, "stage", "done");
			Both.Theirs.Commit();
			CHECK_ERROR(AnswerToClash, Mine.Commit());
			Mine.Rollback();
			// One made in a batch, whose environment has gone by the time of the commit.
			Mine["t.w_order"].ForEachBatch(FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Both.Order}}, 10, [&](const FRecordset& Batch)
			{ Both.Visit(Batch.Env()); });
			Both.TheyChange("stage", "open");
			CHECK_ERROR(AnswerToClash, Mine.Commit());
			Mine.Rollback();
			CHECK_EQ(Kept("open", "eager"), 1);
		});

		Run("stored values: reading a value that is not stored has nothing worked out again that is stored", []
		{
			const FBoth Both("twait");
			const FRecordset Visit = Both.Visit(Both.Mine);
			Both.Mine.Commit();
			GLettersKept = 0;
			CHECK_EQ(Visit.Get("letters").AsInt(), 0);
			Both.Mine.Commit();
			CHECK_EQ(GLettersKept, 0); // else whoever reads would keep the records of others waiting
			const FRecordset Label = Base::Create(Both.Mine["t.w_label"], Both.Mine.Vals({{"name", "abc"}}));
			Base::Write(Visit, Both.Mine.Vals({{"label_ids", FValue::Ids(Label.Ids())}}));
			CHECK_EQ(Visit.Get("letters").AsInt(), 3); // the one read first, and the other still follows
			Both.Mine.Commit();
			CHECK_EQ(Saved("t.w_visit", FDomain{{.Field = "letters_kept", .OperatorCode = ST_EQ, .Value = 3}}), 1);
			CHECK_EQ(GLettersKept, 1);
		});

		Run("stored values: who saves a record while somebody changes what it keeps of another waits for them", []
		{
			const FBoth Both("twait");
			Both.Visit(Both.Mine);
			FBoth::Change(Both.Theirs, Both.Order, "stage", "done");
			Both.Theirs["t.w_order"].Browse({Both.Order}).LockForChange(); // what was put off is sent
			std::string Problem;
			std::thread Saving([&]
			{
				try
				{
					Both.Mine.Commit();
				}
				catch (const std::exception& Error)
				{
					Problem = Error.what();
					Both.Mine.Rollback();
				}
			});
			std::this_thread::sleep_for(std::chrono::milliseconds(200)); // whether it waits by now or comes later, the answer is the same
			Both.Theirs.Commit();
			Saving.join();
			CHECK(Has(Problem, AnswerToClash));
		});

		Run("stored values: what one changes oneself is no clash, nor is a record one has let go of, or deleted", []
		{
			const FBoth Both("twait");
			const FEnv& Mine = Both.Mine;
			const FRecordset Visit = Both.Add(Mine, "t.w_visit");
			CHECK_EQ(Visit.Get("order_stage").AsStr(), "draft");
			FBoth::Change(Mine, Both.Order, "stage", "mine");
			CHECK_EQ(Visit.Get("order_stage").AsStr(), "mine");
			Base::Write(Visit, Mine.Vals({{"order_id", FValue::Ref(Both.Other)}}));
			CHECK_EQ(Visit.Get("order_stage").AsStr(), "open");
			FBoth::Change(Mine, Both.Order, "stage", "again"); // nothing keeps it any more
			Mine.Commit();
			CHECK_EQ(Saved("t.w_visit", FDomain{{.Field = "order_stage", .OperatorCode = ST_EQ, .Value = "open"}}), 1);
			const FRecordset Second = Both.Add(Mine, "t.w_visit");
			CHECK_EQ(Second.Get("order_stage").AsStr(), "again");
			Base::Unlink(Mine["t.w_order"].Browse({Both.Order}));
			Mine.Commit();
			CHECK_EQ(Saved("t.w_visit", FDomain{{.Field = "order_stage", .OperatorCode = ST_EQ, .Value = FValue()}}), 1);
		});

		Run("stored values: what comes from the records of a new link of many is asked for again too", []
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			const st_id Label = Base::Create(Mine["t.w_label"], Mine.Vals({{"name", "abc"}})).Id();
			const FRecordset Visit = Base::Create(Mine["t.w_visit"], Mine.Vals({{"name", "labelled"}}));
			Mine.Commit();
			Base::Write(Visit, Mine.Vals({{"label_ids", FValue::Ids({Label})}}));
			CHECK_EQ(Visit.Get("letters_kept").AsInt(), 3);
			Base::Write(Theirs["t.w_label"].Browse({Label}), Theirs.Vals({{"name", "abcde"}}));
			Theirs.Commit();
			CHECK_ERROR(AnswerToClash, Mine.Commit());
			Mine.Rollback();
			Base::Write(Visit, Mine.Vals({{"label_ids", FValue::Ids({Label})}}));
			Mine.Commit();
			CHECK_EQ(Saved("t.w_visit", FDomain{{.Field = "letters_kept", .OperatorCode = ST_EQ, .Value = 5}}), 1);
		});
	}

	void KeyTests()
	{
		Run("keys: who keeps a name waits for whoever kept it first, and then sees what that one did", []
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			Mine.LockKey("one open order for group 7");
			int64_t SeenByTheirs = -1;
			std::thread Making([&]
			{
				Theirs.LockKey("one open order for group 7");
				SeenByTheirs = Base::SearchCount(Theirs["t.w_order"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "group 7"}});
				Theirs.Commit();
			});
			std::this_thread::sleep_for(std::chrono::milliseconds(200)); // whether it waits by now or comes later, the answer is the same
			Base::Create(Mine["t.w_order"], Mine.Vals({{"name", "group 7"}}));
			Mine.Commit();
			Making.join();
			CHECK_EQ(SeenByTheirs, int64_t(1));
		});

		Run("taking free: of three who take free records at once, each gets others and none waits; what is let go of is free again", []
		{
			Begin({"twait"});
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				for (const char* Name : {"a", "b", "c", "d", "e"})
				{
					const bool bDone = std::string_view(Name) == "e";
					Base::Create(Env["t.w_order"], Env.Vals({{"name", Name}, {"state", bDone ? "done" : "open"}}));
				}
				Env.Commit();
			}
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const Host::FEnvPtr ThirdHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			const FEnv Third(ThirdHandle.get());
			const auto Names = [](const FRecordset& Records)
			{
				FStrings Out;
				for (const FRecordset&& One : Records)
				{
					Out.emplace_back(One.Get("name").AsStr());
				}
				return Out;
			};
			const auto OpenOnes = []
			{ return FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "open"}}.OrderBy("name", true).Limit(2); };
			CHECK_EQ(Names(Mine["t.w_order"].TakeFree(OpenOnes())), (FStrings{"d", "c"}));   // its order, and its limit
			CHECK_EQ(Names(Theirs["t.w_order"].TakeFree(OpenOnes())), (FStrings{"b", "a"})); // passes over Mine's, waits for none
			CHECK(Third["t.w_order"].TakeFree(OpenOnes()).Ids().empty());                    // all kept; "e" is done
			CHECK_ERROR("no offset", Third["t.w_order"].TakeFree(FDomain().Offset(1)));
			Third.Rollback();
			// A record taken is kept as LockForChange keeps it: who changes it waits, and it is read again as it is.
			std::atomic<bool> bChanged = false;
			std::thread Changing([&]
			{
				const FRecordset D = Base::Search(Third["t.w_order"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "d"}});
				D.LockForChange();
				Base::Write(D, Third.Vals({{"amount", 4}}));
				bChanged = true;
				Third.Commit();
			});
			std::this_thread::sleep_for(std::chrono::milliseconds(200));
			CHECK(!bChanged); // whether it waits by now or has yet to come so far
			Mine.Rollback();  // "d" and "c" are free again
			Changing.join();
			CHECK_EQ(Names(Mine["t.w_order"].TakeFree(OpenOnes())), (FStrings{"d", "c"}));
			CHECK_EQ(Base::Search(Mine["t.w_order"], FDomain{{"name", ST_EQ, "d"}}).Get("amount").AsInt(), int64_t(4));
			Mine.Rollback();
			Theirs.Rollback();
		});

		Run("adding by key: one record for each key, empty links a key too; of two who add to a new key at once, one makes it and the other adds", []
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			const FRecordset Orders = Mine["t.w_order"];
			const st_id Parent = Base::Create(Orders, Mine.Vals({{"name", "parent"}})).Id();
			const auto Row = [](const FEnv& Env, FValue ParentId, int64_t Amount, double Weight)
			{ return Env.Vals({{"parent_id", ParentId}, {"amount", Amount}, {"weight", Weight}, {"name", "kept"}}); };
			const FRecordset Kept = Orders.AddByKey({"parent_id", "amount"}, {"weight"}, {Row(Mine, FValue(), 7, 1.5), Row(Mine, FValue::Ref(Parent), 7, 1), Row(Mine, FValue(), 7, 2.25)});
			const std::vector<st_id> Ids = Kept.Ids();
			CHECK(Ids.size() == 3 && Ids.at(0) == Ids.at(2) && Ids.at(0) != Ids.at(1)); // one record for each key, in the rows' order
			CHECK_EQ(Kept.Browse({Ids.at(0)}).Get("weight").AsFloat(), 3.75);
			CHECK_EQ(Kept.Browse({Ids.at(1)}).Get("weight").AsFloat(), 1.0);
			CHECK_EQ(Base::SearchCount(Orders, FDomain{{"name", ST_EQ, "kept"}}), int64_t(2));
			Mine.Commit();
			// Two at once on a key nobody has yet: the second waits for the first and adds to what it made.
			const st_id First = Orders.AddByKey({"parent_id", "amount"}, {"weight"}, {Row(Mine, FValue(), 9, 1)}).Ids().at(0);
			st_id Second = 0;
			std::thread Adding([&]
			{
				Second = Theirs["t.w_order"].AddByKey({"parent_id", "amount"}, {"weight"}, {Row(Theirs, FValue(), 9, 1)}).Ids().at(0);
				Theirs.Commit();
			});
			CHECK(Becomes([]
			{ return SomeoneWaitsForALock(); })); // for the key: it cannot see what Mine has not saved
			Mine.Commit();
			Adding.join();
			CHECK_EQ(Second, First);
			CHECK_EQ(Orders.Browse({First}).Get("weight").AsFloat(), 2.0);
			CHECK_ERROR("keys are links or whole numbers: 'name' is not", Orders.AddByKey({"name"}, {"weight"}, {Row(Mine, FValue(), 1, 1)}));
			CHECK_ERROR("a stored decimal field", Orders.AddByKey({"amount"}, {"amount"}, {Row(Mine, FValue(), 7, 1), Row(Mine, FValue(), 7, 1)}));
			Mine.Rollback();
		});

		Run("adding by key: many keys at once, some there, some new, some twice; a record beside them that has a part of each is left alone", []
		{
			Begin({"twait"});
			AsSystem([](FEnv& Env)
			{
				const FRecordset Orders = Env["t.w_order"];
				const st_id Parent = Base::Create(Orders, Env.Vals({{"name", "parent"}})).Id();
				const auto Row = [&](st_id ParentId, int64_t Amount, double Weight)
				{ return Env.Vals({{"parent_id", ParentId == 0 ? FValue() : FValue::Ref(ParentId)}, {"amount", Amount}, {"weight", Weight}, {"name", "kept"}}); };
				const std::vector<st_id> There = Orders.CreateMany({Row(0, 7, 1), Row(Parent, 7, 1), Row(0, 8, 1), Row(Parent, 9, 1)}).Ids();
				const FRecordset Kept = Orders.AddByKey({"parent_id", "amount"}, {"weight"}, {Row(Parent, 8, 2), Row(0, 7, 4), Row(Parent, 7, 8), Row(0, 7, 16), Row(Parent, 8, 32), Row(Parent, 6, 64)});
				const std::vector<st_id> Ids = Kept.Ids();
				CHECK_EQ(Ids.size(), 6U);
				CHECK_EQ(Ids.at(1), There.at(0));
				CHECK_EQ(Ids.at(2), There.at(1));
				CHECK_EQ(Ids.at(3), There.at(0));
				CHECK_EQ(Ids.at(4), Ids.at(0));
				const auto WeightOf = [&](st_id Id)
				{ return Orders.Browse({Id}).Get("weight").AsFloat(); };
				CHECK_EQ(WeightOf(There.at(0)), 21.0);
				CHECK_EQ(WeightOf(There.at(1)), 9.0);
				CHECK_EQ(WeightOf(There.at(2)), 1.0);
				CHECK_EQ(WeightOf(There.at(3)), 1.0);
				CHECK_EQ(WeightOf(Ids.at(0)), 34.0);
				CHECK_EQ(WeightOf(Ids.at(5)), 64.0);
				CHECK_EQ(Base::SearchCount(Orders, FDomain{{"name", ST_EQ, "kept"}}), int64_t{6});
				CHECK(Orders.AddByKey({"parent_id", "amount"}, {"weight"}, {}).IsEmpty());
				// More of them than are looked for at once, of which every other one is there.
				std::vector<FVals> Many;
				std::vector<FVals> Half;
				for (int64_t Amount = 1000; Amount < 1230; ++Amount)
				{
					Many.push_back(Row(0, Amount, 1));
					if (Amount % 2 == 0)
					{
						Half.push_back(Row(0, Amount, 1));
					}
				}
				Orders.CreateMany(Half);
				const FRecordset All = Orders.AddByKey({"parent_id", "amount"}, {"weight"}, Many);
				int64_t Amount = 1000;
				for (const FRecordset&& One : All)
				{
					CHECK_EQ(One.Get("amount").AsInt(), Amount);
					CHECK_EQ(One.Get("weight").AsFloat(), Amount % 2 == 0 ? 2.0 : 1.0);
					++Amount;
				}
				CHECK_EQ(Amount, int64_t{1230});
				CHECK_EQ(Base::SearchCount(Orders, FDomain{{"amount", ST_GE, 1000}}), int64_t{230});
			});
		});

		Run("adding by key: who holds the record of a key and adds to it waits for nobody, and of another who adds to it meanwhile both amounts land", []
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			const auto Add = [](const FEnv& Env, double Weight)
			{
				try
				{
					Env["t.w_order"].AddByKey({"parent_id", "amount"}, {"weight"}, {Env.Vals({{"parent_id", FValue()}, {"amount", int64_t{5}}, {"weight", Weight}, {"name", "held"}})});
					Env.Commit();
					return std::string();
				}
				catch (const std::exception& Problem)
				{
					Env.Rollback();
					return std::string(Problem.what());
				}
			};
			CHECK_EQ(Add(Mine, 1), std::string());
			const FRecordset Kept = Base::Search(Mine["t.w_order"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "held"}});
			Kept.LockForChange(); // its row is held, as TakeFree holds it
			std::string TheirsSaid = "not done";
			std::thread Adding([&]
			{ TheirsSaid = Add(Theirs, 2); }); // finds the record, and waits for its row
			CHECK(Becomes([]
			{ return SomeoneWaitsForALock(); })); // they wait for the row
			CHECK_EQ(Add(Mine, 4), std::string());
			Adding.join();
			CHECK_EQ(TheirsSaid, std::string());
			CHECK_EQ(Kept.Get("weight").AsFloat(), 7.0);
			Mine.Rollback();
		});
		Run("adding by key: the record of a key is added to also when the one who adds may not see it, or it is archived, and none is made twice", []
		{
			Begin({"twait"});
			const auto Handle = Host::NewEnvAs(2);
			const FEnv Env(Handle.get());
			const FRecordset Lines = Env["t.w_ledger"];
			const FRecordset AllLines = Env.Sudo()["t.w_ledger"];
			const st_id Hidden = Base::Create(AllLines, Env.Vals({{"name", "hidden"}, {"amount", 1}, {"weight", 1.0}})).Id();
			const st_id Archived = Base::Create(AllLines, Env.Vals({{"name", "archived"}, {"amount", 2}, {"weight", 1.0}, {"active", false}})).Id();
			const auto Row = [&](int64_t Amount)
			{ return Env.Vals({{"name", "added"}, {"amount", Amount}, {"weight", 2.0}}); };
			CHECK_EQ(Base::SearchCount(Lines, FDomain{{"amount", ST_EQ, 1}}), int64_t(0)); // the rule hides it from them
			CHECK_EQ(Lines.AddByKey({"amount"}, {"weight"}, {Row(1), Row(2)}).Ids(), (std::vector<st_id>{Hidden, Archived}));
			CHECK_EQ(Base::SearchCount(AllLines, FDomain{}.WithArchived()), int64_t(2));
			CHECK_EQ(AllLines.Browse({Hidden}).Get("weight").AsFloat(), 3.0);
			CHECK_EQ(AllLines.Browse({Archived}).Get("weight").AsFloat(), 3.0);
			Env.Rollback();
		});
		Run("keys: another name does not wait, a name is let go of when the work is taken back, and a name has bounds", []
		{
			Begin({"twait"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			Mine.LockKey("a");
			Theirs.LockKey("b"); // would wait for good if every name were one lock
			Theirs.Commit();
			Mine.Rollback();
			Theirs.LockKey("a"); // the work that kept it was taken back
			Theirs.Commit();
			// So is a name, or a record, kept in a step that is taken back while the work goes on, as PostgreSQL lets them go (418).
			// What was kept before the step stays kept, and who waits for what the step kept goes on at once.
			std::vector<st_id> Orders;
			for (const char* Name : {"kept in a step", "taken free in a step", "kept before"})
			{
				Orders.push_back(Base::Create(Mine["t.w_order"], Mine.Vals({{"name", Name}})).Id());
			}
			Mine.Commit();
			const FRecordset Kept = Mine["t.w_order"].Browse({Orders.at(0)});
			const FRecordset Before = Mine["t.w_order"].Browse({Orders.at(2)});
			Before.LockForChange();
			std::thread Waiting;
			std::atomic<bool> bWent = false;
			CHECK_ERROR("taken back", Mine.Atomic([&]
			{
				Mine.LockKey("c");
				Kept.LockForChange();
				Before.LockForChange();
				CHECK_EQ(Mine["t.w_order"].TakeFree(FDomain{{"id", ST_EQ, Orders.at(1)}}).Num(), 1U);
				Waiting = std::thread([&]
				{
					try
					{
						Theirs.LockKey("c");
						bWent = true;
					}
					catch (const std::exception&)
					{ // waited the thirty seconds: the name was never let go of
						bWent = false;
					}
				});
				CHECK(Becomes([]
				{ return SomeoneWaitsForALock(); }));
				throw FError("taken back");
			}));
			Waiting.join();
			CHECK(bWent);
			CHECK_EQ(Theirs["t.w_order"].TakeFree(FDomain{{"id", ST_IN, FValue::Ids(Orders)}}.OrderBy("id")).Ids(), (std::vector<st_id>{Orders.at(0), Orders.at(1)}));
			Theirs.Commit();
			Mine.Rollback();
			CHECK_ERROR("1 to 1000 bytes", Mine.LockKey(""));
			CHECK_ERROR("1 to 1000 bytes", Mine.LockKey(std::string(1001, 'k')));
			Mine.LockKey(std::string(1000, 'k'));
			CHECK_ERROR("no zero byte", Mine.LockKey(std::string("a\0b", 3)));
			Mine.Rollback();
		});
	}

	void ModelsWaitingTestsEach()
	{
		DeletingTests();
		SearchingTests();
		StepTests();
		BatchTests();
		MadeTogetherTests();
		KeptCopyTests();
		ClashTests();
		StoredFromOthersTests();
		AddingTests();
		KeyTests();
	}
} // namespace

extern const FArea ModelsWaitingTests;
constinit const FArea ModelsWaitingTests("waiting", {&AppTwait, &AppTwaitzero, &AppTwaitday, &AppTwaitmoment}, ModelsWaitingTestsEach);
