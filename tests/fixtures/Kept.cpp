// An app as somebody could build it for this Strata: it uses as much of what Strata offers an app as one story can. What a new
// interface brings is added to its story here. At a release it is copied as it stands, with the headers of that day, to
// tests/released (node tools/interface.mjs --release), where it is never changed again (tests/mounting/ReleasedTests.cpp).
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "base/models/res_partner.h"

#include <Strata/BaseModels.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	// Kept for the whole database: counts the events it was told of.
	struct FKeptCounter
	{
		int64_t Told = 0;
	};
} // namespace

struct FKeptTag : TModel<FKeptTag>
{
	STRATA_MODEL_CLASS(FKeptTag)
	static constexpr auto _name = "kept.tag";
	static constexpr auto _description = "Kept Tag";
	static constexpr bool _parent_store = true;

	FChar Name = Char("name").Required();
	FMany2one ParentId = Many2one("parent_id", "kept.tag");
};

struct FKeptLine : TModel<FKeptLine>
{
	STRATA_MODEL_CLASS(FKeptLine)
	static constexpr auto _name = "kept.line";
	static constexpr auto _description = "Kept Line";

	FMany2one OrderId = Many2one("order_id", "kept.order").Required().OnDelete(Cascade);
	FInteger Pieces = Integer("pieces").Default(1);
	FFloat Price = Float("price");
	FFloat Amount = Float("amount").Compute("_compute_amount").Depends({"pieces", "price"}).Store();

	STRATA_METHOD("_compute_amount", ComputeAmount)
	void ComputeAmount_Implementation()
	{
		for (const FKeptLine& Line : *this)
		{
			Line.Amount = static_cast<double>(Line.Pieces) * Line.Price;
		}
	}
};

namespace
{
	std::string TellStory(FEnv Env);
} // namespace

// What is said of a topic: a model of its own for each that takes FKeptRemarked, open to whoever may open the topic. Some of it
// is for people inside the company alone.
struct FKeptRemark : TModel<FKeptRemark>
{
	STRATA_MODEL_CLASS(FKeptRemark)
	static constexpr auto _name = "kept.remark";
	static constexpr bool _abstract = true;
	static constexpr FInsidersOnly _insiders_only{"kind=inside"};

	FSelection Kind = Selection("kind", {{"open", "Open"}, {"inside", "Inside"}}).Required();
};

struct FKeptRemarked : TModel<FKeptRemarked>
{
	STRATA_MODEL_CLASS(FKeptRemarked)
	static constexpr auto _name = "kept.remarked";
	static constexpr bool _abstract = true;

	FOne2many RemarkIds = One2many("remark_ids", "kept.remark", "res_id").OwnTable();
};

struct FKeptOrder : TModel<FKeptOrder>
{
	STRATA_MODEL_CLASS(FKeptOrder)
	static constexpr auto _name = "kept.order";
	static constexpr auto _description = "Kept Order";
	static constexpr auto _order = "name desc, id";

	FChar Name = Char("name").Required().Index();
	FSelection State = Selection("state", {{"draft", "Draft"}, {"done", "Done"}}).Default("draft");
	FDate Day = Date("day");
	FMany2one PartnerId = Many2one("partner_id", "res.partner");
	FOne2many LineIds = One2many("line_ids", "kept.line", "order_id");
	FMany2many TagIds = Many2many("tag_ids", "kept.tag");
	FFloat Total = Float("total").Compute("_compute_total").Depends({"line_ids.amount"}).Store();
	FChar City = Char("city").Related("partner_id.city");
	FInteger Finished = Integer("finished").Default(0);

	STRATA_METHOD("_compute_total", ComputeTotal)
	void ComputeTotal_Implementation()
	{
		for (const FKeptOrder& Order : *this)
		{
			double Sum = 0;
			for (const FRecordset&& Line : Order.Related("line_ids"))
			{
				Sum += Line.Get("amount").AsFloat();
			}
			Order.Total = Sum;
		}
	}

	STRATA_METHOD("kept_story", Story)
	std::string Story_Implementation()
	{
		return TellStory(Env());
	}

	STRATA_CONSTRAINS("_check_name", CheckName, "name")
	void CheckName_Implementation()
	{
		for (const FKeptOrder& Order : *this)
		{
			if (Order.Name == "refused")
			{
				throw FValidationError("kept: not that name");
			}
		}
	}

	STRATA_ONCHANGE("_onchange_partner", OnchangePartner, "partner_id")
	void OnchangePartner_Implementation()
	{
		for (const FKeptOrder& Order : *this)
		{
			Order.Name = "for " + std::string(Order.Related("partner_id").Get("name").AsStr());
		}
	}

	STRATA_AFTER_CHANGE("_after_state", AfterState, "state")
	void AfterState_Implementation()
	{
		for (const FKeptOrder& Order : *this)
		{
			if (Order.State == "done" && Order.Before("state").AsStr() == "draft")
			{
				Order.Finished = 1;
				Env().Emit("kept.done", {FValue(Order.Id())});
			}
		}
	}
};

// Builds on a method and on a model of the base app.
struct FKeptPartner : TExtend<FKeptPartner, FResPartner>
{
	STRATA_MODEL_CLASS(FKeptPartner)
	FInteger Orders = Integer("kept_orders").Default(0);
	FOne2many OrderIds = One2many("kept_order_ids", "kept.order", "partner_id");
	FFloat Revenue = Float("kept_revenue").SumOf("kept_order_ids", "total");
	FInteger Counted = Integer("kept_counted").CountOf("kept_order_ids");

	STRATA_METHOD("create", OnCreate)
	FRecordset OnCreate_Implementation(FSuper Super, FVals Values)
	{
		FVals Own = Env().Vals({{"name", std::string(Values.Get("name").AsStr()) + " (kept)"}});
		Own.Set("city", Values.Get("city"));
		return Super(Own);
	}
};

namespace
{
	TMethod<int64_t(int64_t)> Twice{"kept_twice"};

	// What an action is refused with; "" when it is not.
	template <typename TAction>
	std::string RefusalOf(FEnv Env, TAction&& Action)
	{
		try
		{
			Env.Atomic(std::forward<TAction>(Action));
		}
		catch (const FError& Refused)
		{
			return Refused.what();
		}
		return "";
	}

	std::string Orders(FEnv Env)
	{
		const FRecordset Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}, {"city", "Ghent"}}));
		const FRecordset Tag = Base::Create(Env["kept.tag"], Env.Vals({{"name", "urgent"}}));
		const FRecordset First = Base::Create(Env["kept.order"], Env.Vals({{"name", "first"}, {"day", FDateValue::Of(2026, 12, 14)}, {"partner_id", FValue::Ref(Ada.Id())}, {"tag_ids", FCommand::List({FCommand::Link(Tag.Id())})}, {"line_ids", FCommand::List({FCommand::Create(Env.Vals({{"pieces", 2}, {"price", 1.5}})), FCommand::Create(Env.Vals({{"price", 4.0}}))})}}));
		std::string Out = std::string(Ada.Get("name").AsStr()) + " in " + std::string(First.Get("city").AsStr()) + ": " + std::to_string(First.Get("total").AsFloat());
		Base::Write(First.Related("line_ids").Filtered([](const FRecordset& Line)
		{ return Line.Get("pieces").AsInt() == 2; }),
		            Env.Vals({{"pieces", 4}}));
		Out += ", then " + std::to_string(First.Get("total").AsFloat()) + ", tagged " + std::string(First.Related("tag_ids").Get("name").AsStr());
		Out += "; " + RefusalOf(Env, [&]
		{ Base::Write(First, Env.Vals({{"name", "refused"}})); }) +
		       ", still " + std::string(First.Get("name").AsStr());
		Base::Write(First, Env.Vals({{"state", "done"}}));
		Env.Commit();
		return Out + "; finished " + std::to_string(First.Get("finished").AsInt()) + ", told " + std::to_string(Env.Service<FKeptCounter>("kept.counter").Told);
	}

	std::string Searches(FEnv Env)
	{
		std::vector<FVals> Many;
		Many.reserve(5);
		for (int64_t Number = 0; Number < 5; ++Number)
		{
			Many.push_back(Env.Vals({{"name", "more " + std::to_string(Number)}, {"state", (Number % 2 != 0) ? "done" : "draft"}}));
		}
		const FRecordset Made = Env["kept.order"].CreateMany(Many);
		std::string Out = std::to_string(Made.Ids().size()) + " more; ";
		for (const FRecordset&& Order : Base::Search(Env["kept.order"], FDomain{{.Field = "name", .OperatorCode = ST_LIKE, .Value = "more"}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}}.Limit(2)))
		{
			Out += std::string(Order.Get("name").AsStr()) + ", ";
		}
		for (const std::vector<FValue>& Row : Env["kept.order"].ReadGroup(FDomain(), {"state"}, {"__count", "total:sum"}))
		{
			Out += std::string(Row.at(0).AsStr()) + " " + std::to_string(Row.at(1).AsInt()) + " of " + std::to_string(Row.at(2).AsFloat()) + ", ";
		}
		int64_t Batches = 0;
		Env["kept.order"].ForEachBatch(FDomain(), 4, [&](const FRecordset&)
		{ ++Batches; });
		Base::Unlink(Made);
		return Out + std::to_string(Batches) + " batches, " + std::to_string(Base::SearchCount(Env["kept.order"], FDomain())) + " left";
	}

	std::string Surroundings(FEnv Env)
	{
		const std::string Before(Env.Setting("kept_setting").AsStr());
		Env.SetSetting("kept_setting", "set");
		return Before + ", " + std::string(Env.Setting("kept_setting").AsStr()) + ", " + (Env.HasGroup("base.group_system") ? "administrator" : "somebody") + ", " + (Env.Sudo().IsSudo() ? "sudo" : "no sudo") + ", " +
		       std::string(Env.Ref("kept.tag_shipped").Get("name").AsStr()) + ", " + std::string(Env["res.partner"].CallDynamic("default_get", {}).IsNull() ? "nothing" : "defaults");
	}

	// Conditions on linked records, a tree kept with its path, and totals worked out when read.
	std::string LinkedRecords(FEnv Env)
	{
		const FRecordset Bea = Base::Create(Env["res.partner"], Env.Vals({{"name", "Bea"}}));
		const auto Order = [&](const char* Name, int64_t Pieces)
		{
			return Base::Create(Env["kept.order"], Env.Vals({{"name", Name}, {"partner_id", FValue::Ref(Bea.Id())}, {"line_ids", FCommand::List({FCommand::Create(Env.Vals({{"pieces", Pieces}, {"price", 1.5}}))})}}));
		};
		const FRecordset Small = Order("small", 2);
		const FRecordset Large = Order("large", 20);
		std::string Out = "with many pieces " + std::string(Base::Search(Env["kept.order"], FDomain::SomeLinked("line_ids", {{.Field = "pieces", .OperatorCode = ST_GT, .Value = 10}})).Get("name").AsStr());
		Out += ", with none of them " + std::to_string(Base::SearchCount(Env["kept.order"], FDomain::NoLinked("line_ids", {{.Field = "pieces", .OperatorCode = ST_GT, .Value = 10}})));
		const FRecordset Root = Base::Create(Env["kept.tag"], Env.Vals({{"name", "root"}}));
		const FRecordset Leaf = Base::Create(Env["kept.tag"], Env.Vals({{"name", "leaf"}, {"parent_id", FValue::Ref(Root.Id())}}));
		Base::Create(Env["kept.tag"], Env.Vals({{"name", "under the leaf"}, {"parent_id", FValue::Ref(Leaf.Id())}}));
		Out += ", under the root " + std::to_string(Base::SearchCount(Env["kept.tag"], FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Root.Id())}}));
		Out += "; revenue " + std::to_string(Bea.Get("kept_revenue").AsFloat());
		Base::Write(Small.Related("line_ids"), Env.Vals({{"pieces", 4}}));
		Out += ", then " + std::to_string(Bea.Get("kept_revenue").AsFloat());
		Base::Unlink(Large);
		Out += ", then " + std::to_string(Bea.Get("kept_revenue").AsFloat());
		Env.Commit();
		return Out + ", of " + std::to_string(Bea.Get("kept_counted").AsInt());
	}

	// Work many do at once on the same records, numbers counted beside a field, rules over several
	// fields, a tree under a field of another name, and a digest.
	std::string AtOnce(FEnv Env)
	{
		const FRecordset Stock = Env["kept.stock"];
		const auto Row = [&](int64_t Shelf, double Quantity)
		{ return Env.Vals({{"shelf", Shelf}, {"quantity", Quantity}}); };
		std::string Out = std::to_string(Base::SearchCount(Stock, FDomain{{.Field = "shelf", .OperatorCode = ST_EQ, .Value = 100}})) + " made when ready";
		const FRecordset Lines = Stock.AddByKey({"shelf", "lot"}, {"quantity"}, {Row(1, 2.5), Row(2, 4), Row(1, 0.5)});
		const FRecordset First = Lines[0];
		Out += ", first shelf " + std::to_string(First.Get("quantity").AsFloat()) + " in " + std::to_string(Base::SearchCount(Stock, FDomain{{.Field = "shelf", .OperatorCode = ST_LE, .Value = 2}})) + " lines";
		First.AddTo("quantity", {-1.0});
		Out += ", then " + std::to_string(First.Get("quantity").AsFloat()) + "; ";
		Out += RefusalOf(Env, [&]
		{ Base::Create(Stock, Row(1, 1)); });
		const std::optional<int64_t> Before = First.IncrementDownTo("uses_left", -2, 0);
		const std::optional<int64_t> None = First.IncrementDownTo("uses_left", -2, 0);
		Out += "; had " + (Before ? std::to_string(*Before) : "none") + ", then " + (None ? std::to_string(*None) : "none") + ", left " + std::to_string(First.Get("uses_left").AsInt());
		First.LockForChange();
		Env.LockKey("kept.stock of the first shelf");
		Out += "; free " + std::to_string(Stock.TakeFree(FDomain{{.Field = "shelf", .OperatorCode = ST_LE, .Value = 2}}.Limit(1)).Ids().size());
		const int64_t One = First.TakeNumberBeside("number", 5);
		const int64_t Two = First.TakeNumberBeside("number", 5);
		Out += "; numbers " + std::to_string(One) + ", " + std::to_string(Two) + ", next " + std::to_string(First.NextNumberBeside("number", 5));
		Base::Write(First, Env.Vals({{"number", 40}}));
		First.RestartNumbersBeside("number");
		Env.Commit();
		Out += ", again from " + std::to_string(First.NextNumberBeside("number", 5));
		const FRecordset Hall = Base::Create(Env["kept.place"], Env.Vals({{"name", "hall"}}));
		Base::Create(Env["kept.place"], Env.Vals({{"name", "corner"}, {"within_id", FValue::Ref(Hall.Id())}}));
		Out += "; in the hall " + std::to_string(Base::SearchCount(Env["kept.place"], FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Hall.Id())}}));
		Env.Commit();
		return Out + "; " + Sha256Hex("kept").substr(0, 8);
	}

	// What interface 18 brought: an addition to a model that no installed app has is left out, and code asks what there is; a new start
	// of numbers that nobody takes from meanwhile.
	std::string Eighteen(FEnv Env)
	{
		const FRecordset First = Base::Search(Env["kept.stock"], FDomain{{.Field = "shelf", .OperatorCode = ST_EQ, .Value = 1}});
		const auto Is = [](bool bThere)
		{ return std::string(bThere ? "there" : "not there"); };
		std::string Out = "stock " + Is(Env.HasModel("kept.stock")) + ", elsewhere " + Is(Env.HasModel("kept.elsewhere"));
		Out += ", its lot " + Is(First.HasField("lot")) + ", its color " + Is(First.HasField("color"));
		First.KeepNumbersBeside("number");
		Base::Write(First, Env.Vals({{"number", First.NextNumberBeside("number", 5) + 100}}));
		First.RestartNumbersBeside("number");
		Env.Commit();
		return Out + "; numbers on from " + std::to_string(First.NextNumberBeside("number", 5));
	}

	// What interface 19 brought: of the records a model keeps with each of its own, some are for people inside the company alone;
	// and code asks how a model and a field are declared.
	std::string Nineteen(FEnv Env)
	{
		const FRecordset Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "Kept guests"}}));
		Base::Create(Env["ir.model.access"], Env.Vals({{"name", "Kept topics"}, {"model_id", FValue::Ref(Env.Ref("kept.model_kept_topic").Id())}, {"group_id", FValue::Ref(Role.Id())}, {"perm_read", true}}));
		const FRecordset Guest = Base::Create(Env["res.users"], Env.Vals({{"name", "Gus"}, {"login", "gus"}, {"group_ids", FValue::Ids({Role.Id()})}}));
		const FRecordset Topic = Base::Create(Env["kept.topic"], Env.Vals({{"name", "tides"}, {"remark_ids", FCommand::List({FCommand::Create(Env.Vals({{"kind", "open"}})), FCommand::Create(Env.Vals({{"kind", "inside"}}))})}}));
		Env.Commit();
		const FRecordset Remarks = Topic.Related("remark_ids");
		const auto Seen = [&]
		{ return std::to_string(Remarks.AllowedFor(Guest.Id()).Ids().size()); };
		std::string const Out = std::to_string(Remarks.Ids().size()) + " remarks, " + Seen() + " of them for somebody from outside, ";
		const st_id Internal = Env.Ref("base.group_user").Id();
		Base::Write(Guest, Env.Vals({{"group_ids", FValue::Ids(&Internal, 1, ST_IDS_ADD)}}));
		Env.Commit();
		const FDeclaredField Kind = Env.DeclaredField("kept.remark", "kind").value_or(FDeclaredField{});
		const FDeclaredModel Remark = Env.DeclaredModel(Remarks.Model()).value_or(FDeclaredModel{});
		return Out + Seen() + " for a colleague; its kind has " + std::to_string(Kind.Choices.size()) + " choices, " + (Remark.bThrough && Remark.May(EPerm::All) ? "and it is reached through its topic" : "and it is told of otherwise") + (Env.DeclaredField("kept.remark", "nothing") ? ", with a field nobody declared" : "");
	}

	// What interface 20 brought: a route that changes the models, called by a background job; not for the system, which tells this story.
	std::string Twenty(FEnv Env)
	{
		return "published later: " + RefusalOf(Env, [&]
		{ Env.ChangeClassesAfterThis("/api/keptpublish", "{}"); });
	}
} // namespace

namespace
{
	std::string TellStory(FEnv Env)
	{
		const FRecordset Built = Base::Create(Env["kept.builder"], Env.Vals({}));
		std::string Out = Orders(Env);
		Out += " | " + Searches(Env);
		Out += " | " + Surroundings(Env);
		Out += " | " + std::string(Built.Get("name").AsStr()) + " " + std::to_string(Built.Call(Twice, 21));
		Out += "; " + RefusalOf(Env, [&]
		{ Base::Create(Env["kept.builder"], Env.Vals({{"name", "x"}})); });
		Out += "; " + RefusalOf(Env, [&]
		{ Base::Create(Env["kept.builder"], Env.Vals({})); });
		Out += " | " + LinkedRecords(Env);
		Out += " | " + AtOnce(Env);
		Out += " | " + Eighteen(Env);
		Out += " | " + Nineteen(Env);
		Out += " | " + Twenty(Env);
		return Out;
	}
} // namespace

STRATA_APP()
{
	App.Service<FKeptCounter>("kept.counter");
	App.Register<FKeptTag, FKeptLine, FKeptRemark, FKeptRemarked, FKeptOrder, FKeptPartner>();
	App.Subscribe("kept.done", [](FEnv Env, const FValue*, uint32_t)
	{ Env.Service<FKeptCounter>("kept.counter").Told++; });
	App.Model("kept.builder").Field("name", Char().Default("built")).Unique("one_name", {"name"}, "kept: that name is taken").Check("no_x", FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "x"}}, "kept: not x");
	App.Model("kept.stock").Field("shelf", Integer()).Field("lot", Integer()).Field("quantity", Float()).Field("uses_left", Integer().Default(3)).Field("number", Integer().Default(7)).UniqueKey("one_line", {"shelf", "lot"}, "kept: one line for a shelf and a lot").Index("by_lot", {"lot", "shelf"}, FDomain{{.Field = "quantity", .OperatorCode = ST_GT, .Value = 0}});
	App.Model("kept.place").Field("name", Char()).Field("within_id", Many2one("kept.place")).ParentName("within_id").Attr("parent_store", FValue(true));
	App.OnReady([](FEnv Env)
	{
		if (!Base::SearchCount(Env["kept.stock"], FDomain{{.Field = "shelf", .OperatorCode = ST_EQ, .Value = 100}}))
		{
			Base::Create(Env["kept.stock"], Env.Vals({{"shelf", 100}}));
		}
	});
	App.Route("/kept", ST_ROUTE_PUBLIC, [](FEnv, const FRouteRequest& Request, FRouteReply& Reply)
	{
		Reply.Status = 200;
		Reply.ContentType = "text/plain";
		Reply.Body = "kept answers " + Request.Method + " " + Request.Path;
	});
	const auto Publish = [](FEnv, const FRouteRequest& Request, FRouteReply& Reply)
	{
		Reply.Status = 200;
		Reply.Body = "kept publishes " + Request.Path;
	};
	App.RouteThatChangesClasses("/api/keptpublish", Publish, Publish);
	App.PublicRoute("/keptform", FPublicRoute().TakesForms().AtMost(100, 3600), [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		const FRouteRequest::FField* const Name = Request.FieldOf("name");
		Reply.Status = 200;
		Reply.ContentType = "text/plain";
		Reply.Body = "kept hears " + (Name ? Name->Value : std::string("nobody")) + (Env.RouteSender().empty() ? "" : " from somewhere");
	});
	App.Model("kept.topic").Inherit("kept.remarked").Field("name", Char());
	App.Extend("kept.elsewhere").Optional().Field("extra", Char());
	App.Extend("res.config.settings").Field("kept_setting", Char().Default("not set"));
	App.Extend("kept.builder").Method(Twice, [](TCall<int64_t(int64_t)>&, int64_t Number)
	{ return 2 * Number; });
}

void StrataAppFiles(FApp& App) noexcept(false)
{
	App.Data("data/kept.xml", R"(<odoo><record id="tag_shipped" model="kept.tag"><field name="name">shipped</field></record></odoo>)");
	App.Texts("fr", "msgctxt \"Kept,Word\"\nmsgid \"kept\"\nmsgstr \"gard\303\251\"\n");
}
