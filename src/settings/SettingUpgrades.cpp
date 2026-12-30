// The rows of ir.setting as apps come, change and go: values that still fit stay, those that do not go, a new setting
// starts with its default or with the value of the Odoo system parameter it takes the place of.
#include "settings/SettingParts.h"
#include "Strata/Base.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "records/Environment.h"

#include <Strata/BaseModels.h>

#include <cstdint>
#include <iostream>

namespace Strata::Core
{
	namespace
	{
		// What a new setting starts with: the value found under the Odoo key it takes the place of,
		// which then goes away, or the code's default. A value found there that does not fit the
		// setting stays where it is, and is told of.
		FVal TakenOver(const Strata::FEnv& AppEnv, const FSetting& Setting)
		{
			FVal Value;
			const FField& Field = Setting.Field();
			const FRecordset Parameter = Field.Replaces.empty() ? FRecordset() : Base::Search(AppEnv["ir.config_parameter"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Field.Replaces}});
			if (Parameter.IsEmpty())
			{
				Value = StartingValue(Field);
				return Value;
			}
			if (!ReadKeptText(Field, FVal::OfStr(std::string(Parameter.Get("value").AsStr())), Value))
			{
				std::cerr << "[strata info] the system parameter '" + Field.Replaces + "' does not hold a value for the setting '" + NameToText(Field.Name) + "'; the setting starts with its default\n";
				Value = StartingValue(Field);
				return Value;
			}
			Base::Unlink(Parameter);
			return Value;
		}

		// Keeps of the rows of a setting those whose value it has a place for, as the app declares it now.
		// Gives whether one of them is the value everyone starts with.
		bool KeepFittingRows(const Strata::FEnv& AppEnv, const FSetting& Setting, const std::string& App, const FRecordset& Had)
		{
			bool bStarts = false; // there is a row with the value everyone starts with
			for (uint32_t Index = 0; Index < Had.Num(); ++Index)
			{
				const FRecordset Row = Had[Index];
				const bool bDefault = Row.Get("scope").AsStr() == "default";
				const FValue Text = Row.Get(Row.Get("is_secret").AsBool() ? "secret_value" : "value");
				FVal Value;
				const bool bFits = ReadKeptText(Setting.Field(), FVal::From(Text.Raw), Value);
				// A value the setting, as it is now, has no place for: it does not fit, or is one company's
				// or user's where the setting is kept for others. What everyone starts with always has one.
				if (!bFits || (!bDefault && Row.Get("level").AsStr() != LevelOf(Setting)))
				{
					Base::Unlink(Row);
					continue;
				}
				bStarts = bStarts || bDefault;
				FVals Values = AppEnv.Vals({{"app", App}, {"level", LevelOf(Setting)}});
				PutValue(Values, Setting, Value);
				Base::Write(Row, Values);
			}
			return bStarts;
		}
	} // namespace

	void SyncSettings(FEnv& Env, const FAppDef& App)
	{
		const Strata::FEnv AppEnv(&Env.Abi);
		const FRecordset Rows = AppEnv["ir.setting"];
		for (const auto& [Key, Setting] : Env.ModelRegistry->AllSettings())
		{
			if (AppOf(Setting) != App.Name)
			{
				continue;
			}
			const FRecordset Had = Base::Search(Rows, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = NameToText(Key)}});
			if (!KeepFittingRows(AppEnv, Setting, App.Name, Had))
			{
				FVals Values = AppEnv.Vals({{"key", NameToText(Key)}, {"app", App.Name}, {"level", LevelOf(Setting)}, {"scope", "default"}});
				PutValue(Values, Setting, TakenOver(AppEnv, Setting));
				Base::Create(Rows, Values);
			}
		}
		// Settings no app declares any more. One that another app declares now is that app's: its values stay.
		const FRecordset Theirs = Base::Search(Rows, FDomain{{.Field = "app", .OperatorCode = ST_EQ, .Value = App.Name}});
		for (uint32_t Index = 0; Index < Theirs.Num(); ++Index)
		{
			if (Env.ModelRegistry->SettingOf(MakePermanentName(Theirs[Index].Get("key").AsStr())) == nullptr)
			{
				Base::Unlink(Theirs[Index]);
			}
		}
	}

	void DropSettings(FEnv& Env, const std::string& App)
	{
		Base::Unlink(Base::Search(Strata::FEnv(&Env.Abi)["ir.setting"], FDomain{{.Field = "app", .OperatorCode = ST_EQ, .Value = App}}));
	}
} // namespace Strata::Core
