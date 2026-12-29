// An action a method answers with, for the client to open next: "ask this first", "here is what was made". The method belongs
// to an app, so what it says is checked before anybody follows it: a word that means nothing, a model that is not there or an
// address that is not safe is a fault of the app, and what the method did is taken back.
#include "records/Environment.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/ModelClass.h"
#include "server/ServerActions.h"
#include "server/ServerMenus.h"
#include "server/ServerOutput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"

#include <base/models/ir_actions.h>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Server
{

	namespace
	{

		constexpr std::string_view DefaultStart = "default_";

		// One action a method gave back, read key by key; what is not as it has to be is thrown as the method's fault.
		class FAnswer
		{
		public:
			FAnswer(const std::string& InMethod, const FValsObj& Values)
				: Method(InMethod)
			{
				for (const auto& [Name, Value] : Values.Items)
				{
					const std::string Key = NameToText(Name);
					(Key.starts_with(DefaultStart) ? Defaults : Said)[std::string_view(Key)] = ValueToJson(Value);
				}
			}
			FAnswer(const FAnswer&) = delete;
			FAnswer& operator=(const FAnswer&) = delete;
			FAnswer(FAnswer&&) = delete;
			FAnswer& operator=(FAnswer&&) = delete;
			~FAnswer() = default;

			[[noreturn]] void Refuse(const std::string& What) const
			{
				throw FFault("method '" + Method + "' answered with an action " + What);
			}

			// The text under a key; "" when it is not given.
			std::string Text(const char* Key) const
			{
				const FJson Value = Said.value(Key, FJson());
				if (!Value.is_null() && !Value.is_string())
				{
					Refuse("whose \"" + std::string(Key) + "\" is no text");
				}
				return Value.is_null() ? "" : Value.get<std::string>();
			}

			// The id under a key; null when there is none.
			FJson Id(const char* Key) const
			{
				FJson Value = Said.value(Key, FJson());
				if (!Value.is_null() && (!Value.is_number_integer() || Value.get<st_id>() <= 0))
				{
					Refuse("whose \"" + std::string(Key) + "\" is no record");
				}
				return Value;
			}

			void OnlyKeys(std::initializer_list<std::string_view> Known, bool bDefaults) const
			{
				for (const auto& [Key, Value] : Said.items())
				{
					if (std::ranges::find(Known, Key) == Known.end())
					{
						Refuse("with \"" + Key + "\", which it does not have");
					}
				}
				if (!bDefaults && !Defaults.empty())
				{
					Refuse("with default values, but no form to put them in");
				}
			}

			// The values a new record starts with, of the fields the person may see: one hidden from them is left out.
			FJson DefaultsFor(const FModelClass* Model) const
			{
				FJson Out = FJson::object();
				for (const auto& [Key, Value] : Defaults.items())
				{
					const FField* Field = RequirePointed(Model).FieldNamed(FindPermanentName(Key.substr(DefaultStart.size())));
					if (Field == nullptr)
					{
						Refuse("with \"" + Key + "\", but model '" + Model->NameText + "' has no such field");
					}
					if (IsVisibleToUser(Model, *Field))
					{
						Out[std::string_view(Key)] = Value;
					}
				}
				return Out;
			}

			FJson Said = FJson::object(); // its keys, the default values apart

		private:
			const std::string& Method;
			FJson Defaults = FJson::object();
		};

		// "Go to this address": only one the client may go to (FIrActionsActUrl).
		FJson AddressAnswered(const FAnswer& Answer)
		{
			Answer.OnlyKeys({"type", "name", "url", "target"}, false);
			const std::string Address = Answer.Text("url");
			const std::string Target = Answer.Text("target");
			if (!FIrActionsActUrl::IsSafeAddress(Address))
			{
				Answer.Refuse("whose address is neither of the web nor of Strata");
			}
			if (!Target.empty() && Target != "new" && Target != "self" && Target != "download")
			{
				Answer.Refuse("whose \"target\" is none of new, self and download");
			}
			return FJson{{"type", "ir.actions.act_url"}, {"url", Address}, {"target", Target.empty() ? "new" : Target}};
		}

		// The window action the answer starts from: the one kept under its "id", or a new one of its "res_model". Null when it
		// opens what the person may not read, or is gone.
		FJson WindowStarted(const FRequest& ClientRequest, const FAnswer& Answer)
		{
			FJson Out;
			if (const FJson Kept = Answer.Id("id"); !Kept.is_null())
			{
				Answer.OnlyKeys({"type", "id", "name", "view_mode", "view_id", "target", "res_id", "res_ids"}, true);
				Out = WindowActionJson(ClientRequest, Kept.get<st_id>());
				return Out;
			}
			Answer.OnlyKeys({"type", "id", "name", "res_model", "view_mode", "view_id", "target", "res_id", "res_ids"}, true);
			const std::string Name = Answer.Text("res_model");
			const st_name Known = FindPermanentName(Name);
			const FModelClass* Named = (Known != 0U) ? ClientRequest.Env()->ModelRegistry->Get(Known) : nullptr;
			if ((Named == nullptr) || Named->bAbstract)
			{
				Answer.Refuse("of model '" + NameForMessage(Name) + "', which is not installed or has no records of its own");
			}
			const FModelClass* Model = ReadableModel(ClientRequest, Name);
			if (Model == nullptr)
			{
				return Out;
			}
			Out = FJson{{"type", "ir.actions.act_window"}, {"id", nullptr}, {"name", DeclaredText(Model, "model", Model->Description)}, {"res_model", Name}, {"target", "current"}, {"limit", 80}, {"res_id", nullptr}, {"help", ""}, {"search_view_id", nullptr}, {"domain", FJson::array()}, {"context", FJson::object()}};
			PutViewKinds(Out, "list,form", nullptr);
			return Out;
		}

		// "Open these records": what the answer says in place of what it starts from.
		FJson WindowAnswered(const FRequest& ClientRequest, const FAnswer& Answer)
		{
			FJson Out = WindowStarted(ClientRequest, Answer);
			if (Out.is_null())
			{
				return Out;
			}
			for (const char* Key : {"name", "target"})
			{
				if (const std::string Given = Answer.Text(Key); !Given.empty())
				{
					Out[Key] = Given;
				}
			}
			if (Answer.Said.contains("target") && Out["target"] != "new" && Out["target"] != "current")
			{
				Answer.Refuse("whose \"target\" is neither new nor current");
			}
			const std::string Kinds = Answer.Text("view_mode");
			const FJson View = Answer.Id("view_id");
			if (!Kinds.empty())
			{
				PutViewKinds(Out, Kinds, View);
			}
			else if (!View.is_null() && !Out["views"].empty())
			{
				Out["views"][0][0] = View;
			}
			if (const FJson Record = Answer.Id("res_id"); !Record.is_null())
			{
				Out["res_id"] = Record;
			}
			Out["res_ids"] = Answer.Said.value("res_ids", FJson());
			if (!Out["res_ids"].is_null() && !Out["res_ids"].is_array())
			{
				Answer.Refuse("whose \"res_ids\" are no records");
			}
			// What stands in place of the action's own, for the address that opens it: a model's records have no action to read it from.
			Out["said"] = FJson::object();
			static constexpr std::array<std::pair<const char*, const char*>, 4> Replaced{{{"name", "name"}, {"view_mode", "view_mode"}, {"views", "view_mode"}, {"views", "view_id"}}};
			for (const auto& [Key, Given] : Replaced)
			{
				if (Out["id"].is_null() || Answer.Said.contains(Given))
				{
					Out["said"][Key] = Out[Key];
				}
			}
			Out["defaults"] = Answer.DefaultsFor(ReadableModel(ClientRequest, Out["res_model"].get<std::string>()));
			return Out;
		}

	} // namespace

	// review: an app's method decides where the client goes next: only these three kinds, only known keys, nothing the person may not read
	FJson AnsweredAction(const FRequest& ClientRequest, const std::string& Method, const FValsObj& Values)
	{
		if (IsBuiltIn(Method))
		{
			return nullptr; // default_get and its like give a record's own values, an action's too
		}
		const FAnswer Answer(Method, Values);
		const FJson Type = Answer.Said.value("type", FJson());
		if (!Type.is_string() || !Type.get<std::string>().starts_with("ir.actions."))
		{
			return nullptr; // values of the method's own: they were never sent, and are not now
		}
		if (Type == "ir.actions.act_window")
		{
			return WindowAnswered(ClientRequest, Answer);
		}
		if (Type == "ir.actions.act_url")
		{
			return AddressAnswered(Answer);
		}
		if (Type != "ir.actions.act_window_close")
		{
			Answer.Refuse("of the type '" + NameForMessage(Type.get<std::string>()) + "', which none can answer with");
		}
		Answer.OnlyKeys({"type"}, false);
		return FJson{{"type", Type}};
	}

} // namespace Strata::Server
