// The companies a user is working in: which they chose, the one the work is done for, and that a record links only to
// what its companies share.
#include "access/Access.h"
#include "access/AccessParts.h"
#include "settings/Settings.h"
#include "basics/Texts.h"

#include <Strata/BaseModels.h>

#include <algorithm>

namespace Strata::Core
{
	namespace
	{
		// What is said of a company that is not the user's, whether or not there is such a company.
		std::string NotYourCompanyMessage(st_id Company)
		{
			return "company " + std::to_string(Company) + " is not one of the companies you work in";
		}

		// With multi-company switched off everyone works in the company they start in, whatever
		// else is theirs: the other companies are not there (the owner, 2026-12-11). The public user apart: it is in every
		// company (res.company's create), so that each company's published pages are for everyone.
		// review: fable: the public user reads in every company; what it may read at all is its role's public rules alone.
		bool OneCompany(FEnv* Env, const FAccessPlan& Plan)
		{
			return !Env->bAsSystem && !Plan.bPublic && Plan.Company != 0 && SwitchFor(Env, "base.group_multi_company") == std::optional<bool>(false); // untested (without "!Env->bAsSystem"; without "Plan.Company != 0"): nobody asks it under sudo, and who has no company may work in none either way
		}

		// Whether the user may work in a company: in one of theirs, and with several companies switched off (`bOne`) only in
		// their own, however the company is named: in the list of a request or as its company (the owner, 2026-12-15).
		bool MayWorkInNow(const FAccessPlan& Plan, bool bOne, st_id Id)
		{
			return bOne ? Id == Plan.Company : Plan.MayWorkIn(Id);
		}
	} // namespace

	st_id UserCompany(FEnv* Env, const FAccessPlan& Plan)
	{
		const std::optional<st_id> Given = CompanyGiven(Env);
		if (!Given)
		{
			return Env->Access.Companies().empty() ? Plan.Company : Env->Access.Companies().front();
		}
		if (*Given && !MayWorkInNow(Plan, OneCompany(Env, Plan), *Given))
		{
			throw FAccessError(NotYourCompanyMessage(*Given));
		}
		return *Given;
	}

	std::optional<st_id> CompanyGiven(FEnv* Env)
	{
		static const st_name Key = MakePermanentName("company_id");
		const FVal* const Set = Env->ContextValue(Key);
		if (!Set)
		{
			return std::nullopt;
		}
		const bool bNone = Set->Type == ST_NULL || (Set->Type == ST_BOOL && !Set->IntValue); // "no company", as nothing and false say it
		if (!bNone && Set->Type != ST_INT && Set->Type != ST_REF)
		{                                                                                      // 2.0 or true was taken for a company's number further on, without it having been asked here whether it is the user's
			throw FAccessError("company_id in the context has to be the number of a company"); // an access error: any other is taken for "none given"
		}
		return bNone ? 0 : Set->IntValue;
	}

	void WorkIn(FEnv* Env, const std::vector<st_id>& Companies, bool bKept)
	{
		const std::shared_ptr<const FAccessPlan> HeldPlan = PlanOf(Env); // held: a later lookup may replace the one kept
		const FAccessPlan& Plan = *HeldPlan;
		const bool bOne = OneCompany(Env, Plan);
		std::vector<st_id> Chosen;
		for (const st_id Id : Companies)
		{
			if (!MayWorkInNow(Plan, bOne, Id))
			{
				if (!bKept)
				{
					throw FAccessError(NotYourCompanyMessage(Id));
				}
			}
			else if (std::find(Chosen.begin(), Chosen.end(), Id) == Chosen.end())
			{
				Chosen.push_back(Id);
			}
		}
		if (bKept && Chosen.empty() && Plan.Company)
		{
			Chosen.push_back(Plan.Company);
		}
		Env->Access.SetCompanies(std::move(Chosen));
	}

	std::vector<st_id> WorkingIn(FEnv* Env)
	{
		return WorkingIn(Env, *PlanOf(Env));
	}

	std::vector<st_id> WorkingIn(FEnv* Env, const FAccessPlan& Plan)
	{
		return !Env->Access.Companies().empty() ? Env->Access.Companies() : OneCompany(Env, Plan) ? std::vector<st_id>{Plan.Company}
		                                                                                          : Plan.Companies;
	}

	const FField* CompanyField(const FModelClass* Model)
	{
		for (const char* Name : {"company_ids", "company_id"})
		{
			const st_name Known = FindPermanentName(Name);
			const int Slot = Known ? Model->Find(Known) : -1;
			if (Slot >= 0 && Model->Fields[static_cast<size_t>(Slot)].LinkedModel && Model->Fields[static_cast<size_t>(Slot)].LinkedModel->NameText == "res.company")
			{
				return &Model->Fields[static_cast<size_t>(Slot)];
			}
		}
		return nullptr;
	}

	namespace
	{
		// Throws unless what a record of `Model` links to in this field is shared with all of the companies `Mine`. The
		// other record's companies are not named: the user may know nothing of them.
		void RequireShared(FEnv* Env, const FModelClass* Model, const FRecordset& Record, const std::vector<st_id>& Mine, const FField& Field)
		{
			const FField* Theirs = CompanyField(Field.LinkedModel);
			const FRecordset Linked = Theirs ? Record.Related(NameToText(Field.Name)) : FRecordset();
			for (uint32_t At = 0; Theirs && At < Linked.Num(); ++At)
			{
				const std::vector<st_id> Shared = Linked[At].Related(NameToText(Theirs->Name)).Ids();
				const bool bEveryOne = !Mine.empty() && std::all_of(Mine.begin(), Mine.end(), [&](st_id Company) { // what a company shares, its branches have too
					const std::vector<st_id> Upwards = WithParents(Env, {Company});
					return std::find_first_of(Shared.begin(), Shared.end(), Upwards.begin(), Upwards.end()) != Shared.end();
				});
				if (!Shared.empty() && !bEveryOne)
				{
					throw FError(FLocText::Format(NSLOCTEXT("Access", "NotShared", "{0}: '{1}' is not shared with every company this record belongs to"), DeclaredText(Model, "field." + NameToText(Field.Name), Field.Label), std::string(Base::DisplayName(Linked[At]))));
				}
			}
		}
	} // namespace

	void CheckCompanies(FEnv* Env, FCache* Cache, st_rs Records, const std::vector<uint32_t>* Slots)
	{
		const FModelClass* Model = Cache->ModelClass;
		std::vector<const FField*> Marked;
		for (const FField& Field : Model->Fields)
		{
			if (Field.bCheckCompany && Field.LinkedModel)
			{
				Marked.push_back(&Field);
			}
		}
		const FField* Own = Marked.empty() || Env->bDraft ? nullptr : CompanyField(Model); // a form being filled in is checked when it is saved
		const auto bWritten = [&](const FField* Field)
		{ return !Slots || std::find(Slots->begin(), Slots->end(), Field->Slot) != Slots->end(); };
		if (!Own || (!bWritten(Own) && std::none_of(Marked.begin(), Marked.end(), bWritten)))
		{
			return; // no link is held to companies here, or none of what was written bears on it
		}
		// speed: one look at each linked record's companies per record saved; they are in the
		// cache after the first, but a batch of new records could ask for them in one go.
		for (uint32_t Index = 0; Index < Records.n; ++Index)
		{
			// Read as the system: the question is what the records are, not what the user may see of them.
			const FRecordset Record(&Env->SudoAbi, st_rs{Records.cache, Records.rows + Index, 1, 0});
			const std::vector<st_id> Mine = Record.Related(NameToText(Own->Name)).Ids();
			for (const FField* Field : Marked)
			{
				RequireShared(Env, Model, Record, Mine, *Field);
			}
		}
	}
} // namespace Strata::Core
