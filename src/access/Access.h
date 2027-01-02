// Who may do what: the rights a user's roles give, the record rules, the companies worked in, and the checks everything else asks.
#pragma once

#include "access/AccessPlan.h" // IWYU pragma: export
#include "records/Environment.h"

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	struct FCache;
	struct FEnv;
	struct FField;
	struct FModelClass;

	// The checks roles, access rows and record rules go through when they are saved (src/access/AccessMethods.cpp).
	void DefineAccessMethods(FAppDef& App);
	// Whether the environment's user holds the role `Xmlid`, directly or through roles it is built on
	// (Odoo's has_group). Read under sudo. False for no such role, and for no user (uid 0).
	bool HasGroup(FEnv* Env, std::string_view Xmlid);
	// Whether holding the role `Role` can only give its holder more: neither it nor a role it is
	// built on forbids or removes anything, in an access row or a rule, or is a role for sharing.
	// `SystemEnv` reads as the system.
	bool RoleOnlyAdds(const Strata::FEnv& SystemEnv, st_id Role);
	// The sentence of the record rule with this ir.rule id, in the language of the request (GLang):
	// the text kept under the key the app declared it with ("Namespace,Key"), else the sentence as
	// written. A rule no installed app declares is given by its stored name.
	std::string RuleSentence(FEnv* Env, st_id Rule);
	// Throws unless the environment may do `Perm` (one st_perm) to records of `Model`, as the roles its
	// user holds say (Odoo's check_access_rights, with Strata's remove and forbid; see src/access/Access.cpp).
	// Passes at once while checks are skipped (sudo, the system).
	void RequireRight(FEnv* Env, const FModelClass* Model, uint32_t Perm);
	// The rows that let somebody in as their user (a login, an API key, a link to choose a password, a passkey, an AI agent
	// and what it may touch): made and changed by the login code alone, sudo and the system included (ROADMAP 351), since
	// one written by hand with a token of the writer's choosing lets the writer in. Ending one is not refused.
	bool IsKeyToLogIn(const FModelClass* Model);
	// While one lives on this thread, code of the host itself does what is refused to everything else, sudo and the system
	// included. `FWhat` only tells one kind of it from another.
	template <typename FWhat>
	class THostAlone
	{
	public:
		THostAlone() noexcept
		{
			++Living();
		}
		~THostAlone()
		{
			--Living();
		}
		THostAlone(const THostAlone&) = delete;
		THostAlone& operator=(const THostAlone&) = delete;
		THostAlone(THostAlone&&) = delete;
		THostAlone& operator=(THostAlone&&) = delete;
		static bool IsOn() noexcept
		{
			return Living() > 0;
		}

	private:
		static int& Living() noexcept
		{
			thread_local int Count = 0;
			return Count;
		}
	};
	// The login code makes or changes such rows (login/AuthParts.h: MakeKeyRow, ChangeKeyRows); RequireRight refuses it to
	// everything else.
	using FMakingKeysToLogIn = THostAlone<struct FKeysToLogIn>;
	// What the host keeps about the database itself: the rows of ir.config_parameter whose key begins with "database." (which
	// files are its own, src/records/FilePlace.h) or "strata." (which of its apps are off or run in spite of a mismatch,
	// src/mounting/StoredApps.cpp). Written over, a database would take other files for its own, or find none of them, or run
	// an app its operator never accepted: so they are the host's alone, whoever asks and whichever way, and no user finds them. The host says that it is
	// the one with an FKeepingHostSettings.
	using FKeepingHostSettings = THostAlone<struct FHostSettings>;
	// Throws when a value given to this field of a record is the key of such a row.
	void RequireNoHostSetting(const FModelClass* Model, const FField& Field, const FVal& Value);
	// Throws when one of these records is such a row, which is about to be written or deleted.
	void RequireNoHostSettings(FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids);
	// The condition that leaves such rows out of what a user finds; none for another model, and none under sudo.
	std::vector<FStoreTerm> NoHostSettings(const FEnv* Env, const FModelClass* Model);
	// Whether a record rule narrows `Perm` on the model for the environment's user. False under sudo.
	bool HasRecordRules(FEnv* Env, const FModelClass* Model, uint32_t Perm);
	bool RulesMayHideRecords(FEnv* Env, const FModelClass* LinkedModel);
	// The one gate to a model's records: the conditions, all to hold, that a record meets when whoever asks may do `Perm` to
	// it. The record rules of their roles (none under sudo), and for everybody that it is not on its way out. Every search,
	// count, total, link, read and check puts these on what it asks of storage; whether the model may be asked at all is
	// RequireRight()'s. What comes to decide who may reach a record is added here, and nowhere else.
	std::vector<FStoreTerm> ReachTerms(FEnv* Env, FModelClass* Model, uint32_t Perm);
	// Records on their way out (src/access/RecordsOnTheirWayOut.cpp): a delete of very many records marks them, and until
	// the job that removes them in steps has come to one it is gone for everybody, the system too. The conditions that
	// leave them out of a search on the model. Empty while no such delete is under way, which a lookup in memory tells,
	// and for the job itself (FEnv::bRemovesInSteps).
	std::vector<FStoreTerm> NotOnTheirWayOut(FEnv* Env, const FModelClass* Model);
	// Takes out of `Ids` the records of the model that are on their way out. Asks storage only while there are any.
	void DropOnTheirWayOut(FEnv* Env, const FModelClass* Model, std::vector<st_id>& Ids);
	// The condition on a record that this link of its own points at one on its way out; none while there is no such record.
	std::vector<FStoreTerm> LinksToOneOnItsWayOut(FEnv* Env, const FField& Link);
	// Which apps are told of changes on the model by its name (ir.follow; src/access/FollowedNames.cpp); null: none, which a
	// lookup in memory tells. It holds until the list is asked for again.
	const FNamedFollowers* FollowersOf(FEnv* Env, const FModelClass* Model);
	// The company the user works for now: the context's, which must be one of theirs (else an
	// FAccessError), or the first of those they are working in, or their own.
	st_id UserCompany(FEnv* Env, const FAccessPlan& Plan);
	// Says which of their companies the environment's user is working in (Odoo's
	// allowed_company_ids), the current one first: what UserCompanies stands for in the record
	// rules, and where new records start. None: all of theirs. A company that is not theirs is
	// an FAccessError, unless the list is a choice `bKept` from before (a session's): then what is
	// no longer theirs is dropped, and with nothing left the user works in their own company alone.
	void WorkIn(FEnv* Env, const std::vector<st_id>& Companies, bool bKept = false);
	// The companies the user is working in: what WorkIn said, or else all of theirs.
	std::vector<st_id> WorkingIn(FEnv* Env);
	// Odoo's check_company, for records that can have several companies: each of `Records` may
	// link, through its fields marked CheckCompany, only to records that every one of its companies
	// shares. A model's companies are its company_ids or its one company_id (none: every
	// company's, and then what it links to must be every company's too). `Slots` are the fields
	// written, or null for a new record. Throws an FError naming the field and the record.
	void CheckCompanies(FEnv* Env, const FCache* Cache, st_rs Records, const std::vector<uint32_t>* Slots);
	// Throws an FAccessError unless the user may do `Perm` to every one of these records by the
	// record rules: one query. A record that is missing and one that is out of reach read the same.
	void RequireRows(FEnv* Env, FModelClass* Model, uint32_t Perm, const std::vector<st_id>& Ids);
	// Whether the roles let the user do `Perm` to the model's records of some companies and not of others.
	bool HasCompanyRights(FEnv* Env, const FModelClass* Model, uint32_t Perm);
	// Throws an FAccessError unless they let the user do it in the companies these records belong to now.
	void RequireCompanyRights(FEnv* Env, FModelClass* Model, uint32_t Perm, const std::vector<st_id>& Ids);
	// The check at the server's edge, before records are sent: the user must be allowed to read
	// every one of them, whatever loaded them into the cache (code under sudo may have, and
	// what sudo loaded can be read again by the same request). Throws an FAccessError.
	void RequireReadable(FEnv* Env, FCache* Cache, const st_rs& Records);
	// Whether the environment's user holds one of these roles (ids of res.groups), directly or
	// through roles built on them. True under sudo.
	bool HoldsAny(FEnv* Env, const std::vector<st_id>& Roles);
	// Whether the environment's user may do `Perm` (one st_perm, or several: any of them) to records
	// of the model, by their roles alone; the record rules are not asked. True under sudo.
	bool IsOperationAllowed(FEnv* Env, const FModelClass* Model, uint32_t Perm);
	// Which of the rights over access the user holds: to change roles (1) and the access rows (2). A save that takes one of
	// them from the user who makes it is asked about first (FRequest::KeepChanges). Both under sudo.
	uint8_t RightsOverAccess(FEnv* Env);
	// Whether the user's roles pass a list of roles named by external id, as Odoo's groups= reads
	// it: they hold one of those named plainly ("sale.group_sale_manager") and none of those named
	// with "!" before them; a list of "!" names only passes everyone who holds none of them. A
	// name no installed app has is held by nobody. True under sudo.
	bool HoldsNamed(FEnv* Env, const std::vector<std::string>& Roles);
	// Whether such a list keeps out ("!sale.group_x") the holders of a role no installed app has: it then keeps out nobody,
	// though whoever wrote it meant somebody. False under sudo.
	bool KeepsOutUnknown(FEnv* Env, const std::vector<std::string>& Roles);
	// Whether the model is there at all for the environment's user: they are allowed at least one
	// of read, write, create and unlink on it. Whoever is allowed none is answered as for a model
	// that does not exist. True under sudo.
	bool KnowsModel(FEnv* Env, const FModelClass* Model);
	// Whether the records a field links to may be read by the environment's user, by their roles alone. True under sudo.
	// Not to be asked of an abstract model's field, which has no linked model.
	bool MayReadLinked(FEnv* Env, const FField& Field);
	// Whether the field is there for the environment's user. Not when it is secret (a password, a
	// key, a token's hash: there for nobody outside), and not when it is kept for roles the user
	// holds none of (FField::Groups). True under sudo: code reads and writes every field.
	bool FieldShown(FEnv* Env, const FModelClass* Model, const FField& Field);
	// The values a choice may take, each with its label in the language of the request, as whoever asks may know them: of models
	// to choose from, those they may not read are not named.
	[[nodiscard]] std::vector<std::pair<std::string, std::string>> ChoicesShown(FEnv* Env, const FModelClass* Model, const FField& Field);
	// The same for whoever works through `Raw`, a record set's own environment, sudo or not: not what the last call into the
	// host left on the environment behind it, which a user's records met inside the system's work would take (414).
	bool FieldShownThrough(st_env* Raw, const FModelClass* Model, const FField& Field);
	// The parts of a model's own order whose field the user sees; `bAllShown` is cleared when one is left out (S3).
	std::string OrderShownTo(FEnv* Env, const FModelClass* Model, bool& bAllShown);
	// Throws when a checked user searches, sorts, groups or totals by a field that is not there
	// for them (FieldShown): the answer would tell what it holds, a guess at a time. The error is
	// the one an unknown field gets.
	// `Tail` is what the message for an unknown field ends with at that place, if anything.
	void RequireShown(FEnv* Env, const FModelClass* Model, const FField& Field, const char* Tail = "");
	// What a user is told about records the rules keep from them, and about ones that do not exist.
	std::string OutOfReach(const FModelClass* Model, uint32_t Perm, const std::vector<st_id>& Ids);
	// Throws unless the environment is the system's: the system user (id 1) and everything that is
	// part of it (its contact, the roles it holds) are changed by the system only.
	void RequireSystemForRoot(const st_env* Env);
	// The same for the public user (base.user_public), as whom whoever is not logged in works: it, the roles it holds and
	// what they are built on are changed by the system only, as a role given to it is given to every stranger.
	void RequireSystemForPublic(const st_env* Env);
	// Refuses, outside the system's own work, to leave the database with nobody who could put
	// things right again: no active user who holds the Settings role, itself or through a role
	// built on it (the owner, 2026-12-12: nobody should lock everyone out by accident). Called
	// after a change of users or roles that could have done so.
	void RequireAdministrator(const Strata::FEnv& Env);
	// These companies and every company above them: a branch works with what its parent shares.
	std::vector<st_id> WithParents(FEnv* Env, const std::vector<st_id>& Companies);
} // namespace Strata::Core
