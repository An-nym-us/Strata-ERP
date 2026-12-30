// The settings apps declare, checked when the models are put together: each is a field that holds one value that can be
// written as text, its name is not taken twice, and its options fit. Anything else fails the install, naming it.
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "settings/SettingParts.h"

#include <cstdint>
#include <map>
#include <string>

namespace Strata::Core
{
	namespace
	{
		// Takes the fields of the two settings models in, one at a time, and refuses one that cannot be a setting.
		class FSettingDeclarations
		{
		public:
			// Fills `InSettings` and `InSwitches`, which are the registry's own.
			FSettingDeclarations(const FRegistry& InModelRegistry, std::map<st_name, FSetting>& InSettings, std::map<std::string, st_name>& InSwitches)
				: ModelRegistry(InModelRegistry), Settings(InSettings), Switches(InSwitches)
			{
			}
			FSettingDeclarations(const FSettingDeclarations&) = delete;
			FSettingDeclarations& operator=(const FSettingDeclarations&) = delete;
			FSettingDeclarations(FSettingDeclarations&&) = delete;
			FSettingDeclarations& operator=(FSettingDeclarations&&) = delete;
			~FSettingDeclarations() = default;

			void Add(FModelClass& Model, FField& Field)
			{
				RequireKeepable(Model, Field);
				const bool bUser = Model.NameText == UserModel;
				FSetting Setting;
				if (bUser)
				{
					Setting.Level = FSetting::User;
				}
				else if (Field.bForDatabase)
				{
					Setting.Level = FSetting::Database;
				}
				Setting.Model = &Model;
				Setting.Slot = Field.Slot;
				Setting.bSecret = HasFlag(Field.Flags, ST_FF_SECRET);
				// It is there for whoever may open the screen: CurrentValues sends no more than whether it has a value.
				Field.Flags &= ~static_cast<uint32_t>(ST_FF_SECRET);
				RequireDefaultFits(Model, Field, Setting.bSecret);
				if (bUser && Field.bForDatabase)
				{
					throw FError(Named(Model, Field) + " is each user's own; a setting for the whole database goes on " + CompanyModel);
				}
				if (Field.Type == ST_F_MANY2ONE)
				{
					LinkToModel(Model, Field);
				}
				if (!Settings.emplace(Field.Name, Setting).second)
				{
					throw FError(Named(Model, Field) + ": a setting of that name is on both " + CompanyModel + " and " + UserModel);
				}
				NoteReplaced(Model, Field);
				NoteSwitch(Model, Field, Setting);
			}

			// A field of any other model has none of the options that are for settings.
			static void RequireNoSetting(const FModelClass& Model, const FField& Field)
			{
				if (Field.bForDatabase || !Field.Replaces.empty() || !Field.ImpliedGroup.empty())
				{
					throw FError("field '" + Model.NameText + "." + NameToText(Field.Name) + "': ForDatabase(), Replaces() and ImpliedGroup() are for settings, the fields of " + CompanyModel + " and " + UserModel);
				}
			}

		private:
			// The setting as messages name it.
			static std::string Named(const FModelClass& Model, const FField& Field)
			{
				return "setting '" + NameToText(Field.Name) + "' (" + Model.NameText + ", app '" + (Field.Apps.empty() ? std::string("?") : Field.Apps.front()) + "')";
			}

			// One value, that can be written as text.
			static void RequireKeepable(const FModelClass& Model, const FField& Field)
			{
				static constexpr auto Kinds = FixedSet<uint32_t>({ST_F_BOOL, ST_F_INT, ST_F_FLOAT, ST_F_CHAR, ST_F_TEXT, ST_F_SELECTION, ST_F_DATE, ST_F_DATETIME, ST_F_MANY2ONE});
				if (!Kinds.contains(Field.Type) || Field.Computed())
				{
					throw FError(Named(Model, Field) + " cannot be kept: a setting is a Boolean, Integer, Float, Char, Text, Selection, Date, Datetime or Many2one field, not worked out from others");
				}
				if (!Field.DefaultMethod.empty())
				{
					throw FError(Named(Model, Field) + ": a setting starts with the value Default() gives; DefaultFrom() is not for settings");
				}
			}

			static void RequireDefaultFits(const FModelClass& Model, const FField& Field, bool bSecret)
			{
				if (bSecret && Field.Type != ST_F_CHAR && Field.Type != ST_F_TEXT)
				{
					throw FError(Named(Model, Field) + ": only a Char or Text setting can be Secret()");
				}
				if (bSecret && Field.bHasDefault)
				{
					throw FError(Named(Model, Field) + " is secret, so it has no Default(): everyone who has the code could read it");
				}
				if (Field.Required() && !Field.bHasDefault)
				{
					throw FError(Named(Model, Field) + " is required, so it needs a Default() to start with");
				}
			}

			void LinkToModel(const FModelClass& Model, FField& Field) const
			{
				Field.LinkedModel = ModelRegistry.Get(Field.Comodel);
				if (Field.bHasDefault)
				{
					throw FError(Named(Model, Field) + ": a record cannot be given as a Default()");
				}
				if ((Field.LinkedModel == nullptr) || Field.LinkedModel->bAbstract) // untested (without "!Field.LinkedModel"): a link to a model that is not there is refused before, as every field's is
				{
					throw FError(Named(Model, Field) + " links to '" + NameToText(Field.Comodel) + "', which holds no records here");
				}
			}

			// The ir.config_parameter key it takes the place of.
			void NoteReplaced(const FModelClass& Model, const FField& Field)
			{
				if (Field.Replaces.empty())
				{
					return;
				}
				if (const auto [FoundEntry, bNew] = Replaced.emplace(Field.Replaces, Field.Name); !bNew)
				{
					throw FError(Named(Model, Field) + " replaces '" + Field.Replaces + "', and so does '" + NameToText(FoundEntry->second) + "'");
				}
			}

			// The role name it answers for.
			void NoteSwitch(const FModelClass& Model, const FField& Field, const FSetting& Setting)
			{
				if (Field.ImpliedGroup.empty())
				{
					return;
				}
				if (Field.Type != ST_F_BOOL || Setting.Level != FSetting::Database || !Strata::HasPart(Field.ImpliedGroup, '.'))
				{ // one company's choice cannot say what a screen that shows several looks like
					throw FError(Named(Model, Field) + ": ImpliedGroup(\"app.role\") is for a Boolean setting with ForDatabase()");
				}
				if (const auto [FoundEntry, bNew] = Switches.emplace(Field.ImpliedGroup, Field.Name); !bNew)
				{
					throw FError(Named(Model, Field) + " answers for '" + Field.ImpliedGroup + "', and so does '" + NameToText(FoundEntry->second) + "'");
				}
			}

			const FRegistry& ModelRegistry;
			std::map<st_name, FSetting>& Settings;
			std::map<std::string, st_name>& Switches;  // a role name a yes-or-no setting answers for -> the setting
			std::map<std::string, st_name> Replaced{}; // an ir.config_parameter key -> the setting that takes its place
		};
	} // namespace

	// The fields of the two settings models, each checked, and the options of settings on no other field.
	void FRegistry::SetupSettings()
	{
		FSettingDeclarations Declarations(*this, Settings, Switches);
		for (const auto& Model : Models)
		{
			const bool bHoldsSettings = Model->NameText == CompanyModel || Model->NameText == UserModel;
			for (FField& Field : Model->Fields)
			{
				if (bHoldsSettings)
				{
					Declarations.Add(*Model, Field);
				}
				else
				{
					FSettingDeclarations::RequireNoSetting(*Model, Field);
				}
			}
		}
	}
} // namespace Strata::Core
