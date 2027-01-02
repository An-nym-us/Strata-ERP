// The functions by which an app asks how models and fields are declared (792, 842). They answer whoever the environment works
// for: a model or field that is not there for them is answered as one nobody ever declared, as fields_get does. The system is
// told everything. No table is read but those the rights come from. And what an app declared out of records and is left out
// (671), which only the system and administrators are told: the reasons name tables, fields and records.
#include "Strata/Sdk.h"
#include "access/Access.h"
#include "basics/AppHandles.h"
#include "basics/Values.h"
#include "models/Declared.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "models/Tables.h"
#include "mounting/Runtime.h"
#include "records/Database.h"
#include "records/Environment.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// The model, for whoever may do anything at all with its records; null for one that is not there for them. The name is
		// only looked up: one nobody declared is not kept.
		const FModelClass* ModelShown(FEnv* Env, std::string_view Name)
		{
			const FModelClass* const Model = RequirePointed(Env).ModelRegistry->Get(FindPermanentName(Name));
			return (Model != nullptr) && KnowsModel(Env, Model) ? Model : nullptr;
		}

		st_str KeptText(FEnv& Env, std::string_view Text)
		{
			return {.ptr = std::data(RequirePointed(Env.Blob(Text)).data), .len = Text.size()};
		}

		const st_str* KeptTexts(FEnv& Env, const std::vector<std::string>& Texts)
		{
			auto* const Out = static_cast<st_str*>(Env.Arena.Alloc((Texts.size() * sizeof(st_str)) + 1));
			std::ranges::transform(Texts, Detail::ListOf(Out, Texts.size()).begin(), [&](const std::string& Text)
			{ return KeptText(Env, Text); });
			return Out;
		}

		// Whether it is a setting whose value is told to nobody, only whether there is one.
		bool IsSecretSetting(const FEnv& Env, const FModelClass& Model, const FField& Field)
		{
			const FRegistry::FSetting* const Setting = Env.ModelRegistry->SettingOf(Field.Name);
			return (Setting != nullptr) && Setting->Model == &Model && Setting->bSecret;
		}

		uint32_t FlagsOf(const FEnv& Env, const FModelClass& Model, const FField& Field)
		{
			FStorePath Through;
			const FField& Kept = KeptField(&Model, Field, Through); // an inherited one does not say itself how it is kept
			const std::array Said{
				std::pair{ST_DF_REQUIRED, Kept.Required()},
				std::pair{ST_DF_READONLY, HasFlag(Field.Flags, ST_FF_READONLY)},
				std::pair{ST_DF_STORED, Kept.Stored()},
				std::pair{ST_DF_COMPUTED, Kept.Computed()},
				std::pair{ST_DF_SECRET, HasFlag(Field.Flags, ST_FF_SECRET) || IsSecretSetting(Env, Model, Field)},
				std::pair{ST_DF_INDEXED, HasIndex(Model, Field)},
				std::pair{ST_DF_INHERITED, Field.bInherited},
				std::pair{ST_DF_FOR_ROLES, !Field.Groups.empty()},
			};
			uint32_t Flags = 0;
			for (const auto& [Flag, bSaid] : Said)
			{
				Flags |= bSaid ? uint32_t{Flag} : 0U;
			}
			return Flags;
		}

		// review: the linked model is named also for somebody who may not read it, as fields_get does; the two are to say the same
		void FillField(FEnv* Env, const FModelClass& Model, const FField& Field, st_declared_field& Out)
		{
			FEnv& Asking = RequirePointed(Env);
			Out.type = Field.Type;
			Out.flags = FlagsOf(Asking, Model, Field);
			Out.digits = Field.Digits;
			Out.size = Field.Size;
			Out.linked_model = Field.Comodel;
			const FField* const Currency = Model.FieldNamed(Field.CurrencyName);
			Out.currency_field = (Currency != nullptr) && FieldShown(Env, &Model, *Currency) ? Currency->Name : 0;
			Out.label = KeptText(Asking, DeclaredText(&Model, "field." + NameToText(Field.Name), Field.Label));
			std::vector<std::string> Choices;
			for (auto& [Value, Label] : ChoicesShown(Env, &Model, Field))
			{
				Choices.push_back(std::move(Value));
				Choices.push_back(std::move(Label));
			}
			Out.choices = KeptTexts(Asking, Choices);
			Out.nchoices = NumberAs<uint32_t>(Choices.size() / 2);
			const std::vector<std::string> Roles = Asking.bAsSystem ? Field.Groups : std::vector<std::string>(); // which roles there are is not for a user to know
			Out.roles = KeptTexts(Asking, Roles);
			Out.nroles = NumberAs<uint32_t>(Roles.size());
		}

		int STRATA_CALL ApiDeclaredField(st_env* RawEnv, const char* ModelName, uint64_t ModelLength, const char* FieldName, uint64_t FieldLength, st_declared_field* Out, int* There)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				st_declared_field& Said = RequirePointed(Out);
				int& bThere = RequirePointed(There);
				Said = {};
				bThere = 0;
				const FModelClass* const Model = ModelShown(Env, std::string_view(ModelName, NumberAs<size_t>(ModelLength)));
				const FField* const Field = Model != nullptr ? Model->FieldNamed(FindPermanentName(std::string_view(FieldName, NumberAs<size_t>(FieldLength)))) : nullptr;
				if ((Field != nullptr) && FieldShown(Env, Model, *Field))
				{
					FillField(Env, *Model, *Field, Said);
					bThere = 1;
				}
				return 1;
			}
			catch (const std::exception& Problem)
			{
				Env->Fail(Problem); // untested: only after a failure of the database, while the rights are read
				return 0;           // untested: as above
			}
		}

		int STRATA_CALL ApiDeclaredModel(st_env* RawEnv, const char* ModelName, uint64_t ModelLength, st_declared_model* Out, int* There)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				st_declared_model& Told = RequirePointed(Out);
				int& bThere = RequirePointed(There);
				Told = {};
				bThere = 0;
				if (const FModelClass* const Model = ModelShown(Env, std::string_view(ModelName, NumberAs<size_t>(ModelLength))))
				{
					Told.flags = (Model->bAbstract ? uint32_t{ST_DM_ABSTRACT} : 0U) | (Model->bTransient ? uint32_t{ST_DM_PASSING} : 0U) | (Model->bByCode ? uint32_t{ST_DM_BY_CODE} : 0U) | (Model->bAccessTable ? uint32_t{ST_DM_ACCESS} : 0U) | (Model->ThroughLink() != nullptr ? uint32_t{ST_DM_THROUGH} : 0U);
					for (const uint32_t Perm : {uint32_t{ST_PERM_READ}, uint32_t{ST_PERM_WRITE}, uint32_t{ST_PERM_CREATE}, uint32_t{ST_PERM_UNLINK}})
					{
						Told.may |= IsOperationAllowed(Env, Model, Perm) ? Perm : 0U;
					}
					Told.label = KeptText(*Env, DeclaredText(Model, "model", Model->Description));
					bThere = 1;
				}
				return 1;
			}
			catch (const std::exception& Problem)
			{
				Env->Fail(Problem); // untested: only after a failure of the database, while the rights are read
				return 0;           // untested: as above
			}
		}

		// review: that nobody but these is told: a reason may name what is hidden from whoever asks
		void RequireAdministrator(FEnv* Env)
		{
			if (!RequirePointed(Env).bAsSystem && (Env->Who.Agent || !HoldsNamed(Env, {"base.group_system"})))
			{
				throw FAccessError("what an app declares in this database and is left out is told to administrators alone");
			}
		}

		int STRATA_CALL ApiLeftOut(st_env* RawEnv, const char* AppName, uint64_t AppLength, const st_left_out** Parts, uint32_t* Count)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				RequireAdministrator(Env);
				const std::string App(AppName, NumberAs<size_t>(AppLength));
				const FGiven& Given = RequirePointed(Env->OwningDatabase).Given;
				std::vector<st_left_out> Out;
				if (Given.Unread.contains(App))
				{
					Out.push_back({.model = KeptText(*Env, ""), .field = KeptText(*Env, ""), .why = KeptText(*Env, "it could not be read when it was asked for: the server's log says why")});
				}
				for (const FLeftOut& One : Given.LeftOut)
				{
					if (One.App == App)
					{
						Out.push_back({.model = KeptText(*Env, One.Model), .field = KeptText(*Env, One.Field), .why = KeptText(*Env, One.Why)});
					}
				}
				auto* const Kept = static_cast<st_left_out*>(Env->Arena.Alloc((Out.size() * sizeof(st_left_out)) + 1));
				std::ranges::copy(Out, Detail::ListOf(Kept, Out.size()).begin());
				RequirePointed(Parts) = Kept;
				RequirePointed(Count) = NumberAs<uint32_t>(Out.size());
				return 1;
			}
			catch (const std::exception& Problem)
			{
				Env->Fail(Problem);
				return 0;
			}
		}
	} // namespace

	void FillDeclaredApi(st_host_api& Api) noexcept
	{
		Api.left_out = &ApiLeftOut;
		Api.declared_field = &ApiDeclaredField;
		Api.declared_model = &ApiDeclaredModel;
	}

} // namespace Strata::Core
