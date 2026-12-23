// What an app may not declare, each refused in a sentence that says what is wrong, and the plain
// screens a model gets when nobody drew one.
#include "Harness.h"

using namespace Strata;

static TMethod<void()> Nothing{"_t_nothing"};
static TMethod<FRecordset(FDomain)> Columns{"_t_columns"};

// Records whose access is that of the one they belong to: no such link, a text, one that is worked out,
// one that may be empty, another record's, and two that point at each other.
STRATA_STATIC_APP(AppTdeca, "tdeca", "1.0", "")
{
	App.Model("t.whole").Field("name", Char());
	App.Model("t.part").Attr("access_through", "gone_id").Field("name", Char());
}
STRATA_STATIC_APP(AppTdecc, "tdecc", "1.0", "")
{
	App.Model("t.whole").Field("name", Char());
	App.Model("t.part").Attr("access_through", "res_id").Field("res_id", Char().Required());
}
STRATA_STATIC_APP(AppTdecd, "tdecd", "1.0", "")
{
	App.Model("t.whole").Field("name", Char());
	App.Model("t.part").Attr("access_through", "res_id").Field("res_id", Many2one("t.whole").Compute(Nothing)).Method(Nothing, [](TCall<void()>&) {});
}
STRATA_STATIC_APP(AppTdeci, "tdeci", "1.0", "")
{
	App.Model("t.whole").Field("name", Char());
	App.Model("t.part").Attr("access_through", "res_id").Field("res_id", Many2one("t.whole"));
}
STRATA_STATIC_APP(AppTdecj, "tdecj", "1.0", "")
{
	App.Model("t.whole").Field("name", Char());
	App.Model("t.holder").Field("res_id", Many2one("t.whole").Required());
	App.Model("t.part").Attr("access_through", "res_id").Delegate("t.holder", "holder_id").Field("holder_id", Many2one("t.holder").Required().OnDelete(Cascade));
}
STRATA_STATIC_APP(AppTdeck, "tdeck", "1.0", "")
{
	App.Model("t.whole").Field("name", Char());
	App.Model("t.part").Attr("access_through", "res_id").Field("res_id", Many2one("t.piece").Required());
	App.Model("t.piece").Attr("access_through", "res_id").Field("res_id", Many2one("t.part").Required());
}
// Such a chain may be as long as it likes.
STRATA_STATIC_APP(AppTdecl, "tdecl", "1.0", "")
{
	App.Model("t.whole").Field("name", Char());
	App.Model("t.part").Attr("access_through", "res_id").Field("res_id", Many2one("t.whole").Required());
	App.Model("t.piece").Attr("access_through", "res_id").Field("res_id", Many2one("t.part").Required());
}
// A list in tables of its own whose records have such a list too.
STRATA_STATIC_APP(AppTdecb, "tdecb", "1.0", "")
{
	App.Model("t.noted").Abstract().Field("note_ids", One2many("t.base_note", "res_id").OwnTable());
	App.Model("t.base_note").Abstract().Inherit("t.noted").Field("body", Char());
	App.Model("t.thing").Inherit("t.noted").Field("name", Char());
}
// A model given such a list by a later app, and what the list's shape says of itself.
STRATA_STATIC_APP(AppTdecm, "tdecm", "1.0", "")
{
	App.Model("t.base_note").Abstract().Description("Note").Table("t_notes_of_all").Field("body", Char());
	App.Model("t.noted").Abstract().Field("note_ids", One2many("t.base_note", "res_id").OwnTable());
	App.Model("t.remarked").Abstract().Field("remark", Char()); // has no such list: who takes it does not bring one
	App.Model("t.thing").Inherit("t.remarked").Description("Thing").Field("name", Char().Tracking(false)).Field("size", Char().Tracking());
	App.Model("t.gadget").Inherit("t.noted").Field("name", Char());
	App.Model("t.middle").Abstract().Inherit("t.noted");
	// Declared twice by one app; and followed ones that are worked out: kept, not kept, and not for everyone.
	App.Extend("t.thing").Field("name", Override().Help("What it is called"));
	App.Extend("t.thing").Field("made", Char().Compute(Nothing).Stored().Tracking()).Field("made_up", Char().Compute(Nothing).Tracking()).Field("secretly", Char().Tracking().Groups("base.group_system")).Method(Nothing, [](TCall<void()>& Self)
	{
		for (const FRecordset One : FRecordset(Self))
		{
			One.Set("made", "x");
			One.Set("made_up", "y");
		}
	});
}
STRATA_STATIC_APP(AppTdecn, "tdecn", "1.0", "tdecm")
{
	App.Extend("t.thing").Inherit("t.noted").Description("Better Thing");
	// The list comes to this one by way of a model of an earlier app.
	App.Model("t.far").Inherit("t.middle").Field("name", Char());
}
// Kept on another record: through a link that is not there, and through a text.
STRATA_STATIC_APP(AppTdeco, "tdeco", "1.0", "")
{
	App.Model("t.holder").Field("name", Char());
	App.Model("t.part").Delegate("t.holder", "gone_id").Field("code", Char());
}
STRATA_STATIC_APP(AppTdecp, "tdecp", "1.0", "")
{
	App.Model("t.holder").Field("name", Char());
	App.Model("t.part").Delegate("t.holder", "code").Field("code", Char());
}
// A board's columns come with the record a field is kept on.
STRATA_STATIC_APP(AppTdecq, "tdecq", "1.0", "")
{
	App.Model("t.board").Field("next_id", Many2one("t.board").GroupExpand("_t_columns")).Method(Columns, [](TCall<FRecordset(FDomain)>& Self, const FDomain&)
	{ return FRecordset(Self); });
	App.Model("t.poster").Delegate("t.board", "board_id").Field("board_id", Many2one("t.board").Required().OnDelete(Cascade));
}
// A board's columns: not a link, no such method, and a method of another shape.
STRATA_STATIC_APP(AppTdece, "tdece", "1.0", "")
{
	App.Model("t.board").Field("name", Char().GroupExpand("_t_columns")).Method(Columns, [](TCall<FRecordset(FDomain)>& Self, const FDomain&)
	{ return FRecordset(Self); });
}
STRATA_STATIC_APP(AppTdecf, "tdecf", "1.0", "")
{
	App.Model("t.board").Field("next_id", Many2one("t.board").GroupExpand("_t_nowhere"));
}
STRATA_STATIC_APP(AppTdecg, "tdecg", "1.0", "")
{
	App.Model("t.board").Field("next_id", Many2one("t.board").GroupExpand("_t_nothing")).Method(Nothing, [](TCall<void()>&) {});
}
STRATA_STATIC_APP(AppTdech, "tdech", "1.0", "")
{ // a method of that name, but another model's
	App.Model("t.board").Field("next_id", Many2one("t.board").GroupExpand("_t_columns"));
	App.Model("t.elsewhere").Field("name", Char()).Method(Columns, [](TCall<FRecordset(FDomain)>& Self, const FDomain&)
	{ return FRecordset(Self); });
}

// What is searched by a method: a stored field, one that is not computed, no such method, and one of another shape.
static TMethod<FValue(int64_t, FValue)> SearchIt{"_t_search_it"};
static FFieldSpec SearchedField(int Kind)
{
	FFieldSpec Field = Boolean();
	Field.Search(Kind == 2 ? "_t_nowhere" : Kind == 3 ? "_t_nothing"
	                                                  : "_t_search_it");
	if (Kind != 1)
	{
		Field.Compute(Nothing).Stored(Kind == 0);
	}
	return Field;
}
static void DeclareSearched(FApp& App, int Kind)
{
	App.Model("t.searched").Field("is_so", SearchedField(Kind)).Method(Nothing, [](TCall<void()>&) {}).Method(SearchIt, [](TCall<FValue(int64_t, FValue)>&, int64_t, FValue)
	{ return FValue(); });
}
STRATA_STATIC_APP(AppTdecr, "tdecr", "1.0", "")
{
	DeclareSearched(App, 0);
}
STRATA_STATIC_APP(AppTdecs, "tdecs", "1.0", "")
{
	DeclareSearched(App, 1);
}
STRATA_STATIC_APP(AppTdect, "tdect", "1.0", "")
{
	DeclareSearched(App, 2);
}
STRATA_STATIC_APP(AppTdecu, "tdecu", "1.0", "")
{
	DeclareSearched(App, 3);
}

// A field that had another name: one that is there still, and on a field that keeps nothing itself.
STRATA_STATIC_APP(AppTdecv, "tdecv", "1.0", "")
{
	App.Model("t.renamed").Field("name", Char()).Field("title", Char().RenamedFrom({"older", "name"}));
}
STRATA_STATIC_APP(AppTdecw, "tdecw", "1.0", "")
{
	App.Model("t.renamed").Field("name", Char()).Field("title", Char().Compute(Nothing).RenamedFrom({"older"})).Method(Nothing, [](TCall<void()>&) {});
}
STRATA_STATIC_APP(AppTdecx, "tdecx", "1.0", "")
{
	App.Model("t.renamed").Field("name", Char()).Field("title_ids", Many2many("t.renamed").RenamedFrom({"older"}));
}

// The same, for a field that is a member of a class.
struct FTRenamedMember : TModel<FTRenamedMember>
{
	static constexpr auto _name = "t.renamed_member";

	FChar Name = Char("name");
	FChar Title = Char("title").RenamedFrom({"name"});
};
struct FTSearchedMember : TModel<FTSearchedMember>
{
	static constexpr auto _name = "t.searched_member";

	FChar Name = Char("name").Search("_t_nowhere");
};
STRATA_STATIC_APP(AppTdecy, "tdecy", "1.0", "")
{
	App.Register<FTRenamedMember>();
}
STRATA_STATIC_APP(AppTdecz, "tdecz", "1.0", "")
{
	App.Register<FTSearchedMember>();
}
// A list is not searched by a method either.
STRATA_STATIC_APP(AppTdecaa, "tdecaa", "1.0", "")
{
	App.Model("t.searched").Field("parent_id", Many2one("t.searched")).Field("child_ids", One2many("t.searched", "parent_id").Search("_t_search_it")).Method(SearchIt, [](TCall<FValue(int64_t, FValue)>&, int64_t, FValue)
	{ return FValue(); });
}
// What becomes of a text when something is deleted; a default that does not fit; a related field that ends at a list;
// and one that depends on what lies behind a link that is not kept.
STRATA_STATIC_APP(AppTdecab, "tdecab", "1.0", "")
{
	App.Model("t.wrong").Field("name", Char().OnDelete(Cascade));
}
STRATA_STATIC_APP(AppTdecac, "tdecac", "1.0", "")
{
	App.Model("t.wrong").Field("size", Integer().Default("many"));
}
STRATA_STATIC_APP(AppTdecad, "tdecad", "1.0", "")
{
	App.Model("t.wrong").Field("next_id", Many2one("t.wrong")).Field("friend_ids", Many2many("t.wrong")).Field("their_ids", Related("next_id.friend_ids"));
}
STRATA_STATIC_APP(AppTdecae, "tdecae", "1.0", "")
{
	App.Model("t.wrong").Field("name", Char()).Field("made_id", Many2one("t.wrong").Compute(Nothing)).Field("title", Char().Compute(Nothing).Depends({"made_id.name"})).Method(Nothing, [](TCall<void()>&) {});
}
// Too long is for a text of its own kind, and at least one letter; one column of a table of links, without the other.
STRATA_STATIC_APP(AppTdecag, "tdecag", "1.0", "")
{
	App.Model("t.wrong").Field("size", Integer().Size(4));
}
STRATA_STATIC_APP(AppTdecah, "tdecah", "1.0", "")
{
	App.Model("t.wrong").Field("name", Char().Size(0));
}
STRATA_STATIC_APP(AppTdecai, "tdecai", "1.0", "")
{
	App.Model("t.wrong").Field("friend_ids", Many2many("t.wrong").Attr("relation", "t_wrong_rel").Attr("column2", "friend_id"));
}
// What a client is told of a field: its conditions, its default; nothing of what it has not.
STRATA_STATIC_APP(AppTdecaf, "tdecaf", "1.0", "")
{
	App.Model("t.told_of").Field("name", Char()).Field("story", Text().TextIndex()).Field("size", Integer().Default(3)).Field("next_id", Many2one("t.told_of").Domain("[('size', '>', 1)]"));
}

// Models to draw a plain screen for.
STRATA_STATIC_APP(AppTdraw, "tdraw", "1.0", "mail")
{
	App.Model("t.active_word").Field("active", Char()).Field("name", Char());                                                            // not the field that archives
	App.Model("t.active_made").Field("active", Boolean().Compute(Nothing)).Field("name", Char()).Method(Nothing, [](TCall<void()>&) {}); // nor one that is not kept
	App.Model("t.talks").Inherit("mail.thread").Field("name", Char());
	App.Model("t.talks_card").Delegate("t.talks", "talks_id").Field("talks_id", Many2one("t.talks").Required().OnDelete(Cascade)); // shows its fields, the messages too
	App.Model("t.plans").Inherit("mail.activity.mixin").Field("name", Char()).Field("friend_ids", Many2many("t.plans"));
	App.Model("t.period").Field("start", Char()).Field("start_date", Datetime().Compute(Nothing)).Field("date", Datetime()).Field("stop", Date()).Field("date_end", Datetime()).Method(Nothing, [](TCall<void()>&) {});
	App.Model("t.day").Field("date", Date()).Field("stop", Datetime());
	App.Model("t.span").Field("start_date", Date()).Field("end_date", Date());
	App.Model("t.begun").Field("start_date", Date()); // begins, and nothing says when it ends
	App.Model("t.measured")
		.Field("name", Char())
		.Field("count", Integer())
		.Field("weight", Float())
		.Field("currency_id", Many2one("res.currency"))
		.Field("worth", Monetary())
		.Field("kind", Selection({{"a", "A"}}))
		.Field("day", Date())
		.Field("at", Datetime())
		.Field("until", Datetime())
		.Field("yes", Boolean())
		.Field("made", Integer().Compute(Nothing))
		.Field("made_day", Date().Compute(Nothing))
		.Field("made_yes", Boolean().Compute(Nothing))
		.Field("tag_ids", Many2many("t.day"))
		.Method(Nothing, [](TCall<void()>&) {});
}

static void DeclarationTests()
{
	Run("declarations: a record that belongs to another must say so with a link that is kept and required, and end somewhere", []
	{
		Begin({});
		std::string Why;
		for (const char* App : {"tdeca", "tdecc", "tdecd", "tdeci", "tdecj", "tdeck"})
		{
			CHECK(!Install({App}, &Why));
			CHECK(Has(Why, "takes its access from the record in '") && Has(Why, "which has to be a stored, required many2one to a model with access of its own"));
		}
		CHECK(Install({"tdecl"}));
		CHECK(!Install({"tdecb"}, &Why));
		CHECK(Has(Why, "field 't.thing.base_note.note_ids' refers to model 't.thing.base_note.base_note', which no installed app defines"));
	});

	Run("declarations: a list in a table of its own belongs to the app that gave the model the list", []
	{
		Begin({"tdecn"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const auto AppsOf = [&](const char* Model)
		{ return Host::Field(Model, "res_id").Apps; };
		CHECK_EQ(AppsOf("t.thing.base_note"), std::string("tdecn"));
		CHECK_EQ(AppsOf("t.gadget.base_note"), std::string("tdecm"));
		CHECK_EQ(AppsOf("t.far.base_note"), std::string("tdecn"));
		CHECK_EQ(std::string(Host::Field("t.thing.base_note", "res_id").Label), std::string("Better Thing")); // as the model is called now
		// Each in a table of its own, whatever the shape is called.
		const FRecordset Thing = Base::Create(Env["t.thing"], Env.Vals({{"name", "a"}}));
		Base::Create(Env["t.gadget"], Env.Vals({{"name", "b"}}));
		Base::Create(Env["t.thing.base_note"], Env.Vals({{"res_id", FValue::Ref(Thing.Id())}, {"body", "of a"}}));
		CHECK_EQ(Thing.Related("note_ids").Num(), 1u);
		CHECK_EQ(Base::SearchCount(Env["t.gadget.base_note"], FDomain()), 0);
		CHECK_EQ(Sorted(Thing.FieldsWith("tracking")), (FStrings{"made", "made_up", "secretly", "size"}));
		CHECK_EQ(Thing.FieldsWith("@tracking"), FStrings{"made"});
		// "->a model": the links to one record of it, no lists and no links elsewhere.
		CHECK_EQ(Env["t.thing.base_note"].FieldsWith("->t.thing"), FStrings{"res_id"});
		CHECK(Env["t.thing.base_note"].FieldsWith("->t.thin").empty());
		CHECK(Thing.FieldsWith("->t.thing.base_note").empty());
		{ // of those the one who asks may see
			const st_id Plain = Base::Create(Env["res.users"], Env.Vals({{"name", "Plain"}, {"login", "plain"}, {"group_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}})).Id();
			Env.Commit();
			const Host::FEnvPtr Theirs = Host::NewEnvAs(Plain);
			CHECK_EQ(Sorted(FEnv(Theirs.get())["t.thing"].FieldsWith("tracking")), (FStrings{"made", "made_up", "size"}));
		}
		CHECK_EQ(Host::Field("t.thing", "name").Apps, std::string("tdecm")); // named once
		Env.Rollback();                                                      // an app's tables are made when nobody is using the others
		std::string Why;
		CHECK(!Install({"tdeco"}, &Why) && Has(Why, "delegates to 't.holder' through 'gone_id', but has no many2one field with that name"));
		CHECK(!Install({"tdecp"}, &Why) && Has(Why, "through 'code', but has no many2one field with that name"));
		CHECK(Install({"tdecq"}));
	});

	Run("declarations: a board takes its columns from a method of the model that gives records, for a link to one", []
	{
		Begin({});
		const std::pair<const char*, const char*> Wrong[] = {{"tdece", "only a link to one record does"}, {"tdecf", "which model 't.board' does not have"}, {"tdecg", "has to take conditions and give records"}, {"tdech", "which model 't.board' does not have"}};
		for (const auto& [App, Reason] : Wrong)
		{
			std::string Why;
			CHECK(!Install({App}, &Why));
			CHECK(Has(Why, "takes a board's columns from method '_t_") && Has(Why, Reason));
		}
	});

	Run("declarations: a renamed field names one that is gone, and keeps a value itself", []
	{
		Begin({});
		for (const char* App : {"tdecv", "tdecw", "tdecx"})
		{
			std::string Why;
			CHECK(!Install({App}, &Why));
			CHECK(Has(Why, "says it was called") && Has(Why, "a name no field has any more"));
		}
	});

	Run("declarations: what a field cannot be is refused, and says why", []
	{
		Begin({});
		const std::pair<const char*, const char*> Wrong[] = {{"tdecy", "a name no field has any more"}, {"tdecz", "only a computed field that is not stored is"}, {"tdecaa", "only a computed field that is not stored is"}, {"tdecab", "on_delete takes SetNull, Restrict or Cascade, on a many2one field"}, {"tdecac", "default of field 't.wrong.size'"}, {"tdecad", "ends at a list of records, which a related field cannot hold"}, {"tdecae", "that link is not stored, so changes behind it cannot be followed"}, {"tdecag", "Size() takes a number of characters, on a Char field"}, {"tdecah", "Size() takes a number of characters, on a Char field"}, {"tdecai", "names one column of its relation table"}};
		for (const auto& [App, Reason] : Wrong)
		{
			std::string Why;
			CHECK(!Install({App}, &Why));
			CHECK(Has(Why, Reason));
		}
		CHECK(FTRenamedMember().IsEmpty() && FTSearchedMember().IsEmpty()); // made as a record, such a class declares nothing
	});

	Run("declarations: a client is told a field's conditions and default, and of no default where there is none", []
	{
		Begin({"tdecaf"});
		const FRemote Told = Get("/api/models/t.told_of");
		const auto Of = [&](const char* Name)
		{
			for (const FJsonDoc& Field : Told.Body["fields"])
			{
				if (Field["name"] == Name)
				{
					return Field;
				}
			}
			return FJsonDoc();
		};
		CHECK(Of("size")["default"] == 3 && Of("next_id")["domain"] == "[('size', '>', 1)]");
		CHECK(!Of("name").contains("default") && !Of("name").contains("domain"));
	});

	Run("declarations: only a computed field that is not stored is searched by a method, and one that gives conditions", []
	{
		Begin({});
		const std::pair<const char*, const char*> Wrong[] = {{"tdecr", "only a computed field that is not stored is"}, {"tdecs", "only a computed field that is not stored is"}, {"tdect", "which model 't.searched' does not have"}, {"tdecu", "has to take a comparison and a value"}};
		for (const auto& [App, Reason] : Wrong)
		{
			std::string Why;
			CHECK(!Install({App}, &Why));
			CHECK(Has(Why, "'t.searched.is_so' is searched by method '_t_") && Has(Why, Reason));
		}
	});

	Run("views: a model nobody drew is shown plainly, with what it has", []
	{
		Begin({"tdraw"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const auto Arch = [&](const char* Model, const char* Type)
		{ return std::string(Base::GetView(Env[Model], 0, Type).Get("arch").AsStr()); };
		CHECK_EQ(Arch("t.active_word", "list"), std::string(R"(<list><field name="name"/><field name="active"/></list>)"));
		CHECK_EQ(Arch("t.active_made", "list"), std::string(R"(<list><field name="name"/><field name="active"/></list>)"));
		CHECK(Has(Arch("t.talks", "form"), "<chatter/>") && !Has(Arch("t.talks", "form"), "message_ids"));
		CHECK(Has(Arch("t.plans", "form"), "<chatter/>") && !Has(Arch("t.plans", "form"), "activity_ids") && Has(Arch("t.plans", "form"), R"(<field name="friend_ids"/>)"));
		CHECK(!Has(Arch("t.day", "form"), "<chatter/>"));
		CHECK(Env["t.talks_card"].Mapped("message_ids").IsEmpty() && !Has(Arch("t.talks_card", "form"), "<chatter/>")); // another record's messages
		CHECK_EQ(Arch("t.plans", "activity"), std::string("<activity/>"));
		CHECK_ERROR("has no activity view", Arch("t.talks", "activity"));
		CHECK_EQ(Arch("t.period", "gantt"), std::string(R"(<gantt date_start="date" date_stop="date_end"/>)"));
		CHECK_EQ(Arch("t.day", "calendar"), std::string(R"(<calendar date_start="date"/>)"));
		CHECK_ERROR("has no gantt view", Arch("t.day", "gantt"));
		CHECK_EQ(Arch("t.span", "gantt"), std::string(R"(<gantt date_start="start_date" date_stop="end_date"/>)"));
		CHECK_EQ(Arch("t.begun", "calendar"), std::string(R"(<calendar date_start="start_date"/>)"));
		CHECK_ERROR("has no gantt view", Arch("t.begun", "gantt"));
		CHECK_ERROR("has no calendar view", Arch("t.talks", "calendar"));
		CHECK_ERROR("has no kanban view", Arch("t.period", "kanban")); // a board is drawn by somebody, whatever dates there are
		// Records with "active" that is no switch are not archived by it.
		Base::Create(Env["t.active_word"], Env.Vals({{"name", "here"}}));
		Base::Create(Env["t.active_made"], Env.Vals({{"name", "here"}}));
		CHECK_EQ(Base::SearchCount(Env["t.active_word"], FDomain()), 1);
		CHECK_EQ(Base::SearchCount(Env["t.active_made"], FDomain()), 1);
	});

	Run("views: what a chart, a calendar and a plan say is checked against the model when they are saved", []
	{
		Begin({"tdraw"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const auto Save = [&](const std::string& Arch)
		{
			std::string Why;
			try
			{
				Env.Atomic([&]
				{ Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "v"}, {"model", "t.measured"}, {"arch", std::string_view(Arch)}})); });
			}
			catch (const FError& Problem)
			{
				Why = Problem.what();
			}
			return Why;
		};
		const auto Total = [&](const std::string& Field)
		{ return Save("<pivot><field " + Field + "/></pivot>"); };
		for (const char* Good : {"name=\"count\" type=\"measure\"", "name=\"weight\" type=\"measure\"", "name=\"worth\" type=\"measure\"", "name=\"tag_ids\" type=\"row\"", "name=\"kind\" type=\"col\"", "name=\"made\"", "name=\"day\" type=\"row\" interval=\"week\"",
		                         "name=\"at\" type=\"row\" interval=\"hour\""})
		{
			CHECK_EQ(Total(Good), std::string());
		}
		CHECK(Has(Total("name=\"name\" type=\"measure\""), "cannot be a measure"));
		CHECK(Has(Total("name=\"made\" type=\"measure\""), "cannot be a measure"));
		CHECK(Has(Total("name=\"made\" type=\"row\""), "it is not stored"));
		CHECK(Has(Total("name=\"day\" type=\"row\" interval=\"hour\""), "interval=\"hour\""));
		CHECK(Has(Total("name=\"day\" type=\"row\" interval=\"age\""), "interval=\"age\""));
		CHECK(Has(Total("name=\"count\" type=\"row\" interval=\"day\""), "interval=\"day\""));
		CHECK(Has(Total("name=\"count\" type=\"sum\""), "it is \"measure\", \"row\" or \"col\""));
		CHECK_EQ(Save("<list><field name=\"name\" type=\"measure\"/></list>"), std::string()); // only a chart and a pivot add up
		const auto Time = [&](const std::string& Says)
		{ return Save("<calendar " + Says + "/>"); };
		for (const char* Good : {"date_start=\"at\" date_stop=\"until\" all_day=\"yes\" color=\"kind\"", "date_start=\"day\" color=\"count\" date_delay=\"count\"", "date_start=\"day\" color=\"currency_id\" date_delay=\"weight\"", "date_start=\"at\" progress=\"weight\"",
		                         "date_start=\"at\" progress=\"made\""})
		{
			CHECK_EQ(Time(Good), std::string());
		}
		CHECK(Has(Time("date_start=\"made_day\""), "is not a stored date"));
		CHECK(Has(Time("date_start=\"name\""), "is not a stored date")); // the first field there is: it is there, and no date
		CHECK(Has(Time("date_start=\"day\" date_delay=\"made\""), "is not a stored number"));
		CHECK(Has(Time("date_start=\"day\" all_day=\"made_yes\""), "is not a stored yes or no"));
		CHECK(Has(Time("date_start=\"day\" color=\"weight\""), "is not a whole number, a choice"));
		CHECK(Has(Time("date_start=\"day\" date_stop=\"until\""), "two days or two moments"));
		// Views inside a field that lists records are that other model's, whichever kind they are.
		for (const char* Kind : {"list", "tree", "form", "kanban", "graph", "pivot", "calendar", "gantt", "activity", "search"})
		{
			CHECK(Has(Save("<form><field name=\"tag_ids\"><" + std::string(Kind) + "><field name=\"nowhere\"/></" + Kind + "></field></form>"), "model 't.day' has no field 'nowhere'"));
		}
		CHECK_EQ(Save("<form><field name=\"tag_ids\"><div><field name=\"nowhere\"/></div></field></form>"), std::string()); // not a view
	});
}

static const FArea GArea("declarations", {&AppTdeca, &AppTdecb, &AppTdecc, &AppTdecd, &AppTdeci, &AppTdecj, &AppTdeck, &AppTdecl, &AppTdecm, &AppTdecn, &AppTdeco, &AppTdecp, &AppTdecq, &AppTdece, &AppTdecf, &AppTdecg, &AppTdech, &AppTdecr, &AppTdecs, &AppTdect, &AppTdecu, &AppTdecv, &AppTdecw, &AppTdecx, &AppTdecy, &AppTdecz, &AppTdecaa, &AppTdecab, &AppTdecac, &AppTdecad, &AppTdecae, &AppTdecaf, &AppTdecag, &AppTdecah, &AppTdecai, &AppTdraw}, []
{
	DeclarationTests();
});
