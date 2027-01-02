// The list of what apps are told of (ir_follow.h). It is told of in src/records/NamedChanges.cpp.
#include <base/models/ir_follow.h>

#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "basics/Text.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Environment.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace Strata
{

	namespace
	{
		// The lines of one follower, as the system: only an app's own code asks for them.
		FRecordset LinesOf(const FRecordset& Follower)
		{
			return Base::Search(Follower.Env().Sudo()["ir.follow"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = std::string(Core::ClassOf(Follower)->NameText)}});
		}

		void RequireFollowable(const Core::FModelClass& Model, std::string_view FieldNames)
		{
			if (Model.bAbstract)
			{
				throw FError("'" + Model.NameText + "' keeps no records: there is nothing to follow");
			}
			for (const std::string& Name : Core::Split(FieldNames, ','))
			{
				const Core::FField* const Field = Name == "*" ? nullptr : Model.FieldNamed(Core::FindPermanentName(Name));
				if (Name != "*" && (Field == nullptr || !Field->MayBeFollowed()))
				{
					throw FError("the field '" + Name + "' of '" + Model.NameText + "' cannot be followed: " + (Field == nullptr ? "there is none" : "it is not one value kept with the record"));
				}
			}
		}
	} // namespace

	void FIrFollower::ToldOfFollowed_Implementation(std::string_view /*What*/, FRecordset /*Records*/, bool /*bFromOutside*/) noexcept(false)
	{
	}

	void FIrFollower::Follow_Implementation(std::string_view Followed, std::string_view FieldNames, bool bMade, bool bDeleted)
	{
		RequireFollowable(RequirePointed(Core::ClassOf(Env()[Followed])), FieldNames);
		const FEnv System = Env().Sudo();
		const FVals Line = System.Vals({{"model", Core::ClassOf(*this)->NameText}, {"res_model", std::string(Followed)}, {"field_names", std::string(FieldNames)}, {"made", bMade}, {"deleted", bDeleted}});
		for (const FRecordset&& Known : LinesOf(*this))
		{
			if (Known.Get("res_model").AsStr() != Followed)
			{
				continue;
			}
			if (Known.Get("field_names").AsStr() != FieldNames || Known.Get("made").AsBool() != bMade || Known.Get("deleted").AsBool() != bDeleted)
			{ // one that says so already is left alone: every server would read the list again
				Base::Write(Known, Line);
			}
			return;
		}
		Base::Create(System["ir.follow"], Line);
	}

	void FIrFollower::FollowOnly_Implementation(std::string_view Models)
	{
		const std::vector<std::string> Kept = Core::Split(Models, ',');
		for (const FRecordset&& Known : LinesOf(*this))
		{
			if (std::ranges::find(Kept, Known.Get("res_model").AsStr()) == Kept.end())
			{
				Base::Unlink(Known);
			}
		}
	}

} // namespace Strata
