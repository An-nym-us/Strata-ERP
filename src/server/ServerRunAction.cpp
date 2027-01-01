// Running an action of a request by its name, within the context the request gives: the table of the actions there are.
#include "access/Access.h"
#include "Strata/Base.h"
#include "basics/OutsideJson.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"
#include "documents/Print.h"
#include "server/AsRead.h"
#include "server/PublicDemo.h"
#include "server/ServerActions.h"
#include "server/ServerDescribe.h"
#include "server/ServerInput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "server/ServerSheets.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		// The context a request gave, in force for as long as this lives, and marked as the
		// request's own (FContextValues::MarkAsked): what it says is the sender's choice, not the server's.
		class FAskedContext
		{
		public:
			FAskedContext(Core::FEnv& InEnv, const FVals& Values) noexcept(false) // the values are copied: without memory this request is refused
				: Env(InEnv), Mark(GApi->context_push(InEnv.Raw(), Values.Raw())), Was(InEnv.Context.MarkAsked(Mark))
			{
			}
			~FAskedContext()
			{
				Core::WithoutThrowing("taking the context of a request away", [this]() noexcept(false)
				{
					Env.Context.MarkAsked(Was); // untested: only a batch whose next call's own code sets a default in the same place would show it
					GApi->context_pop(Env.Raw(), Mark);
				});
			}
			FAskedContext(const FAskedContext&) = delete;
			FAskedContext& operator=(const FAskedContext&) = delete;
			FAskedContext(FAskedContext&&) = delete;
			FAskedContext& operator=(FAskedContext&&) = delete;

		private:
			Core::FEnv& Env;
			const uint32_t Mark, Was;
		};

		// Puts the companies the request works in back to what they were before an action said its own.
		class FCompaniesKept
		{
		public:
			explicit FCompaniesKept(Core::FEnv& InEnv)
				: Env(InEnv), Was(InEnv.Access.Companies())
			{
			}
			~FCompaniesKept()
			{
				Core::WithoutThrowing("going back to the companies of before", [this]() noexcept
				{ Env.Access.SetCompanies(std::move(Was)); });
			}
			FCompaniesKept(const FCompaniesKept&) = delete;
			FCompaniesKept& operator=(const FCompaniesKept&) = delete;
			FCompaniesKept(FCompaniesKept&&) = delete;
			FCompaniesKept& operator=(FCompaniesKept&&) = delete;

		private:
			Core::FEnv& Env;
			std::vector<st_id> Was;
		};

		// What a request's context says to the server, without what only the server's own code may say.
		FVals ContextValues(FRequest& ClientRequest, const FJson& Given)
		{
			FVals Values(GApi->vals_new(ClientRequest.Env()->Raw()));
			for (auto Item = Given.begin(); Item != Given.end(); ++Item)
			{
				if (Item.key() == "uid" || Item.key() == "su" || Item.key() == "superuser")
				{ // who a request is for is its session's business alone
					RefuseRequest(403, "\"" + Item.key() + "\" cannot be given in the context: a request works for the user who is logged in");
				}
				if (Item.key() == "tracking_disable")
				{ // only the server's own code and apps may keep a change out of a record's history
					RefuseRequest(403, "\"tracking_disable\" cannot be given in the context: what changes is always noted");
				}
				if (Item.value().is_array() || Item.value().is_object())
				{
					continue; // lists and objects in a context are for the client; allowed_company_ids alone is read (WorkInCompanies)
				}
				GApi->vals_set(Values.Raw(), MakeRequestName(Item.key()), ValueOfAnyType(ClientRequest, Item.value(), "\"" + Item.key() + "\" in the context"));
			}
			return Values;
		}

		// The companies a request's context says to work in.
		void WorkInCompanies(Core::FEnv* Env, const FJson& Given)
		{
			if (Given.contains("allowed_company_ids"))
			{ // Odoo's key: the companies to work in for this action, the current one first; none: all of the user's
				const FJson& List = Given["allowed_company_ids"];
				if (!List.is_array() || !std::ranges::all_of(List, [](const FJson& One)
				{ return Core::WholeNumberIn(One).has_value(); }))
				{
					RefuseRequest(400, "\"allowed_company_ids\" in the context is a list of company ids, the one to work in first");
				}
				Core::WorkIn(Env, List.get<std::vector<st_id>>());
			}
			std::ignore = Strata::FEnv(RequirePointed(Env).Raw()).Company(); // a "company_id" that is not one of the user's is refused here, before anything is done for it
		}

		// What a client needs to draw a model: its views, each with every app's changes applied, and its fields.
		FJson DoGetViews(const FRequest& ClientRequest, FModelClass* Model, const FJson& In)
		{
			RefuseUnknownKeys(In, {"views"}, "get_views");
			static const char* const Shape = R"("views" is a list of [view id or false, type], like [[false, "list"], [false, "form"]])";
			// not fuzzed: written here
			const FJson Asked = In.contains("views") ? In["views"] : FJson::parse(R"([[false, "list"], [false, "form"], [false, "search"]])");
			if (!Asked.is_array())
			{
				RefuseRequest(400, Shape);
			}
			FJson Views = FJson::object();
			for (const FJson& One : Asked)
			{
				const std::optional<int64_t> Id = One.is_array() && One.size() == 2 && !One[0].is_boolean() && !One[0].is_null() ? Core::WholeNumberIn(One[0]) : 0;
				if (!One.is_array() || One.size() != 2 || !One[1].is_string() || !Id)
				{
					RefuseRequest(400, Shape);
				}
				const FVals Got = Base::GetView(ClientRequest.All(Model), *Id, One.at(1).get<std::string>());
				FJson View = FJson::object();
				View["arch"] = std::string(Got.Get("arch").AsStr());
				View["id"] = (Got.Get("id").AsInt() != 0) ? FJson(Got.Get("id").AsInt()) : FJson(nullptr);
				const std::string Type(Got.Get("type").AsStr());
				Views[std::string_view(Type)] = std::move(View);
			}
			FJson Out = FJson::object();
			Out["model"] = Model->NameText;
			Out["views"] = std::move(Views);
			Out["may"] = MayJson(Model);
			Out["transient"] = Model->bTransient;       // a question: its record is no screen one comes back to
			Out["guards_access"] = Model->bAccessTable; // the form asks check_save what a save would take from the person
			FJson Told = ModelJson(RequirePointed(Model));
			Out["description"] = std::move(Told["description"]); // the model's name for people
			Out["fields"] = std::move(Told["fields"]);
			Out["documents"] = FJson::array(); // what its records can be printed as
			for (const Documents::FLayout& One : Documents::LayoutsOf(ClientRequest.All(Model)))
			{
				Out["documents"].push_back({{"id", One.Id}, {"name", One.Name}});
			}
			Out["actions"] = BoundActions(ClientRequest, Model);                                      // what its Actions menu offers
			Out["printers"] = Out["documents"].empty() ? FJson::array() : PrintersFor(ClientRequest); // where they may be printed
			return Out;
		}

		// POST /api/models/<model>/fields_get, {}: the model's fields as a client draws them, for a signed-in person who may
		// reach the model; a field kept from them is not there (ModelJson).
		FJson DoFieldsGet(const FRequest& /*unused*/, const FModelClass* Model, const FJson& In)
		{
			RefuseUnknownKeys(In, {}, "fields_get");
			return FJson{{"fields", ModelJson(RequirePointed(Model))["fields"]}};
		}

		// A search that always gives the records; without "fields", all of them.
		FJson DoSearchRead(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
		{
			FJson With = In.is_object() ? In : FJson::object();
			if (!With.contains("fields"))
			{
				FJson All = FJson::array();
				for (const FField& Field : Model->Fields)
				{
					if (IsVisibleToUser(Model, Field))
					{
						All.push_back(NameToText(Field.Name));
					}
				}
				With["fields"] = std::move(All);
			}
			return DoSearch(ClientRequest, Model, With);
		}

		// What does an action: some say that they change nothing of the request, or of the model either.
		using FDoAction = std::variant<FJson (*)(FRequest&, FModelClass*, const FJson&), FJson (*)(const FRequest&, FModelClass*, const FJson&),
		                               FJson (*)(const FRequest&, const FModelClass*, const FJson&)>;

		struct FAction
		{
			FDoAction Does;
			bool bOnlyReads = false; // OnlyReads()
		};
		constexpr bool Reads = true;

		constexpr auto Actions = FixedMap<std::string_view, FAction>({
			{"check_save", {DoCheckSave}},
			{"copy", {DoCopy}},
			{"count", {DoCount, Reads}},
			{"create", {DoCreate}},
			{"default_get", {DoDefaultGet}},
			{"exists", {DoExists, Reads}},
			{"export", {DoExport}},
			{"fields_get", {DoFieldsGet, Reads}},
			{"get_views", {DoGetViews, Reads}},
			{"import", {DoImport}},
			{"linked_counts", {DoLinkedCounts, Reads}},
			{"name_search", {DoNameSearch, Reads}},
			{"new_id", {DoNewId}},
			{"onchange", {DoOnchange}},
			{"print", {DoPrint}},
			{"read", {DoRead, Reads}},
			{"read_group", {DoReadGroup, Reads}},
			{"resequence", {DoResequence}},
			{"run_action", {DoRunAction}},
			{"search", {DoSearch, Reads}},
			{"search_read", {DoSearchRead, Reads}},
			{"unlink", {DoUnlink}},
			{"write", {DoWrite}},
		});

		// An abstract model keeps no records: its table, its links and the models its fields lead to are never set up
		// (RegistryRelations.cpp), so what names a record of it or gives values for one ends here, whichever way it was asked
		// (HTTP, JSON-RPC, an agent's tool, a list that is followed). What describes the model or works out values for a form is
		// answered, and its methods run without a record: the two settings screens are abstract models.
		void RequireKeepsRecords(const FModelClass* Model, const FJson& In, bool bNeedsRecords)
		{
			const auto Names = [&](const char* Key)
			{ return In.contains(Key) && !In[Key].empty(); }; // null is empty, too
			if (Model->bAbstract && (bNeedsRecords || Names("id") || Names("ids")))
			{
				throw FError("model '" + Model->NameText + "' is abstract and holds no records");
			}
		}

		// The built-in actions come first; any other name is a method of the model.
		FJson RunByName(FRequest& ClientRequest, FModelClass* Model, const std::string& Action, const FJson& In)
		{
			if (const auto Found = Actions.find(Action); Found != Actions.end())
			{
				static constexpr auto OfNoRecord = FixedSet<std::string_view>({"check_save", "default_get", "fields_get", "get_views", "onchange"});
				return std::visit([&](const auto Does)
				{
					RequireKeepsRecords(Model, In, !OfNoRecord.contains(Action));
					return Does(ClientRequest, Model, In);
				}, Found->second.Does);
			}
			RequireKeepsRecords(Model, In, false);
			return DoCall(ClientRequest, Model, Action.starts_with("call/") ? Action.substr(5) : Action, In);
		}

		// What may change records is done only where they are as the request read them, if it says so.
		FJson RunAction(FRequest& ClientRequest, FModelClass* Model, const std::string& Action, const FJson& In)
		{
			RequireOpenInPublicDemo(RequirePointed(Model), Action, In);
			LimitDemoWriting(ClientRequest, Action);
			if (!In.contains("stamps") || OnlyReads(Action)) // what only reads is asked for them (DoRead)
			{
				return RunByName(ClientRequest, Model, Action, In);
			}
			RequireKeepsRecords(Model, In, true);
			RequireAsRead(ClientRequest, Model, In);
			FJson Rest = In;
			Rest.erase("stamps");
			return RunByName(ClientRequest, Model, Action, Rest);
		}

	} // namespace

	bool IsBuiltIn(std::string_view Name)
	{
		return Actions.contains(Name);
	}

	bool OnlyReads(std::string_view Name)
	{
		const auto Found = Actions.find(Name);
		return Found != Actions.end() && Found->second.bOnlyReads;
	}

	std::vector<std::string> BuiltIn()
	{
		std::vector<std::string> Out;
		for (const auto& Known : Actions)
		{
			Out.emplace_back(Known.first);
		}
		return Out;
	}

	FJson RunActionInContext(FRequest& ClientRequest, FModelClass* Model, const std::string& Action, const FJson& In)
	{
		if (!In.contains("context")) // what is no object has none
		{
			return RunAction(ClientRequest, Model, Action, In);
		}
		const FJson& Given = In["context"];
		if (!Given.is_object())
		{
			RefuseRequest(400, R"("context" is an object, like {"active_test": false})");
		}
		if (Given.contains("lose_own_access") && Given["lose_own_access"] == true)
		{
			ClientRequest.LetLoseOwnAccess();
		}
		Core::FEnv& Env = RequirePointed(ClientRequest.Env());
		const FAskedContext Pushed(Env, ContextValues(ClientRequest, Given));
		const FCompaniesKept Companies(Env);
		WorkInCompanies(ClientRequest.Env(), Given);
		FJson Rest = In;
		Rest.erase("context");
		return RunAction(ClientRequest, Model, Action, Rest);
	}

} // namespace Strata::Server
