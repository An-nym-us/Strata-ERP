// One request to the remote interface: its environment, and what it may see (ServerRequest.h).
#include "server/ServerRequest.h"
#include <Strata/Server.h>
#include "basics/Texts.h"
#include "models/Registry.h"

namespace Strata::Server
{

	thread_local Core::FEnv* FRequest::Asking = nullptr;

	FRequest::FRequest(const Core::Auth::FWho& Who)
		: Handle(Host::NewEnvAs(Who.Uid)), OwnEnv(Owner(Handle.get()))
	{
		OwnEnv->Who.Agent = Who.Agent;
		if (!Who.bKey)
		{ // a session works in the companies it kept, or in the user's own until it chooses; a key in all of the user's
			Core::WorkIn(OwnEnv, Who.Companies, true);
		}
		LimitToRequestTime(OwnEnv);
		RightsAtStart = Core::RightsOverAccess(OwnEnv);
		Asking = OwnEnv; // last: if the above throws, the destructor does not run to take it back
	}

	void LimitToRequestTime(Core::FEnv* Env)
	{
		if (const int Seconds = GRequestSeconds.load(); Seconds > 0)
		{
			Env->Transaction.LimitTime(Seconds * 1000);
		}
	}

	void LimitRequestTime(int Seconds)
	{
		GRequestSeconds = Seconds;
	}

	FRequest::~FRequest()
	{
		Asking = nullptr; // untested: requests are not made inside one another, and nothing asks outside one; it only leaves no pointer behind
	}

	FRecordset FRequest::All(FModelClass* Model) const
	{
		return FRecordset(OwnEnv->Raw(), st_rs{&OwnEnv->Cache(Model)->Abi, nullptr, 0, 0});
	}

	const std::string& FRequest::DisplayName(FModelClass* Model, st_id Id)
	{
		auto [FoundEntry, Fresh] = Names.try_emplace({Model, Id});
		if (Fresh) // untested (always so): it only saves asking for the same name twice
		{
			try
			{
				// The name of a linked record is shown also when the record itself is out of the
				// user's reach (Odoo reads it under sudo too): a link is not left as a bare number.
				FoundEntry->second = std::string(Base::DisplayName(FRecordset(OwnEnv->Raw(), Browse(OwnEnv, OwnEnv->Cache(Model), &Id, 1)).Sudo()));
			}
			catch (const FError&)
			{ // the record is gone: the link is shown without a name
			}
		}
		return FoundEntry->second;
	}

	void FRequest::KnowNames(FModelClass* Model, const std::vector<st_id>& Ids)
	{
		std::vector<st_id> Unknown;
		for (const st_id Id : Ids)
		{
			if (!Names.contains({Model, Id}))
			{
				Unknown.push_back(Id);
			}
		}
		if (Unknown.empty())
		{
			return;
		}
		// One recordset: the first name read loads the names of all of them. Under sudo, as DisplayName.
		const FRecordset Records = FRecordset(OwnEnv->Raw(), Browse(OwnEnv, OwnEnv->Cache(Model), Unknown.data(), static_cast<uint32_t>(Unknown.size()))).Sudo();
		for (uint32_t Index = 0; Index < Records.Num(); ++Index)
		{
			try
			{
				Names[{Model, Unknown[Index]}] = std::string(Base::DisplayName(Records[Index]));
			}
			catch (const FError&)
			{ // untested: a record gone since its group was counted; DisplayName asks for it alone
			}
		}
	}

	std::vector<st_id>& FRequest::NewIds()
	{
		return Lists.emplace_back();
	}

	FDomain& FRequest::NewDomain()
	{
		return Domains.emplace_back();
	}

	const st_domain* FRequest::Keep(const st_domain& Domain)
	{
		return &RawDomains.emplace_back(Domain);
	}

	std::string FRequest::LosingOwnAccess()
	{
		return NSLOCTEXT("Access", "LosesOwnAccess", "After this you can no longer change roles and access yourself: a role of yours forbids it. Save anyway only if someone else can undo it.").ToString();
	}

	void FRequest::KeepChanges()
	{
		// review: the rights are asked again of the access as this transaction changed it; whoever changed none keeps them
		if (OwnEnv->Access.IsWritten() && !bMayLoseOwnAccess && (Core::RightsOverAccess(OwnEnv) & RightsAtStart) != RightsAtStart)
		{
			throw FProblem{409, LosingOwnAccess(), "LosesOwnAccess"};
		}
		try
		{
			OwnEnv->Commit();
		}
		catch (const FError& Exception)
		{
			RefuseRequest(409, Exception.what());
		}
	}

	[[noreturn]] void FRequest::ThrowPendingError()
	{
		OwnEnv->Rethrow();
	}

	FSpoken::FSpoken(const FJson& In)
	{
		static const FJson::json_pointer Lang("/context/lang");
		if (In.contains(Lang) && In.at(Lang).is_string())
		{
			Core::GLang = In.at(Lang).get<std::string>();
		}
	}

	FSpoken::~FSpoken()
	{
		Core::GLang = Before;
	}

	bool IsAdministrator()
	{
		Core::FEnv* const Asking = FRequest::AskingEnv();
		return Asking && !Asking->Who.Agent && Core::HoldsNamed(Asking, {"base.group_system"});
	}

	FModelClass* FindModel(const FRequest& ClientRequest, const std::string& Name)
	{
		const st_name NameId = FindPermanentName(Name);
		FModelClass* Model = NameId ? ClientRequest.Env()->ModelRegistry->Get(NameId) : nullptr;
		if (!Model || !Core::KnowsModel(ClientRequest.Env(), Model))
		{ // a model the user is allowed nothing on is answered as one that does not exist
			RefuseRequest(404, "there is no model '" + NameForMessage(Name) + "'");
		}
		return Model;
	}

	bool IsVisibleToUser(const FModelClass* Model, const Core::FField& Field)
	{
		return Core::FieldShown(FRequest::AskingEnv(), Model, Field);
	}

	const Core::FField& FieldOf(const FModelClass* Model, std::string_view Name)
	{
		const Core::FField* const Field = Model->FieldNamed(FindPermanentName(Name));
		if (!Field || !IsVisibleToUser(Model, *Field))
		{ // every name a request gives comes through here: a secret field (a password, a key, a
			// token's hash) and one kept for other roles are answered as a field that does not exist
			RefuseRequest(400, Core::NoSuchField(Model, NameForMessage(Name)));
		}
		return *Field;
	}

	FModelClass* TargetOf(const FRequest& ClientRequest, const Core::FField& Field)
	{
		return Field.LinkedModel ? Field.LinkedModel : (Field.Comodel ? ClientRequest.Env()->ModelRegistry->Get(Field.Comodel) : nullptr);
	}

} // namespace Strata::Server
