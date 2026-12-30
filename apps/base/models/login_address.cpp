// Where the links to choose a password and the notices go, and whose word counts for it (problem 482): the e-mail address of the user's
// contact, once somebody who manages users stood by it with their own password. Whichever way the address changes (the
// contact written, the user tied to another contact), it is decided here and nowhere else.
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "models/Definitions.h"
#include "records/Environment.h"

#include "access/Access.h"
#include "base/BaseParts.h"
#include "login/AuthParts.h"
#include <base/models/res_users.h>

#include <cstdint>
#include <map>
#include <string>

namespace Strata::Core
{
	namespace
	{
		// Whether whoever works here manages users (Access Rights), or is the system at its own work. Code that works under
		// sudo for somebody else is not.
		bool ManagesUsers(const st_env* Raw)
		{
			return Owner(Raw)->Who.bSystem || HasGroup(Owner(Raw), "base.group_erp_manager");
		}

		// review: the owner decides (problem 482; the safe default until then, and all of it stands here). Which address
		// counts at once: one the system writes at its own work, and the first a user is given by who manages users. Any
		// other waits until who manages users confirms it with their own password (Auth::ConfirmAddress), whoever wrote it.
		// So nobody who got hold of a user manager's login or key changes where a user's links go. It does give a first address
		// without a password: to a user who has none, or to one it makes, roles included. And whoever may change the settings
		// chooses the mail server that carries the links, and so could read them there (problem 769, the owner decides).
		bool CountsAtOnce(const st_env* Raw, bool bFirst)
		{
			return Owner(Raw)->Who.bSystem || (bFirst && ManagesUsers(Raw));
		}

		// The links to choose a password that went to an address open nothing any more. One that was handed over went to none,
		// so no address that counts later ends it.
		void EndSentLinks(const FRecordset& User)
		{
			Base::Unlink(Base::Search(User.Env().Sudo()["res.users.password_link"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(User.Id())}, {.Field = "email", .OperatorCode = ST_NE, .Value = FValue()}}));
		}

		// Whose word an address is, kept on the user: `Until` is where the links go while it waits.
		void KeepWaiting(const FRecordset& User, bool bWaits, const std::string& Until)
		{
			Base::Write(User.Sudo(), User.Env().Vals({{"email_awaits_confirmation", bWaits}, {"email_until_confirmed", !bWaits || Until.empty() ? FValue() : FValue(Until)}}));
		}

		// From now on the links go to the address of the user's contact. Those made before went to `Former` and open
		// nothing, and whoever reads that mailbox is told that another address counts.
		void LettersGoToContact(const FRecordset& User, const std::string& Former, st_id By)
		{
			KeepWaiting(User, false, {});
			EndSentLinks(User);
			Auth::Note(User.Env().Sudo(), User.Id(), "email_confirmed", By);
			if (!Former.empty())
			{
				Strata::Cast<FResUsers>(User.Sudo()).SendAddressChanged(Former);
			}
		}

		// res.users' _confirm_email. The caller keeps the user, which whoever writes the address waits for (FAddressChange):
		// what is read here stays as it is until the confirmation is stored.
		bool ConfirmAddress(const FRecordset& User, std::string_view Shown, st_id By)
		{
			if (User.Get("email").AsStr() != Shown)
			{
				return false;
			}
			if (User.Get("email_awaits_confirmation").AsBool())
			{
				LettersGoToContact(User, FResUsers::EmailInUse(User), By);
			}
			return true;
		}
	} // namespace

	FRecordset UsersWithContact(const FRecordset& Partners)
	{
		return Base::Search(Partners.Env().Sudo()["res.users"], FDomain{{.Field = "partner_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Partners)}}.WithArchived());
	}

	void RequireManager(const FRecordset& Refused)
	{
		if (!IsSuperuser(Refused.RawEnv()) && !ManagesUsers(Refused.RawEnv()))
		{
			throw FAccessError(OutOfReach(ClassOf(Refused), ST_PERM_WRITE, Refused.Ids()));
		}
	}

	FAddressChange::FAddressChange(const FRecordset& InUsers, const FRecordset& NewContact)
		: Users(InUsers)
	{
		// The contacts first, then the users: an address, and whether it counts, are decided together, whoever else is at
		// either. A contact a user is tied to now is kept too, so that who writes its address meanwhile finds the user there.
		(Users.Mapped("partner_id") | NewContact).LockForChange();
		Users.LockForChange();
		for (uint32_t Index = 0; Index < Users.Num(); ++Index)
		{
			const FRecordset User = Users[Index];
			Were[User.Id()] = {.Shown = std::string(User.Get("email").AsStr()), .LinksTo = FResUsers::EmailInUse(User)};
		}
	}

	void FAddressChange::Settle(const st_env* Writer) const
	{
		const st_id By = Owner(Writer)->Who.Uid;
		for (uint32_t Index = 0; Index < Users.Num(); ++Index)
		{
			const FRecordset User = Users[Index];
			const FWas& Was = Were.at(User.Id());
			const bool bBack = Was.LinksTo == std::string(User.Get("email").AsStr()); // the address the links go to anyway
			if (!bBack && CountsAtOnce(Writer, Was.Shown.empty() && Was.LinksTo.empty()))
			{
				LettersGoToContact(User, Was.LinksTo, By);
				continue;
			}
			KeepWaiting(User, !bBack, Was.LinksTo);
			Auth::Note(User.Env().Sudo(), User.Id(), "email_changed", By);
		}
	}

	FRecordset KeepUsersContacts(const FRecordset& Users, st_id Contact)
	{
		const FRecordset Moved = Users.Sudo().Filtered([Contact](const FRecordset& User)
		{ return User.Related("partner_id").Id() != Contact; });
		if (!Moved.IsEmpty())
		{
			RequireManager(Users.Browse(Moved.Ids()));
		}
		return Moved;
	}

	void EndLinksOf(const FRecordset& Users)
	{
		Base::Unlink(Base::Search(Users.Env().Sudo()["res.users.password_link"], FDomain{{.Field = "user_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Users)}}));
	}

	void DefineLoginAddress(FAppDef& App)
	{
		FModelBuilder(ModelDefOf(App, "res.users")).Method(Base::ConfirmEmail, [](TCall<bool(std::string_view, int64_t)>& Self, std::string_view Shown, int64_t By)
		{ return ConfirmAddress(Self, Shown, By); });
	}
} // namespace Strata::Core
