// Calling a method of a model from outside, as an app declared it: the arguments checked one by one, the result as JSON.
#include "access/Access.h"
#include "Strata/Sdk.h"
#include "access/AgentLimits.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include "server/DeprecatedUse.h"
#include "server/PublicDemo.h"
#include "server/ServerActions.h"
#include "server/ServerDescribe.h"
#include "server/ServerInput.h"
#include "server/ServerOutput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		// The number of a method that may be called from outside. A model that has none of that name says so, and one
		// that has it as its app's own business refuses.
		uint32_t CallableMethod(const FRequest& ClientRequest, const FModelClass* Model, const std::string& Name, st_name NameId)
		{
			const uint32_t Id = (NameId != 0U) ? MethodFind(NameId) : 0;
			const Core::FAgentLimits* const Agent = ClientRequest.Env()->Who.Agent.get();
			const FModelClass& Known = RequirePointed(Model);
			if (!Known.Chains.Has(Id) || ((Agent != nullptr) && !Core::AgentMayCall(*Agent, Model, Id)))
			{ // one an agent may not call is not there for it
				RefuseRequest(404, "model '" + Known.NameText + "' has no method '" + NameForMessage(Name) + "'");
			}
			if (const std::string Why = Known.OnlyForCode(Name, NameId); !Why.empty())
			{
				RefuseRequest(403, "method '" + Name + "' " + Why + " and cannot be called from outside");
			}
			return Id;
		}

		// One argument, of the type (an ST_SIG code) the method was declared with.
		st_value ArgumentFrom(FRequest& ClientRequest, const FModelClass* Model, const std::string& Method, uint64_t Type, const FJson& Item, size_t Place)
		{
			const std::string What = "argument " + std::to_string(Place) + " of '" + Method + "'";
			switch (Type)
			{
				case ST_SIG_BOOL:
					return BooleanFrom(Item, What);
				case ST_SIG_INT:
					return WholeNumberFrom(Item, What);
				case ST_SIG_FLOAT:
					return NumberFrom(Item, What);
				case ST_SIG_TEXT:
					return TextFrom(Item, What);
				case ST_SIG_VALUE:
					return ValueOfAnyType(ClientRequest, Item, What);
				case ST_SIG_VALS:
					return Detail::PointerValue(ValsFrom(ClientRequest, Model, Item, What).Raw());
				case ST_SIG_DOMAIN:
					return Detail::PointerValue(ClientRequest.Keep(DomainFrom(ClientRequest, Model, Item, 0).Raw()));
				default:
					RefuseRequest(400, "method '" + Method + "' takes records as an argument, which a remote call cannot pass");
			}
		}

		std::vector<st_value> ArgumentsFrom(FRequest& ClientRequest, const FModelClass* Model, const std::string& Method, uint64_t Signature, const FJson& In)
		{
			const FJson None = FJson::array();
			const FJson& Given = In.contains("args") ? In["args"] : None;
			const std::vector<uint64_t> Types = ArgCodes(Signature);
			if (!Given.is_array() || Given.size() != Types.size())
			{
				RefuseRequest(400, "method '" + Method + "' takes " + std::to_string(Types.size()) + (Types.size() == 1 ? " argument" : " arguments") +
				                       ", given as the list \"args\"");
			}
			std::vector<st_value> Arguments;
			Arguments.reserve(Types.size());
			for (size_t Index = 0; Index < Types.size(); ++Index)
			{
				Arguments.push_back(ArgumentFrom(ClientRequest, Model, Method, Types.at(Index), Given[Index], Index + 1));
			}
			return Arguments;
		}

		// What a method gave back, of the type it was declared with.
		FJson ResultJson(const FRequest& ClientRequest, const std::string& Method, uint64_t Signature, const st_value& Returned)
		{
			switch (Signature & 15U)
			{
				case ST_SIG_BOOL:
					return Detail::WholeIn(Returned) != 0;
				case ST_SIG_RECORDS:
					return Returned.type == ST_IDS ? IdArray(Detail::IdsIn(Returned)) : FJson::array();
				case ST_SIG_INT:
				case ST_SIG_FLOAT:
				case ST_SIG_TEXT:
				case ST_SIG_VALUE:
					return ValueToJson(Returned);
				case ST_SIG_VALS:
				{
					const auto* const Values = Detail::PointedAtBy<FValsObj>(Returned); // what the method's signature says it gives
					return (Values != nullptr) ? AnsweredAction(ClientRequest, Method, *Values) : nullptr;
				}
				default:
					return nullptr;
			}
		}

	} // namespace

	FJson DoCall(FRequest& ClientRequest, FModelClass* Model, const std::string& Name, const FJson& In)
	{
		RequireMethodOpenInPublicDemo(Name);
		RefuseUnknownKeys(In, {"ids", "args"}, "call");
		const st_name NameId = FindPermanentName(Name);
		const uint64_t Signature = MethodSig(CallableMethod(ClientRequest, Model, Name, NameId));
		NoteUse("method", Model->NameText + "." + Name);
		const FRecordset Self = RecordsFrom(ClientRequest, Model, In, false);
		const FRequest::FReadingFor Each(ClientRequest, std::max(Self.Num(), 1U)); // "write" is a method as well, and an app's own may write what it is given
		const std::vector<st_value> Arguments = ArgumentsFrom(ClientRequest, Model, Name, Signature, In);
		// The records a request names are the caller's to read, or no method hears of them: many work under sudo, and would
		// tell a hidden record from one that is not there (491), or act on it.
		// review: only the records it runs on are asked about, not those its arguments name, which a method may use with the system's rights
		Core::RequireReadable(ClientRequest.Env(), Core::CacheOf(Self.Raw().cache), Self.Raw());
		st_value Returned = Detail::NoValue();
		if (GApi->call_dynamic(ClientRequest.Env()->Raw(), Self.Raw(), NameId, Arguments.data(), NumberAs<uint32_t>(Arguments.size()), &Returned) == 0)
		{
			ClientRequest.ThrowPendingError();
		}
		FJson Out = FJson::object();
		Out["result"] = ResultJson(ClientRequest, Name, Signature, Returned);
		return Out;
	}

} // namespace Strata::Server
