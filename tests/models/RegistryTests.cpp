// What the registry makes of the apps' models: each way of declaring one wrongly refused at the install in a sentence
// that says what is wrong, and what a model declared rightly gets: its table, delegation, related fields, what may be
// written, what methods are told of, the rules it keeps and the fields that hold files.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "records/Environment.h"

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <base/models/ir_wording.h>

using namespace Strata;

namespace
{
	constexpr TMethod<void()> TotalHere{"_t_total_here"}, SplitHere{"_t_split_here"}, NoneHere{"_t_none_here"}, WorkHere{"_t_work_here"}, CountHere{"_t_count_here"}, MarkedHere{"_t_marked_here"}, ShowHere{"_t_show_here"}, SameWork{"_t_same_work"}, PointHere{"_t_point_here"};
	constexpr TMethod<int64_t()> IntHere{"_t_int_here"};
	constexpr TMethod<FVals()> WarnHere{"_t_warn_here"};
	constexpr TMethod<FRecordset(FDomain)> ColumnsHere{"_t_columns_here"};
	int GCounted = 0, GMarked = 0; // how often the methods told of changes ran
	st_id GPointedFile = 0;        // the file a worked-out link points at

} // namespace

// One model, with what each refused app adds to it.
#define STRATA_REFUSED_APP(Ident, Name, ...)                                                                                                                                      \
	STRATA_STATIC_APP(Ident, Name, "1.0", "")                                                                                                                                     \
	{                                                                                                                                                                             \
		App.Model("t.bad").Field("name", Char()).Field("user_id", Many2one("res.users")).Field("next_id", Many2one("t.bad")).Method(NoneHere, [](TCall<void()>&) {}).__VA_ARGS__; \
	}

// The model and its parents.
STRATA_STATIC_APP(AppTrg1, "trg1", "1.0", "")
{
	App.Model("t.bad").Field("name", Char());
	App.Extend("t.bad").Table("t_other");
}
STRATA_REFUSED_APP(AppTrg2, "trg2", Inherit("t.nowhere"))
STRATA_STATIC_APP(AppTrg3, "trg3", "1.0", "")
{
	App.Model("t.plain").Field("name", Char());
	App.Model("t.bad").Abstract().Inherit("t.plain");
}
STRATA_STATIC_APP(AppTrg4, "trg4", "1.0", "")
{
	App.Model("t.first").Field("name", Char());
	App.Model("t.second").Inherit("t.first");
	App.Extend("t.first").Inherit("t.second");
}
STRATA_STATIC_APP(AppTrg5, "trg5", "1.0", "")
{
	App.Model("t.x").Abstract().Field("x", Char());
	App.Model("t.y").Abstract().Field("y", Char());
	App.Model("t.a").Abstract().Inherit("t.x").Inherit("t.y");
	App.Model("t.b").Abstract().Inherit("t.y").Inherit("t.x");
	App.Model("t.bad").Inherit("t.a").Inherit("t.b");
}
STRATA_REFUSED_APP(AppTrg6, "trg6", RecName("nothing"))
STRATA_REFUSED_APP(AppTrg7, "trg7", Delegate("t.bad", "self_id").Field("self_id", Many2one("t.bad").Required().OnDelete(Cascade)))
STRATA_REFUSED_APP(AppTrg8, "trg8", Delegate("t.nowhere", "gone_id").Field("gone_id", Many2one("t.nowhere").Required().OnDelete(Cascade)))
// Record rules.
STRATA_STATIC_APP(AppTrg9, "trg9", "1.0", "")
{
	App.Model("t.bad").Abstract().Field("name", Char()).Rule("r", NSLOCTEXT("T", "Mine", "Mine"), FDomain());
}
STRATA_REFUSED_APP(AppTrg10, "trg10", Rule("r", NSLOCTEXT("T", "Nothing", ""), FDomain()))
STRATA_REFUSED_APP(AppTrg11, "trg11", Rule("r", NSLOCTEXT("T", "Mine", "Mine"), FDomain(), static_cast<EPerm>(0)))
STRATA_REFUSED_APP(AppTrg12, "trg12", Rule("r", NSLOCTEXT("T", "Mine", "Mine"), FDomain(), static_cast<EPerm>(uint32_t{ST_PERM_ALL} + 1)))
STRATA_REFUSED_APP(AppTrg13, "trg13", Rule("r", NSLOCTEXT("T", "Mine", "Mine"), FDomain{{"user_id", ST_EQ, EnvRef(static_cast<st_envref>(0))}}))
STRATA_REFUSED_APP(AppTrg14, "trg14", Rule("r", NSLOCTEXT("T", "Mine", "Mine"), FDomain{{"user_id", ST_EQ, EnvRef(static_cast<st_envref>(ST_ENVREF_COMPANIES + 1))}}))
STRATA_REFUSED_APP(AppTrg15, "trg15", Rule("", NSLOCTEXT("T", "Mine", "Mine"), FDomain()))
STRATA_REFUSED_APP(AppTrg16, "trg16", Rule("r", NSLOCTEXT("T", "Mine", "Mine"), FDomain()).Rule("r", NSLOCTEXT("T", "Mine", "Mine"), FDomain()))
STRATA_REFUSED_APP(AppTrg17, "trg17", Unique("u", {}, "No two"))
STRATA_REFUSED_APP(AppTrg49, "trg49", Rule("r", NSLOCTEXT("T", "Mine", "Mine"), FDomain{{"name", ST_EQ, Strata::UserId}}))
// Names the database would cut or take otherwise (302).
STRATA_REFUSED_APP(AppTrg50, "trg50", Table("t_a_table_whose_name_is_one_byte_longer_than_the_database_keepsx"))
STRATA_REFUSED_APP(AppTrg51, "trg51", Table("T_Bad"))
STRATA_REFUSED_APP(AppTrg52, "trg52", Field("a_field_whose_column_name_is_one_byte_longer_than_the_database_x", Char()))
STRATA_REFUSED_APP(AppTrg53, "trg53", Field("9lives", Char()))
STRATA_STATIC_APP(AppTrg54, "trg54", "1.0", "")
{
	App.Model("t.a_rather_long_model_name_on_one_side_of_the_list_of_pairs").Field("name", Char());
	App.Model("t.bad").Field("x_ids", Many2many("t.a_rather_long_model_name_on_one_side_of_the_list_of_pairs"));
}
STRATA_REFUSED_APP(AppTrg55, "trg55", Field("y_ids", Many2many("t.bad").Relation("t_bad_pairs", "Left_id", "right_id")))
STRATA_REFUSED_APP(AppTrg56, "trg56", Onchange("_t_int_here", {"name"}).Method(IntHere, [](TCall<int64_t()>&)
{ return int64_t(1); }))
STRATA_REFUSED_APP(AppTrg57, "trg57", Constrains("_t_warn_here", {"name"}).Method(WarnHere, [](TCall<FVals()>& Self)
{ return Self.Env().Vals(); }))
// Two rules whose names the database would cut to the same.
STRATA_STATIC_APP(AppTrglong, "trglong", "1.0", "")
{
	App.Model("t.long")
		.Field("code", Char())
		.Field("other", Char())
		.Unique("a_rule_with_a_name_long_enough_to_be_cut_by_the_database_one", {"code"}, "the first rule")
		.Unique("a_rule_with_a_name_long_enough_to_be_cut_by_the_database_two", {"other"}, "the second rule");
}
// Defaults, dependencies and what is worked out.
STRATA_REFUSED_APP(AppTrg18, "trg18", Field("title", Char().DefaultFrom("_t_columns_here")).Method(ColumnsHere, [](TCall<FRecordset(FDomain)>& Self, const FDomain&)
{
	const FRecordset& All = Self;
	return All;
}))
STRATA_REFUSED_APP(AppTrg19, "trg19", Field("title", Char().Compute(NoneHere).DefaultFrom("_t_none_here")))
STRATA_REFUSED_APP(AppTrg20, "trg20", Field("parent_id", Many2one("t.bad")).Field("child_ids", One2many("t.bad", "parent_id").DefaultFrom("_t_none_here")))
STRATA_REFUSED_APP(AppTrg21, "trg21", Field("title", Char().Compute(NoneHere).Depends({"name.size"})))
STRATA_REFUSED_APP(AppTrg22, "trg22", Field("gone_id", Many2one("t.nowhere")).Field("title", Char().Compute(NoneHere).Depends({"gone_id.name"})))
STRATA_REFUSED_APP(AppTrg23, "trg23", Field("title", Char().Depends({"name"})))
STRATA_REFUSED_APP(AppTrg24, "trg24", Field("title", Char().Compute(NoneHere).Default("x")))
// Totals of children: a stored one over records that are not the model's own parts, and totals declared wrongly.
#define STRATA_T_CHILDREN Field("parent_id", Many2one("t.bad")).Field("child_ids", One2many("t.bad", "parent_id")).Field("weight", Float())
STRATA_REFUSED_APP(AppTrg58, "trg58", STRATA_T_CHILDREN.Field("total", Float().Compute(NoneHere).Stored().Depends({"child_ids.weight"})))
// A many2many the path ends on is the record's own links (t.forget in ChangeTests); one the path goes through is not.
STRATA_REFUSED_APP(AppTrg59, "trg59", Field("tag_ids", Many2many("t.bad")).Field("weight", Float()).Field("heavy", Float().Compute(NoneHere).Stored().Depends({"tag_ids.weight"})))
STRATA_REFUSED_APP(AppTrg60, "trg60", STRATA_T_CHILDREN.Field("total", Float().Attr("sum_of", FValue("child_ids.weight")).Stored()))
STRATA_REFUSED_APP(AppTrg61, "trg61", STRATA_T_CHILDREN.Field("total", Float().Attr("sum_of", FValue("parent_id.weight"))))
STRATA_REFUSED_APP(AppTrg62, "trg62", STRATA_T_CHILDREN.Field("guess", Float().Compute(NoneHere)).Field("total", Float().Attr("sum_of", FValue("child_ids.guess"))))
STRATA_REFUSED_APP(AppTrg63, "trg63", STRATA_T_CHILDREN.Field("total", Float().Attr("sum_of", FValue("child_ids"))))
STRATA_REFUSED_APP(AppTrg64, "trg64", STRATA_T_CHILDREN.Field("total", Float().Compute(NoneHere).Attr("sum_of", FValue("child_ids.weight"))))
STRATA_REFUSED_APP(AppTrg65, "trg65", STRATA_T_CHILDREN.Field("name_total", Float().Attr("sum_of", FValue("child_ids.parent_id"))))
STRATA_REFUSED_APP(AppTrg66, "trg66", STRATA_T_CHILDREN.Field("count", Integer().Compute(NoneHere).Stored().Depends({"child_ids"})))
STRATA_REFUSED_APP(AppTrg67, "trg67", STRATA_T_CHILDREN.Field("total", Float().Attr("sum_of", FValue("child_ids.child_ids.weight"))))
// A worked-out list that names no field its records link back with (595): there is nothing to wait on.
STRATA_REFUSED_APP(AppTrg68, "trg68", Field("near_ids", One2many("t.bad", "").Compute(NoneHere)).Field("count", Integer().Compute(NoneHere).Stored().Depends({"near_ids"})))
STRATA_REFUSED_APP(AppTrg69, "trg69", Field("near_ids", One2many("t.bad", "").Compute(NoneHere)).Field("count", Integer().Compute(NoneHere).Depends({"near_ids.name"})))
STRATA_REFUSED_APP(AppTrg25, "trg25", Field("title", Char().DependsContext({"lang"})))
STRATA_REFUSED_APP(AppTrg26, "trg26", Field("title", Char().Compute(NoneHere).Stored().DependsContext({"lang"})))
STRATA_REFUSED_APP(AppTrg27, "trg27", Field("parent_id", Many2one("t.bad")).Field("child_ids", One2many("t.bad", "parent_id").Compute(NoneHere).Inverse("_t_none_here")))
// What a field may say of itself.
// An ondelete outside st_ondelete comes as the number an app sends (one written in C, or past the SDK): a value cast to the
// enum that it cannot hold is undefined in C++ itself, and the sanitizer says so.
STRATA_REFUSED_APP(AppTrg28, "trg28", Field("other_id", Many2one("t.bad").Attr("ondelete", FValue(0))))
STRATA_REFUSED_APP(AppTrg29, "trg29", Field("other_id", Many2one("t.bad").Attr("ondelete", FValue(ST_OD_CASCADE + 1))))
STRATA_REFUSED_APP(AppTrg30, "trg30", Field("weight", Float().Digits(-1)))
STRATA_REFUSED_APP(AppTrg31, "trg31", Field("weight", Float().Digits(16)))
// Numbers of more than 32 bits whose last 32 would be one a field takes.
namespace
{
	constexpr int64_t PastFourBytes = int64_t{UINT32_MAX} + 1;
} // namespace
STRATA_REFUSED_APP(AppTrg70, "trg70", Field("other_id", Many2one("t.bad").Attr("ondelete", FValue(PastFourBytes + ST_OD_CASCADE))))
STRATA_REFUSED_APP(AppTrg71, "trg71", Field("weight", Float().Attr("digits", FValue(PastFourBytes + 2))))
STRATA_REFUSED_APP(AppTrg72, "trg72", Field("code", Char().Attr("size", FValue(PastFourBytes + 8))))
STRATA_REFUSED_APP(AppTrg73, "trg73", Field("title", Char().DependsOnModels({"t.bad"})))
STRATA_REFUSED_APP(AppTrg74, "trg74", Field("title", Char().Compute(NoneHere).Stored().DependsOnModels({"t.bad"})))
STRATA_REFUSED_APP(AppTrg75, "trg75", Field("title", Char().Compute(NoneHere).DependsOnModels({"t.nowhere"})))
STRATA_REFUSED_APP(AppTrg76, "trg76", Field("title", Char().Compute(NoneHere).DependsOnModels({"t.bad"})).Field("kept", Char().Compute(NoneHere).Stored().Depends({"title"})))
STRATA_REFUSED_APP(AppTrg32, "trg32", Field("shown", Char().Attr("related", FValue("next_id.name"))))
STRATA_REFUSED_APP(AppTrg33, "trg33", Field("shown", Related("next_id.name").Compute(NoneHere)))
STRATA_REFUSED_APP(AppTrg34, "trg34", Field("shown", Related("next_id.nothing")))
STRATA_REFUSED_APP(AppTrg35, "trg35", Field("gone_id", Many2one("t.nowhere")).Field("shown", Related("gone_id.name")))
STRATA_REFUSED_APP(AppTrg36, "trg36", Field("title", Char().OwnTable()))
STRATA_REFUSED_APP(AppTrg37, "trg37", Field("note_ids", One2many("t.bad", "next_id").OwnTable()))
STRATA_REFUSED_APP(AppTrg38, "trg38", Field("note_ids", One2many("t.nowhere", "res_id").OwnTable()))
STRATA_STATIC_APP(AppTrg47, "trg47", "1.0", "")
{
	App.Model("t.mix").Abstract().Field("name", Char());
	App.Model("t.bad").Field("mix_ids", Many2many("t.mix").OwnTable());
}
STRATA_REFUSED_APP(AppTrg48, "trg48", Field("title", Char().Stored(false).DependsContext({"lang"})))
// Lists of records.
STRATA_REFUSED_APP(AppTrg39, "trg39", Field("child_ids", One2many("t.bad", "nothing_id")))
STRATA_REFUSED_APP(AppTrg40, "trg40", Field("made_id", Many2one("t.bad").Compute(NoneHere)).Field("made_ids", One2many("t.bad", "made_id")))
STRATA_STATIC_APP(AppTrg41, "trg41", "1.0", "")
{
	App.Model("t.mix").Abstract().Field("name", Char());
	App.Model("t.bad").Field("mix_ids", Many2many("t.mix"));
}
// Two fields in one table of pairs: the same twice, and four ways of not being its two sides.
STRATA_STATIC_APP(AppTrg42, "trg42", "1.0", "")
{
	App.Model("t.other").Field("name", Char());
	App.Model("t.bad").Field("x_ids", Many2many("t.other").Relation("t_pairs", "a_id", "b_id")).Field("z_ids", Many2many("t.other").Relation("t_pairs", "a_id", "b_id"));
}
STRATA_STATIC_APP(AppTrg43, "trg43", "1.0", "")
{
	App.Model("t.bad").Field("x_ids", Many2many("t.other").Relation("t_pairs", "a_id", "b_id"));
	App.Model("t.other").Field("y_ids", Many2many("t.bad").Relation("t_pairs", "c_id", "a_id"));
}
STRATA_STATIC_APP(AppTrg44, "trg44", "1.0", "")
{
	App.Model("t.bad").Field("x_ids", Many2many("t.other").Relation("t_pairs", "a_id", "b_id"));
	App.Model("t.other").Field("y_ids", Many2many("t.bad").Relation("t_pairs", "c_id", "b_id"));
}
STRATA_STATIC_APP(AppTrg45, "trg45", "1.0", "")
{
	App.Model("t.bad").Field("x_ids", Many2many("t.other").Relation("t_pairs", "a_id", "b_id"));
	App.Model("t.other").Field("y_ids", Many2many("t.bad").Relation("t_pairs", "a_id", "c_id"));
}
STRATA_STATIC_APP(AppTrg46, "trg46", "1.0", "")
{
	App.Model("t.third").Field("name", Char());
	App.Model("t.bad").Field("x_ids", Many2many("t.other").Relation("t_pairs", "a_id", "b_id"));
	App.Model("t.other").Field("y_ids", Many2many("t.third").Relation("t_pairs", "b_id", "a_id"));
}

// Models declared rightly: a table of its own, a wizard, what is written on which parent record, choices, a link to an abstract model.
STRATA_STATIC_APP(AppTrgok, "trgok", "1.0", "")
{
	App.Model("t.kept").Abstract(false).Transient(false).Table("t_kept_here").Field("name", Char()).Field("whole", Float().Digits(0)).Field("fine", Float().Digits(15)).Field("code", Char().Size(1)).Field("create_date", Char());
	App.Model("t.passing").Transient().Field("name", Char());
	App.Model("t.holder").Field("name", Char());
	App.Model("t.part").Delegate("t.holder", "first_id").Field("first_id", Many2one("t.holder").OnDelete(Cascade)).Field("second_id", Many2one("t.holder").OnDelete(Cascade));
	App.Extend("t.part").Delegate("t.holder", "second_id");
	App.Model("t.delegating").Abstract().Delegate("t.holder", "holder_id");
	App.Model("t.taker").Inherit("t.delegating").Field("holder_id", Many2one("t.holder").Required().OnDelete(Cascade));
	App.Model("t.kinds").Field("kind", Selection({{"a", "Plain A"}})).Field("shape", Selection({{"round", "Round"}}));
	App.Extend("t.kinds").Field("kind", Override().SelectionAdd({{"a", "Better A"}})).Field("shape", Char());
	App.Model("t.notelike").Abstract().Description("Note-like").Field("body", Char());
	App.Model("t.base_note").Abstract().Inherit("t.notelike").Field("title", Char());
	App.Model("t.noted").Field("name", Char()).Field("note_ids", One2many("t.base_note", "res_id").OwnTable()).Field("like_id", Many2one("t.notelike"));
	App.Model("t.orig").Field("name", Char()).Rule("r", NSLOCTEXT("T", "Orig", "Records of the original"), FDomain());
	App.Model("t.copy").Inherit("t.orig");
}
// Related fields, what may be written, and a parent declared after the model that delegates to it.
STRATA_STATIC_APP(AppTrgflags, "trgflags", "1.0", "")
{
	App.Model("t.flags").Field("name", Char()).Field("next_id", Many2one("t.flags")).Field("kind", Selection({{"a", "A"}, {"b", "B"}})).Field("near_kind", Related("next_id.kind")).Field("far_name", Related("far_id.name")).Field("far_id", Related("next_id.next_id").Stored());
	App.Extend("t.flags").Field("near_name", Related("next_id.name")).Field("near_open", Related("next_id.name").Readonly(false)).Field("file_ids", Many2many("ir.attachment").Relation("t_flag_files"));
	App.Extend("t.flags").Field("made_fixed", Char().Compute(NoneHere).Stored().Readonly()).Field("made_loose", Char().Compute(NoneHere).Stored().Readonly(false)).Field("made_shown", Char().Compute(NoneHere).Readonly(false)).Field("made_plain", Char().Compute(NoneHere)).Method(NoneHere, [](TCall<void()>&) {});
	App.Model("t.child").Delegate("t.parent", "parent_id").Field("parent_id", Many2one("t.parent").Required().OnDelete(Cascade)).Field("code", Char()).Field("next_id", Many2one("t.numbers"));
	App.Model("t.parent").Field("name", Char().Default("unnamed")).Field("code", Char()).Field("next_id", Many2one("t.flags")).Field("next_name", Related("next_id.name"));
	App.Model("t.numbers").Field("name", Integer());
}
// Methods told of changes, and what methods that work fields out may read.
STRATA_STATIC_APP(AppTrgwatch, "trgwatch", "1.0", "")
{
	App.Model("t.watched").Field("name", Char()).Field("size", Integer()).Field("plain", Char()).Field("worked", Char().Compute(WorkHere).Stored().Depends({"name"}).Attr("t_watch", FValue(true)));
	App.Extend("t.watched").AfterChange("_t_count_here", {"name"}).AfterChange("_t_marked_here", {"@t_watch"}).Method(WorkHere, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("worked", std::string(One.Get("name").AsStr()) + "!");
		}
	});
	App.Extend("t.watched").AfterChange("_t_count_here", {"size"}).Method(CountHere, [](TCall<void()>&)
	{ ++GCounted; })
		.Method(MarkedHere, [](TCall<void()>&)
	{ ++GMarked; });
	App.Model("t.base").Field("name", Char());
	App.Model("t.over").Delegate("t.base", "base_id").Field("base_id", Many2one("t.base").Required().OnDelete(Cascade)).Field("shown", Char().Compute(ShowHere).Depends({"name"})).Method(ShowHere, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("shown", "<" + std::string(One.Get("name").AsStr()) + ">");
		}
	});
	App.Model("t.parted").Field("part", Integer()).Field("total", Integer().Compute(TotalHere).Depends({"part"}).Stored().Inverse("_t_split_here").Readonly(false)).Method(TotalHere, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("total", One.Get("part").AsInt() * 2);
		}
	}).Method(SplitHere, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("part", One.Get("total").AsInt() / 2);
		}
	});
	App.Model("t.two").Field("name", Char()).Field("worked", Char().Compute(SameWork).Depends({"name"})).Method(SameWork, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("worked", One.Get("name"));
		}
	});
	App.Model("t.one").Field("other_id", Many2one("t.two")).Field("result", Char().Compute(SameWork).Depends({"other_id.name"})).Method(SameWork, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("result", One.Related("other_id").Get("worked"));
		}
	});
}
// Fields that name files but hold none of their own: one worked out, one of a file itself, and a list found through the files.
STRATA_STATIC_APP(AppTrgfiles, "trgfiles", "1.0", "")
{
	App.Extend("ir.attachment").Field("t_thumb_id", File()).Field("t_owner_id", Many2one("t.shows"));
	App.Model("t.shows").Field("name", Char()).Field("shown_id", Many2one("ir.attachment").Compute(PointHere)).Field("file_ids", One2many("ir.attachment", "t_owner_id")).Method(PointHere, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("shown_id", FValue::Ref(GPointedFile));
		}
	});
}

namespace
{
	void RegistryTests()
	{
		Run("registry: every way of declaring a model or a field wrongly is refused at the install, saying what is wrong", []
		{
			Begin({});
			constexpr auto Wrong = std::to_array<std::pair<const char*, const char*>>({
				{"trg1", "cannot change the table of model 't.bad' while extending it"},
				{"trg2", "inherits from unknown model 't.nowhere'"},
				{"trg3", "abstract model 't.bad' cannot inherit from non-abstract model 't.plain'"},
				{"trg4", "inherits from itself"},
				{"trg5", "has an inconsistent inheritance order"},
				{"trg6", "names 'nothing' as its record name, but has no such field"},
				{"trg7", "model 't.bad' delegates to itself"},
				{"trg8", "delegates to unknown model 't.nowhere'"},
				{"trg9", "an abstract model has no records for a rule to choose from"},
				{"trg10", "has no sentence"},
				{"trg11", "applies to unknown operations or has unknown flags"},
				{"trg12", "applies to unknown operations or has unknown flags"},
				{"trg13", "with a stand-in for the user it cannot take"},
				{"trg14", "with a stand-in for the user it cannot take"},
				{"trg15", "is named '': a rule's key is its external id"},
				{"trg16", "record rule 'trg16.r' of model 't.bad' is declared twice"},
				{"trg17", "rule 'u' of model 't.bad' names no fields"},
				{"trg18", "which has to take no arguments"},
				{"trg19", "cannot have a default: it is computed or lists records"},
				{"trg20", "cannot have a default: it is computed or lists records"},
				{"trg21", "but 't.bad.name' does not refer to other records"},
				{"trg22", "field 't.bad.gone_id' refers to model 't.nowhere', which no installed app defines"},
				{"trg23", "has depends() but no compute method"},
				{"trg24", "is computed, so it cannot have a default"},
				{"trg25", "DependsContext() belongs on a computed field that is not stored"},
				{"trg26", "DependsContext() belongs on a computed field that is not stored"},
				{"trg27", "Inverse() belongs on a computed field that holds one value"},
				{"trg28", "on_delete takes SetNull, Restrict or Cascade"},
				{"trg29", "on_delete takes SetNull, Restrict or Cascade"},
				{"trg30", "Digits() takes 0 to 15 decimals"},
				{"trg31", "Digits() takes 0 to 15 decimals"},
				{"trg32", "a related field is declared with Related"},
				{"trg33", "is a related field; it cannot have a compute method as well"},
				{"trg34", "reads 'nothing', but model 't.bad' has no such field"},
				{"trg35", "goes through model 't.nowhere', which no installed app defines"},
				{"trg36", "OwnTable() belongs on a one2many of an abstract model"},
				{"trg37", "OwnTable() belongs on a one2many of an abstract model"},
				{"trg38", "OwnTable() belongs on a one2many of an abstract model"},
				{"trg39", "finds its records through 't.bad.nothing_id', but there is no such field"},
				{"trg40", "finds its records through 't.bad.made_id', which is not a stored many2one field"},
				{"trg41", "refers to 't.mix', which is abstract and holds no records"},
				{"trg42", "would share the relation table 't_pairs'"},
				{"trg43", "both use the relation table 't_pairs', but not as its two sides"},
				{"trg44", "both use the relation table 't_pairs', but not as its two sides"},
				{"trg45", "both use the relation table 't_pairs', but not as its two sides"},
				{"trg46", "both use the relation table 't_pairs', but not as its two sides"},
				{"trg47", "OwnTable() belongs on a one2many of an abstract model"},
				{"trg48", "DependsContext() belongs on a computed field that is not stored"},
				{"trg49", "record rule 'trg49.r' of model 't.bad': field 't.bad.name'"}, // a text compared with the user
				{"trg50", "the table of model 't.bad' 't_a_table_whose_name_is_one_byte_longer_than_the_database_keepsx' is longer than the 63 bytes"},
				{"trg51", "the table of model 't.bad' 'T_Bad' may hold only small letters, digits and _"},
				{"trg52", "the column of field 't.bad.a_field_whose_column_name_is_one_byte_longer_than_the_database_x' 'a_field_whose_column_name_is_one_byte_longer_than_the_database_x' is longer"},
				{"trg53", "the column of field 't.bad.9lives' '9lives' may hold only small letters, digits and _, and not begin with a digit"},
				{"trg54", "the relation table of field 't.bad.x_ids' (name one with Relation()) 't_a_rather_long_model_name_on_one_side_of_the_list_of_pairs_t_bad_rel' is longer"},
				{"trg55", "a column of the relation table of field 't.bad.y_ids' 'Left_id' may hold only"},
				{"trg56", "take and return nothing, or take nothing and return FVals"},
				{"trg57", "is checked by method '_t_warn_here', which has to take and return nothing"},
				{"trg58", R"('t.bad.total' is stored and worked out from 'child_ids.weight', but t.bad records are not parts of t.bad (deleting it does not delete them): every change to one of them would rewrite it, and whoever changes another would wait. Declare a total that is worked out when read, SumOf("child_ids", "weight"), or leave out Store().)"},
				{"trg59", "is stored and worked out from 'tag_ids.weight', but t.bad records are not parts of t.bad"},
				{"trg60", "is a total of children, worked out when it is read: it is never stored. Leave out Store()."},
				{"trg61", "adds up 'parent_id', which is not a list of children (One2many)"},
				{"trg62", "adds up 'guess', which is not a number kept in the database"},
				{"trg63", "is a total of children, so it is a Float or Monetary field (SumOf) or an Integer one (CountOf, or SumOf whole numbers)"},
				{"trg64", R"(is a total of children: SumOf("children", "number") or CountOf("children"), with no compute method and no other path)"},
				{"trg65", "adds up 'parent_id', which is not a number kept in the database"},
				{"trg66", "is stored and worked out from 'child_ids', but t.bad records are not parts of t.bad (deleting it does not delete them): every change to one of them would rewrite it, and whoever changes another would wait. Declare a total that is worked out when read, CountOf(\"child_ids\"), or leave out Store()."},
				{"trg67", "with no compute method and no other path"},
				{"trg68", "the list 'near_ids' names no field that links its records back to the record it is on"},
				{"trg69", "the list 'near_ids' names no field that links its records back to the record it is on"},
				{"trg70", "on_delete takes SetNull, Restrict or Cascade"},
				{"trg71", "Digits() takes 0 to 15 decimals"},
				{"trg72", "Size() takes a number of characters"},
				{"trg73", "DependsOnModels() belongs on a computed field that is not stored"},
				{"trg74", "DependsOnModels() belongs on a computed field that is not stored"},
				{"trg75", "DependsOnModels() names 't.nowhere', which is no model"},
				{"trg76", "is stored, but worked out from one that adds up records of 't.bad'"},
			});
			for (const auto& [App, Reason] : Wrong)
			{
				std::string Why;
				CHECK(!Install({App}, &Why));
				CHECK_EQ(Has(Why, Reason) ? std::string(Reason) : Why, std::string(Reason));
			}
			CHECK_EQ(Host::Installed(), (FStrings{"base"}));
		});

		Run("registry: two rules whose names the database would cut to the same stay two (302)", []
		{
			Begin({"trglong"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			Base::Create(Env["t.long"], Env.Vals({{"code", "a"}, {"other", "b"}}));
			Env.Commit();
			CHECK_ERROR("the first rule", (Base::Create(Env["t.long"], Env.Vals({{"code", "a"}, {"other", "c"}})), Env.Commit()));
			Env.Rollback();
			CHECK_ERROR("the second rule", (Base::Create(Env["t.long"], Env.Vals({{"code", "d"}, {"other", "b"}})), Env.Commit()));
		});

		Run("registry: a model declared rightly has its table, its parents and its choices as its definitions say, the last one last", []
		{
			Begin({});
			std::string Why;
			CHECK(Install({"trgok"}, &Why));
			CHECK_EQ(Why, "");
			CHECK(Has(Host::Describe(), "model t.kept  table t_kept_here"));
			CHECK_EQ(Host::Field("t.kept", "create_date").Type, "char"); // its own, not the one every model gets
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const auto Transient = [&](const char* Model)
			{ return Base::Search(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}}).Get("transient").AsBool(); };
			CHECK(!Transient("t.kept") && Transient("t.passing"));
			const FRecordset Kept = Base::Create(Env["t.kept"], Env.Vals({{"name", "here"}, {"code", "x"}, {"whole", 2.0}, {"fine", 0.5}}));
			CHECK_EQ(Kept.Get("code").AsStr(), "x");
			// The link declared last is the one the parent's fields are kept through.
			CHECK(Host::Field("t.part", "second_id").bRequired && !Host::Field("t.part", "first_id").bRequired);
			// A mixin that delegates gives its takers the parent's fields, and has none itself.
			CHECK(Host::Field("t.taker", "name").bInherited && !Host::Field("t.delegating", "name").bFound);
			const FRecordset Kinds = Base::Create(Env["t.kinds"], Env.Vals({{"kind", "a"}, {"shape", "square"}}));
			CHECK_EQ(Base::Worded(Kinds, "kind"), "Better A");
			CHECK_EQ(Host::Field("t.kinds", "shape").Selection, "");                                                                          // a text now, with no choices
			CHECK_EQ(Base::Search(Env["ir.model"], FDomain{{"model", ST_EQ, "t.noted.base_note"}}).Get("name").AsStr(), "t.noted.base_note"); // not the mixin's name
			// A link to an abstract model has no table to be checked against, and holds nothing but empty.
			const FRecordset Noted = Base::Create(Env["t.noted"], Env.Vals({{"name", "noted"}}));
			CHECK(Noted.Get("like_id").IsNull());
			Base::Unlink(Noted);
		});

		Run("registry: related fields take what they read, and what may be written is what the declaration says", []
		{
			Begin({});
			std::string Why;
			CHECK(Install({"trgflags"}, &Why));
			CHECK_EQ(Why, "");
			CHECK_EQ(Host::Field("t.flags", "near_kind").Selection, "a,b");
			CHECK_EQ(Host::Field("t.flags", "far_name").Type, "char"); // through a link that is related itself, and kept
			CHECK_EQ(Host::Field("t.flags", "far_id").Type, "many2one");
			CHECK(Host::Field("t.flags", "near_name").bReadonly && !Host::Field("t.flags", "near_open").bReadonly);
			CHECK(Host::Field("t.flags", "made_fixed").bReadonly && !Host::Field("t.flags", "made_loose").bReadonly);
			CHECK(Host::Field("t.flags", "made_shown").bReadonly && Host::Field("t.flags", "made_plain").bReadonly);
			CHECK_EQ(Host::Field("t.flags", "file_ids").Relation, "t_flag_files");
			// The parent's fields come to a model declared before it; one of its own stays its own, and a related one reads as on the parent.
			CHECK(Host::Field("t.child", "name").bInherited && !Host::Field("t.child", "code").bInherited);
			CHECK_EQ(Host::Field("t.child", "next_name").Type, "char");
			CHECK_EQ(Host::Field("t.parent", "name").DefaultValue, "unnamed");
			CHECK_EQ(Host::Field("t.child", "name").DefaultValue, ""); // the parent record gives it
		});

		Run("registry: a method is told of the fields it names, once however many apps name them, and of the marked ones only", []
		{
			Begin({});
			std::string Why;
			CHECK(Install({"trgwatch"}, &Why));
			CHECK_EQ(Why, "");
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset One = Base::Create(Env["t.watched"], Env.Vals({{"name", "a"}, {"size", 1}}));
			Env.Commit();
			GCounted = GMarked = 0;
			Base::Write(One, Env.Vals({{"name", "b"}, {"size", 2}}));
			Env.Commit();
			CHECK_EQ(GCounted, 1);
			CHECK_EQ(GMarked, 1); // what is worked out from the name changed
			Base::Write(One, Env.Vals({{"plain", "c"}}));
			Env.Commit();
			CHECK_EQ(GCounted, 1);
			CHECK_EQ(GMarked, 1);
			// A field worked out from the parent's field reads it; one that reads what it does not depend on is refused,
			// also where the field read is worked out by a method of the same name.
			const FRecordset Over = Base::Create(Env["t.over"], Env.Vals({{"name", "x"}}));
			CHECK_EQ(Over.Get("shown").AsStr(), "<x>");
			// A value given to one with a method that sets it goes through that method.
			const FRecordset Parted = Base::Create(Env["t.parted"], Env.Vals({{"part", 1}}));
			CHECK_EQ(Parted.Get("total").AsInt(), 2);
			Base::Write(Parted, Env.Vals({{"total", 10}}));
			CHECK_EQ(Parted.Get("part").AsInt(), 5);
			const FRecordset Two = Base::Create(Env["t.two"], Env.Vals({{"name", "y"}}));
			const FRecordset Pointing = Base::Create(Env["t.one"], Env.Vals({{"other_id", FValue::Ref(Two.Id())}}));
			CHECK_ERROR("which 'result' does not say it depends on", Pointing.Get("result"));
		});

		Run("registry: the fields a user's access is worked out from are few; others change nobody's", []
		{
			Begin({});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const auto Counts = [&](const char* Model, st_id Id, const char* Field, const FValue& Value)
			{
				Base::Write(Env[Model].Browse({Id}), Env.Vals({{Field, Value}}));
				const bool bWritten = Core::Owner(Env.Raw())->Access.IsWritten();
				Env.Rollback();
				return bWritten;
			};
			const st_id Admin = Env.Ref("base.user_admin").Id();
			const st_id Company = Env.Ref("base.main_company").Id();
			CHECK(!Counts("res.users", Admin, "login", FValue("renamed")) && Counts("res.users", Admin, "active", FValue(true)));
			CHECK(!Counts("res.company", Company, "name", FValue("Renamed")) && Counts("res.company", Company, "parent_id", FValue()));
		});

		Run("registry: files are the record's only through its own links to them", []
		{
			Begin({});
			std::string Why;
			CHECK(Install({"trgfiles"}, &Why));
			CHECK_EQ(Why, "");
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Free = Base::Create(Env["ir.attachment"], Env.Vals({{"name", "free"}}));
			GPointedFile = Free.Id();
			const FRecordset Shows = Base::Create(Env["t.shows"], Env.Vals({{"name", "x"}})); // what it points at by working it out is not taken
			Base::Create(Env["ir.attachment"], Env.Vals({{"name", "with a picture"}, {"t_thumb_id", FValue::Ref(Free.Id())}}));
			Base::Write(Shows, Env.Vals({{"file_ids", FValue::Ids({Free.Id()})}}));
			CHECK(Free.Get("res_model").IsNull());
			CHECK_EQ(Shows.Related("file_ids").Ids(), (std::vector<st_id>{Free.Id()}));
		});
	}
} // namespace

extern const FArea ModelsRegistryTests;
constinit const FArea ModelsRegistryTests("registry",
                                          {&AppTrg1, &AppTrg2, &AppTrg3, &AppTrg4, &AppTrg5, &AppTrg6, &AppTrg7, &AppTrg8, &AppTrg9, &AppTrg10, &AppTrg11, &AppTrg12, &AppTrg13, &AppTrg14, &AppTrg15, &AppTrg16,
                                           &AppTrg17, &AppTrg18, &AppTrg19, &AppTrg20, &AppTrg21, &AppTrg22, &AppTrg23, &AppTrg24, &AppTrg25, &AppTrg26, &AppTrg27, &AppTrg28, &AppTrg29, &AppTrg30, &AppTrg31, &AppTrg32,
                                           &AppTrg33, &AppTrg34, &AppTrg35, &AppTrg36, &AppTrg37, &AppTrg38, &AppTrg39, &AppTrg40, &AppTrg41, &AppTrg42, &AppTrg43, &AppTrg44, &AppTrg45, &AppTrg46, &AppTrg47, &AppTrg48, &AppTrg49, &AppTrg50, &AppTrg51, &AppTrg52, &AppTrg53, &AppTrg54, &AppTrg55, &AppTrg56, &AppTrg57, &AppTrg58, &AppTrg59, &AppTrg60, &AppTrg61, &AppTrg62, &AppTrg63, &AppTrg64, &AppTrg65, &AppTrg66, &AppTrg67, &AppTrg68, &AppTrg69, &AppTrg70, &AppTrg71, &AppTrg72, &AppTrg73, &AppTrg74, &AppTrg75, &AppTrg76, &AppTrglong, &AppTrgok, &AppTrgflags,
                                           &AppTrgwatch, &AppTrgfiles},
                                          []
{
	RegistryTests();
});
