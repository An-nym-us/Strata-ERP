// Models and fields declared in records of a database join the classes of the installed apps (FitDeclared): what fits is
// there, what does not is left out alone with the reason, and nothing declared changes or opens a part an app ships.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "basics/Values.h"
#include "models/Declared.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constexpr TMethod<void()> OfMixin{"_t_dmixin_does"};
	constexpr TMethod<void()> OfPlace{"_t_dplace_does"};
	constexpr TMethod<void()> OfVisit{"_t_dvisit_does"};
	constexpr TMethod<void()> OfVisitToo{"_t_dvisit_does_too"};
	constexpr TMethod<void()> OpenToAll{"t_dvisit_opens"};
	constexpr TMethod<FRecordset(FDomain)> Columns{"_t_dvisit_columns"};
	constexpr TMethod<FValue()> Starts{"_t_dvisit_starts"};
	constexpr auto Nothing = [](TCall<void()>& /*Self*/) noexcept {};
} // namespace

STRATA_STATIC_APP(AppTdfits, "tdfits", "1.0", "")
{
	App.Model("t.dmixin").Abstract().Field("x_mixed", Char()).Method(OfMixin, Nothing);
	App.Model("t.dline").Abstract().Field("text", Char());
	App.Model("t.dplace").Field("line_ids", One2many("t.dline", "res_id").OwnTable()).Field("visit_ids", Many2many("t.dvisit").Groups("base.group_system")).Field("name", Char()).Field("x_known", Char()).Field("hidden", Char().Groups("base.group_system")).Field("secret", Char().Secret()).Field("amount", Integer());
	App.Model("t.dvisit").Field("name", Char()).Field("place_id", Many2one("t.dplace")).Field("closed_id", Many2one("t.dplace").Groups("base.group_system")).Field("fixed_id", Many2one("t.dplace").Readonly());
	App.Model("t.dtakes").Inherit("t.dplace").Field("x_own", Char());
	App.Model("t.dholds").Delegate("t.dplace", "place_id").Field("place_id", Many2one("t.dplace").Required().OnDelete(Cascade)).Field("x_holds", Char());
	App.Extend("t.dplace").Method(OfPlace, Nothing);
	App.Extend("t.dvisit").Method(OfVisit, Nothing).Method(OfVisitToo, Nothing).Method(OpenToAll, Nothing).Method(Columns, [](TCall<FRecordset(FDomain)>& Self, const FDomain& /*Among*/)
	{ return Self.Env()["t.dplace"]; })
		.Method(Starts, [](TCall<FValue()>& /*Self*/) noexcept
	{ return FValue(1); });
}

namespace
{
	using FOptions = std::vector<std::pair<const char*, Core::FVal>>;

	Core::FVal Said(const char* Text)
	{
		return Core::FVal::OfStr(Text);
	}
	Core::FVal Yes() noexcept
	{
		return Core::FVal::OfInt(1);
	}

	// What one app declares, put together by hand.
	class FParts
	{
	public:
		explicit FParts(std::string Name)
			: App(std::move(Name)), Parts(std::make_shared<Core::FAppDef>())
		{
		}
		Core::FModelDef& Model(std::string_view Name, const FOptions& Options = {})
		{
			Core::FModelDef& Made = Parts->Models.emplace_back();
			Made.App = Parts.get();
			Made.Name = Core::MakePermanentName(Name);
			for (const auto& [Key, Value] : Options)
			{
				Made.Attributes.emplace_back(Core::MakePermanentName(Key), Value);
			}
			return Made;
		}
		Core::FModelDef& Extend(std::string_view Name)
		{
			Core::FModelDef& Made = Model(Name);
			Made.bExtends = true;
			return Made;
		}
		[[nodiscard]] Core::FDeclared Done() const
		{
			return {.App = App, .Parts = Parts};
		}

	private:
		std::string App;
		std::shared_ptr<Core::FAppDef> Parts;
	};

	void Put(Core::FModelDef& Model, std::string_view Name, uint32_t Type, const FOptions& Options = {})
	{
		Core::FFieldDef& Field = Model.Fields.emplace_back();
		Field.Name = Core::MakePermanentName(Name);
		Field.Type = Type;
		for (const auto& [Key, Value] : Options)
		{
			Field.Attributes.emplace_back(Core::MakePermanentName(Key), Value);
		}
	}

	// Has a definition bring a method; nobody runs it here.
	void Bring(Core::FModelDef& Model, std::string_view Method)
	{
		static constinit int Anything = 0;
		const uint32_t Id = Core::MethodFind(Core::MakePermanentName(Method));
		CHECK(Id != 0);
		Model.Methods.push_back({.Method = Id, .FunctionPointer = &Anything, .Thunk = [](void* /*Function*/, st_call* /*Call*/, const st_value* /*Given*/, uint32_t /*Count*/, st_value* /*Out*/) noexcept
		{ return 0; }});
	}
	void Watch(Core::FModelDef& Model, std::string_view Method, const FStrings& Fields, uint32_t Kind = ST_C_METHOD)
	{
		Core::FConstraintDef& Rule = Model.Constraints.emplace_back();
		Rule.Kind = Kind;
		Rule.Name = Core::MakePermanentName(Method);
		for (const std::string& Field : Fields)
		{
			Rule.Fields.push_back(Core::MakePermanentName(Field));
		}
	}

	Core::FFitted Fit(const std::vector<Core::FDeclared>& Given)
	{
		const std::shared_ptr<Core::FRegistry> Plain = Core::MakeRegistry({"base", "tdfits"});
		Core::FFitted Fitted = Core::FitDeclared(*Plain, Given);
		CHECK(Fitted.Classes != nullptr);
		CHECK_EQ(Fitted.Classes->AllApps().size(), Plain->AllApps().size());
		return Fitted;
	}

	// "app: model.field", sorted; a reason is asked for by itself.
	FStrings Out(const Core::FFitted& Fitted)
	{
		FStrings All;
		for (const Core::FLeftOut& One : Fitted.LeftOut)
		{
			CHECK(!One.Why.empty());
			All.push_back(One.App + ": " + One.Model + (One.Field.empty() ? "" : "." + One.Field));
		}
		return Sorted(All);
	}
	std::string WhyOf(const Core::FFitted& Fitted, const std::string& Field)
	{
		for (const Core::FLeftOut& One : Fitted.LeftOut)
		{
			if (One.Field == Field)
			{
				return One.Why;
			}
		}
		return "it is there";
	}
	const Core::FField* FieldOf(const Core::FFitted& Fitted, const char* Model, std::string_view Field)
	{
		const Core::FModelClass* const Class = Fitted.Classes->Get(Core::FindPermanentName(Model));
		return Class == nullptr ? nullptr : Class->FieldNamed(Core::FindPermanentName(Field));
	}

	void EachOfWhatFits()
	{
		Run("declared parts: fields and models from records are there beside the apps' own, and say where they come from", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Place = Made.Extend("t.dplace");
			Put(Place, "x_note", ST_F_CHAR, {{"label", Said("Note")}, {"default", Said("new")}});
			Put(Place, "x_trips", ST_F_ONE2MANY, {{"comodel", Said("x_trip")}, {"inverse", Said("x_place")}});
			Core::FModelDef& Trip = Made.Model("x_trip", {{"description", Said("Trip")}, {"rec_name", Said("x_name")}, {"order", Said("x_name desc")}});
			Trip.Inherit = {Core::MakePermanentName("t.dmixin")};
			Put(Trip, "x_name", ST_F_CHAR);
			Put(Trip, "x_place", ST_F_MANY2ONE, {{"comodel", Said("t.dplace")}, {"ondelete", Core::FVal::OfInt(ST_OD_CASCADE)}});
			Put(Trip, "x_place_name", ST_F_RELATED, {{"related", Said("x_place.name")}});
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK(Fitted.LeftOut.empty());
			const Core::FField* const Note = FieldOf(Fitted, "t.dplace", "x_note");
			CHECK(Note != nullptr && Note->bFromRecords && Note->Label == "Note" && Note->Apps == FStrings{"tdfits"});
			CHECK(!FieldOf(Fitted, "t.dplace", "name")->bFromRecords);
			CHECK(FieldOf(Fitted, "t.dtakes", "x_note") != nullptr && FieldOf(Fitted, "t.dholds", "x_note") != nullptr);
			const Core::FModelClass* const Class = Fitted.Classes->Get(Core::FindPermanentName("x_trip"));
			const Core::FModelClass& Trips = RequirePointed(Class);
			CHECK(Trips.bFromRecords && Trips.OriginApp == "tdfits" && Trips.Table == "x_trip" && Trips.Description == "Trip");
			CHECK_EQ(Core::NameToText(Trips.RecName), "x_name");
			CHECK(!Trips.Order.empty() && FieldOf(Fitted, "x_trip", "x_mixed") != nullptr);
			CHECK_EQ(FieldOf(Fitted, "x_trip", "x_place_name")->Type, uint32_t{ST_F_CHAR});
		});

		Run("declared parts: one that does not fit is left out alone, with the reason", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Place = Made.Extend("t.dplace");
			Put(Place, "x_first", ST_F_CHAR);
			Put(Place, "x_nowhere", ST_F_MANY2ONE, {{"comodel", Said("t.gone")}});
			Put(Place, "x_path", ST_F_RELATED, {{"related", Said("x_last.nothing")}});
			Put(Place, "x_digits", ST_F_CHAR, {{"digits", Core::FVal::OfInt(2)}});
			Put(Place, "x_last", ST_F_MANY2ONE, {{"comodel", Said("t.dvisit")}});
			Made.Extend("t.gone");
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"tdfits: t.dplace.x_digits", "tdfits: t.dplace.x_nowhere", "tdfits: t.dplace.x_path", "tdfits: t.gone"}));
			CHECK(FieldOf(Fitted, "t.dplace", "x_first") != nullptr && FieldOf(Fitted, "t.dplace", "x_last") != nullptr);
			CHECK(FieldOf(Fitted, "t.dplace", "x_digits") == nullptr);
			CHECK(Has(WhyOf(Fitted, "x_nowhere"), "'t.gone', which no installed app has") && Has(WhyOf(Fitted, "x_path"), "nothing") && Has(WhyOf(Fitted, "x_digits"), "Digits()"));
			CHECK(Fit({}).LeftOut.empty());
		});

		Run("declared parts: of two that take one name the first has it, on every model that has the field", []
		{
			Begin({"tdfits"});
			FParts First("tdfits");
			FParts Second("base");
			Put(First.Extend("t.dtakes"), "x_same", ST_F_CHAR);
			Put(Second.Extend("t.dplace"), "x_same", ST_F_INT);
			Core::FModelDef& Holds = Second.Extend("t.dholds");
			Put(Holds, "x_same", ST_F_BOOL);
			Put(Holds, "x_known", ST_F_CHAR);
			Core::FModelDef& Place = First.Extend("t.dplace");
			for (const char* Name : {"x_known", "x_own", "x_holds"})
			{
				Put(Place, Name, ST_F_CHAR);
			}
			Core::FModelDef& New = First.Model("x_new");
			New.Inherit = {Core::MakePermanentName("t.dmixin")};
			Put(New, "x_mixed", ST_F_INT);
			Second.Model("x_new");
			const Core::FFitted Fitted = Fit({First.Done(), Second.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"base: t.dholds.x_known", "base: t.dplace.x_same", "base: x_new", "tdfits: t.dplace.x_holds", "tdfits: t.dplace.x_known", "tdfits: t.dplace.x_own", "tdfits: x_new.x_mixed"}));
			CHECK_EQ(FieldOf(Fitted, "t.dtakes", "x_same")->Type, uint32_t{ST_F_CHAR});
			CHECK(FieldOf(Fitted, "t.dplace", "x_same") == nullptr);
			CHECK_EQ(FieldOf(Fitted, "t.dholds", "x_same")->Type, uint32_t{ST_F_BOOL});
			CHECK_EQ(FieldOf(Fitted, "x_new", "x_mixed")->Type, uint32_t{ST_F_CHAR});
		});

		Run("declared parts: a model goes with all its fields where its rules or its access do not fit, and what leads to it too", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Closed = Made.Model("x_ruled");
			Put(Closed, "x_name", ST_F_CHAR);
			Core::FRecordRuleDef Rule;
			Rule.Key = Core::MakePermanentName("x_ruled_mine");
			Rule.Sentence = "Mine";
			Rule.Domain.push_back({.Field = Core::MakePermanentName("x_owner"), .OperatorCode = ST_EQ, .Value = Yes(), .Ids = {}});
			Closed.RecordRules.push_back(Rule);
			Put(Made.Extend("t.dplace"), "x_ruled_id", ST_F_MANY2ONE, {{"comodel", Said("x_ruled")}});
			Put(Made.Model("x_through", {{"access_through", Said("x_missing")}}), "x_name", ST_F_CHAR);
			Put(Made.Model("x_loose", {{"order", Said("x_missing")}}), "x_name", ST_F_CHAR);
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"tdfits: t.dplace.x_ruled_id", "tdfits: x_loose.order", "tdfits: x_ruled", "tdfits: x_through"}));
			CHECK(Has(WhyOf(Fitted, ""), "x_owner"));
			CHECK(FieldOf(Fitted, "x_loose", "x_name") != nullptr && FieldOf(Fitted, "x_ruled", "x_name") == nullptr);
			Put(Closed, "x_owner", ST_F_INT);
			const Core::FFitted Now = Fit({Made.Done()});
			CHECK_EQ(Out(Now), (FStrings{"tdfits: x_loose.order", "tdfits: x_through"}));
			CHECK_EQ(Now.Classes->Get(Core::FindPermanentName("x_ruled"))->RecordRules.size(), size_t{1});
		});
	}

	void EachOfWhatMayNotBe()
	{
		Run("declared parts: a name begins with x_ and holds small letters, digits and _, 40 at the most", []
		{
			Begin({"tdfits"});
			const std::string Longest = "x_" + std::string(Core::MostLettersOfDeclared - 2, 'a');
			const std::vector<std::string> Wrong{"", "x_", "note", "X_note", "x_Note", "x_no te", "x_no\"te", "x_n\xC3\xB6te", "x_a.b", Longest + "a", std::string("x_a\0b", 5)};
			FParts Made("tdfits");
			Core::FModelDef& Place = Made.Extend("t.dplace");
			for (const std::string& Name : Wrong)
			{
				Put(Place, Name, ST_F_CHAR);
				Made.Model(Name);
			}
			Put(Place, Longest, ST_F_CHAR);
			Put(Place, "x_1", ST_F_CHAR);
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Fitted.LeftOut.size(), 2 * Wrong.size());
			for (const Core::FLeftOut& One : Fitted.LeftOut)
			{
				CHECK(Has(One.Why, "begin with x_"));
			}
			CHECK(FieldOf(Fitted, "t.dplace", Longest) != nullptr && FieldOf(Fitted, "t.dplace", "x_1") != nullptr);
		});

		Run("declared parts: nothing declared changes what an app ships, names code or gives a role", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Place = Made.Extend("t.dplace");
			Put(Place, "x_keep", ST_F_KEEP);
			Put(Place, "x_type", uint32_t{ST_F_REFERENCE} + 1);
			for (const char* Key : {"compute", "inverse_method", "default_method", "search_method", "group_expand", "depends", "own_table", "implied_group", "for_database", "renamed_from", "selection_add", "reference"})
			{
				Put(Place, std::string("x_") + Key, ST_F_CHAR, {{Key, Said("name")}});
			}
			Put(Place, "x_unsaid", ST_F_REFERENCE);
			Put(Place, "x_cascade", ST_F_MANY2ONE, {{"comodel", Said("t.dvisit")}, {"ondelete", Core::FVal::OfInt(ST_OD_CASCADE)}});
			Put(Place, "x_links", ST_F_MANY2MANY, {{"comodel", Said("res.groups")}, {"relation", Said("res_groups_users_rel")}, {"column1", Said("a")}, {"column2", Said("b")}});
			Put(Place, "x_table", ST_F_MANY2MANY, {{"comodel", Said("t.dvisit")}, {"relation", Said("x_made")}, {"column1", Said("a")}, {"column2", Said("b")}});
			Made.Model("x_made");
			for (const char* Model : {"ir.model", "res.groups", "res.config.settings", "res.users.settings", "base", "t.dmixin"})
			{
				Put(Made.Extend(Model), "x_more", ST_F_CHAR);
			}
			Made.Extend("t.dvisit").Attributes.emplace_back(Core::MakePermanentName("order"), Said("name"));
			Made.Extend("t.dtakes").Delegates.emplace_back(Core::MakePermanentName("t.dplace"), Core::MakePermanentName("place_id"));
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Fitted.LeftOut.size(), size_t{2 + 12 + 4 + 6 + 2});
			CHECK_EQ(Fitted.Classes->Get(Core::FindPermanentName("x_made"))->Table, "x_made");
			CHECK_EQ(WhyOf(Fitted, "x_keep"), "it says no type there is");
			CHECK_EQ(WhyOf(Fitted, "x_type"), "it says no type there is");
			CHECK(Has(WhyOf(Fitted, "x_table"), "'x_made' is there already"));
			for (const Core::FField& Field : Fitted.Classes->Get(Core::FindPermanentName("t.dplace"))->Fields)
			{
				CHECK(!Field.bFromRecords);
			}
		});

		Run("declared parts: a new model takes from mixins alone, delegates to nothing and brings no code", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			for (const char* Key : {"table", "abstract", "transient", "by_code", "code_methods", "insiders_only", "about_field"})
			{
				Made.Model(std::string("x_") + Key, {{Key, Said("x_other")}});
			}
			Made.Model("x_itself").Delegates.emplace_back(Core::MakePermanentName("x_itself"), Core::MakePermanentName("x_id"));
			for (const std::string_view Parent : {"t.dplace", "x_itself", "t.gone", "base"})
			{
				Made.Model(std::string("x_of_") + std::to_string(Parent.size()) + "_" + Parent.front()).Inherit = {Core::MakePermanentName(Parent)};
			}
			Made.Model("x_checks").Constraints.emplace_back();
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Fitted.LeftOut.size(), size_t{7 + 1 + 4 + 1});
		});

		Run("declared parts: a field worked out from a hidden one is kept for the same roles, or there is none", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Visit = Made.Extend("t.dvisit");
			Put(Visit, "x_open", ST_F_RELATED, {{"related", Said("place_id.name")}});
			Put(Visit, "x_hidden", ST_F_RELATED, {{"related", Said("place_id.hidden")}});
			Put(Visit, "x_wider", ST_F_RELATED, {{"related", Said("place_id.hidden")}, {"groups", Said("base.group_user")}});
			Put(Visit, "x_secret", ST_F_RELATED, {{"related", Said("place_id.secret")}});
			Put(Visit, "x_way", ST_F_RELATED, {{"related", Said("closed_id.name")}});
			Put(Visit, "x_same", ST_F_RELATED, {{"related", Said("closed_id.name")}, {"groups", Said("base.group_system")}});
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"tdfits: t.dvisit.x_secret", "tdfits: t.dvisit.x_way", "tdfits: t.dvisit.x_wider"}));
			CHECK_EQ(FieldOf(Fitted, "t.dvisit", "x_hidden")->Groups, FStrings{"base.group_system"});
		});

		Run("declared parts: a list shows and sets no links that are kept from somebody or set by nobody", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Place = Made.Extend("t.dplace");
			Put(Place, "x_closed", ST_F_ONE2MANY, {{"comodel", Said("t.dvisit")}, {"inverse", Said("closed_id")}});
			Put(Place, "x_closed_same", ST_F_ONE2MANY, {{"comodel", Said("t.dvisit")}, {"inverse", Said("closed_id")}, {"groups", Said("base.group_system")}});
			Put(Place, "x_fixed", ST_F_ONE2MANY, {{"comodel", Said("t.dvisit")}, {"inverse", Said("fixed_id")}});
			Put(Place, "x_fixed_read", ST_F_ONE2MANY, {{"comodel", Said("t.dvisit")}, {"inverse", Said("fixed_id")}, {"readonly", Yes()}});
			Put(Place, "x_shared", ST_F_MANY2MANY, {{"comodel", Said("t.dvisit")}, {"relation", Said("x_shared")}}); // t.dtakes has the places' fields too: two lists in one table
			const auto Pairs = [](const char* Linked, const char* Mine, const char* Theirs, const char* Table = "x_pairs")
			{ return FOptions{{"comodel", Said(Linked)}, {"relation", Said(Table)}, {"column1", Said(Mine)}, {"column2", Said(Theirs)}}; };
			Core::FModelDef& Tour = Made.Model("x_tour");
			Put(Tour, "x_pairs_here", ST_F_MANY2MANY, Pairs("t.dvisit", "x_one", "x_other"));
			Put(Tour, "x_even_here", ST_F_MANY2MANY, Pairs("t.dvisit", "x_one", "x_other", "x_even"));
			Core::FModelDef& Visit = Made.Extend("t.dvisit");
			Put(Visit, "x_places", ST_F_MANY2MANY, {{"comodel", Said("t.dplace")}}); // the app's own list of places' visits is in the table these two would share
			FOptions Narrower = Pairs("x_tour", "x_other", "x_one");
			Narrower.emplace_back("groups", Said("base.group_system"));
			Put(Visit, "x_pairs_narrow", ST_F_MANY2MANY, Narrower);
			Put(Visit, "x_even_there", ST_F_MANY2MANY, Pairs("x_tour", "x_other", "x_one", "x_even"));
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"tdfits: t.dplace.x_closed", "tdfits: t.dplace.x_fixed", "tdfits: t.dplace.x_shared", "tdfits: t.dvisit.x_pairs_narrow"}));
			CHECK(Has(WhyOf(Fitted, "x_closed"), "closed_id") && Has(WhyOf(Fitted, "x_fixed"), "read only") && Has(WhyOf(Fitted, "x_pairs_narrow"), "table of its own"));
			const Core::FField* const Places = FieldOf(Fitted, "t.dvisit", "x_places");
			CHECK(Places != nullptr && Places->Mirrors.empty() && Places->RelationTableName == "t_dvisit_x_places_rel");
			const Core::FField* const There = FieldOf(Fitted, "t.dvisit", "x_even_there");
			CHECK(There != nullptr && There->Mirrors.size() == 1 && Has(WhyOf(Fitted, "x_shared"), "relation table"));
		});

		Run("declared parts: what shows a field of another record is neither stored nor set, and names no record where it is hidden", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Visit = Made.Extend("t.dvisit");
			Put(Visit, "x_stored", ST_F_RELATED, {{"related", Said("place_id.name")}, {"store", Yes()}});
			Put(Visit, "x_set", ST_F_RELATED, {{"related", Said("place_id.name")}, {"readonly", Core::FVal::OfInt(0)}});
			Put(Visit, "x_shown", ST_F_RELATED, {{"related", Said("place_id.name")}});
			const auto Named = [&Made](const char* Model, uint32_t Type, const FOptions& Options)
			{
				Core::FModelDef& Trip = Made.Model(Model, {{"rec_name", Said("x_called")}});
				Put(Trip, "x_place", ST_F_MANY2ONE, {{"comodel", Said("t.dplace")}});
				Put(Trip, "x_called", Type, Options);
			};
			Named("x_open", ST_F_CHAR, {});
			Named("x_roles", ST_F_CHAR, {{"groups", Said("base.group_system")}});
			Named("x_secret", ST_F_CHAR, {{"secret", Yes()}});
			Named("x_follows", ST_F_RELATED, {{"related", Said("x_place.name")}});
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"tdfits: t.dvisit.x_set", "tdfits: t.dvisit.x_stored", "tdfits: x_follows.rec_name", "tdfits: x_roles.rec_name", "tdfits: x_secret.rec_name"}));
			CHECK(FieldOf(Fitted, "t.dvisit", "x_shown")->WorkedOutAsReader() && !FieldOf(Fitted, "x_roles", "x_called")->WorkedOutAsReader());
			CHECK_EQ(Core::NameToText(Fitted.Classes->Get(Core::FindPermanentName("x_open"))->RecName), "x_called");
		});

		Run("declared parts: what is said twice, or cannot be understood, leaves the field out and never opens it", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Place = Made.Extend("t.dplace");
			Put(Place, "x_twice", ST_F_MANY2ONE, {{"comodel", Said("t.dvisit")}, {"ondelete", Core::FVal::OfInt(ST_OD_SET_NULL)}, {"ondelete", Core::FVal::OfInt(ST_OD_CASCADE)}});
			for (const char* Key : {"secret", "readonly", "required", "check_company"})
			{
				Put(Place, std::string("x_") + Key, ST_F_CHAR, {{Key, Said("true")}});
			}
			const std::vector<Core::FVal> NoRoles{Said(""), Said(","), Said("!"), Said("base.group_user, !"), Yes()};
			for (size_t At = 0; At < NoRoles.size(); ++At)
			{
				Put(Place, "x_roles_" + std::to_string(At), ST_F_CHAR, {{"groups", NoRoles.at(At)}});
			}
			for (const uint32_t Link : {uint32_t{ST_F_MANY2ONE}, uint32_t{ST_F_ONE2MANY}, uint32_t{ST_F_MANY2MANY}})
			{
				Put(Place, "x_link_" + std::to_string(Link), Link);
			}
			Put(Place, "x_text", ST_F_CHAR, {{"comodel", Said("t.dvisit")}});
			Put(Place, "x_right", ST_F_CHAR, {{"secret", Core::FVal::OfInt(0)}, {"groups", Said("base.group_user,!base.group_portal")}});
			Made.Model("x_twice", {{"access_through", Said("x_a")}, {"access_through", Said("x_b")}});
			Core::FModelDef& Sorted = Made.Model("x_sorted", {{"order", Said("x_a, x_a, x_a, x_a, x_a")}});
			Put(Sorted, "x_a", ST_F_MANY2ONE, {{"comodel", Said("x_sorted")}});
			Core::FModelDef& Shorter = Made.Model("x_shorter", {{"order", Said("x_a, x_a, x_a, x_a")}});
			Put(Shorter, "x_a", ST_F_MANY2ONE, {{"comodel", Said("x_shorter")}});
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Fitted.LeftOut.size(), size_t{1 + 4 + 5 + 3 + 1 + 1 + 1});
			CHECK(FieldOf(Fitted, "t.dplace", "x_right") != nullptr && !WhyOf(Fitted, "order").empty());
			CHECK(Fitted.Classes->Get(Core::FindPermanentName("x_sorted"))->Order.empty() != Fitted.Classes->Get(Core::FindPermanentName("x_shorter"))->Order.empty());
			for (const Core::FField& Field : Fitted.Classes->Get(Core::FindPermanentName("t.dplace"))->Fields)
			{
				CHECK(!Field.bFromRecords || Core::NameToText(Field.Name) == "x_right");
			}
		});

		Run("declared parts: no two keep their records in one table, and none is called as the database calls its own", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			for (const char* Name : {"x_a_seq", "x_a_pkey", "x_a_idx"})
			{
				Made.Model(Name);
			}
			Put(Made.Model("x_a"), "x_bs", ST_F_MANY2MANY, {{"comodel", Said("t.dvisit")}});
			Made.Model("x_a_x_bs_rel");
			Core::FModelDef& Visit = Made.Extend("t.dvisit");
			Put(Visit, "x_ended", ST_F_MANY2MANY, {{"comodel", Said("t.dplace")}, {"relation", Said("x_b_idx")}, {"column1", Said("a")}, {"column2", Said("b")}});
			Put(Made.Extend("t.dplace.dline"), "x_more", ST_F_CHAR);
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"tdfits: t.dplace.dline", "tdfits: t.dvisit.x_ended", "tdfits: x_a.x_bs", "tdfits: x_a_idx", "tdfits: x_a_pkey", "tdfits: x_a_seq"}));
			CHECK(Has(WhyOf(Fitted, "x_bs"), "x_a_x_bs_rel"));
		});

		Run("declared parts: who said a name first keeps it, also where that part cannot be now or its app is about to go", []
		{
			Begin({"tdfits"});
			FParts First("tdfits");
			FParts Second("base");
			Put(First.Extend("t.dplace"), "x_ref", ST_F_MANY2ONE, {{"comodel", Said("t.gone")}});
			Put(Second.Extend("t.dplace"), "x_ref", ST_F_MANY2ONE, {{"comodel", Said("t.dvisit")}});
			First.Model("x_trip").Inherit = {Core::MakePermanentName("t.gone")};
			Second.Model("x_trip");
			CHECK_EQ(Out(Fit({First.Done(), Second.Done()})), (FStrings{"base: t.dplace.x_ref", "base: x_trip", "tdfits: t.dplace.x_ref", "tdfits: x_trip"}));

			Core::FDeclared Going = First.Done();
			Going.App = "tdgone"; // an app that is not among the installed ones any more
			Going.bNamesOnly = true;
			const Core::FFitted Without = Fit({Going, Second.Done()});
			CHECK_EQ(Out(Without), (FStrings{"base: t.dplace.x_ref", "base: x_trip"}));
			CHECK(FieldOf(Without, "t.dplace", "x_ref") == nullptr);
			CHECK(Fit({Second.Done()}).LeftOut.empty());
		});

		Run("declared parts: of two that take one name the one whose values the database keeps has it, and what comes later is what is one too many", []
		{
			Begin({"tdfits"});
			FParts First("tdfits");
			FParts Second("base");
			Put(First.Extend("t.dplace"), "x_ref", ST_F_CHAR);
			Put(Second.Extend("t.dholds"), "x_ref", ST_F_INT);
			First.Model("x_trip");
			Second.Model("x_trip");
			Core::FDeclared Kept = Second.Done();
			Kept.Noted = {{"t.dholds", "x_ref"}, {"x_trip", ""}};
			const Core::FFitted Fitted = Fit({First.Done(), Kept});
			CHECK_EQ(Out(Fitted), (FStrings{"tdfits: t.dplace.x_ref", "tdfits: x_trip"}));
			CHECK_EQ(FieldOf(Fitted, "t.dholds", "x_ref")->Type, uint32_t{ST_F_INT});

			FParts Many("tdfits");
			Core::FModelDef& Visit = Many.Extend("t.dvisit");
			for (size_t At = 0; At <= Core::MostDeclaredFields; ++At)
			{
				Put(Visit, "x_" + std::to_string(At), ST_F_INT);
			}
			Core::FDeclared Full = Many.Done();
			Full.Noted = {{"t.dvisit", "x_" + std::to_string(Core::MostDeclaredFields)}};
			CHECK_EQ(Out(Fit({Full})), FStrings{"tdfits: t.dvisit.x_" + std::to_string(Core::MostDeclaredFields - 1)});
		});

		Run("declared parts: where very many do not fit the search for them ends, and the apps' own classes are there", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Put(Made.Extend("t.dplace"), "x_note", ST_F_CHAR);
			for (size_t At = 0; At < Core::MostDeclaredModels; ++At)
			{
				Made.Model("x_m" + std::to_string(At), {{"access_through", Said("x_missing")}});
			}
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Fitted.LeftOut.size(), Core::MostDeclaredModels);
			CHECK(FieldOf(Fitted, "t.dplace", "x_note") != nullptr && Fitted.Classes->Get(Core::FindPermanentName("x_m0")) == nullptr);
		});

		Run("declared parts: one field more than the most is left out", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Place = Made.Extend("t.dplace");
			for (size_t At = 0; At <= Core::MostDeclaredFields; ++At)
			{
				Put(Place, "x_" + std::to_string(At), ST_F_INT);
			}
			for (size_t At = 0; At <= Core::MostDeclaredModels; ++At)
			{
				Made.Model("x_m" + std::to_string(At));
			}
			CHECK_EQ(Out(Fit({Made.Done()})), (FStrings{"tdfits: t.dplace.x_" + std::to_string(Core::MostDeclaredFields), "tdfits: x_m" + std::to_string(Core::MostDeclaredModels)}));

			FParts Following("tdfits");
			Core::FModelDef& Visit = Following.Extend("t.dvisit");
			for (size_t At = 0; At < Core::MostDeclaredFollowing; ++At)
			{
				Put(Visit, "x_" + std::to_string(At), ST_F_RELATED, {{"related", Said("place_id.name")}});
			}
			CHECK(Fit({Following.Done()}).LeftOut.empty());
			Core::FModelDef& Beside = Following.Extend("t.dplace"); // as the other has the most fields already
			Put(Beside, "x_visit", ST_F_MANY2ONE, {{"comodel", Said("t.dvisit")}});
			Put(Beside, "x_related", ST_F_RELATED, {{"related", Said("x_visit.name")}});
			Put(Beside, "x_summed", ST_F_INT, {{"sum_of", Said("x_visit.id")}});
			const Core::FFitted Full = Fit({Following.Done()});
			CHECK_EQ(Out(Full), (FStrings{"tdfits: t.dplace.x_related", "tdfits: t.dplace.x_summed"}));
			CHECK(Has(WhyOf(Full, "x_related"), "worked out from others") && Has(WhyOf(Full, "x_summed"), "worked out from others"));
		});

		Run("declared parts: all models together have a most of fields too, a choice field has one of choices, and a model's name is shorter than a field's", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			for (size_t At = 0; At <= Core::MostDeclaredInAll; ++At)
			{
				const std::string Of = "x_m" + std::to_string(At / 100);
				if (At % 100 == 0)
				{
					Made.Model(Of);
				}
				Put(Made.Extend(Of), "x_" + std::to_string(At), ST_F_INT);
			}
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Out(Fitted), FStrings{"tdfits: x_m20.x_2000"});
			CHECK(Has(Fitted.LeftOut.at(0).Why, "2000 declared fields already"));

			FParts Chosen("tdfits");
			std::string Choices;
			for (size_t At = 0; At < Core::MostDeclaredChoices; ++At)
			{
				Choices += (At == 0 ? "" : "\n") + std::to_string(At) + "=Choice";
			}
			Put(Chosen.Extend("t.dplace"), "x_most", ST_F_SELECTION, {{"selection", Core::FVal::OfStr(Choices)}});
			Choices += "\nz=Last";
			Put(Chosen.Extend("t.dplace"), "x_more", ST_F_SELECTION, {{"selection", Core::FVal::OfStr(Choices)}});
			const std::string Longest = "x_" + std::string(Core::MostLettersOfDeclaredModel - 2, 'a');
			Chosen.Model(Longest);
			Chosen.Model(Longest + "a");
			Put(Chosen.Extend("t.dplace"), Longest + "a", ST_F_CHAR);
			CHECK_EQ(Out(Fit({Chosen.Done()})), (FStrings{"tdfits: t.dplace.x_more", "tdfits: " + Longest + "a"}));
		});

		Run("declared parts: what its app leaves out says why, keeps its name from every other app, and is another definition than the same one that is there", []
		{
			Begin({"tdfits"});
			FParts First("tdfits");
			FParts Second("base");
			Put(First.Extend("t.dplace"), "x_ref", ST_F_CHAR);
			First.Model("x_trip");
			const Core::FDeclared There = First.Done();
			FParts Leaves("tdfits");
			Core::FModelDef& Place = Leaves.Extend("t.dplace");
			Put(Place, "x_ref", ST_F_CHAR);
			Place.Fields.at(0).WhyOut = "not now";
			Leaves.Model("x_trip").WhyOut = "nor this";
			Put(Second.Extend("t.dplace"), "x_ref", ST_F_INT);
			Second.Model("x_trip");
			const Core::FFitted Fitted = Fit({Leaves.Done(), Second.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"base: t.dplace.x_ref", "base: x_trip", "tdfits: t.dplace.x_ref", "tdfits: x_trip"}));
			CHECK_EQ(WhyOf(Fitted, "x_ref"), "not now");
			CHECK_EQ(WhyOf(Fitted, ""), "nor this");
			CHECK(Core::DeclareTheSame(There, There) && !Core::DeclareTheSame(There, Leaves.Done()));
			FParts ModelAlone("tdfits");
			Put(ModelAlone.Extend("t.dplace"), "x_ref", ST_F_CHAR);
			ModelAlone.Model("x_trip").WhyOut = "nor this";
			CHECK(!Core::DeclareTheSame(There, ModelAlone.Done()));
		});
	}

	Core::FRecordRuleDef RuleOf(std::string_view Key, const char* Field)
	{
		Core::FRecordRuleDef Rule;
		Rule.Key = Core::MakePermanentName(Key);
		Rule.Sentence = "Mine";
		Rule.Domain.push_back({.Field = Core::MakePermanentName(Field), .OperatorCode = ST_EQ, .Value = Yes(), .Ids = {}});
		return Rule;
	}

	// A model with one part of each kind that is compared, and what `Change` makes of it.
	template <class F>
	Core::FDeclared TripWith(const F& Change)
	{
		FParts Made("tdfits");
		Core::FModelDef& Trip = Made.Model("x_trip", {{"order", Said("x_count")}, {"log_access", Yes()}});
		Trip.Inherit = {Core::MakePermanentName("t.dmixin")};
		Put(Trip, "x_count", ST_F_INT, {{"label", Said("Count")}});
		Watch(Trip, "_t_dvisit_does", {"x_count"});
		Trip.RecordRules.push_back(RuleOf("x_mine", "x_count"));
		Change(Trip);
		return Made.Done();
	}

	void EachOfWhatIsCompared()
	{
		Run("declared parts: two definitions are the same only while nothing said in them differs", []
		{
			Begin({"tdfits"});
			const Core::FDeclared There = TripWith([](Core::FModelDef& /*Trip*/) noexcept {});
			const auto IsTheSame = [&There](const auto& Change)
			{ return Core::DeclareTheSame(There, TripWith(Change)); };
			const st_name Another = Core::MakePermanentName("x_another");
			CHECK(IsTheSame([](Core::FModelDef& /*Trip*/) noexcept {}));
			CHECK(!IsTheSame([&](Core::FModelDef& Trip) noexcept
			{ Trip.Name = Another; }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip) noexcept
			{ Trip.bExtends = true; }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip) noexcept
			{ Trip.Inherit.clear(); }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip)
			{ Trip.WhyOut = "not now"; }));
			CHECK(!IsTheSame([&](Core::FModelDef& Trip)
			{ Trip.Attributes.at(0).first = Another; }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip)
			{ Trip.Attributes.at(0).second = Said("x_count desc"); }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip)
			{ Trip.Attributes.at(1).second.Type = ST_BOOL; })); // 1 and yes
			CHECK(!IsTheSame([&](Core::FModelDef& Trip)
			{ Trip.Fields.at(0).Name = Another; }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip)
			{ Trip.Fields.at(0).Type = ST_F_FLOAT; }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip)
			{ Trip.Fields.at(0).WhyOut = "not now"; }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip)
			{ Trip.Fields.at(0).Attributes.clear(); }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip)
			{ Trip.Constraints.at(0).Kind = ST_C_UNIQUE; }));
			CHECK(!IsTheSame([&](Core::FModelDef& Trip)
			{ Trip.Constraints.at(0).Name = Another; }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip)
			{ Trip.Constraints.at(0).Fields.clear(); }));
			CHECK(!IsTheSame([&](Core::FModelDef& Trip)
			{ Trip.RecordRules.at(0).Key = Another; }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip)
			{ Trip.RecordRules.at(0).Sentence = "Ours"; }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip)
			{ Trip.RecordRules.at(0).Perms = ST_PERM_CREATE; }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip)
			{ Trip.RecordRules.at(0).Flags = ST_RULE_GLOBAL; }));
			CHECK(!IsTheSame([](Core::FModelDef& Trip)
			{ Trip.RecordRules.at(0).Domain.clear(); }));
			Core::FDeclared Theirs = There;
			Theirs.App = "base";
			CHECK(!Core::DeclareTheSame(There, Theirs));
		});

		Run("declared parts: a record rule has a name of its own that begins with x_, or its model is left out", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			const auto AddWithRule = [&Made](const char* Name, const char* Key)
			{
				Core::FModelDef& Model = Made.Model(Name);
				Put(Model, "x_owner", ST_F_INT);
				Model.RecordRules.push_back(RuleOf(Key, "x_owner"));
			};
			AddWithRule("x_first", "x_mine");
			AddWithRule("x_again", "x_mine");
			AddWithRule("x_plain", "mine");
			AddWithRule("x_other", "x_theirs");
			CHECK_EQ(Out(Fit({Made.Done()})), (FStrings{"tdfits: x_again", "tdfits: x_plain"}));
		});

		Run("declared parts: to a model fields and checks can be added, and of all else a definition may hold no part", []
		{
			Begin({"tdfits"});
			const st_name Place = Core::MakePermanentName("t.dplace");
			const st_name Mixin = Core::MakePermanentName("t.dmixin");
			const auto Made = [](FParts& Parts)
			{ Put(Parts.Model("x_trip"), "x_name", ST_F_CHAR); };
			const auto Refuses = [&](const auto& Change)
			{
				FParts Shipped("tdfits");
				Core::FModelDef& Visit = Shipped.Extend("t.dvisit");
				Put(Visit, "x_note", ST_F_CHAR);
				Change(Visit);
				FParts Own("tdfits");
				Made(Own);
				Core::FModelDef& Trip = Own.Extend("x_trip");
				Put(Trip, "x_note", ST_F_CHAR);
				Change(Trip);
				const Core::FFitted ToShipped = Fit({Shipped.Done()});
				const Core::FFitted ToOwn = Fit({Own.Done()});
				CHECK_EQ(ToShipped.LeftOut.size(), ToOwn.LeftOut.size());
				return FieldOf(ToShipped, "t.dvisit", "x_note") == nullptr && FieldOf(ToOwn, "x_trip", "x_note") == nullptr && FieldOf(ToOwn, "x_trip", "x_name") != nullptr;
			};
			CHECK(!Refuses([](Core::FModelDef& /*Added*/) noexcept {}));
			CHECK(Refuses([&](Core::FModelDef& Added)
			{ Added.Inherit.push_back(Mixin); }));
			CHECK(Refuses([&](Core::FModelDef& Added)
			{ Added.Delegates.emplace_back(Place, Core::MakePermanentName("place_id")); }));
			CHECK(Refuses([](Core::FModelDef& Added)
			{ Added.Attributes.emplace_back(Core::MakePermanentName("order"), Said("id")); }));
			CHECK(Refuses([](Core::FModelDef& Added)
			{ Watch(Added, "x_alone", {"id"}, ST_C_UNIQUE); }));
			CHECK(Refuses([](Core::FModelDef& Added)
			{
				Watch(Added, "_t_dplace_does", {"id"});
				Added.Constraints.back().Check.push_back({.Field = Core::MakePermanentName("id"), .OperatorCode = ST_EQ, .Value = Yes(), .Ids = {}});
			}));
			CHECK(Refuses([](Core::FModelDef& Added)
			{ Added.RecordRules.push_back(RuleOf("x_mine", "id")); }));
			CHECK(Refuses([](Core::FModelDef& Added)
			{ Added.RuleSwitches.push_back({.Rule = "x_mine", .Role = "base.group_user", .Mode = ST_RULE_ALLOW}); }));

			FParts Alone("tdfits"); // what takes from another model brings nothing beside it, no method and no check either
			Made(Alone);
			Core::FModelDef& WithMethod = Alone.Extend("x_trip");
			WithMethod.Inherit = {Mixin};
			Bring(WithMethod, "_t_dvisit_does");
			CHECK_EQ(Out(Fit({Alone.Done()})), FStrings{"tdfits: x_trip.t.dmixin"});
			FParts Watching("tdfits");
			Made(Watching);
			Core::FModelDef& WithCheck = Watching.Extend("x_trip");
			WithCheck.Inherit = {Mixin};
			Watch(WithCheck, "_t_dvisit_does", {"x_name"});
			CHECK_EQ(Out(Fit({Watching.Done()})), FStrings{"tdfits: x_trip.t.dmixin"});

			FParts New("tdfits");
			New.Model("x_switches").RuleSwitches.push_back({.Rule = "x_mine", .Role = "base.group_user", .Mode = ST_RULE_ALLOW});
			CHECK_EQ(Out(Fit({New.Done()})), FStrings{"tdfits: x_switches"});
		});

		Run("declared parts: a field the database holds something else for is left out, on every model that has its model's fields, and no other", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Place = Made.Extend("t.dplace");
			for (const char* Name : {"x_here", "x_there", "x_elsewhere", "x_free"})
			{
				Put(Place, Name, ST_F_CHAR);
			}
			Core::FDeclared Held = Made.Done();
			Held.Unfit = {{{"t.dplace", "x_here"}, "held here"}, {{"t.dtakes", "x_there"}, "held there"}, {{"t.dvisit", "x_elsewhere"}, "held elsewhere"}, {{"t.gone", "x_free"}, "held by nobody"}};
			const Core::FFitted Fitted = Fit({Held});
			CHECK_EQ(Out(Fitted), (FStrings{"tdfits: t.dplace.x_here", "tdfits: t.dplace.x_there"}));
			CHECK_EQ(WhyOf(Fitted, "x_here"), "held here");
			CHECK_EQ(WhyOf(Fitted, "x_there"), "held there");
		});

		Run("declared parts: a list of links has a table with a name that fits, is secret on both sides or on none, and an added link lets go what it leads to", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			const auto Links = [](Core::FModelDef& Model, const char* Name, const char* Linked, const char* Table, bool bFirst, bool bSecret = false)
			{
				FOptions Options{{"comodel", Said(Linked)}, {"relation", Said(Table)}, {"column1", Said(bFirst ? "x_one" : "x_other")}, {"column2", Said(bFirst ? "x_other" : "x_one")}};
				if (bSecret)
				{
					Options.emplace_back("secret", Yes());
				}
				Put(Model, Name, ST_F_MANY2MANY, Options);
			};
			Core::FModelDef& Tour = Made.Model("x_tour");
			Core::FModelDef& Visit = Made.Extend("t.dvisit");
			Links(Tour, "x_named", "t.dvisit", "links_of_mine", true);
			Links(Tour, "x_open_here", "t.dvisit", "x_half", true);
			Links(Visit, "x_secret_there", "x_tour", "x_half", false, true);
			Links(Tour, "x_secret_here", "t.dvisit", "x_whole", true, true);
			Links(Visit, "x_as_secret", "x_tour", "x_whole", false, true);
			Put(Visit, "x_lets_go", ST_F_MANY2ONE, {{"comodel", Said("t.dplace")}, {"ondelete", Core::FVal::OfInt(ST_OD_SET_NULL)}});
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"tdfits: t.dvisit.x_secret_there", "tdfits: x_tour.x_named"}));
			CHECK(Has(WhyOf(Fitted, "x_named"), "has no fitting name") && Has(WhyOf(Fitted, "x_secret_there"), "table of its own"));
		});
	}

	void EachOfItsMethods()
	{
		Run("declared parts: a field is worked out, starts and has its columns by methods its app brings with it, and by no other", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Place = Made.Extend("t.dplace");
			Bring(Place, "_t_dvisit_does");
			Bring(Place, "_t_dvisit_starts");
			Bring(Place, "_t_dvisit_columns");
			Bring(Place, "t_dvisit_opens");
			Bring(Place, "_t_dplace_does");
			Put(Place, "x_sum", ST_F_INT, {{"compute", Said("_t_dvisit_does")}, {"store", Yes()}, {"depends", Said("amount,name")}, {"rule_text", Said("amount * 2")}});
			Put(Place, "x_loose", ST_F_INT, {{"compute", Said("_t_dvisit_does")}, {"depends", Said("amount")}});
			Put(Place, "x_switched", ST_F_INT, {{"compute", Said("_t_dvisit_does")}, {"depends", Said("amount")}, {"store", Core::FVal::OfInt(0)}});
			Put(Place, "x_silent", ST_F_INT, {{"compute", Said("_t_dvisit_does")}, {"store", Yes()}});
			Put(Place, "x_empty", ST_F_INT, {{"compute", Said("_t_dvisit_does")}, {"store", Yes()}, {"depends", Said("")}});
			Put(Place, "x_shipped", ST_F_INT, {{"compute", Said("_t_dplace_does")}, {"store", Yes()}, {"depends", Said("amount")}});
			Put(Place, "x_start", ST_F_INT, {{"default_method", Said("_t_dvisit_starts")}});
			Put(Place, "x_board", ST_F_MANY2ONE, {{"comodel", Said("t.dvisit")}, {"group_expand", Said("_t_dvisit_columns")}});
			Put(Made.Extend("t.dtakes"), "x_elsewhere", ST_F_INT, {{"default_method", Said("_t_dvisit_starts")}}); // brought to the model it takes from
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"tdfits: t.dplace._t_dplace_does", "tdfits: t.dplace.t_dvisit_opens", "tdfits: t.dplace.x_empty", "tdfits: t.dplace.x_loose", "tdfits: t.dplace.x_shipped", "tdfits: t.dplace.x_silent", "tdfits: t.dplace.x_switched", "tdfits: t.dtakes.x_elsewhere"}));
			CHECK(Has(WhyOf(Fitted, "_t_dplace_does"), "has a method of that name already") && Has(WhyOf(Fitted, "t_dvisit_opens"), "begins with _"));
			CHECK(Has(WhyOf(Fitted, "x_shipped"), "does not bring to this model") && Has(WhyOf(Fitted, "x_loose"), "is stored, and says"));
			const Core::FField* const Sum = FieldOf(Fitted, "t.dplace", "x_sum");
			CHECK(Sum != nullptr && Sum->Stored() && Sum->Computed() && Sum->RuleText == "amount * 2" && Sum->Depends == FStrings({"amount", "name"}));
			CHECK(FieldOf(Fitted, "t.dplace", "x_start")->DefaultMethodId != 0U && FieldOf(Fitted, "t.dplace", "x_board")->GroupExpandId != 0U);
		});

		Run("declared parts: a method is brought where none of its name is, on no model it comes to, and by one app alone", []
		{
			Begin({"tdfits"});
			FParts First("tdfits");
			FParts Second("base");
			Bring(First.Extend("t.dplace"), "_t_dvisit_does");
			Bring(First.Extend("t.dplace"), "_t_dvisit_does"); // the same one, with another field
			Core::FModelDef& Mixed = First.Model("x_mixes");
			Mixed.Inherit = {Core::MakePermanentName("t.dmixin")};
			Bring(Mixed, "_t_dmixin_does");
			Bring(Second.Extend("t.dtakes"), "_t_dvisit_does"); // has it from t.dplace now
			Bring(Second.Extend("t.dplace"), "_t_dvisit_does_too");
			Bring(Second.Extend("t.dvisit"), "_t_dplace_does");
			const Core::FFitted Fitted = Fit({First.Done(), Second.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"base: t.dtakes._t_dvisit_does", "tdfits: x_mixes._t_dmixin_does"}));
			const auto Runs = [&](const char* Model, std::string_view Method)
			{ return Fitted.Classes->Get(Core::FindPermanentName(Model))->Chains.Has(Core::MethodFind(Core::FindPermanentName(Method))); };
			CHECK(Runs("t.dplace", "_t_dvisit_does") && Runs("t.dtakes", "_t_dvisit_does_too") && Runs("t.dvisit", "_t_dplace_does") && Runs("x_mixes", "_t_dmixin_does"));
		});

		Run("declared parts: what a method works out from a hidden field is kept for the same roles, or there is none", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Visit = Made.Extend("t.dvisit");
			Bring(Visit, "_t_dplace_does");
			const auto From = [&](const char* Name, const char* Paths, const std::string& Roles)
			{
				FOptions Options{{"compute", Said("_t_dplace_does")}, {"store", Yes()}, {"depends", Said(Paths)}};
				if (!Roles.empty())
				{
					Options.emplace_back("groups", Core::FVal::OfStr(Roles));
				}
				Put(Visit, Name, ST_F_CHAR, Options);
			};
			From("x_open", "name,place_id.name", "");
			From("x_hidden", "name,place_id.hidden", "");
			From("x_same", "place_id.hidden,closed_id.name", "base.group_system");
			From("x_way", "closed_id.name", "");
			From("x_secret", "place_id.secret", "base.group_system");
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"tdfits: t.dvisit.x_hidden", "tdfits: t.dvisit.x_secret", "tdfits: t.dvisit.x_way"}));
			CHECK(Has(WhyOf(Fitted, "x_hidden"), "not everybody who sees this one may see"));
		});

		Run("declared parts: a check is a method its app brings, of fields that are there; one that does not fit is left out alone", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Core::FModelDef& Place = Made.Extend("t.dplace");
			Bring(Place, "_t_dvisit_does");
			Put(Place, "x_count", ST_F_INT);
			Watch(Place, "_t_dvisit_does", {"amount", "x_count"});
			Watch(Place, "_t_dplace_does", {"amount"});
			Core::FModelDef& Trip = Made.Model("x_trip");
			Bring(Trip, "_t_dvisit_does_too");
			Watch(Trip, "_t_dvisit_does_too", {"x_missing"});
			Watch(Made.Extend("t.dtakes"), "x_alone", {"name"}, ST_C_UNIQUE);
			Watch(Made.Model("x_unique"), "x_alone", {"id"}, ST_C_UNIQUE);
			const Core::FFitted Fitted = Fit({Made.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"tdfits: t.dplace._t_dplace_does", "tdfits: t.dtakes", "tdfits: x_trip._t_dvisit_does_too", "tdfits: x_unique"}));
			CHECK(Fitted.Classes->Get(Core::FindPermanentName("x_trip")) != nullptr);
			FParts Another("tdfits");
			Core::FModelDef& Other = Another.Extend("t.dplace");
			Bring(Other, "_t_dvisit_does");
			Put(Other, "x_count", ST_F_INT);
			Watch(Other, "_t_dvisit_does", {"x_count"});
			FParts Same("tdfits");
			Core::FModelDef& Alike = Same.Extend("t.dplace");
			Bring(Alike, "_t_dvisit_does");
			Put(Alike, "x_count", ST_F_INT);
			const Core::FDeclared Without = Same.Done();
			CHECK(!Core::DeclareTheSame(Another.Done(), Without));
			Watch(Alike, "_t_dvisit_does", {"x_count"});
			CHECK(Core::DeclareTheSame(Another.Done(), Same.Done()));
			Alike.Constraints.at(0).Fields.push_back(Core::MakePermanentName("amount"));
			CHECK(!Core::DeclareTheSame(Another.Done(), Same.Done()));
		});
	}

	void EachOfWhatIsAddedToItsOwn()
	{
		Run("declared parts: an app adds to a model of its own, and what that takes from another model goes alone while the other is missing", []
		{
			Begin({"tdfits"});
			FParts Made("tdfits");
			Made.Extend("x_trip").Inherit = {Core::MakePermanentName("t.dmixin")}; // before it, which makes no difference
			Put(Made.Extend("x_trip"), "x_later", ST_F_CHAR);
			Made.Extend("x_trip").Inherit = {Core::MakePermanentName("t.gone")};
			Put(Made.Model("x_trip", {{"by_code", Yes()}}), "x_name", ST_F_CHAR);
			Put(Made.Extend("x_trip"), "x_mixed", ST_F_CHAR); // the mixin has one
			Core::FModelDef& Both = Made.Extend("x_trip");
			Both.Inherit = {Core::MakePermanentName("t.dline")};
			Put(Both, "x_both", ST_F_CHAR);
			Made.Extend("x_trip").Attributes.emplace_back(Core::MakePermanentName("order"), Said("x_name"));
			FParts Other("base");
			Put(Other.Extend("x_trip"), "x_theirs", ST_F_CHAR);
			const Core::FFitted Fitted = Fit({Made.Done(), Other.Done()});
			CHECK_EQ(Out(Fitted), (FStrings{"base: x_trip", "tdfits: x_trip", "tdfits: x_trip.t.dline", "tdfits: x_trip.t.gone", "tdfits: x_trip.x_mixed"}));
			CHECK(FieldOf(Fitted, "x_trip", "x_name") != nullptr && FieldOf(Fitted, "x_trip", "x_later") != nullptr && FieldOf(Fitted, "x_trip", "x_mixed") != nullptr);
			CHECK(Fitted.Classes->Get(Core::FindPermanentName("x_trip"))->bByCode);
		});

		Run("declared parts: what may be said of a field and of a model is on one list, and nothing else is taken", []
		{
			Begin({"tdfits"});
			const FStrings OfField{"check_company", "column1", "column2", "comodel", "compute", "copy", "currency_field", "default", "default_method", "depends", "digits", "domain", "group_expand", "groups", "help", "image", "index", "inverse", "label", "ondelete", "readonly", "reference", "related", "relation", "required", "rule_text", "secret", "selection", "size", "store", "sum_of", "text_index", "tracking"};
			const FStrings OfModel{"access_through", "by_code", "description", "log_access", "order", "parent_name", "parent_store", "rec_name"};
			const FStrings OfCode{"about_field", "abstract", "code_methods", "depends_context", "depends_on_models", "for_database", "implied_group", "insiders_only", "inverse_method", "models_with", "optional", "own_table", "renamed_from", "replaces", "rule_formerly", "search_method", "selection_add", "table", "transient", "nothing_there_is"};
			std::vector<std::string> All = OfField;
			All.insert(All.end(), OfModel.begin(), OfModel.end());
			All.insert(All.end(), OfCode.begin(), OfCode.end());
			FParts Made("tdfits");
			Core::FModelDef& Place = Made.Extend("t.dplace");
			for (const std::string& Key : All)
			{
				Put(Place, "x_" + Key, ST_F_CHAR, {{Key.c_str(), Yes()}});
				Made.Model("x_" + Key, {{Key.c_str(), Yes()}});
			}
			FStrings Refused;
			for (const Core::FLeftOut& One : Fit({Made.Done()}).LeftOut)
			{
				if (Has(One.Why, "which only an app's code can say of a "))
				{
					Refused.push_back((One.Field.empty() ? "model " + One.Model : "field " + One.Field));
				}
			}
			FStrings Wanted;
			for (const std::string& Key : All)
			{
				if (std::ranges::find(OfField, Key) == OfField.end())
				{
					Wanted.push_back("field x_" + Key);
				}
				if (std::ranges::find(OfModel, Key) == OfModel.end())
				{
					Wanted.push_back("model x_" + Key);
				}
			}
			CHECK_EQ(Sorted(Refused), Sorted(Wanted));
		});
	}

	void ModelsDeclaredTestsEach()
	{
		EachOfWhatIsCompared();
		EachOfItsMethods();
		EachOfWhatIsAddedToItsOwn();
		EachOfWhatFits();
		EachOfWhatMayNotBe();
	}
} // namespace

extern const FArea ModelsDeclaredTests;
constinit const FArea ModelsDeclaredTests("declared parts", {&AppTdfits}, ModelsDeclaredTestsEach);
