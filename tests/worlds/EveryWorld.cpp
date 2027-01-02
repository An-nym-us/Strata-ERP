// The records the worlds of EveryWorld.h are made of: one of any model, with what it must have.
#include "worlds/EveryWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "base/models/ir_attachment.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Everything
{
	namespace
	{
		// A value for a field that must have one.
		FValue Needed(const FEnv& Env, const FModelFacts::FFieldFacts& Field, const std::vector<std::pair<std::string, std::string>>& Choices, int Nth, int Depth)
		{
			switch (Field.Type)
			{
				case ST_F_BOOL:
					return {true};
				case ST_F_INT:
					return {NumberAs<int64_t>(Nth) + 1};
				case ST_F_FLOAT:
				case ST_F_MONETARY:
					return {Nth + 1.5};
				case ST_F_SELECTION:
					return {Env.Hold(Choices.empty() ? "" : Choices.front().first)};
				case ST_F_DATE:
					return {Today()};
				case ST_F_DATETIME:
					return {Now().AddSeconds(NextNumber())};
				case ST_F_MANY2ONE:
				{
					if (Field.Comodel == std::string_view("ir.attachment")) // a file is one record's alone: a new one each time, and a picture by its first bytes, as some fields take nothing else
					{
						return FValue::Ref(Base::AddFile(Env, "every.png", "\x89PNG\r\n\x1a\n every").Id());
					}
					const FRecordset There = Base::Search(Env[Field.Comodel], FDomain().Limit(1).OrderBy("id desc"));
					return FValue::Ref(There.IsEmpty() ? MakeOne(Env, Field.Comodel, Nth, Depth + 1) : There.Id());
				}
				default:
					return {Env.Hold("every " + Field.Name + " " + std::to_string(Nth))};
			}
		}

		// Whether a rule of the model has one record at the most for the same links, this being the first of them: a new record to
		// link to has none yet, whatever the others are.
		bool IsFirstOfUniqueLinks(const Core::FModelClass& Class, const Core::FField& Field)
		{
			std::set<std::string> Links;
			for (const Core::FField& One : Class.Fields)
			{
				if (One.Type == ST_F_MANY2ONE)
				{
					Links.insert(One.Column);
				}
			}
			return std::ranges::any_of(Class.Rules, [&](const Core::FModelClass::FRule& Rule)
			{
				const std::vector<std::string>& Columns = Rule.Store.Columns;
				const bool bLinksAlone = std::ranges::all_of(Columns, [&](const std::string& Column)
				{ return Links.contains(Column); });
				return bLinksAlone && !Rule.Store.bIndexOnly && !Columns.empty() && Columns.front() == Field.Column;
			});
		}
	} // namespace

	st_id MakeOne(const FEnv& Env, const std::string& Model, int Nth, int Depth, st_id Company)
	{
		if (Depth > 4)
		{
			throw FError("the models it needs need each other");
		}
		FVals Vals = Env.Vals({});
		// What a model asks beyond its fields' own declarations. Add a line when a new model needs one.
		struct FAsks
		{
			std::string_view Of, Field, Value;
		};
		static constexpr auto Special = std::to_array<FAsks>({
			{.Of = "ir.ui.view", .Field = "arch", .Value = "<list><field name=\"name\"/></list>"},
			{.Of = "ir.ui.view", .Field = "type", .Value = "list"},
			{.Of = "ir.ui.view", .Field = "model", .Value = "res.partner"},
			{.Of = "ir.actions.act_window", .Field = "res_model", .Value = "res.partner"},
			{.Of = "ir.actions.act_url", .Field = "url", .Value = "https://strata.example"},
			{.Of = "ir.actions.server", .Field = "update_path", .Value = "create_date"}, // a field every model has
			{.Of = "ir.actions.server", .Field = "value", .Value = "null"},
			{.Of = "ir.cron", .Field = "model", .Value = "ir.job"}, // one an app made to be scheduled
			{.Of = "ir.cron", .Field = "method", .Value = "_cron_clear"},
			{.Of = "ir.mail_server", .Field = "smtp_host", .Value = "mail.every.example"}, // only what may be a server's name
			{.Of = "fetchmail.server", .Field = "server", .Value = "mail.every.example"},
			{.Of = "fetchmail.server", .Field = "email", .Value = "office@every.example"},
		});
		if (Model == "res.users.twofactor" || Model == "res.groups.limit" || Model == "mail.mailbox" || Model == "stock.user.warehouse") // one for each user: it needs somebody who has none
		{
			int First = 100; // each of these models has users of its own
			if (Model == "res.groups.limit")
			{
				First = 200;
			}
			else if (Model == "mail.mailbox")
			{
				First = 300;
			}
			else if (Model == "stock.user.warehouse")
			{
				First = 400;
			}
			const st_id Person = MakeOne(Env, "res.users", First + Nth, Depth + 1);
			Vals.Set("user_id", FValue::Ref(Person));
			if (Model == "res.groups.limit") // and who was given the role
			{
				Base::Write(Env["res.users"].Browse({Person}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_partner_manager").Id()})}}));
			}
		}
		if (Model == "res.groups.limit")
		{
			Vals.Set("group_id", FValue::Ref(Env.Ref("base.group_partner_manager").Id()));
			Vals.Set("company_ids", FValue::Ids({(Company != 0) ? Company : Env.Ref("base.main_company").Id()}));
		}
		// One for each pair, which no rule of links alone says: it needs a partner of its own.
		static constexpr auto Paired = FixedMap<std::string_view, std::pair<std::string_view, std::string_view>>({
			{"stock.quant", {"lot_id", "stock.lot"}}, // one for each product, place and lot
			{"stock.count.line", {"lot_id", "stock.lot"}},
			{"stock.put.in.pack.line", {"move_line_id", "stock.move.line"}},
		});
		if (const auto Pair = Paired.find(Model); Pair != Paired.end())
		{
			Vals.Set(Pair->second.first, FValue::Ref(MakeOne(Env, std::string(Pair->second.second), Nth, Depth + 1)));
		}
		const std::string Address = "every" + std::to_string(Nth) + "@example.com";
		if (Model == "ir.actions.server") // of a model that is installed
		{
			Vals.Set("model_id", FValue::Ref(Env.Ref("base.model_res_partner").Id()));
		}
		if (Model == "stock.move" || Model == "stock.move.line" || Model == "purchase.order.line" || Model == "purchase.requisition.line" || Model == "product.supplierinfo") // in a unit the product can be counted in
		{
			const FRecordset Product = Env["product.product"].Browse({MakeOne(Env, "product.product", Nth, Depth + 1)});
			Vals.Set("product_id", FValue::Ref(Product.Id()));
			Vals.Set("uom_id", FValue::Ref(Product.Related("uom_id").Id()));
		}
		if (Model == "purchase.order.line") // of a request: one that is placed takes on no other
		{
			Vals.Set("order_id", FValue::Ref(MakeOne(Env, "purchase.order", Nth, Depth + 1, Company)));
		}
		if (Model == "purchase.requisition.line") // of an agreement of its own company, whose it then is
		{
			Vals.Set("requisition_id", FValue::Ref(MakeOne(Env, "purchase.requisition", Nth, Depth + 1, Company)));
		}
		if (Model == "stock.warehouse.orderpoint") // of a product tracked in stock that has none yet
		{
			const st_id Product = MakeOne(Env, "product.product", Nth, Depth + 1);
			Base::Write(Env["product.product"].Browse({Product}), Env.Vals({{"is_storable", true}}));
			Vals.Set("product_id", FValue::Ref(Product));
		}
		if (Model == "stock.picking") // of an operation of its own company, with a number no other transfer has
		{
			Vals.Set("name", FValue(std::string_view("every transfer " + std::to_string(NextNumber()))));
			const FDomain Here = (Company != 0) ? FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company)}} : FDomain();
			Vals.Set("picking_type_id", FValue::Ref(Base::Search(Env["stock.picking.type"], Here).Ids().front()));
		}
		if (Model == "stock.move.line") // of a transfer, which makes it a move
		{
			Vals.Set("picking_id", FValue::Ref(MakeOne(Env, "stock.picking", Nth, Depth + 1, Company)));
		}
		if (Model == "stock.storage.category.capacity") // of a product or of a package type
		{
			Vals.Set("product_id", FValue::Ref(MakeOne(Env, "product.product", Nth, Depth + 1)));
			Vals.Set("storage_category_id", FValue::Ref(MakeOne(Env, "stock.storage.category", Nth, Depth + 1, Company)));
		}
		if (Model == "stock.putaway.rule") // one that seeks among the places of a category
		{
			Vals.Set("sublocation", "closest_location");
			Vals.Set("storage_category_id", FValue::Ref(MakeOne(Env, "stock.storage.category", Nth, Depth + 1, Company)));
		}
		if (Model == "stock.lot") // a lot's number is the product's alone: one never used before
		{
			Vals.Set("name", FValue(std::string_view("every lot " + std::to_string(NextNumber()))));
			Vals.Set("product_id", FValue::Ref(MakeOne(Env, "product.product", Nth, Depth + 1, Company))); // of its own company, or of every one
		}
		if (Model == "mail.alias")
		{
			Vals.Set("alias_name", FValue(std::string_view(Address)));
		}
		if (Model == "ir.printer" && (Company != 0)) // its account works in its company
		{
			Vals.Set("station_user_id", FValue::Ref(Base::Search(Env["res.users"], FDomain{{.Field = "company_ids", .OperatorCode = ST_IN, .Value = FValue::Ids({Company})}}).Ids().front()));
		}
		if (Model == "res.currency.rate") // a rate for each day, so each record is another one
		{
			Vals.Set("name", FValue(Today() + Nth));
		}
		if (Model == "website") // what the one that came with the app holds
		{
			Vals.Set("content", FValue(Base::Search(Env[Model], FDomain().Limit(1)).Get("content").AsStr()));
		}
		if (Model == "website.section") // one that stands on the website
		{
			Vals.Set("content", FValue(Env.Hold(ParseJson(std::string(Base::Search(Env["website"], FDomain().Limit(1)).Get("content").AsStr()).c_str()).at("footer").at(0).dump())));
		}
		for (const FAsks& One : Special)
		{
			if (One.Of == Model)
			{
				Vals.Set(One.Field, FValue(One.Value));
			}
		}
		const Core::FEnv* Host = Core::Owner(Env.Raw());
		const Core::FModelClass& Class = RequirePointed(Host->ModelRegistry->Get(Core::MakePermanentName(Model)));
		for (const Core::FField& Field : Class.Fields)
		{
			const std::string Name = Core::NameToText(Field.Name);
			if ((Company != 0) && Name == "company_id" && !Field.Computed() && Field.Type == ST_F_MANY2ONE)
			{
				Vals.Set(Name, FValue::Ref(Company));
			}
			const bool bWrites = !Field.Computed() && Field.Type != ST_F_ONE2MANY && Field.Type != ST_F_MANY2MANY;
			const bool bName = Name == "name" || Name == "login";
			if (!bWrites || Vals.Has(Name) || ((!Field.Required() || Field.bHasDefault || !Field.DefaultMethod.empty()) && !bName))
			{
				continue;
			}
			if (Field.bInherited && !Field.Required())
			{
				continue;
			}
			const std::string Linked = (Field.Comodel != 0) ? Core::NameToText(Field.Comodel) : "";
			Vals.Set(Name, IsFirstOfUniqueLinks(Class, Field) ? FValue::Ref(MakeOne(Env, Linked, Nth, Depth + 1)) : Needed(Env, {.Name = Name, .Comodel = Linked, .Type = Field.Type}, Field.Selection, Nth, Depth));
		}
		const Core::FMakingKeysToLogIn AsTheLoginCode; // a login or a key is there as its flow would make it, to be asked of
		return Base::Create(Env[Model], Vals).Id();
	}

	void SwitchEverythingOn()
	{
		AsSystem([&](FEnv& Env)
		{
			for (const FModelFacts& Model : EveryModel())
			{
				for (const FModelFacts::FFieldFacts& Field : Model.Fields)
				{
					if (Model.Name == "res.config.settings" && Field.Type == ST_F_BOOL)
					{
						Env.SetSetting(Field.Name, true);
					}
				}
			}
			Env.Commit();
		});
	}

} // namespace Everything
