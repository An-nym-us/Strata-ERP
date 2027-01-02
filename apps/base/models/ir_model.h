// What the database is made of, as records: its models, the ids data files give records, and what roles may do with
// each model.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	struct FResGroups;

	// class IrModel(models.Model):
	//     _name = 'ir.model'
	//
	// One row per model of the database, written by Strata itself whenever an app
	// is installed or upgraded (Odoo's _reflect_models). Every app that declares a
	// model or adds to it gives the row the external id <app>.model_<name with dots
	// as underscores>, as Odoo does, so a data file names it: model_id:id = sale.model_sale_order.
	struct FIrModel : TModel<FIrModel>
	{
		STRATA_MODEL_CLASS(FIrModel)
		static constexpr auto _name = "ir.model";
		static constexpr auto _description = "Models";
		static constexpr auto _order = "model";

		FChar Name = Char("name").String("Model Description").Required().Readonly();
		FChar Model = Char("model").Required().Index().Readonly();
		Strata::FText Info = Text("info").String("Information").Readonly();
		FBoolean Transient = Boolean("transient").String("Transient Model").Readonly();

		FConstraint ModelUnique = Unique("obj_name_uniq", {"model"}, "Each model must have a unique name.");
	};

	// class IrModelData(models.Model):
	//     _name = 'ir.model.data'
	//
	// The id a data file gives a record ("base.USD"): which record it is. Loading
	// the file again finds the record through it and updates it. Env().Ref() reads it.
	struct FIrModelData : TModel<FIrModelData>
	{
		STRATA_MODEL_CLASS(FIrModelData)
		static constexpr auto _name = "ir.model.data";
		static constexpr auto _description = "Model Data";
		static constexpr auto _order = "module, model, name";
		static constexpr auto _rec_name = "complete_name";

		FChar Name = Char("name").String("External Identifier").Required().Index();
		FChar Module = Char("module").Required().Index();
		FChar Model = Char("model").String("Model Name").Required().Index();
		FInteger ResId = Integer("res_id").String("Record ID").Index();
		FBoolean Noupdate = Boolean("noupdate").String("Non Updatable").Default(false).Help("Set on ids given from code (FIrModelData::Assign). A record a data file made follows its file on every upgrade, until somebody changes it.");
		FBoolean Changed = Boolean("changed").String("Changed by People").Readonly().Default(false).Help("Set on a record of a data file that somebody has changed since: upgrades leave it as it is.");
		FChar CompleteName = Char("complete_name").String("Complete ID").Compute("_compute_complete_name").Depends({"module", "name"});

		FConstraint NameUnique = Unique("module_name_uniq", {"module", "name"}, "Another record of this app already has that external id");

		// Gives a record made in code (an install hook, say) an external id, so
		// Env().Ref("sale.default_team") finds it. Data files never touch such a record.
		static void Assign(const FEnv& Env, std::string_view ExternalId, const FRecordset& Record)
		{
			const size_t Dot = ExternalId.find('.');
			if (Dot == std::string_view::npos || Record.Num() != 1)
			{
				throw FError("an external id is written 'app.name' and names one record");
			}
			const FRecordset Rows = Env["ir.model.data"];
			const FVals Values = Env.Vals({{"module", ExternalId.substr(0, Dot)}, {"name", ExternalId.substr(Dot + 1)}, {"model", Record.Model()}, {"res_id", Record.Id()}, {"noupdate", true}});
			const FRecordset Had = Base::Search(Rows, FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = ExternalId.substr(0, Dot)}, {.Field = "name", .OperatorCode = ST_EQ, .Value = ExternalId.substr(Dot + 1)}});
			if (Had.IsEmpty())
			{
				Base::Create(Rows, Values);
			}
			else
			{
				Base::Write(Had, Values);
			}
		}

		STRATA_METHOD("_compute_complete_name", ComputeCompleteName)
		void ComputeCompleteName_Implementation()
		{
			for (const FIrModelData& Row : *this)
			{
				Row.CompleteName = std::string(Row.Module) + "." + std::string(Row.Name);
			}
		}
	};

	// class IrModelAccess(models.Model):
	//     _name = 'ir.model.access'
	//
	// What a role may do with a model's records: read, write, create, unlink. With
	// no role it holds for every user. `mode` is Strata's: an allow (Odoo's only
	// kind), a remove (takes back what a base role allows, for this role only) or a
	// forbid (holds for this role and every role built on it; it wins over any allow).
	struct FIrModelAccess : TModel<FIrModelAccess>
	{
		STRATA_MODEL_CLASS(FIrModelAccess)
		static constexpr auto _name = "ir.model.access";
		static constexpr auto _description = "Model Access";
		static constexpr auto _order = "model_id, group_id, name, id";

		FChar Name = Char("name").Required().Index();
		FBoolean Active = Boolean("active").Default(true).Help("If you uncheck the active field, it will disable the ACL without deleting it (if you delete a native ACL, it will be re-created when you reload the module).");
		TMany2one<FIrModel> ModelId = Many2one("model_id", "ir.model").String("Model").Required().Index().OnDelete(Cascade);
		TMany2one<FResGroups> GroupId = Many2one("group_id", "res.groups").String("Group").Index().OnDelete(Restrict);
		FBoolean PermRead = Boolean("perm_read").String("Read Access").Default(false);
		FBoolean PermWrite = Boolean("perm_write").String("Write Access").Default(false);
		FBoolean PermCreate = Boolean("perm_create").String("Create Access").Default(false);
		FBoolean PermUnlink = Boolean("perm_unlink").String("Delete Access").Default(false);
		FSelection Mode = Selection("mode", {{"allow", "Allow"}, {"remove", "Remove"}, {"forbid", "Forbid"}})
		                      .Default("allow")
		                      .Required()
		                      .Help("Allow: the role may. Remove: what a role this one is built on allows, this role does not (roles built on this one are not touched). Forbid: no user holding this role may, whatever other roles allow; roles built on it cannot undo it.");

		// A row for every user can only allow: there is no role to remove from, and a forbid for everyone is no access row at all.
		FConstraint AllowOnlyForAll = Check("allow_only_for_all", FDomain{{.Field = "group_id", .OperatorCode = ST_NE, .Value = FValue()}} || FDomain{{.Field = "mode", .OperatorCode = ST_EQ, .Value = "allow"}}, "An access row for every user (no group) can only allow.");
	};

} // namespace Strata
