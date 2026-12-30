// Values kept by key, for what no app declares a setting for.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// class IrConfigParameter(models.Model):
	//     _name = 'ir.config_parameter'
	//
	// Values kept by key, for what no app declares a setting for.
	struct FIrConfigParameter : TModel<FIrConfigParameter>
	{
		STRATA_MODEL_CLASS(FIrConfigParameter)
		static constexpr auto _name = "ir.config_parameter";
		static constexpr auto _description = "System Parameter";
		static constexpr auto _rec_name = "key";
		static constexpr auto _order = "key";

		FChar Key = Char("key").Required().Index();
		Strata::FText Value = Text("value").Required();

		FConstraint KeyUnique = Unique("key_uniq", {"key"}, "Key must be unique.");

		STRATA_METHOD("get_param", GetParam)
		std::string GetParam_Implementation(std::string_view ParamKey, std::string_view Default)
		{
			const FRecordset Found = Base::Search(Env()["ir.config_parameter"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = ParamKey}}.Limit(1));
			return Found.IsEmpty() ? std::string(Default) : std::string(Found.Get("value").AsStr());
		}

		// Sets a parameter; an empty value removes it. True if it had a value before.
		STRATA_METHOD("set_param", SetParam)
		bool SetParam_Implementation(std::string_view ParamKey, std::string_view NewValue)
		{
			const FRecordset Parameters = Env()["ir.config_parameter"];
			const FRecordset Found = Base::Search(Parameters, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = ParamKey}}.Limit(1));
			if (Found.IsEmpty())
			{
				if (!NewValue.empty())
				{
					Base::Create(Parameters, Env().Vals({{"key", ParamKey}, {"value", NewValue}}));
				}
				return false;
			}
			if (NewValue.empty())
			{
				Base::Unlink(Found);
			}
			else
			{
				Base::Write(Found, Env().Vals({{"value", NewValue}}));
			}
			return true;
		}
	};

} // namespace Strata
