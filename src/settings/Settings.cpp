// The values of the settings apps declare: the fields of res.config.settings (one value per company, or one for
// the whole database) and of res.users.settings (one per user). Keeps the values as rows of ir.setting, reads them
// (a company without a value of its own uses its parent company's, then the one every company starts with) and answers
// the two screens that show them.
// Yes-or-no settings that stand for a role name (Odoo's implied_group) answer for it here.
#include "settings/Settings.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "access/AccessPlan.h"
#include "access/KeptCopies.h"
#include "access/PublicDemo.h"
#include "basics/AppHandles.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/Registry.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "settings/SettingParts.h"
#include "storage/Store.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace Strata::Core
{
	// The values kept for settings, read once and shared until one of them changes (KeptOf):
	// those every company starts with and each company's own. A user's own are not here.
	struct FSettings
	{
		// A map makes its first piece of memory at once on Windows, which can fail.
		explicit FSettings(FTablesSeen Seen) noexcept(std::is_nothrow_default_constructible_v<std::map<st_id, st_id>>)
			: MadeFrom(std::move(Seen))
		{
		}
		FSettings(const FSettings&) = delete;
		FSettings& operator=(const FSettings&) = delete;
		FSettings(FSettings&&) = delete;
		FSettings& operator=(FSettings&&) = delete;
		~FSettings() = default;
		void Keep(st_name Key, st_id Company, FVal Value) // company 0: the value all start with
		{
			Values[Key][Company] = std::move(Value);
		}
		void NoteBranch(st_id Branch, st_id Parent)
		{
			ParentOf[Branch] = Parent;
		}
		// The company's own value, else that of the nearest company above it, else the one all start with; null when none is kept.
		[[nodiscard]] const FVal* ValueFor(st_name Key, st_id Company) const
		{
			const auto Found = Values.find(Key);
			if (Found == Values.end())
			{
				return nullptr;
			}
			const std::map<st_id, FVal>& ByCompany = Found->second;
			std::set<st_id> Asked; // companies are kept from being their own branch, but this must end whatever the table says
			while ((Company != 0) && Asked.insert(Company).second)
			{
				if (const auto Own = ByCompany.find(Company); Own != ByCompany.end())
				{
					return &Own->second;
				}
				const auto Parent = ParentOf.find(Company);
				Company = Parent == ParentOf.end() ? 0 : Parent->second;
			}
			const auto Everybodys = ByCompany.find(0);
			return Everybodys == ByCompany.end() ? nullptr : &Everybodys->second;
		}
		// These companies and every company above them.
		[[nodiscard]] std::vector<st_id> WithParents(const std::vector<st_id>& Companies) const
		{
			std::vector<st_id> Out = Companies;
			for (size_t Index = 0; Index < Out.size(); ++Index)
			{
				const auto Up = ParentOf.find(Out.at(Index));
				if (Up != ParentOf.end() && std::ranges::find(Out, Up->second) == Out.end())
				{
					Out.push_back(Up->second);
				}
			}
			return Out;
		}

		const FTablesSeen MadeFrom;

	private:
		std::map<st_name, std::map<st_id, FVal>> Values{}; // setting -> company -> value
		std::map<st_id, st_id> ParentOf{};                 // branch -> its parent company
	};

	FVal StartingValue(const FField& Field)
	{
		FVal Value = Field.DefaultValue;
		if (Field.Type == ST_F_BOOL)
		{
			Value.Type = ST_BOOL;
		}
		return Value;
	}

	bool ReadKeptText(const FField& Field, const FVal& Text, FVal& Out)
	{
		Out = FVal{};
		std::string ErrorText;
		FVal Read;
		if (Text.IsNull())
		{
			return !Field.Required() && Field.Type != ST_F_BOOL;
		}
		return (FromText(Field.Type, Text.StringValue, Read) == nullptr) && ConvertToFieldType(Field, Read, Out, ErrorText);
	}

	void PutValue(FVals& Values, const FSetting& Setting, const FVal& Value)
	{
		const std::string Text = Value.Text();
		const FValue Said = Value.IsNull() ? FValue() : FValue(Text);
		Values.Set("is_secret", FValue(Setting.bSecret));
		Values.Set("secret_value", Setting.bSecret ? Said : FValue());
		Values.Set("value", Setting.bSecret ? FValue() : Said);
	}

	namespace
	{
		// Keeps the values a screen sends, {name: value}, for the current company or the user.
		constexpr TMethod<bool(FVals)> SetValues{"set_values"};

		// What a screen is given for a secret setting that has a value, and what it sends back
		// when nothing was typed over it.
		constexpr std::string_view Mask = "********";

		std::string NoSuch(st_name Key)
		{
			return "no installed app declares the setting '" + NameToText(Key) + "'";
		}

		const FSetting& DeclaredSetting(const FRegistry& ModelRegistry, st_name Key)
		{
			const FSetting* Found = ModelRegistry.SettingOf(Key);
			if (Found == nullptr)
			{
				throw FError(NoSuch(Key));
			}
			return *Found;
		}

		// The rows of ir.setting that meet these conditions, as (key, company, value) with the value
		// where the setting keeps it.
		struct FKept
		{
			st_name Key;
			st_id Company;
			FVal Text;
		};
		std::vector<FKept> KeptRows(FEnv* Env, const std::vector<FStoreTerm>& Terms)
		{
			FEnv& Asking = RequirePointed(Env);
			const FModelClass* Rows = Asking.ModelRegistry->Get(MakePermanentName("ir.setting"));
			std::vector<FKept> Out;
			// access: none, the values themselves; what a person is given of them is decided in CurrentValues
			const std::vector<st_id> Ids = Asking.Store().Search(Rows->Table, Terms, {});
			for (const std::vector<FVal>& Row : Asking.Store().Read(Rows->Table, Ids, {"key", "company_id", "is_secret", "secret_value", "value"})) // access: none, as above
			{
				if (Row.size() == 5) // untested: nothing is read of a row another user deleted between the two reads
				{
					Out.push_back({.Key = MakePermanentName(Row.at(0).StringValue), .Company = Row.at(1).IsNull() ? 0 : Row.at(1).IntValue, .Text = (Row.at(2).IntValue != 0) ? Row.at(3) : Row.at(4)});
				}
			}
			return Out;
		}
		FStoreTerm OfUser(const FVal& Uid)
		{
			FStoreTerm Term;
			Term.Column = "user_id";
			Term.OperatorCode = ST_EQ;
			Term.Value = Uid;
			return Term;
		}

		// The values every company starts with and each company's own.
		void ReadValues(FEnv* Env, FSettings& Kept)
		{
			for (const FKept& Row : KeptRows(Env, {OfUser(FVal{})}))
			{
				const FSetting* Setting = Env->ModelRegistry->SettingOf(Row.Key);
				FVal Value;
				// What the code no longer understands is as if it were not there: the next value that is stands in.
				if ((Setting != nullptr) && ReadKeptText(Setting->Field(), Row.Text, Value))
				{
					Kept.Keep(Row.Key, Row.Company, std::move(Value));
				}
			}
		}

		// Which company is a branch of which.
		void ReadBranches(FEnv* Env, FSettings& Kept)
		{
			FEnv& Asking = RequirePointed(Env);
			const std::string& Companies = Asking.ModelRegistry->TableOf("res.company");
			// access: none, which company is a branch of which, to find whose value holds
			const std::vector<st_id> Ids = Asking.Store().Search(Companies, {}, {});
			const std::vector<std::vector<FVal>> Parents = Asking.Store().Read(Companies, Ids, {"parent_id"}); // access: none, as above
			for (size_t Index = 0; Index < Parents.size(); ++Index)
			{
				const std::vector<FVal>& Parent = Parents.at(Index);
				if (!Parent.empty() && !Parent.front().IsNull()) // untested: nothing is read of a company another user deleted between the two reads
				{
					Kept.NoteBranch(Ids.at(Index), Parent.front().IntValue);
				}
			}
		}

		// All of that. Held like a user's access (PlanOf): read again once a committed transaction
		// changed a setting, and from this transaction's own rows once it did itself.
		const FSettings& KeptOf(FEnv* Env)
		{
			FDatabase* OwningDatabase = Env->OwningDatabase;
			const FTablesNow Now(Env);
			if (Now.StillHolds(Env->Access.Settings().get()))
			{
				return *Env->Access.Settings();
			}
			if (!Env->Access.IsWritten()) // untested (never so): the settings are then read again, which is only slower
			{
				if (const std::shared_ptr<const FSettings> Known = OwningDatabase->Access.Settings(); Now.StillHolds(Known.get())) // untested: reading them again gives the same, only later
				{
					Env->Access.KeepSettings(Known);
					return *Env->Access.Settings();
				}
			}
			const auto Built = std::make_shared<FSettings>(Now.Seen());
			ReadValues(Env, *Built);
			ReadBranches(Env, *Built);
			Env->Access.KeepSettings(Built);
			if (!Env->Access.IsWritten()) // untested (never so): the settings are then read again, which is only slower
			{
				OwningDatabase->Access.KeepSettings(Env->Access.Settings()); // untested: without it everyone reads them for themselves, which only takes longer
			}
			return *Env->Access.Settings();
		}

		// The company a setting is read and kept for: the one the work is done for.
		st_id CurrentCompany(FEnv* Env)
		{
			const FValue Company = Strata::FEnv(RequirePointed(Env).Raw()).Context("company_id");
			return Company.IsNull() ? 0 : Company.AsInt();
		}

		std::map<st_name, FVal> ReadMine(FEnv* Env)
		{
			std::map<st_name, FVal> Mine;
			FVal Uid;
			Uid.Type = ST_REF;
			Uid.IntValue = Env->Who.Uid;
			for (const FKept& Row : KeptRows(Env, {OfUser(Uid)}))
			{
				const FSetting* Setting = Env->ModelRegistry->SettingOf(Row.Key);
				FVal Value;
				if ((Setting != nullptr) && ReadKeptText(Setting->Field(), Row.Text, Value))
				{
					Mine[Row.Key] = std::move(Value);
				}
			}
			return Mine;
		}

		// The user's own values, read once per environment.
		const std::map<st_name, FVal>& MineOf(FEnv* Env)
		{
			const std::optional<std::map<st_name, FVal>>& Own = Env->Access.OwnSettings();
			if (!Own)
			{
				Env->Access.KeepOwnSettings(ReadMine(Env));
			}
			return RequirePointed(Own ? &*Own : nullptr);
		}

		// The least and the most a number among base's own settings takes.
		struct FBounds
		{
			std::string_view Key;
			int64_t Least, Most;
		};
		constexpr auto Bounds = std::to_array<FBounds>({{.Key = "password_minlength", .Least = 8, .Most = 128}, {.Key = "session_days", .Least = 1, .Most = 3650}, {.Key = "unsaved_files_mb", .Least = 1, .Most = 1048576}, {.Key = "delete_at_once", .Least = 100, .Most = 10000000}});

		// What the two settings models give a screen: the value of each setting that is there for the
		// person asking, for their company or themselves. Of a secret one only whether it has a value.
		FVals CurrentValues(const TCall<FVals()>& Self)
		{
			const FEntry Env = Enter(Self.RawEnv()); // sudo reads every setting (414)
			const FModelClass* Model = HostSide(Self.Raw().cache)->ModelClass;
			Self.CheckAccess(EPerm::Read);
			FVals Out = Self.Env().Vals();
			for (const auto& [Key, Setting] : Env->ModelRegistry->AllSettings())
			{
				if (Setting.Model == Model && FieldShown(Env, Model, Setting.Field()))
				{
					const FVal Value = ReadSetting(Env, Key);
					GApi->vals_set(Out.Raw(), Key, Setting.bSecret && !Value.IsNull() ? FValue(Mask).Raw : Value.View());
				}
			}
			return Out;
		}

		// Keeps what a screen sends, all of it or none.
		bool SaveValues(const TCall<bool(FVals)>& Self, FVals Vals)
		{
			const FEntry Env = Enter(Self.RawEnv()); // sudo saves every setting (414)
			const FModelClass* Model = HostSide(Self.Raw().cache)->ModelClass;
			Self.Env().Atomic([&]
			{
				for (const auto& [Key, Value] : HostSide(Vals.Raw())->Items)
				{
					const FSetting& Setting = DeclaredSetting(*Env->ModelRegistry, Key);
					if (Setting.Model != Model)
					{
						throw FError(NoSuch(Key));
					}
					const FVal Given = FVal::From(Value);
					if (!Setting.bSecret || Given.StringValue != Mask)
					{
						WriteSetting(Env, Key, Given);
					}
				}
			});
			return true;
		}

		// Whether any of these rows of ir.setting holds for more than one user.
		bool AreShared(const FRecordset& Rows)
		{
			for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
			{
				if (Rows[Index].Get("user_id").IsNull()) // untested: saying it of a user's own only makes everyone's be read again
				{
					return true;
				}
			}
			return false; // untested: as above
		}
		// Rows of ir.setting were written: what was read of them is read again. One user's own choice
		// is nothing to the others, so it does not make everyone's be read again.
		void SettingsWereWritten(const FRecordset& Rows, bool bShared) noexcept
		{
			const FEntry Env = HostEnv(Rows);
			Env->Access.ForgetOwnSettings();
			if (bShared) // untested: doing it for a user's own only makes everyone's be read again
			{
				Env->Access.NoteWritten();
			}
		}

		// What is kept when a setting is given this value: as its field holds it, and "nothing" for an empty text. Throws when
		// the field cannot take it, or must have one.
		FVal ValueToKeep(const FField& Field, const FVal& Given)
		{
			FVal Value;
			std::string ErrorText;
			if (!ConvertToFieldType(Field, Given, Value, ErrorText))
			{
				throw FError("'" + Field.Label + "' " + ErrorText);
			}
			for (const FBounds& Bound : Bounds)
			{
				if (NameToText(Field.Name) == Bound.Key && !Value.IsNull() && (Value.IntValue < Bound.Least || Value.IntValue > Bound.Most))
				{
					throw FError("'" + Field.Label + "' is a number from " + std::to_string(Bound.Least) + " to " + std::to_string(Bound.Most));
				}
			}
			if (Value.IsNull() || (Value.IsText() && Value.StringValue.empty()))
			{
				if (Field.Required())
				{
					throw FError("'" + Field.Label + "' is required");
				}
				Value = FVal{};
				Value.Type = Field.Type == ST_F_BOOL ? ST_BOOL : ST_NULL;
			}
			return Value;
		}

		// Whose value a row holds: one company's, one user's, or (with neither) what everyone starts with.
		std::string ScopeOf(st_id Company, st_id User)
		{
			if (Company != 0)
			{
				return "company," + std::to_string(Company);
			}
			return User != 0 ? "user," + std::to_string(User) : std::string("default");
		}

		// Writes the value's row: the one company's, the one user's, or the one everyone starts with.
		void KeepRow(FEnv* Env, const FSetting& Setting, const FVal& Value)
		{
			const Strata::FEnv SystemEnv(&Env->SudoAbi);
			const st_id Company = Setting.Level == FSetting::Company ? CurrentCompany(Env) : 0;
			// The value of no company is what every company without its own starts with: only the system changes it (S7).
			if (Setting.Level == FSetting::Company && (Company == 0) && !Env->bAsSystem)
			{
				throw FError("'" + Setting.Field().Label + "' is kept for each company: choose the company it is for");
			}
			const st_id User = Setting.Level == FSetting::User ? Env->Who.Uid : 0;
			const std::string Scope = ScopeOf(Company, User);
			const FRecordset Rows = SystemEnv["ir.setting"];
			const std::string Name = NameToText(Setting.Field().Name);
			const FRecordset Had = Base::Search(Rows, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Name}, {.Field = "scope", .OperatorCode = ST_EQ, .Value = Scope}});
			FVals Values = SystemEnv.Vals();
			PutValue(Values, Setting, Value);
			if (!Had.IsEmpty())
			{
				Base::Write(Had, Values);
				return;
			}
			Values.Set("key", FValue(Name));
			Values.Set("app", FValue(AppOf(Setting)));
			Values.Set("level", FValue(LevelOf(Setting)));
			Values.Set("scope", FValue(Scope));
			Values.Set("company_id", (Company != 0) ? FValue::Ref(Company) : FValue());
			Values.Set("user_id", (User != 0) ? FValue::Ref(User) : FValue());
			Base::Create(Rows, Values);
		}
	} // namespace

	FVal ReadSetting(FEnv* Env, st_name Key)
	{
		FVal Value;
		const FSetting& Setting = DeclaredSetting(*Env->ModelRegistry, Key);
		static const st_name Silent = MakePermanentName("database_silent");
		if (GPublicDemo && Key == Silent)
		{
			Value = FVal::OfInt(1);
			Value.Type = ST_BOOL;
			return Value; // no mail and no scheduled actions, whatever is kept
		}
		const FField& Field = Setting.Field();
		// Asked before what is kept: it may work the user's access out, which reads settings itself, and after somebody
		// else's change frees the copy read before.
		const st_id Company = Setting.Level == FSetting::Company ? CurrentCompany(Env) : 0;
		const FVal* Found = nullptr;
		if (Setting.Level == FSetting::User)
		{
			const std::map<st_name, FVal>& Mine = MineOf(Env);
			const auto Own = Mine.find(Key);
			Found = Own == Mine.end() ? nullptr : &Own->second;
		}
		if (Found == nullptr)
		{
			Found = KeptOf(Env).ValueFor(Key, Company);
		}
		Value = (Found != nullptr) ? *Found : StartingValue(Field);
		if (Value.Type == ST_REF && Strata::FEnv(&Env->SudoAbi)[Field.LinkedModel->NameText].Browse({Value.IntValue}).Exists().IsEmpty())
		{
			Value = FVal{}; // the record was deleted since: the setting says nothing
		}
		return Value;
	}

	void WriteSetting(FEnv* Env, st_name Key, const FVal& Given)
	{
		FEnv& Asking = RequirePointed(Env);
		const FSetting& Setting = DeclaredSetting(*Asking.ModelRegistry, Key);
		const FField& Field = Setting.Field();
		RequireRight(Env, Setting.Model, ST_PERM_WRITE);
		if (!FieldShown(Env, Setting.Model, Field))
		{
			throw FError(NoSuch(Key));
		}
		const FVal Value = ValueToKeep(Field, Given);
		// Looked for as the user: one they may not read is as one that is not there, and says nothing more (S12).
		const Strata::FEnv Looking = Asking.bAsSystem ? Strata::FEnv(&Asking.SudoAbi) : Strata::FEnv(Asking.Raw());
		if (Value.Type == ST_REF && Base::SearchCount(Looking[Field.LinkedModel->NameText], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Value.IntValue}}) == 0)
		{
			throw FError("'" + Field.Label + "': there is no " + Field.LinkedModel->Description + " record with id " + std::to_string(Value.IntValue));
		}
		KeepRow(Env, Setting, Value);
	}

	std::optional<bool> SwitchFor(FEnv* Env, const std::string& Role)
	{
		const st_name Switch = Env->ModelRegistry->SwitchOf(Role);
		if (Switch == 0U)
		{
			return std::nullopt;
		}
		return ReadSetting(Env, Switch).IntValue != 0;
	}

	std::vector<st_id> WithParents(FEnv* Env, const std::vector<st_id>& Companies)
	{
		return KeptOf(Env).WithParents(Companies);
	}

	void DefineSettingMethods(FAppDef& App)
	{
		for (const char* Model : {CompanyModel, UserModel})
		{
			FModelBuilder(ModelDefOf(App, Model))
				.Method(Base::DefaultGet, [](TCall<FVals()>& Self)
			{ return CurrentValues(Self); })
				.Method(SetValues, [](TCall<bool(FVals)>& Self, FVals Vals)
			{ return SaveValues(Self, Vals); });
		}
		FModelBuilder(ModelDefOf(App, "ir.setting"))
			.Method(Base::Create, [](TCall<FRecordset(FVals)>& Self, FVals Vals)
		{
			const FRecordset Made = Self.Super(Vals);
			SettingsWereWritten(Made, AreShared(Made));
			return Made;
		}).Method(Base::Write, [](TCall<bool(FVals)>& Self, FVals Vals)
		{
			const bool bDone = Self.Super(Vals);
			SettingsWereWritten(Self, AreShared(Self));
			return bDone;
		}).Method(Base::Unlink, [](TCall<bool()>& Self)
		{
			const bool bShared = AreShared(Self);
			const bool bDone = Self.Super();
			SettingsWereWritten(Self, bShared);
			return bDone;
		});
	}

} // namespace Strata::Core
