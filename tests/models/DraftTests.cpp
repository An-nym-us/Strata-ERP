// A form being filled in is held to no rule of its table, on either storage, and what its onchange methods read is what was
// typed; saving asks every rule as before (ROADMAP 741).
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "worlds/OfTest.h"

#include "basics/WithoutThrowing.h"

#include <cstdint>
#include <string>
#include <utility>

using namespace Strata;

namespace
{
	// What a form's method did besides, for the tests to ask for: see _onchange_note.
	constinit TOfTest<std::string> GAlso;
} // namespace

struct FTSheetLine;

struct FTSheet : TModel<FTSheet>
{
	STRATA_MODEL_CLASS(FTSheet)
	static constexpr auto _name = "t.sheet";
	static constexpr auto _description = "Sheet";

	FChar Name = Char("name");
	FChar Kind = Char("kind").Default("plain");
	FChar Code = Char("code");
	FChar City = Char("city");
	FChar Note = Char("note");
	FChar Seen = Char("seen");
	FChar Wide = Char("wide").Compute("_compute_wide").Depends({"name"}).Store();
	TOne2many<FTSheetLine> LineIds = One2many("line_ids", "t.sheet_line", "sheet_id");
	FInteger Total = Integer("total").Compute("_compute_total").Depends({"line_ids.quantity"}).Store();

	FConstraint HasName = Check("has_name", FDomain{{.Field = "kind", .OperatorCode = ST_NE, .Value = "plain"}} || FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = FValue()}}, "A sheet has a name");
	FConstraint OneCode = Unique("code_uniq", {"code"}, "That code is taken");
	FConstraint WideInBounds = Check("wide_in_bounds", FDomain{{.Field = "wide", .OperatorCode = ST_NE, .Value = "too wide"}}, "That is too wide");

	STRATA_METHOD("_compute_wide", ComputeWide)
	void ComputeWide_Implementation()
	{
		for (const FTSheet& Sheet : *this)
		{
			Sheet.Wide = std::string(Sheet.Name) == "wide" ? "too wide" : "fits";
		}
	}
	STRATA_METHOD("_compute_total", ComputeTotal)
	void ComputeTotal_Implementation()
	{
		for (const FTSheet& Sheet : *this)
		{
			int64_t Sum = 0;
			for (const FRecordset&& Line : FRecordset(Sheet.LineIds))
			{
				Sum += Line.Get("quantity").AsInt();
			}
			Sheet.Total = Sum;
		}
	}

	[[nodiscard]] std::string Reads() const
	{
		return std::string(Name) + "/" + std::string(Kind) + "/" + std::string(Code) + "/" + std::string(City) + "/" + std::string(Wide);
	}

	// Says what the method reads: at once, and after what GAlso asks for.
	STRATA_ONCHANGE("_onchange_note", OnchangeNote, "note", "city")
	void OnchangeNote_Implementation()
	{
		std::string Said = Reads();
		if (*GAlso == "taken back")
		{ // everything is read from the table again; what the step typed goes with it
			try
			{
				Env().Atomic([&]
				{
					Name = "in between";
					Code = "in between";
					Code = "A"; // refused once more
					throw FError("not this");
				});
			}
			catch (const FError&)
			{
				Said += " then " + Reads();
			}
		}
		if (*GAlso == "batches")
		{
			ForEachBatch(FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids({Id()})}}, 1, [&](FTSheet& Batch)
			{
				Said += " then " + Batch.Reads();
				Batch.Code = "B"; // taken as well
			});
			Said += " then " + Reads();
		}
		if (*GAlso == "named")
		{ // no longer what the table refused
			Name = "Named";
			Code = "free";
			std::ignore = SearchCount(FDomain());
			Said += " then " + Reads() + ", found " + std::to_string(SearchCount(FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Named"}}));
		}
		if (*GAlso == "commit")
		{
			Env().Commit();
		}
		Said += ", in its city " + std::to_string(SearchCount(FDomain{{.Field = "city", .OperatorCode = ST_EQ, .Value = std::string(City)}}));
		Said += ", of its code " + std::to_string(SearchCount(FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = "A"}}));
		Seen = Said;
	}
};

struct FTSheetLine : TModel<FTSheetLine>
{
	STRATA_MODEL_CLASS(FTSheetLine)
	static constexpr auto _name = "t.sheet_line";
	static constexpr auto _description = "Line";
	static constexpr auto _rec_name = "code";

	TMany2one<FTSheet> SheetId = Many2one("sheet_id", "t.sheet").Required().OnDelete(Cascade);
	FChar Code = Char("code");
	FInteger Quantity = Integer("quantity").Default(1);

	FConstraint Once = Unique("sheet_code_uniq", {"sheet_id", "code"}, "Once on a sheet");
	FConstraint SomeOfIt = Check("some_of_it", FDomain{{.Field = "quantity", .OperatorCode = ST_GT, .Value = 0}}, "A line has some of it");
};

// Rules that let no row with empty columns in either: such a draft has no row at all.
struct FTStrict : TModel<FTStrict>
{
	STRATA_MODEL_CLASS(FTStrict)
	static constexpr auto _name = "t.strict";
	static constexpr auto _description = "Strict";

	FChar Name = Char("name");
	FChar Seen = Char("seen");
	FInteger Shelf = Integer("shelf");
	FInteger Lot = Integer("lot");

	FConstraint HasName = Check("has_name", FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = FValue()}}, "A name is needed");
	FConstraint OneAPlace = UniqueKey("place_key", {"shelf", "lot"}, "One a place");

	STRATA_ONCHANGE("_onchange_place", OnchangePlace, "shelf", "lot")
	void OnchangePlace_Implementation()
	{
		try
		{
			Env().Atomic(Throwing(FError("read it all again")));
		}
		catch (const FError&)
		{
			Seen = std::string(Name) + "/" + std::to_string(static_cast<int64_t>(Shelf)) + "/" + std::to_string(static_cast<int64_t>(Lot));
		}
		Name = "Given";
		std::ignore = SearchCount(FDomain());
		Seen = std::string(Seen) + " then " + std::string(Name);
	}
};

static constexpr TMethod<void()> FromCompany{"_t_from_company"};
static constexpr TMethod<void()> OfCountry{"_t_of_country"};
STRATA_STATIC_APP(AppTdraft, "tdraft", "1.0", "")
{
	App.Register<FTSheet, FTSheetLine, FTStrict>();
	App.Extend("res.partner")
		.Method(FromCompany, [](TCall<void()>& Self)
	{
		const FRecordset Company = Self[0].Related("parent_id");
		if (!Company.IsEmpty())
		{
			Self[0].Set("city", Company.Get("city"));
			Self[0].Set("country_id", Company.Get("country_id"));
			Self[0].Set("lang", Company.Get("lang"));
		}
	}).Onchange("_t_from_company", {"parent_id"})
		.Method(OfCountry, [](TCall<void()>& Self)
	{
		if (Self[0].Related("state_id").Related("country_id").Ids() != Self[0].Related("country_id").Ids())
		{
			Self[0].Set("state_id", FValue());
		}
	}).Onchange("_t_of_country", {"country_id"});
}

namespace
{
	// Everything these tables hold, to see that a form left nothing.
	std::string Kept()
	{
		auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		std::string All;
		for (const auto& [Model, Named] : {std::pair("t.sheet", "name"), std::pair("t.sheet_line", "code"), std::pair("t.strict", "name"), std::pair("res.partner", "name")})
		{
			for (const FRecordset&& One : Base::Search(Env[std::string_view(Model)], FDomain().WithArchived()))
			{
				All += std::string(Model) + " " + std::to_string(One.Id()) + " " + std::string(One.Get("write_date").IsNull() ? "" : "written") + " " + std::string(One.Get(Named).AsStr()) + "\n";
			}
		}
		return All;
	}
	std::string SeenOf(const FVals& Shown)
	{
		return std::string(Shown.Get("seen").AsStr());
	}
	// Nothing a form was asked for before is left for the next test's method to do.
	struct FAlso
	{
		explicit FAlso(const char* What)
		{
			*GAlso = What;
		}
		~FAlso()
		{
			Core::WithoutThrowing("forgetting what a form asks", []
			{ GAlso->clear(); });
		}
		FAlso(const FAlso&) = delete;
		FAlso(FAlso&&) = delete;
		FAlso& operator=(const FAlso&) = delete;
		FAlso& operator=(FAlso&&) = delete;
	};

	void ModelsDraftTestsEach()
	{
		Run("drafts: a new contact whose company is chosen before the name is filled in from it; saving it nameless is refused", []
		{
			Begin({"tdraft"});
			st_id Company = 0;
			st_id Country = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Country = Base::Search(Env["res.country"], FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = "BE"}}).Id();
				Company = Base::Create(Env["res.partner"], Env.Vals({{"name", "Deco"}, {"city", "Ghent"}, {"lang", "nl_BE"}, {"country_id", FValue::Ref(Country)}})).Id();
				Env.Commit();
			}
			const std::string Before = Kept();
			const FRemote Form = Post("/api/models/res.partner/onchange", {{"values", {{"name", nullptr}, {"type", "contact"}, {"parent_id", Company}}}, {"field", "parent_id"}});
			CHECK_EQ(Form.Status, 200);
			const FJsonDoc Shown = Form.Body.value("value", FJsonDoc::object());
			CHECK(Shown.value("city", "") == "Ghent" && Shown.value("lang", "") == "nl_BE");
			CHECK(Has(Shown.value("country_id", FJsonDoc()).dump(), std::to_string(Country)));
			CHECK(!Shown.contains("type") && !Shown.contains("name")); // as the form has them
			CHECK_EQ(Kept(), Before);
			REFUSED("/api/models/res.partner/create", ("{\"values\": {\"parent_id\": " + std::to_string(Company) + "}}").c_str(), 422, "Contacts require a name");
		});

		Run("drafts: a contact whose name was emptied still answers to its country, and keeps its name", []
		{
			Begin({"tdraft"});
			st_id Contact = 0;
			st_id Other = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Here = Base::Search(Env["res.country"], FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = "US"}});
				Other = Base::Search(Env["res.country"], FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = "BE"}}).Id();
				const FRecordset State = Base::Create(Env["res.country.state"], Env.Vals({{"name", "Draftland"}, {"code", "ZZD"}, {"country_id", FValue::Ref(Here.Id())}}));
				Contact = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}, {"country_id", FValue::Ref(Here.Id())}, {"state_id", FValue::Ref(State.Id())}})).Id();
				Env.Commit();
			}
			const std::string Before = Kept();
			const FRemote Form = Post("/api/models/res.partner/onchange", {{"id", Contact}, {"values", {{"name", nullptr}, {"country_id", Other}}}, {"field", "country_id"}});
			CHECK_EQ(Form.Status, 200);
			const FJsonDoc Shown = Form.Body.value("value", FJsonDoc::object());
			CHECK(Shown.contains("state_id") && Shown["state_id"].is_null());
			CHECK(!Shown.contains("name")); // the old name does not come back into the form
			CHECK_EQ(Kept(), Before);
			REFUSED("/api/models/res.partner/write", ("{\"ids\": [" + std::to_string(Contact) + "], \"values\": {\"name\": null}}").c_str(), 422, "Contacts require a name");
			CHECK_EQ(Kept(), Before);
		});

		Run("drafts: a value that is taken is read as it was typed, whatever else the methods do; saving it is refused", []
		{
			Begin({"tdraft"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			auto Sheets = Cast<FTSheet>(Env["t.sheet"]);
			Sheets.Create({{"name", "First"}, {"code", "A"}});
			FTSheet Second = Sheets.Create({{"name", "Second"}, {"code", "B"}, {"city", "Ghent"}});
			Env.Commit();
			const std::string Before = Kept();
			const auto New = [&](std::string_view Changed = "note")
			{ return SeenOf(Base::Onchange(Sheets, Env.Vals({{"name", FValue()}, {"code", "A"}, {"city", "Bruges"}, {"note", "x"}}), Changed)); };
			const auto Edited = [&]
			{ return SeenOf(Base::Onchange(Second, Env.Vals({{"name", FValue()}, {"code", "A"}, {"city", "Bruges"}, {"note", "x"}}), "note")); };
			// A search finds the draft by what no rule refused (its city), and not by what one did.
			const std::string Typed = "/plain/A/Bruges/fits";
			const std::string Found = ", in its city 1, of its code 1";
			CHECK_EQ(New(), Typed + Found);
			CHECK_EQ(Edited(), Typed + Found);
			{
				const FAlso Also("taken back");
				CHECK_EQ(New(), Typed + " then " + Typed + Found);
				CHECK_EQ(Edited(), Typed + " then " + Typed + Found);
			}
			{
				const FAlso Also("batches");
				CHECK_EQ(New(), Typed + " then " + Typed + " then /plain/B/Bruges/fits" + Found);
				CHECK_EQ(Edited(), Typed + " then " + Typed + " then /plain/B/Bruges/fits, in its city 1, of its code 1");
			}
			{
				const FAlso Also("named");
				CHECK_EQ(New(), Typed + " then Named/plain/free/Bruges/fits, found 1" + Found);
				CHECK_EQ(Edited(), Typed + " then Named/plain/free/Bruges/fits, found 1" + Found);
			}
			{ // a method cannot save what no rule was asked about
				const FAlso Also("commit");
				CHECK_ERROR("a form being filled in saves nothing", New());
				CHECK_ERROR("a form being filled in saves nothing", Edited());
			}
			CHECK_EQ(New(), Typed + Found);
			Env.Rollback();
			CHECK_EQ(Kept(), Before);
			CHECK_ERROR("That code is taken", Env.Atomic([&]
			{ Sheets.Create({{"name", "Third"}, {"code", "A"}}); }));
			CHECK_ERROR("That code is taken", Env.Atomic([&]
			{ Second.Code = "A"; }));
			CHECK_ERROR("A sheet has a name", Env.Atomic([&]
			{ Second.Name = ""; Second.Set("name", FValue()); }));
			CHECK(Second.Code == "B" && Second.Name == "Second"); // nothing of the forms is read any more
			Env.Rollback();
		});

		Run("drafts: a value worked out that a rule refuses keeps nobody from filling in the form", []
		{
			Begin({"tdraft"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			auto Sheets = Cast<FTSheet>(Env["t.sheet"]);
			const FTSheet Sheet = Sheets.Create({{"name", "First"}});
			Env.Commit();
			const FRecordset& Made = Sheet;
			for (const FRecordset& On : {Made, Env["t.sheet"].Browse(nullptr, 0)})
			{
				const FVals Shown = Base::Onchange(On, Env.Vals({{"name", "wide"}, {"city", "Ghent"}}), "city");
				CHECK_EQ(std::string(Shown.Get("wide").AsStr()), std::string("too wide"));
				CHECK_EQ(SeenOf(Shown), std::string("wide/plain//Ghent/too wide, in its city 1, of its code 0"));
			}
			CHECK_ERROR("That is too wide", Env.Atomic([&]
			{ Sheets.Create({{"name", "wide"}}); }));
			Env.Rollback();
		});

		Run("drafts: the lines of a new record are there for its totals, also those a rule refuses; saving refuses each", []
		{
			Begin({"tdraft"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			auto Sheets = Cast<FTSheet>(Env["t.sheet"]);
			FTSheet Saved = Sheets.Create({{"name", "Saved"}, {"line_ids", FCommand::List({FCommand::Create(Env.Vals({{"code", "a"}, {"quantity", 2}}))})}});
			Env.Commit();
			const std::string Before = Kept();
			const st_id Line = FRecordset(Saved.LineIds).Id();
			// The list goes into the values in the statement that makes it: it points at what is gone after that.
			const auto WithLines = [&](const FValue& Name, int64_t First, int64_t Second)
			{ return Env.Vals({{"name", Name}, {"line_ids", FCommand::List({FCommand::Create(Env.Vals({{"code", "x"}, {"quantity", First}})), FCommand::Create(Env.Vals({{"code", "x"}, {"quantity", Second}}))})}}); };
			// Neither named, nor its lines told apart, nor one of them of any quantity.
			CHECK_EQ(Base::Onchange(Sheets, WithLines(FValue(), 4, 3), "line_ids").Get("total").AsInt(), int64_t(7));
			CHECK_EQ(Base::Onchange(Sheets, WithLines(FValue(), 4, 0), "line_ids").Get("total").AsInt(), int64_t(4));
			CHECK_EQ(Base::Onchange(Sheets, WithLines(FValue(), -4, 1), "line_ids").Get("total").AsInt(), int64_t(-3));
			CHECK_EQ(Base::Onchange(Saved, Env.Vals({{"line_ids", FCommand::List({FCommand::Update(Line, Env.Vals({{"quantity", 0}})), FCommand::Create(Env.Vals({{"code", "a"}, {"quantity", 5}}))})}}), "line_ids").Get("total").AsInt(), int64_t(5));
			// A line's own form, on a sheet that is there and has one of that code.
			CHECK(!Base::Onchange(Env["t.sheet_line"], Env.Vals({{"sheet_id", FValue::Ref(Saved.Id())}, {"code", "a"}, {"quantity", 0}}), "code").Has("code"));
			if (!Program().Postgres.empty())
			{ // what is no rule of the table stays refused; the store in memory does not ask it
				CHECK_ERROR("links to a record that does not exist", Base::Onchange(Env["t.sheet_line"], Env.Vals({{"sheet_id", FValue::Ref(987654)}, {"code", "a"}}), "code"));
			}
			Env.Rollback();
			CHECK_EQ(Kept(), Before);
			CHECK_ERROR("Once on a sheet", Env.Atomic([&]
			{ Base::Create(Sheets, WithLines("Twice", 4, 3)); }));
			CHECK_ERROR("A line has some of it", Env.Atomic([&]
			{ Sheets.Create({{"name", "None"}, {"line_ids", FCommand::List({FCommand::Create(Env.Vals({{"code", "x"}, {"quantity", 0}}))})}}); }));
			CHECK_ERROR("A line has some of it", Env.Atomic([&]
			{ Saved.Write({{"line_ids", FCommand::List({FCommand::Update(Line, Env.Vals({{"quantity", 0}}))})}}); }));
			Env.Rollback();
		});

		Run("drafts: a rule that lets in no row without a value refuses no form either; saving is refused", []
		{
			Begin({"tdraft"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			auto Strict = Cast<FTStrict>(Env["t.strict"]);
			Strict.Create({{"name", "Both"}, {"shelf", 1}, {"lot", 5}});
			Strict.Create({{"name", "No lot"}, {"shelf", 1}});
			Strict.Create({{"name", "No shelf"}, {"lot", 5}});
			FTStrict Neither = Strict.Create({{"name", "Neither"}});
			Env.Commit();
			const std::string Before = Kept();
			const FRecordset& Made = Neither;
			for (const FRecordset& On : {Made, Env["t.strict"].Browse(nullptr, 0)})
			{
				CHECK_EQ(SeenOf(Base::Onchange(On, Env.Vals({{"name", FValue()}, {"shelf", 1}, {"lot", 5}}), "lot")), std::string("/1/5 then Given"));
				CHECK_EQ(SeenOf(Base::Onchange(On, Env.Vals({{"name", "Typed"}, {"shelf", 1}, {"lot", 5}}), "lot")), std::string("Typed/1/5 then Given"));
				CHECK_EQ(SeenOf(Base::Onchange(On, Env.Vals({{"name", FValue()}, {"shelf", 7}, {"lot", 7}}), "lot")), std::string("/7/7 then Given"));
			}
			Env.Rollback();
			CHECK_EQ(Kept(), Before);
			CHECK_ERROR("A name is needed", Env.Atomic([&]
			{ Strict.Create({{"shelf", 9}}); }));
			CHECK_ERROR("One a place", Env.Atomic([&]
			{ Strict.Create({{"name", "x"}, {"shelf", 1}, {"lot", 5}}); }));
			CHECK_ERROR("One a place", Env.Atomic([&]
			{ Neither.Write({{"shelf", 1}}); }));
			Env.Rollback();
		});
	}
} // namespace

extern const FArea ModelsDraftTests;
constinit const FArea ModelsDraftTests("drafts", {&AppTdraft}, ModelsDraftTestsEach);
