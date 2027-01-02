// The functions an app's library calls in the host to say what it brings (models, fields, methods, data files) and to ask
// for what is not about records: texts, services, events, settings, the log. Those about records are in records/EnvApi.cpp and what it names.
#include "settings/Settings.h"
#include "Strata/Sdk.h"
#include "basics/Addresses.h"
#include "basics/AppHandles.h"
#include "basics/Crypto.h"
#include "basics/Texts.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"
#include "models/Definitions.h"
#include "mounting/AppsTurn.h"
#include "mounting/OpenDefinition.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"
#include "records/RouteCall.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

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
				App->Error.swap(App->WithoutMemory);
			}
		}

		// An app gave something with a handle that is not one of the definition being asked for here: it is not taken. What is
		// being defined on this thread is refused, as a part of it may have gone astray.
		void RefuseHandle() noexcept
		{
			if (const FOpenDefinition* const Open = FOpenDefinition::Now())
			{
				RefuseDefinition(&Open->App(), "it was given for something else than what is being defined");
				return;
			}
			WithoutThrowing("an app's definition was refused", []
			{ WriteToServerLog("an app gave a part of a definition while nobody asked it for one, or on another thread: it is not taken"); });
		}

		// What an app asks of the host while it is defined: nothing thrown crosses the plain interface back into it.
		template <typename WorkType>
		void Taking(FAppDef* App, const WorkType& Work) noexcept
		{
			try
			{
				Work();
			}
			catch (const std::exception& Problem)
			{
				WithoutThrowing("an app's definition was refused", [&]
				{ RefuseDefinition(App, Problem.what()); });
			}
			catch (...) // untested: the host's own code throws only standard exceptions
			{
				RefuseDefinition(App, "an unknown error");
			}
		}
		// The same for a part of the app itself, which `Work` is given, and of one of its models.
		template <typename WorkType>
		void Defining(st_appdef* Handle, const WorkType& Work) noexcept
		{
			const FOpenDefinition* const Open = FOpenDefinition::Now();
			FAppDef* const App = (Open != nullptr) ? Open->AppOf(Handle) : nullptr;
			if (App == nullptr)
			{
				RefuseHandle();
				return;
			}
			Taking(App, [&]
			{ Work(*App); });
		}
		template <typename WorkType>
		void DefiningModel(st_modeldef* Handle, const WorkType& Work) noexcept
		{
			const FOpenDefinition* const Open = FOpenDefinition::Now();
			FModelDef* const Model = (Open != nullptr) ? Open->ModelOf(Handle) : nullptr;
			if (Model == nullptr)
			{
				RefuseHandle();
				return;
			}
			Taking(&Open->App(), [&]
			{ Work(*Model); });
		}
		// The same for what only an app's code can bring, once, as it is mounted.
		template <typename WorkType>
		void DefiningCode(st_appdef* Handle, const WorkType& Work) noexcept
		{
			Defining(Handle, [&](FAppDef& App)
			{
				if (FOpenDefinition::Now()->IsOfRecords())
				{
					throw FError("models and fields are all an app can declare out of records");
				}
				Work(App);
			});
		}

		// What an app asks for outside a definition, where nothing can be refused: the answer is `Otherwise`, and the log says why.
		template <typename ResultType, typename WorkType>
		ResultType Answering(ResultType Otherwise, const WorkType& Work) noexcept
		{
			try
			{
				return Work();
			}
			catch (...) // untested: needs memory to run out while a name is made
			{
				TellInLog("an app's call to the host failed");
				return Otherwise;
			}
		}

		st_name STRATA_CALL ApiIntern(const char* Text, uint64_t TextLength) noexcept
		{
			return Answering(st_name{0}, [&]
			{ return MakePermanentName(std::string_view(Text, static_cast<size_t>(TextLength))); });
		}
		st_str STRATA_CALL ApiNameStr(st_name Name)
		{
			return NameToTextView(Name);
		}
		uint32_t STRATA_CALL ApiMethodId(st_name Name, uint64_t MethodSignature) noexcept
		{
			return Answering(uint32_t{0}, [&]
			{ return MethodId(Name, MethodSignature); });
		}

		st_modeldef* STRATA_CALL ApiDefModel(st_appdef* AppDef, st_name Name, int Extends) noexcept
		{
			st_modeldef* Out = nullptr; // what is refused gives none, and what is given for none is refused
			Defining(AppDef, [&](FAppDef& App)
			{
				FModelDef& Made = App.Models.emplace_back();
				Made.App = &App;
				Made.Name = Name;
				Made.bExtends = Extends != 0;
				Out = AppSide<st_modeldef>(&Made);
			});
			return Out;
		}
		void STRATA_CALL ApiDefInherit(st_modeldef* ModelDef, st_name Parent) noexcept
		{
			DefiningModel(ModelDef, [&](FModelDef& Model)
			{ Model.Inherit.push_back(Parent); });
		}
		void STRATA_CALL ApiDefDelegate(st_modeldef* ModelDef, st_name Parent, st_name Link) noexcept
		{
			DefiningModel(ModelDef, [&](FModelDef& Model)
			{ Model.Delegates.emplace_back(Parent, Link); });
		}
		void STRATA_CALL ApiDefAttr(st_modeldef* ModelDef, st_name Key, st_value Value) noexcept
		{
			DefiningModel(ModelDef, [&](FModelDef& Model)
			{ Model.Attributes.emplace_back(Key, FVal::From(Value)); });
		}
		void STRATA_CALL ApiDefConstraint(st_modeldef* ModelDef, uint32_t Kind, st_name Name, const st_name* Fields, uint32_t FieldCount, const st_domain* Check,
		                                  const char* Message, uint64_t Length) noexcept
		{
			DefiningModel(ModelDef, [&](FModelDef& Model)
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
				const auto Named = Detail::ListOf(Fields, FieldCount);
				Rule.Fields.assign(Named.begin(), Named.end());
				Rule.Message.assign(Message ? Message : "", Message ? static_cast<size_t>(Length) : 0);
				Rule.Check = KeepConditions(Check);
				Model.Constraints.push_back(std::move(Rule));
			});
		}
		void STRATA_CALL ApiDefRule(st_modeldef* ModelDef, st_name Key, st_name TextKey, const char* Sentence, uint64_t Length, const st_domain* Domain, uint32_t Perms,
		                            uint32_t Flags) noexcept
		{
			DefiningModel(ModelDef, [&](FModelDef& Model)
			{
				FRecordRuleDef Rule;
				Rule.Key = Key;
				Rule.TextKey = TextKey ? NameToText(TextKey) : std::string();
				Rule.Sentence.assign(Sentence ? Sentence : "", Sentence ? static_cast<size_t>(Length) : 0);
				Rule.Domain = KeepConditions(Domain);
				Rule.Perms = Perms;
				Rule.Flags = Flags;
				Model.RecordRules.push_back(std::move(Rule)); // checked when the registry is built
			});
		}
		void STRATA_CALL ApiDefRuleOn(st_modeldef* ModelDef, st_name Key, st_name Role, uint32_t Mode) noexcept
		{
			DefiningModel(ModelDef, [&](FModelDef& Model)
			{ Model.RuleSwitches.push_back({.Rule = NameToText(Key), .Role = NameToText(Role), .Mode = Mode}); }); // the role is looked up when the app is installed
		}
		void STRATA_CALL ApiDefField(st_modeldef* ModelDef, st_name Field, uint32_t Type) noexcept
		{
			DefiningModel(ModelDef, [&](FModelDef& Model)
			{
				FFieldDef& FieldDef = Model.Field(Field);
				if (Type != ST_F_KEEP)
				{
					FieldDef.Type = Type;
				}
			});
		}
		void STRATA_CALL ApiDefFieldAttr(st_modeldef* ModelDef, st_name Field, st_name Key, st_value Value) noexcept
		{
			DefiningModel(ModelDef, [&](FModelDef& Model)
			{ Model.Field(Field).Attributes.emplace_back(Key, FVal::From(Value)); });
		}
		void STRATA_CALL ApiDefMethod(st_modeldef* ModelDef, uint32_t Method, void* FunctionPointer, st_thunk Thunk) noexcept
		{
			DefiningModel(ModelDef, [&](FModelDef& Model)
			{
				if ((Method == 0U) || (FunctionPointer == nullptr) || (Thunk == nullptr))
				{
					throw FError("a method was registered without a valid key or implementation");
				}
				if (!DeclareMethod(Method))
				{
					throw FError("a method it defines is already declared with a different signature");
				}
				Model.Methods.push_back({.Method = Method, .FunctionPointer = FunctionPointer, .Thunk = Thunk});
			});
		}
		void STRATA_CALL ApiDefService(st_appdef* AppDef, st_name Name, uint32_t Scope, st_service_new Make, st_service_free Free) noexcept
		{
			DefiningCode(AppDef, [&](FAppDef& App)
			{ App.Services.push_back({.Name = Name, .Scope = Scope, .Make = Make, .Free = Free}); });
		}
		void STRATA_CALL ApiDefHook(st_appdef* AppDef, uint32_t Kind, st_hook_fn FunctionPointer) noexcept
		{
			DefiningCode(AppDef, [&](FAppDef& App)
			{ App.Hooks.push_back({.Kind = Kind, .FunctionPointer = FunctionPointer}); });
		}
		// Apps register HTTP prefixes through one generic hook; the prefix and the access are checked here,
		// so a malformed route cannot shadow the interface or run with the wrong identity.
		// Whether a route's prefix is a path, and it has something to answer with.
		bool IsCleanRoute(std::string_view Prefix, st_route_fn FunctionPointer)
		{
			return (FunctionPointer != nullptr) && Prefix.size() >= 2 && Prefix.size() <= 200 && Prefix.front() == '/' && std::ranges::none_of(Prefix, [](char Letter) noexcept
			{ return Letter <= ' ' || Letter > '~' || Letter == '?' || Letter == '#'; });
		}

		void STRATA_CALL ApiDefRoute(st_appdef* AppDef, const char* Prefix, uint64_t PrefixLen, uint32_t Access, st_route_fn FunctionPointer) noexcept
		{
			DefiningCode(AppDef, [&](FAppDef& App)
			{
				const std::string_view Given = Prefix ? std::string_view(Prefix, static_cast<size_t>(PrefixLen)) : std::string_view();
				if (!IsCleanRoute(Given, FunctionPointer) || (Access != ST_ROUTE_USER && Access != ST_ROUTE_PUBLIC))
				{
					throw FError("a route needs a clean path prefix and a valid access");
				}
				App.Routes.push_back({.Prefix = std::string(Given), .Access = Access, .FunctionPointer = FunctionPointer});
			});
		}
		// Whether what a public route says of itself is something the host keeps: flags there are, a size with forms alone, and
		// a limit of so many in so long, or none.
		bool IsKeepable(const FRouteDef& Route) noexcept
		{
			constexpr uint32_t Day = 24 * 60 * 60;
			const bool bForms = HasFlag(Route.Flags, ST_ROUTE_FORMS);
			const bool bLimit = Route.MostRequests > 0 && Route.WithinSeconds > 0 && Route.WithinSeconds <= Day;
			return !HasFlag(Route.Flags, ~(uint32_t{ST_ROUTE_FRONT_PAGE} | uint32_t{ST_ROUTE_FORMS})) && bForms == (Route.MostFormBytes > 0) && Route.MostFormBytes <= LargestForm &&
			       (bLimit || (Route.MostRequests == 0 && Route.WithinSeconds == 0));
		}
		void STRATA_CALL ApiDefPublicRoute(st_appdef* AppDef, const char* Prefix, uint64_t PrefixLen, uint32_t Flags, uint64_t MostFormBytes, uint32_t MostRequests, uint32_t Seconds, st_route_fn FunctionPointer) noexcept
		{
			DefiningCode(AppDef, [&](FAppDef& App)
			{
				const FRouteDef Route{.Prefix = Prefix ? std::string(Prefix, static_cast<size_t>(PrefixLen)) : std::string(), .Access = ST_ROUTE_PUBLIC, .FunctionPointer = FunctionPointer, .Flags = Flags, .MostFormBytes = MostFormBytes, .MostRequests = MostRequests, .WithinSeconds = Seconds};
				if (!IsCleanRoute(Route.Prefix, FunctionPointer))
				{
					throw FError("a route needs a clean path prefix and a valid access");
				}
				if (!IsKeepable(Route))
				{
					throw FError("a public route takes forms of 1 byte to 10 MB, and limits a sender to one request or more within a second to a day");
				}
				App.Routes.push_back(Route);
			});
		}
		void STRATA_CALL ApiDefClassRoute(st_appdef* AppDef, const char* Prefix, uint64_t PrefixLen, st_route_fn Before, st_route_fn After) noexcept
		{
			DefiningCode(AppDef, [&](FAppDef& App)
			{
				const FRouteDef Route{.Prefix = Prefix ? std::string(Prefix, static_cast<size_t>(PrefixLen)) : std::string(), .Access = ST_ROUTE_USER, .FunctionPointer = Before, .bChangesClasses = true, .After = After};
				if (!IsCleanRoute(Route.Prefix, Before))
				{
					throw FError("a route that changes the models needs a clean path prefix, and something to do before they change");
				}
				App.Routes.push_back(Route);
			});
		}
		void STRATA_CALL ApiDefSubscribe(st_appdef* AppDef, st_name Event, st_event_fn FunctionPointer, void* User) noexcept
		{
			DefiningCode(AppDef, [&](FAppDef& App)
			{ App.Subs.push_back({.Event = Event, .FunctionPointer = FunctionPointer, .User = User}); });
		}
		void STRATA_CALL ApiDefFail(st_appdef* AppDef, const char* MessageText, uint64_t TextLength) noexcept
		{
			Defining(AppDef, [&](FAppDef& App)
			{ App.Error.assign(MessageText, static_cast<size_t>(TextLength)); });
		}
		void STRATA_CALL ApiDefData(st_appdef* AppDef, const char* Name, uint64_t NameLen, const char* Bytes, uint64_t TextLength) noexcept
		{
			DefiningCode(AppDef, [&](FAppDef& App)
			{
				const FAppDef::FFile File{.Name = std::string(Name, static_cast<size_t>(NameLen)), .Bytes = std::string_view(Bytes, static_cast<size_t>(TextLength))};
				(File.Name.starts_with("static/") ? App.Pictures : App.Data).push_back(File);
			});
		}
		void STRATA_CALL ApiDefTexts(st_appdef* AppDef, const char* Lang, uint64_t LangLen, const char* Bytes, uint64_t TextLength) noexcept
		{
			DefiningCode(AppDef, [&](FAppDef& App)
			{ App.Texts.push_back({.Name = std::string(Lang, static_cast<size_t>(LangLen)), .Bytes = std::string_view(Bytes, static_cast<size_t>(TextLength))}); });
		}
		void STRATA_CALL ApiDefMigration(st_appdef* AppDef, const char* Version, uint64_t TextLength, st_hook_fn FunctionPointer) noexcept
		{
			DefiningCode(AppDef, [&](FAppDef& App)
			{ App.Migrations.push_back({.Version = std::string(Version, static_cast<size_t>(TextLength)), .FunctionPointer = FunctionPointer}); });
		}
		void STRATA_CALL ApiDefFromRecords(st_appdef* AppDef, st_declare_fn FunctionPointer) noexcept
		{
			DefiningCode(AppDef, [&](FAppDef& App)
			{
				if (FunctionPointer == nullptr)
				{
					throw FError("nothing was given to ask it by");
				}
				App.FromRecords.push_back(FunctionPointer);
			});
		}
		void STRATA_CALL ApiDefLeaveOut(st_appdef* AppDef, st_name ModelName, st_name FieldName, const char* Why, uint64_t Length) noexcept
		{
			Defining(AppDef, [&](FAppDef& App)
			{
				if (!FOpenDefinition::Now()->IsOfRecords() || ModelName == 0 || Why == nullptr || Length == 0)
				{
					throw FError("what is left out is a model or a field declared out of records, with the reason");
				}
				const bool bAdds = !NameToText(ModelName).starts_with("x_"); // as a whole, what the app adds to a model of another
				const auto Said = std::ranges::find_if(App.Models, [&](const FModelDef& Model) noexcept
				{ return Model.Name == ModelName && (FieldName != 0 || Model.bExtends == bAdds); });
				const bool bNew = Said == App.Models.end(); // asked before one is added: `Said` is good for nothing after that
				FModelDef& Model = bNew ? App.Models.emplace_back() : *Said;
				if (bNew)
				{
					Model.App = &App;
					Model.Name = ModelName;
					Model.bExtends = FieldName != 0 || bAdds;
				}
				(FieldName == 0 ? Model.WhyOut : Model.Field(FieldName).WhyOut).assign(Why, NumberAs<size_t>(Length));
			});
		}
		st_str STRATA_CALL ApiTranslate(st_env* RawEnv, const char* Namespace, uint64_t NamespaceLen, const char* Key, uint64_t KeyLen, const char* Source, uint64_t SourceLen)
		{
			static const st_name LangKey = MakePermanentName("lang");
			std::string_view Lang = GLang;
			if (RawEnv != nullptr)
			{
				const FEntry Env = Enter(RawEnv);
				const FVal* const Set = Env->ContextValue(LangKey);
				Lang = (Set != nullptr) && Set->IsText() ? std::string_view(Set->StringValue) : std::string_view();
			}
			if (!Lang.empty())
			{
				if (const std::string* Text = TextFor(Lang, std::string_view(Namespace, NamespaceLen), std::string_view(Key, KeyLen),
				                                      std::string_view(Source, SourceLen)))
				{
					return st_str{.ptr = Text->data(), .len = Text->size()};
				}
			}
			return st_str{.ptr = Source, .len = SourceLen};
		}
		st_str STRATA_CALL ApiSha256Hex(const char* Text, uint64_t Length)
		{
			const std::string_view Letters = Crypto::DigestForApp(std::string_view((Text != nullptr) ? Text : "", Length));
			return st_str{.ptr = Letters.data(), .len = Letters.size()};
		}

		// ---- host functions: services, events, settings ---------------------------------------

		// The service of that name in this environment, made on first use; none, with the error set, when there is none.
		void* ServiceFor(FEnv& Env, st_name Name)
		{
			if (const auto FoundEntry = Env.Services.find(Name); FoundEntry != Env.Services.end())
			{
				return FoundEntry->second.first;
			}
			const FServiceDef* const Found = Env.ModelRegistry->ServiceOf(Name);
			if (Found == nullptr)
			{
				Env.SetError("no installed app provides the service '" + NameToText(Name) + "'");
				return nullptr;
			}
			void* const Pointer = TheRuntime().Services.FindOrMake(Env, *Found);
			if (Pointer == nullptr)
			{
				Env.SetError("service '" + NameToText(Name) + "' could not be created");
			}
			return Pointer;
		}

		void* STRATA_CALL ApiService(st_env* RawEnv, st_name Name)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				return ServiceFor(*Env, Name);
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
			if (Subscribers == nullptr)
			{
				return;
			}
			for (const FSubDef& Sub : *Subscribers)
			{
				Sub.FunctionPointer(RawEnv, Sub.User, Args, Count);
				if (Env->Abi.error != 0U)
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
					*Out = Detail::TextValue(std::string_view(std::data(Env->Blob(Value.StringValue)->data), Value.StringValue.size())); // the caller's own copy
					Out->type = Value.Type;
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

		// The request a public route is answering in this environment: who sent it, and the form it brought.
		int STRATA_CALL ApiRouteSender(st_env* RawEnv, st_str* Name)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				const auto Today = std::chrono::floor<FDays>(std::chrono::system_clock::now()).time_since_epoch().count();
				const std::string Said = (Env->RouteCall != nullptr) && !Env->RouteCall->Address.empty() ? SenderOnDay(Env->RouteCall->Address, Today) : std::string();
				const st_blob* const Kept = Env->Blob(Said);
				*Name = {.ptr = std::data(Kept->data), .len = Said.size()};
				return 1;
			}
			catch (const std::exception& Problem) // the key that names are made with cannot be read
			{
				Env->Fail(Problem);
				return 0;
			}
		}
		int STRATA_CALL ApiRouteForm(st_env* RawEnv, const st_form_field** Fields, uint32_t* Count)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				const TListView<const FFormField> Form = (Env->RouteCall != nullptr) ? TListView<const FFormField>(Env->RouteCall->Form) : TListView<const FFormField>();
				auto* const Out = static_cast<st_form_field*>(Env->Arena.Alloc((Form.size() * sizeof(st_form_field)) + 1));
				auto Next = Detail::ListOf(Out, Form.size()).begin();
				for (const FFormField& Field : Form)
				{
					*Next++ = {.name = Field.Name.data(), .name_len = Field.Name.size(), .value = Field.Value.data(), .value_len = Field.Value.size(), .file_name = Field.FileName.empty() ? nullptr : Field.FileName.data(), .file_name_len = Field.FileName.size(), .content_type = Field.ContentType.data(), .content_type_len = Field.ContentType.size()};
				}
				RequirePointed(Fields) = Out;
				RequirePointed(Count) = NumberAs<uint32_t>(Form.size());
				return 1;
			}
			catch (const std::exception& Problem)
			{
				Env->Fail(Problem); // untested: only when there is no memory left
				return 0;           // untested: as above
			}
		}

		void STRATA_CALL ApiLog(int Level, const char* MessageText, uint64_t TextLength) noexcept
		{
			WithoutThrowing("an app's line for the log could not be written", [&]
			{ std::cerr << std::string(Level >= 2 ? "[strata error] " : "[strata info] ").append(MessageText, static_cast<size_t>(TextLength)).append("\n"); });
		}

	} // namespace

	void FillAppApi(st_host_api& Api) noexcept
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
		Api.def_public_route = &ApiDefPublicRoute;
		Api.def_class_route = &ApiDefClassRoute;
		Api.route_sender = &ApiRouteSender;
		Api.route_form = &ApiRouteForm;
		Api.def_subscribe = &ApiDefSubscribe;
		Api.def_fail = &ApiDefFail;
		Api.def_data = &ApiDefData;
		Api.def_texts = &ApiDefTexts;
		Api.def_migration = &ApiDefMigration;
		Api.def_from_records = &ApiDefFromRecords;
		Api.def_leave_out = &ApiDefLeaveOut;
		Api.sha256_hex = &ApiSha256Hex;
		Api.translate = &ApiTranslate;
		Api.service = &ApiService;
		Api.emit = &ApiEmit;
		Api.setting_get = &ApiSettingGet;
		Api.setting_set = &ApiSettingSet;
		Api.log = &ApiLog;
	}

} // namespace Strata::Core
