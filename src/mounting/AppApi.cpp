// The functions an app's library calls in the host to say what it brings (models, fields, methods, data files) and to ask
// for what is not about records: texts, services, events, settings, the log. Those about records are in records/EnvApi.cpp and what it names.
#include "settings/Settings.h"
#include "basics/Crypto.h"
#include "basics/Texts.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"

#include <algorithm>
#include <cstdio>

namespace Strata::Core
{

	namespace
	{

		FAppDef* AppDefinitionOf(st_appdef* AppDef)
		{
			return reinterpret_cast<FAppDef*>(AppDef);
		}
		FModelDef* ModelDefinitionOf(st_modeldef* ModelDef)
		{
			return reinterpret_cast<FModelDef*>(ModelDef);
		}

		// ---- host functions: definitions ----------------------------------------------------

		// An app is refused because what it gave could not be kept: memory ran out, or a length no text has. Nothing is
		// thrown from here, and the words fit where they go without taking memory when nothing else will.
		void RefuseDefinition(FAppDef* App, const char* Why) noexcept
		{
			try
			{
				App->Error = App->Error.empty() ? std::string("a definition it gave could not be kept: ") + Why : App->Error;
			}
			catch (...) // untested: memory that runs out twice in a row cannot be brought about in a test
			{
				App->Error.assign("out of memory");
			}
		}

		// What an app asks of the host while it is defined: nothing thrown crosses the plain interface back into it.
		template <typename WorkType>
		void Defining(FAppDef* App, const WorkType& Work) noexcept
		{
			try
			{
				Work();
			}
			catch (const std::exception& Problem)
			{
				RefuseDefinition(App, Problem.what());
			}
			catch (...) // untested: the host's own code throws only standard exceptions
			{
				RefuseDefinition(App, "an unknown error");
			}
		}

		// What an app asks for outside a definition, where nothing can be refused: the answer is `Otherwise`, and the log says why.
		template <typename ResultType, typename WorkType>
		ResultType Answering(ResultType Otherwise, const WorkType& Work) noexcept
		{
			try
			{
				return Work();
			}
			catch (const std::exception& Problem) // untested: needs memory to run out while a name is made
			{
				std::fprintf(stderr, "strata: an app's call to the host failed: %s\n", Problem.what());
				return Otherwise;
			}
		}

		st_name STRATA_CALL ApiIntern(const char* Text, uint64_t TextLength)
		{
			return Answering(st_name{0}, [&]
			{ return MakePermanentName(std::string_view(Text, static_cast<size_t>(TextLength))); });
		}
		st_str STRATA_CALL ApiNameStr(st_name Name)
		{
			return NameToTextView(Name);
		}
		uint32_t STRATA_CALL ApiMethodId(st_name Name, uint64_t MethodSignature)
		{
			return Answering(uint32_t{0}, [&]
			{ return MethodId(Name, MethodSignature); });
		}

		st_modeldef* STRATA_CALL ApiDefModel(st_appdef* AppDef, st_name Name, int Extends)
		{
			FAppDef* const App = AppDefinitionOf(AppDef);
			static thread_local FModelDef Discarded; // what an app that is refused goes on giving; read by nobody
			FModelDef* Made = &Discarded;
			Defining(App, [&]
			{
				Made = &App->Models.emplace_back();
				Made->Name = Name;
				Made->bExtends = Extends != 0;
			});
			Made->App = App;
			return reinterpret_cast<st_modeldef*>(Made);
		}
		void STRATA_CALL ApiDefInherit(st_modeldef* ModelDef, st_name Parent)
		{
			FModelDef* const Model = ModelDefinitionOf(ModelDef);
			Defining(Model->App, [&]
			{ Model->Inherit.push_back(Parent); });
		}
		void STRATA_CALL ApiDefDelegate(st_modeldef* ModelDef, st_name Parent, st_name Link)
		{
			FModelDef* const Model = ModelDefinitionOf(ModelDef);
			Defining(Model->App, [&]
			{ Model->Delegates.emplace_back(Parent, Link); });
		}
		void STRATA_CALL ApiDefAttr(st_modeldef* ModelDef, st_name Key, st_value Value)
		{
			FModelDef* const Model = ModelDefinitionOf(ModelDef);
			Defining(Model->App, [&]
			{ Model->Attributes.emplace_back(Key, FVal::From(Value)); });
		}
		void STRATA_CALL ApiDefConstraint(st_modeldef* ModelDef, uint32_t Kind, st_name Name, const st_name* Fields, uint32_t FieldCount, const st_domain* Check,
		                                  const char* Message, uint64_t Length)
		{
			FModelDef* const Model = ModelDefinitionOf(ModelDef);
			Defining(Model->App, [&]
			{
				if (Kind < ST_C_UNIQUE || Kind > ST_C_UNIQUE_KEY)
				{
					throw FError("a rule of a kind there is none of");
				}
				if ((Kind == ST_C_UNIQUE || Kind == ST_C_UNIQUE_KEY) && Check && Check->n)
				{
					throw FError("records are alike or not among all of them, not among some");
				}
				FConstraintDef Rule;
				Rule.Kind = Kind;
				Rule.Name = Name;
				Rule.Fields.assign(Fields, Fields + FieldCount);
				Rule.Message.assign(Message ? Message : "", Message ? static_cast<size_t>(Length) : 0);
				Rule.Check = KeepConditions(Check);
				Model->Constraints.push_back(std::move(Rule));
			});
		}
		void STRATA_CALL ApiDefRule(st_modeldef* ModelDef, st_name Key, st_name TextKey, const char* Sentence, uint64_t Length, const st_domain* Domain, uint32_t Perms,
		                            uint32_t Flags)
		{
			FModelDef* const Model = ModelDefinitionOf(ModelDef);
			Defining(Model->App, [&]
			{
				FRecordRuleDef Rule;
				Rule.Key = Key;
				Rule.TextKey = TextKey ? NameToText(TextKey) : std::string();
				Rule.Sentence.assign(Sentence ? Sentence : "", Sentence ? static_cast<size_t>(Length) : 0);
				Rule.Domain = KeepConditions(Domain);
				Rule.Perms = Perms;
				Rule.Flags = Flags;
				Model->RecordRules.push_back(std::move(Rule)); // checked when the registry is built
			});
		}
		void STRATA_CALL ApiDefRuleOn(st_modeldef* ModelDef, st_name Key, st_name Role, uint32_t Mode)
		{
			FModelDef* const Model = ModelDefinitionOf(ModelDef);
			Defining(Model->App, [&]
			{ Model->RuleSwitches.push_back({NameToText(Key), NameToText(Role), Mode}); }); // the role is looked up when the app is installed
		}
		void STRATA_CALL ApiDefField(st_modeldef* ModelDef, st_name Field, uint32_t Type)
		{
			FModelDef* const Model = ModelDefinitionOf(ModelDef);
			Defining(Model->App, [&]
			{
				FFieldDef& FieldDef = Model->Field(Field);
				if (Type != ST_F_KEEP)
				{
					FieldDef.Type = Type;
				}
			});
		}
		void STRATA_CALL ApiDefFieldAttr(st_modeldef* ModelDef, st_name Field, st_name Key, st_value Value)
		{
			FModelDef* const Model = ModelDefinitionOf(ModelDef);
			Defining(Model->App, [&]
			{ Model->Field(Field).Attributes.emplace_back(Key, FVal::From(Value)); });
		}
		void STRATA_CALL ApiDefMethod(st_modeldef* ModelDef, uint32_t Method, void* FunctionPointer, st_thunk Thunk)
		{
			FModelDef* const Model = ModelDefinitionOf(ModelDef);
			if (!Method || !FunctionPointer || !Thunk)
			{
				RefuseDefinition(Model->App, "a method was registered without a valid key or implementation");
				return;
			}
			Defining(Model->App, [&]
			{ Model->Methods.push_back({Method, FunctionPointer, Thunk}); });
		}
		void STRATA_CALL ApiDefService(st_appdef* AppDef, st_name Name, uint32_t Scope, st_service_new Make, st_service_free Free)
		{
			FAppDef* const App = AppDefinitionOf(AppDef);
			Defining(App, [&]
			{ App->Services.push_back({Name, Scope, Make, Free}); });
		}
		void STRATA_CALL ApiDefHook(st_appdef* AppDef, uint32_t Kind, st_hook_fn FunctionPointer)
		{
			FAppDef* const App = AppDefinitionOf(AppDef);
			Defining(App, [&]
			{ App->Hooks.push_back({Kind, FunctionPointer}); });
		}
		// review: fable: apps register HTTP prefixes through one generic hook; validate the prefix and access here
		// so a malformed route cannot shadow the interface or run with the wrong identity.
		void STRATA_CALL ApiDefRoute(st_appdef* AppDef, const char* Prefix, uint64_t PrefixLen, uint32_t Access, st_route_fn FunctionPointer)
		{
			FAppDef* const App = AppDefinitionOf(AppDef);
			Defining(App, [&]
			{
				const std::string_view Given = Prefix ? std::string_view(Prefix, static_cast<size_t>(PrefixLen)) : std::string_view();
				if (!FunctionPointer || Given.size() < 2 || Given.size() > 200 || Given.front() != '/' || (Access != ST_ROUTE_USER && Access != ST_ROUTE_PUBLIC) ||
				    std::any_of(Given.begin(), Given.end(), [](unsigned char Letter)
				{ return Letter <= 0x20 || Letter >= 0x7f || Letter == '?' || Letter == '#'; }))
				{
					RefuseDefinition(App, "a route needs a clean path prefix and a valid access");
					return;
				}
				App->Routes.push_back({std::string(Given), Access, FunctionPointer});
			});
		}
		void STRATA_CALL ApiDefSubscribe(st_appdef* AppDef, st_name Event, st_event_fn FunctionPointer, void* User)
		{
			FAppDef* const App = AppDefinitionOf(AppDef);
			Defining(App, [&]
			{ App->Subs.push_back({Event, FunctionPointer, User}); });
		}
		void STRATA_CALL ApiDefFail(st_appdef* AppDef, const char* MessageText, uint64_t TextLength)
		{
			FAppDef* const App = AppDefinitionOf(AppDef);
			Defining(App, [&]
			{ App->Error.assign(MessageText, static_cast<size_t>(TextLength)); });
		}
		void STRATA_CALL ApiDefData(st_appdef* AppDef, const char* Name, uint64_t NameLen, const char* Bytes, uint64_t TextLength)
		{
			FAppDef* const App = AppDefinitionOf(AppDef);
			Defining(App, [&]
			{
				const FAppDef::FFile File{std::string(Name, static_cast<size_t>(NameLen)), std::string_view(Bytes, static_cast<size_t>(TextLength))};
				(File.Name.rfind("static/", 0) == 0 ? App->Pictures : App->Data).push_back(File);
			});
		}
		void STRATA_CALL ApiDefTexts(st_appdef* AppDef, const char* Lang, uint64_t LangLen, const char* Bytes, uint64_t TextLength)
		{
			FAppDef* const App = AppDefinitionOf(AppDef);
			Defining(App, [&]
			{ App->Texts.push_back({std::string(Lang, static_cast<size_t>(LangLen)), std::string_view(Bytes, static_cast<size_t>(TextLength))}); });
		}
		void STRATA_CALL ApiDefMigration(st_appdef* AppDef, const char* Version, uint64_t TextLength, st_hook_fn FunctionPointer)
		{
			FAppDef* const App = AppDefinitionOf(AppDef);
			Defining(App, [&]
			{ App->Migrations.push_back({std::string(Version, static_cast<size_t>(TextLength)), FunctionPointer}); });
		}
		st_str STRATA_CALL ApiTranslate(st_env* RawEnv, const char* Namespace, uint64_t NamespaceLen, const char* Key, uint64_t KeyLen, const char* Source, uint64_t SourceLen)
		{
			static const st_name LangKey = MakePermanentName("lang");
			std::string_view Lang = GLang;
			if (RawEnv)
			{
				const FVal* Set = Owner(RawEnv)->ContextValue(LangKey);
				Lang = Set && Set->IsText() ? std::string_view(Set->StringValue) : std::string_view();
			}
			if (!Lang.empty())
			{
				if (const std::string* Text = TextFor(Lang, std::string_view(Namespace, static_cast<size_t>(NamespaceLen)), std::string_view(Key, static_cast<size_t>(KeyLen)),
				                                      std::string_view(Source, static_cast<size_t>(SourceLen))))
				{
					return st_str{Text->data(), Text->size()};
				}
			}
			return st_str{Source, SourceLen};
		}
		st_str STRATA_CALL ApiSha256Hex(const char* Text, uint64_t Length)
		{
			static thread_local std::string Digest;
			Digest = Crypto::Sha256Hex(std::string_view(Text ? Text : "", static_cast<size_t>(Length)));
			return st_str{Digest.data(), Digest.size()};
		}

		// ---- host functions: services, events, settings ---------------------------------------

		// The service of that name in this environment, made on first use; none, with the error set, when there is none.
		void* ServiceFor(const FEntry& Env, st_name Name)
		{
			if (auto FoundEntry = Env->Services.find(Name); FoundEntry != Env->Services.end())
			{
				return FoundEntry->second.first;
			}
			const FServiceDef* const Found = Env->ModelRegistry->ServiceOf(Name);
			if (!Found)
			{
				Env->SetError("no installed app provides the service '" + NameToText(Name) + "'");
				return nullptr;
			}
			void* const Pointer = TheRuntime().Services.FindOrMake(*Env, *Found);
			if (!Pointer)
			{
				Env->SetError("service '" + NameToText(Name) + "' could not be created");
			}
			return Pointer;
		}

		void* STRATA_CALL ApiService(st_env* RawEnv, st_name Name)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				return ServiceFor(Env, Name);
			}
			catch (const std::exception& Problem) // untested: needs memory to run out while a service is made
			{
				Env->Fail(Problem);
				return nullptr;
			}
		}
		void STRATA_CALL ApiEmit(st_env* RawEnv, st_name Event, const st_value* Args, uint32_t Count)
		{
			const FEntry Env = Enter(RawEnv);
			const std::vector<FSubDef>* const Subscribers = Env->ModelRegistry->SubscribersOf(Event);
			if (!Subscribers)
			{
				return;
			}
			for (const FSubDef& Sub : *Subscribers)
			{
				Sub.FunctionPointer(RawEnv, Sub.User, Args, Count);
				if (Env->Abi.error)
				{
					return;
				}
			}
		}

		int STRATA_CALL ApiSettingGet(st_env* RawEnv, st_name Key, st_value* Out)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				const FVal Value = ReadSetting(Env, Key);
				*Out = Value.View();
				if (Value.IsText())
				{
					Out->u.s = Env->Blob(Value.StringValue)->data; // the caller's own copy
				}
				return 1;
			}
			catch (const std::exception& Problem)
			{
				Env->Fail(Problem);
				return 0;
			}
		}
		int STRATA_CALL ApiSettingSet(st_env* RawEnv, st_name Key, st_value Value)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				WriteSetting(Env, Key, FVal::From(Value));
				return 1;
			}
			catch (const std::exception& Problem)
			{
				Env->Fail(Problem);
				return 0;
			}
		}

		void STRATA_CALL ApiLog(int Level, const char* MessageText, uint64_t TextLength)
		{
			std::fprintf(stderr, "[strata %s] %.*s\n", Level >= 2 ? "error" : "info", static_cast<int>(TextLength), MessageText);
		}

	} // namespace

	void FillAppApi(st_host_api& Api)
	{
		Api.abi_version = STRATA_ABI_VERSION;
		Api.struct_size = sizeof(st_host_api);
		Api.make_permanent_name = &ApiIntern;
		Api.name_str = &ApiNameStr;
		Api.method_id = &ApiMethodId;
		Api.def_model = &ApiDefModel;
		Api.def_inherit = &ApiDefInherit;
		Api.def_delegate = &ApiDefDelegate;
		Api.def_attr = &ApiDefAttr;
		Api.def_constraint = &ApiDefConstraint;
		Api.def_rule = &ApiDefRule;
		Api.def_rule_on = &ApiDefRuleOn;
		Api.def_field = &ApiDefField;
		Api.def_field_attr = &ApiDefFieldAttr;
		Api.def_method = &ApiDefMethod;
		Api.def_service = &ApiDefService;
		Api.def_hook = &ApiDefHook;
		Api.def_route = &ApiDefRoute;
		Api.def_subscribe = &ApiDefSubscribe;
		Api.def_fail = &ApiDefFail;
		Api.def_data = &ApiDefData;
		Api.def_texts = &ApiDefTexts;
		Api.def_migration = &ApiDefMigration;
		Api.sha256_hex = &ApiSha256Hex;
		Api.translate = &ApiTranslate;
		Api.service = &ApiService;
		Api.emit = &ApiEmit;
		Api.setting_get = &ApiSettingGet;
		Api.setting_set = &ApiSettingSet;
		Api.log = &ApiLog;
	}

} // namespace Strata::Core
