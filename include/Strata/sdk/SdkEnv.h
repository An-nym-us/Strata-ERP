// Strata/SdkEnv.h
//
// Values to write, domains, and the environment (part of Strata/Sdk.h).
#pragma once

#include "SdkRecords.h"

#include <memory>
#include <string>
#include <vector>

namespace Strata
{

	// ---- vals, domains, environment --------------------------------------------

	class FVals
	{
		st_vals* Ptr = nullptr;

	public:
		FVals() = default;
		explicit FVals(st_vals* Vals)
			: Ptr(Vals)
		{
		}
		FVals& Set(std::string_view Field, const FValue& Value)
		{
			GApi->vals_set(Ptr, Detail::MakePermanentName(Field), Value.Raw);
			return *this;
		}
		template <class T>
		FVals& Set(const TField<T>& Field, std::type_identity_t<T> Value)
		{
			GApi->vals_set(Ptr, Field.Name, FValue(Value).Raw);
			return *this;
		}
		bool Has(std::string_view Field) const
		{
			st_value Value{};
			return GApi->vals_get(Ptr, Detail::MakePermanentName(Field), &Value) != 0;
		}
		FValue Get(std::string_view Field) const
		{
			st_value Value{};
			GApi->vals_get(Ptr, Detail::MakePermanentName(Field), &Value);
			return FValue(Value);
		}
		uint32_t Num() const
		{
			return GApi->vals_count(Ptr);
		}
		st_vals* Raw() const
		{
			return Ptr;
		}
	};

	struct FTerm
	{
		std::string_view Field;
		st_op OperatorCode;
		FValue Value;
	};

	// What to search for, in what order, and which slice of the result to return.
	//
	//   FDomain{{"state", ST_EQ, "sale"}, {"amount", ST_GT, 100.0}}   both must hold
	//   FDomain::Any({A, B})   or   A || B                             either holds
	//   FDomain::Not(A)        or   !A                                 does not hold
	//   Domain.OrderBy("name desc, id").Offset(40).Limit(20)           the third page of twenty
	class FDomain
	{
		std::vector<st_term> Terms; // "and", "or" and "not" stand before what they apply to, as in Odoo
		std::vector<st_order> Orders;
		uint32_t MaxRows = 0;
		uint32_t Skip = 0;
		// What the conditions' texts and lists of ids view: copies of the domain's own, shared with its copies. A domain kept
		// in a variable never views a value that went at the end of the line that made it (problem 323).
		std::vector<std::shared_ptr<const void>> Held;

		// The value with what it views copied into the domain.
		st_value Kept(const st_value& Value)
		{
			st_value Out = Value;
			if ((Value.type == ST_STR || Value.type == ST_BYTES) && Value.len)
			{
				auto Text = std::make_shared<const std::string>(Value.u.s, Value.len);
				Out.u.s = Text->data();
				Held.push_back(std::move(Text));
			}
			else if (Value.type == ST_IDS && Value.len)
			{
				auto Ids = std::make_shared<const std::vector<st_id>>(Value.u.ids, Value.u.ids + Value.len);
				Out.u.ids = Ids->data();
				Held.push_back(std::move(Ids));
			}
			return Out;
		}

		// Whether the operator applies to the one condition after it: "not", "any" and "not any".
		static bool AppliesToNext(uint32_t OperatorCode)
		{
			return OperatorCode == ST_NOT || OperatorCode == ST_ANY || OperatorCode == ST_NOT_ANY;
		}
		// How many complete conditions stand side by side.
		uint32_t Roots() const
		{
			uint32_t Count = 0;
			int64_t Open = 0;
			for (const st_term& Term : Terms)
			{
				if (Open == 0)
				{
					++Count;
					Open = 1;
				}
				Open += (Term.op == ST_AND || Term.op == ST_OR) ? 1 : (AppliesToNext(Term.op) ? 0 : -1);
			}
			return Count;
		}
		// Adds everything `Part` asks for as one condition.
		void AppendWhole(const FDomain& Part)
		{
			const uint32_t Count = Part.Roots();
			if (Count == 0)
			{
				Operator(ST_TRUE);
				return;
			}
			for (uint32_t Index = 1; Index < Count; ++Index)
			{
				Operator(ST_AND);
			}
			Terms.insert(Terms.end(), Part.Terms.begin(), Part.Terms.end());
			Held.insert(Held.end(), Part.Held.begin(), Part.Held.end());
		}
		static FDomain Linking(std::string_view Path, st_op OperatorCode, const FDomain& Linked)
		{
			FDomain Out;
			return Out.WhereLinkedNamed(Detail::MakePermanentName(Path), OperatorCode == ST_NOT_ANY, Linked);
		}
		static FDomain Join(st_op OperatorCode, std::initializer_list<FDomain> Parts)
		{
			FDomain Joined;
			for (size_t Index = 1; Index < Parts.size(); ++Index)
			{
				Joined.Operator(OperatorCode);
			}
			for (const FDomain& Part : Parts)
			{
				Joined.AppendWhole(Part);
			}
			return Joined;
		}

	public:
		FDomain() = default;
		FDomain(std::initializer_list<FTerm> InTerms)
		{
			for (const FTerm& Term : InTerms)
			{
				Where(Term.Field, Term.OperatorCode, Term.Value);
			}
		}
		FDomain& Where(std::string_view Field, st_op OperatorCode, const FValue& Value)
		{
			return WhereNamed(Detail::MakePermanentName(Field), OperatorCode, Value);
		}
		// The same, for a field whose name the host has already looked up.
		FDomain& WhereNamed(st_name Field, st_op OperatorCode, const FValue& Value)
		{
			Terms.push_back(st_term{Field, static_cast<uint32_t>(OperatorCode), Kept(Value.Raw)});
			return *this;
		}
		// One more condition, as SomeLinked or (with `bNone`) NoLinked make it, for a path whose name the host has already looked up.
		FDomain& WhereLinkedNamed(st_name Path, bool bNone, const FDomain& Linked)
		{
			Terms.push_back(st_term{Path, static_cast<uint32_t>(bNone ? ST_NOT_ANY : ST_ANY), FValue().Raw});
			AppendWhole(Linked);
			return *this;
		}
		// The value every record has to have in `Field`: that of a condition "field = value" these
		// conditions hold as a whole ("project_id", in the conditions of one project's board). Null without one.
		FValue Fixed(std::string_view Field) const
		{
			const st_name Name = Detail::MakePermanentName(Field);
			int Open = 0; // how many conditions still belong to an operator
			for (const st_term& Term : Terms)
			{
				if (Term.op == ST_AND && Open == 0)
				{
					continue; // both its sides must hold
				}
				const bool bJoins = Term.op == ST_AND || Term.op == ST_OR;
				if (Open == 0 && Term.op == ST_EQ && Term.field == Name)
				{
					return FValue(Term.value);
				}
				Open += bJoins ? (Open == 0 ? 2 : 1) : AppliesToNext(Term.op) ? (Open == 0 ? 1 : 0)
				                                                              : (Open == 0 ? 0 : -1);
			}
			return FValue();
		}
		// For writing conditions the way Odoo does: ST_OR and ST_AND apply to the next
		// two conditions, ST_NOT to the next one. Any() and Not() are easier to read.
		FDomain& Operator(st_op OperatorCode)
		{
			Terms.push_back(st_term{0, static_cast<uint32_t>(OperatorCode), FValue().Raw});
			return *this;
		}
		// Records that meet every one of `Parts`.
		static FDomain All(std::initializer_list<FDomain> Parts)
		{
			return Join(ST_AND, Parts);
		}
		// Records that meet at least one of `Parts`.
		static FDomain Any(std::initializer_list<FDomain> Parts)
		{
			return Parts.size() == 0 ? Not(FDomain()) : Join(ST_OR, Parts);
		}
		// Records of which some record `Path` leads to meets `Linked`, as Odoo's "any": orders with a line over 100 are
		// FDomain::SomeLinked("order_line", {{"price_subtotal", ST_GT, 100.0}}). Records it leads to that the user may not read
		// do not count.
		static FDomain SomeLinked(std::string_view Path, const FDomain& Linked)
		{
			return Linking(Path, ST_ANY, Linked);
		}
		// Records of which no record `Path` leads to meets `Linked`, as Odoo's "not any"; one that leads nowhere is among them.
		static FDomain NoLinked(std::string_view Path, const FDomain& Linked)
		{
			return Linking(Path, ST_NOT_ANY, Linked);
		}
		// Records that do not meet `Part`.
		static FDomain Not(const FDomain& Part)
		{
			FDomain Negated;
			Negated.Operator(ST_NOT);
			Negated.AppendWhole(Part);
			return Negated;
		}
		// Records whose field has one of these values: FDomain::In("state", {"draft", "sent"}).
		// (For ids, {"partner_id", ST_IN, FValue::Ids(...)} does the same in one comparison.)
		static FDomain In(std::string_view Field, std::initializer_list<FValue> Values)
		{
			if (Values.size() == 0)
			{
				return Not(FDomain()); // nothing is in an empty list
			}
			FDomain Out;
			for (size_t Index = 1; Index < Values.size(); ++Index)
			{
				Out.Operator(ST_OR);
			}
			for (const FValue& Value : Values)
			{
				Out.Where(Field, ST_EQ, Value);
			}
			return Out;
		}
		static FDomain NotIn(std::string_view Field, std::initializer_list<FValue> Values)
		{
			return Not(In(Field, Values));
		}
		friend FDomain operator&&(const FDomain& Left, const FDomain& Right)
		{
			return All({Left, Right});
		}
		friend FDomain operator||(const FDomain& Left, const FDomain& Right)
		{
			return Any({Left, Right});
		}
		FDomain operator!() const
		{
			return Not(*this);
		}

		// The order of the result: stored fields of the model, or "id". Without one,
		// the model's own order applies. Records that tie come in id order.
		FDomain& OrderBy(std::string_view Field, bool bDescending)
		{
			Orders.push_back(st_order{Detail::MakePermanentName(Field), bDescending ? 1u : 0u});
			return *this;
		}
		// The same, written as Odoo does: "name desc, id". `Named` turns a field's text into its name.
		FDomain& OrderBy(std::string_view Spec, st_name (*Named)(std::string_view) = &Detail::MakePermanentName)
		{
			while (!Spec.empty())
			{
				const size_t Comma = Spec.find(',');
				std::string_view Part = Spec.substr(0, Comma);
				Spec = Comma == std::string_view::npos ? std::string_view() : Spec.substr(Comma + 1);
				while (!Part.empty() && Part.front() == ' ')
				{
					Part.remove_prefix(1);
				}
				while (!Part.empty() && Part.back() == ' ')
				{
					Part.remove_suffix(1);
				}
				const size_t Space = Part.find(' ');
				std::string Direction(Space == std::string_view::npos ? std::string_view() : Part.substr(Space + 1));
				for (char& MethodChain : Direction)
				{
					MethodChain = (MethodChain >= 'A' && MethodChain <= 'Z') ? static_cast<char>(MethodChain - 'A' + 'a') : MethodChain;
				}
				while (!Direction.empty() && Direction.front() == ' ')
				{
					Direction.erase(0, 1);
				}
				if (!Direction.empty() && Direction != "asc" && Direction != "desc")
				{
					throw FError("an order is written like \"name desc, id\"; '" + std::string(Part) + "' is not understood");
				}
				if (Part.empty())
				{
					throw FError("an order is written like \"name desc, id\"; a field name is missing");
				}
				Orders.push_back(st_order{Named(Part.substr(0, Space)), Direction == "desc" ? 1u : 0u});
			}
			return *this;
		}
		FDomain& Limit(uint32_t Count)
		{
			MaxRows = Count;
			return *this;
		}
		// A model with an "active" field hides the records where it is off, unless
		// the conditions name "active" themselves or this is asked for.
		FDomain& WithArchived()
		{
			Terms.push_back(st_term{0, ST_WITH_ARCHIVED, st_value{}});
			return *this;
		}
		// Skips this many records from the start of the result.
		FDomain& Offset(uint32_t Count)
		{
			Skip = Count;
			return *this;
		}
		static FDomain FromRaw(st_domain Domain)
		{
			FDomain Conditions;
			for (uint32_t Index = 0; Index < Domain.n; ++Index)
			{
				Conditions.Terms.push_back(st_term{Domain.terms[Index].field, Domain.terms[Index].op, Conditions.Kept(Domain.terms[Index].value)});
			}
			Conditions.Orders.assign(Domain.order, Domain.order + Domain.norder);
			Conditions.MaxRows = Domain.limit;
			Conditions.Skip = Domain.offset;
			return Conditions;
		}
		st_domain Raw() const
		{
			return st_domain{Terms.data(), static_cast<uint32_t>(Terms.size()), MaxRows, Skip, static_cast<uint32_t>(Orders.size()), Orders.data()};
		}
	};

	// One change to the records of a to-many field, as Odoo's Command. Written
	// as a list, they are applied in order:
	//
	//   Order.Write({{"line_ids", FCommand::List({
	//       FCommand::Create(Env.Vals({{"name", "Screws"}, {"qty", 10}})),   // a new line
	//       FCommand::Update(Line.Id(), Env.Vals({{"qty", 2}})),              // change one
	//       FCommand::Delete(Old.Id())})}});                                  // delete one
	struct FCommand
	{
		st_command Raw{};

		static FCommand Create(const FVals& Values)
		{
			return Make(ST_CMD_CREATE, 0, Values.Raw());
		}
		static FCommand Update(st_id Id, const FVals& Values)
		{
			return Make(ST_CMD_UPDATE, Id, Values.Raw());
		}
		// Deletes the record itself.
		static FCommand Delete(st_id Id)
		{
			return Make(ST_CMD_DELETE, Id, nullptr);
		}
		// Takes the record out of the list; the record stays. For a user, only one they may see is taken out: the link to any
		// other stays, without a word. Under Sudo() every one. The same for Clear and Set, which replace what the user is shown.
		static FCommand Unlink(st_id Id)
		{
			return Make(ST_CMD_UNLINK, Id, nullptr);
		}
		static FCommand Link(st_id Id)
		{
			return Make(ST_CMD_LINK, Id, nullptr);
		}
		static FCommand Clear()
		{
			return Make(ST_CMD_CLEAR, 0, nullptr);
		}
		static FCommand Set(std::initializer_list<st_id> Ids)
		{
			FCommand Command = Make(ST_CMD_SET, 0, nullptr);
			Command.Raw.ids = Ids.begin();
			Command.Raw.n = static_cast<uint32_t>(Ids.size());
			return Command;
		}
		// The value to write to the field. The list is not copied here: pass it on (into vals) in the same statement.
		static FValue List(std::initializer_list<FCommand> Commands)
		{
			static_assert(sizeof(FCommand) == sizeof(st_command));
			FValue Result;
			Result.Raw.type = ST_COMMANDS;
			Result.Raw.len = static_cast<uint32_t>(Commands.size());
			Result.Raw.u.p = Commands.begin();
			return Result;
		}

	private:
		static FCommand Make(uint32_t OperatorCode, st_id Id, st_vals* Values)
		{
			FCommand Command;
			Command.Raw.op = OperatorCode;
			Command.Raw.id = Id;
			Command.Raw.vals = Values;
			return Command;
		}
	};

	// Keeps context values in force until it goes out of scope; see FEnv::WithContext.
	class FContextScope
	{
		st_env* Env;
		uint32_t Pushed;

	public:
		FContextScope(st_env* RawEnv, uint32_t Token)
			: Env(RawEnv), Pushed(Token)
		{
		}
		FContextScope(FContextScope&& Other) noexcept
			: Env(Other.Env), Pushed(Other.Pushed)
		{
			Other.Env = nullptr;
		}
		FContextScope(const FContextScope&) = delete;
		FContextScope& operator=(const FContextScope&) = delete;
		~FContextScope()
		{
			if (Env)
			{
				GApi->context_pop(Env, Pushed);
			}
		}
	};

	class FEnv
	{
		st_env* Ptr;

	public:
		explicit FEnv(st_env* Env)
			: Ptr(Env)
		{
		}

		FRecordset operator[](std::string_view Model) const
		{
			return At(Detail::MakePermanentName(Model));
		}
		FRecordset operator[](const FName& Model) const
		{
			return At(Model.Id);
		}
		FRecordset At(st_name Model) const
		{
			st_cache* Cache = GApi->env_cache(Ptr, Model);
			if (!Cache)
			{
				Detail::Raise(Ptr);
			}
			return FRecordset(Ptr, st_rs{Cache, nullptr, 0, 0});
		}
		FVals Vals(std::initializer_list<std::pair<std::string_view, FValue>> Items = {}) const
		{
			FVals Vals(GApi->vals_new(Ptr));
			for (const auto& NameAndValue : Items)
			{
				Vals.Set(NameAndValue.first, NameAndValue.second);
			}
			return Vals;
		}
		// Copies text into request memory, so a string_view of it can be returned from a method.
		std::string_view Hold(std::string_view Text) const
		{
			char* Pointer = static_cast<char*>(Detail::TakeMemory(Ptr, Text.size() + 1));
			std::memcpy(Pointer, Text.data(), Text.size());
			Pointer[Text.size()] = 0;
			return std::string_view(Pointer, Text.size());
		}
		// Conditions as a value a method can return: they and the values in them are copied into request memory.
		FValue Hold(const FDomain& Conditions) const
		{
			const st_domain Given = Conditions.Raw();
			st_domain* const Kept = static_cast<st_domain*>(Detail::TakeMemory(Ptr, sizeof(st_domain)));
			st_term* const Terms = static_cast<st_term*>(Detail::TakeMemory(Ptr, sizeof(st_term) * (Given.n + 1)));
			for (uint32_t Index = 0; Index < Given.n; ++Index)
			{
				Terms[Index] = Given.terms[Index];
				st_value& Value = Terms[Index].value;
				if (Value.type == ST_STR)
				{
					Value.u.s = Hold(std::string_view(Value.u.s, Value.len)).data();
				}
				else if (Value.type == ST_IDS)
				{
					st_id* const Ids = static_cast<st_id*>(Detail::TakeMemory(Ptr, sizeof(st_id) * (Value.len + 1)));
					std::copy_n(Value.u.ids, Value.len, Ids);
					Value.u.ids = Ids;
				}
			}
			*Kept = st_domain{Terms, Given.n, 0, 0, 0, nullptr};
			FValue Out;
			Out.Raw.type = ST_PTR;
			Out.Raw.u.p = Kept;
			return Out;
		}
		template <class ServiceType>
		ServiceType& Service(std::string_view Name) const
		{
			void* Pointer = GApi->service(Ptr, Detail::MakePermanentName(Name));
			if (!Pointer)
			{
				Detail::Raise(Ptr);
			}
			return *static_cast<ServiceType*>(Pointer);
		}
		void Emit(std::string_view Event, std::initializer_list<FValue> Args = {}) const
		{
			GApi->emit(Ptr, Detail::MakePermanentName(Event), Args.size() ? &Args.begin()->Raw : nullptr, static_cast<uint32_t>(Args.size()));
			if (Detail::Failed(Ptr))
			{
				Detail::Raise(Ptr);
			}
		}
		// The value of a setting an app declared (a field of res.config.settings or res.users.settings,
		// by its name): the one kept for the company the work is done for, else its parent company's,
		// else the one every company starts with. A user's setting is the one of the user at work.
		//   Env().Setting("default_credit").AsFloat()      Env().Setting(Sale::DefaultCredit)
		FValue Setting(std::string_view Key) const
		{
			st_value Value{};
			if (!GApi->setting_get(Ptr, Detail::MakePermanentName(Key), &Value))
			{
				Detail::Raise(Ptr);
			}
			return FValue(Value);
		}
		template <class T>
		T Setting(const TField<T>& Key) const;
		// Sets one, for the same company or user. Outside sudo, only for someone who may change it on the screen.
		void SetSetting(std::string_view Key, const FValue& Value) const
		{
			if (!GApi->setting_set(Ptr, Detail::MakePermanentName(Key), Value.Raw))
			{
				Detail::Raise(Ptr);
			}
		}

		// What travels with the work being done, as Odoo's context does: the company,
		// a date, whether archived records show ("active_test"). Null when not set.
		FValue Context(std::string_view Key) const
		{
			st_value Value{};
			if (!GApi->context_get(Ptr, Detail::MakePermanentName(Key), &Value) && Ptr->main->error)
			{ // refused, not unset: a company the context names that is not one of the user's
				Detail::Raise(Ptr);
			}
			return FValue(Value);
		}
		// Sets context values for as long as the result is kept:
		//   auto Scope = Env().WithContext({{"active_test", false}});
		// Everything called until Scope goes away sees them, then the earlier values are back.
		[[nodiscard]] FContextScope WithContext(std::initializer_list<std::pair<std::string_view, FValue>> Items) const
		{
			return FContextScope(Ptr, GApi->context_push(Ptr, Vals(Items).Raw()));
		}
		// The same, for the company the work is done for.
		[[nodiscard]] FContextScope WithCompany(const FRecordset& Company) const
		{
			return WithContext({{"company_id", FValue(static_cast<int64_t>(Company.IsEmpty() ? 0 : Company.Id()))}});
		}
		// The record a data file made, by the id the file gave it, as Odoo's env.ref():
		//   Env().Ref("base.USD")        "<app>.<id>"
		// Throws when there is none, or gives an empty recordset if asked not to throw.
		FRecordset Ref(std::string_view ExternalId, bool bRaiseIfNotFound = true) const;
		// The language of the work being done ("fr", "fr_BE"); empty when none is set.
		std::string Lang() const
		{
			const FValue Value = Context("lang");
			return Value.IsNull() ? std::string() : std::string(Value.AsStr());
		}
		// The company the work is being done for: the one set with WithCompany, or
		// else the first company there is. Empty when there are no companies.
		FRecordset Company() const
		{
			const FRecordset Companies = (*this)["res.company"];
			const int64_t Id = Context("company_id").AsInt();
			return Id > 0 ? Companies.Browse({Id}) : Companies;
		}

		// Everything changed through an environment is one transaction: nobody else
		// sees it until Commit(), and Rollback() - or closing the environment
		// without committing - throws it away.
		// Keeps a name to this work until it is committed or taken back, on every server: whoever keeps the same name meanwhile
		// waits. For what has no record yet to lock: Env.LockKey("stock.picking open for group " + std::to_string(GroupId)).
		void LockKey(std::string_view Key) const
		{
			if (!GApi->lock_key(Ptr, Key.data(), Key.size()))
			{
				Detail::Raise(Ptr);
			}
		}
		void Commit() const
		{
			if (!GApi->commit(Ptr))
			{
				Detail::Raise(Ptr);
			}
		}
		void Rollback() const
		{
			if (!GApi->rollback(Ptr))
			{
				Detail::Raise(Ptr);
			}
		}
		// Runs `Body` as one step: if it throws, what it changed is undone, the rest
		// of the transaction stays, and the error goes on to the caller. What follows from
		// its changes (values worked out, methods told of them, the database's own rules) is
		// settled when it ends: a refusal then is the step's too, and undoes it the same way.
		template <class F>
		void Atomic(F&& Body) const
		{
			const uint32_t Mark = GApi->savepoint(Ptr);
			if (!Mark)
			{
				Detail::Raise(Ptr);
			}
			try
			{
				Body();
			}
			catch (...)
			{
				GApi->savepoint_end(Ptr, Mark, 0);
				GApi->clear_error(Ptr);
				throw;
			}
			if (!GApi->savepoint_end(Ptr, Mark, 1))
			{
				Detail::Raise(Ptr);
			}
		}
		st_env* Raw() const
		{
			return Ptr;
		}

		// The user the work is done for (a res.users id), the same under sudo.
		st_id Uid() const
		{
			return Ptr->uid;
		}
		// That user's record, read under sudo as Odoo's env.user is, so code can always read who it works for.
		FRecordset User() const
		{
			return Sudo()["res.users"].Browse({Uid()});
		}
		// Whether the user holds the role with this external id, directly or through a role built on
		// it, as Odoo's has_group("sale.group_sale_manager"). False for a role that does not exist.
		bool HasGroup(std::string_view Xmlid) const
		{
			const int Holds = GApi->has_group(Ptr, Detail::MakePermanentName(Xmlid));
			if (Detail::Failed(Ptr))
			{
				Detail::Raise(Ptr);
			}
			return Holds != 0;
		}
		// This environment with checks skipped (On) or applied (Off): see FRecordset::Sudo.
		FEnv Sudo(bool bOn = true) const
		{
			return FEnv(GApi->env_sudo(Ptr, bOn ? 1 : 0));
		}
		bool IsSudo() const
		{
			return (Ptr->flags & ST_ENV_SU) != 0;
		}
	};

	inline FRecordset FRecordset::TakeFree(const FDomain& Conditions) const
	{
		const st_rs Taken = GApi->take_free(EnvPtr, RawRecords, Conditions.Raw());
		if (Detail::Failed(EnvPtr))
		{
			Detail::Raise(EnvPtr);
		}
		return FRecordset(EnvPtr, Taken);
	}
	inline FRecordset FRecordset::Seen() const
	{
		return IsSudo() || IsEmpty() ? *this : AllowedFor(Env().Uid());
	}
	inline FEnv FRecordset::Env() const
	{
		return FEnv(EnvPtr);
	}

} // namespace Strata
