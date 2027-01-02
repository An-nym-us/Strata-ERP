// Strata/SdkEnv.h
//
// Values to write, domains, and the environment (part of Strata/Sdk.h).
#pragma once

#include "SdkDeclared.h"
#include "SdkLetters.h"
#include "SdkRecords.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata
{

	// ---- vals, domains, environment --------------------------------------------

	class FVals
	{
		st_vals* Ptr = nullptr;

	public:
		FVals() = default;
		explicit FVals(st_vals* Vals) noexcept
			: Ptr(Vals)
		{
		}
		FVals& Set(const std::string_view& Field, const FValue& Value)
		{
			GApi->vals_set(Ptr, Detail::MakePermanentName(Field), Value.Raw);
			return *this;
		}
		template <class T, Detail::CNoValueOf<T> OtherType>
		FVals& Set(const TField<T>& Field, const OtherType& Value) = delete;
		template <class T>
		FVals& Set(const TField<T>& Field, std::type_identity_t<T> Value)
		{
			GApi->vals_set(Ptr, Field.NameNumber(), FValue(Value).Raw);
			return *this;
		}
		[[nodiscard]] bool Has(const std::string_view& Field) const
		{
			st_value Value = Detail::NoValue();
			return GApi->vals_get(Ptr, Detail::MakePermanentName(Field), &Value) != 0;
		}
		[[nodiscard]] FValue Get(const std::string_view& Field) const
		{
			st_value Value = Detail::NoValue();
			GApi->vals_get(Ptr, Detail::MakePermanentName(Field), &Value);
			return {Value};
		}
		[[nodiscard]] uint32_t Num() const noexcept
		{
			return GApi->vals_count(Ptr);
		}
		[[nodiscard]] st_vals* Raw() const noexcept
		{
			return Ptr;
		}
	};

	namespace Detail
	{
		// Whether a value views bytes that are not its own (a text, or bytes): what a copy of it that is kept has to copy.
		inline bool ViewsBytes(const st_value& Value) noexcept
		{
			return IsOneOf(Value.type, TextKinds);
		}
	} // namespace Detail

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
		std::vector<st_term> Terms{}; // "and", "or" and "not" stand before what they apply to, as in Odoo
		std::vector<st_order> Orders{};
		uint32_t MaxRows = 0;
		uint32_t Skip = 0;
		// What the conditions' texts and lists of ids view: copies of the domain's own, shared with its copies. A domain kept
		// in a variable never views a value that went at the end of the line that made it (problem 323).
		std::vector<std::shared_ptr<const void>> Held{};

		// The value with what it views copied into the domain.
		st_value Kept(const st_value& Value)
		{
			st_value Out = Value;
			if (Detail::ViewsBytes(Value) && (Value.len != 0U)) // untested (without "Value.len"): an empty one is copied as empty
			{
				auto Text = std::make_shared<const std::string>(Detail::TextIn(Value));
				Out = Detail::TextValue(*Text);
				Out.type = Value.type;
				Held.push_back(std::move(Text));
			}
			else if (Value.type == ST_IDS && (Value.len != 0U))
			{
				const TListView<const st_id> Given = Detail::IdsIn(Value);
				auto Ids = std::make_shared<const std::vector<st_id>>(Given.begin(), Given.end());
				Out = Detail::IdsValue(Ids->data(), Value.len);
				Held.push_back(std::move(Ids));
			}
			return Out;
		}

		// Whether the operator applies to the one condition after it: "not", "any" and "not any".
		static constexpr bool AppliesToNext(uint32_t OperatorCode) noexcept
		{
			return OperatorCode == ST_NOT || OperatorCode == ST_ANY || OperatorCode == ST_NOT_ANY;
		}
		// How many more conditions wait for their end after a term than before it: an "and" or "or" takes two in place of one.
		static constexpr int OpenedBy(uint32_t OperatorCode) noexcept
		{
			if (OperatorCode == ST_AND || OperatorCode == ST_OR)
			{
				return 1;
			}
			return AppliesToNext(OperatorCode) ? 0 : -1;
		}
		// How many complete conditions stand side by side.
		[[nodiscard]] uint32_t Roots() const noexcept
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
				Open += OpenedBy(Term.op);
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
		static FDomain Linking(const std::string_view& Path, st_op OperatorCode, const FDomain& Linked)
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
		FDomain& Where(const std::string_view& Field, st_op OperatorCode, const FValue& Value)
		{
			return WhereNamed(Detail::MakePermanentName(Field), OperatorCode, Value);
		}
		// The same, for a field whose name the host has already looked up.
		FDomain& WhereNamed(st_name Field, st_op OperatorCode, const FValue& Value)
		{
			Terms.push_back(st_term{.field = Field, .op = static_cast<uint32_t>(OperatorCode), .value = Kept(Value.Raw)});
			return *this;
		}
		// One more condition, as SomeLinked or (with `bNone`) NoLinked make it, for a path whose name the host has already looked up.
		FDomain& WhereLinkedNamed(st_name Path, bool bNone, const FDomain& Linked)
		{
			Terms.push_back(st_term{.field = Path, .op = static_cast<uint32_t>(bNone ? ST_NOT_ANY : ST_ANY), .value = FValue().Raw});
			AppendWhole(Linked);
			return *this;
		}
		// The value every record has to have in `Field`: that of a condition "field = value" these
		// conditions hold as a whole ("project_id", in the conditions of one project's board). Null without one.
		[[nodiscard]] FValue Fixed(const std::string_view& Field) const
		{
			const st_name Name = Detail::MakePermanentName(Field);
			int Open = 0; // how many conditions still belong to an operator
			for (const st_term& Term : Terms)
			{
				if (Term.op == ST_AND && Open == 0)
				{
					continue; // both its sides must hold
				}
				if (Open == 0 && Term.op == ST_EQ && Term.field == Name)
				{
					return {Term.value};
				}
				Open += OpenedBy(Term.op) + (Open == 0 ? 1 : 0); // a condition that begins here is one more
			}
			return {};
		}
		// For writing conditions the way Odoo does: ST_OR and ST_AND apply to the next
		// two conditions, ST_NOT to the next one. Any() and Not() are easier to read.
		FDomain& Operator(st_op OperatorCode)
		{
			Terms.push_back(st_term{.field = 0, .op = static_cast<uint32_t>(OperatorCode), .value = FValue().Raw});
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
			return std::empty(Parts) ? Not(FDomain()) : Join(ST_OR, Parts);
		}
		// Records of which some record `Path` leads to meets `Linked`, as Odoo's "any": orders with a line over 100 are
		// FDomain::SomeLinked("order_line", {{"price_subtotal", ST_GT, 100.0}}). Records it leads to that the user may not read
		// do not count.
		static FDomain SomeLinked(const std::string_view& Path, const FDomain& Linked)
		{
			return Linking(Path, ST_ANY, Linked);
		}
		// Records of which no record `Path` leads to meets `Linked`, as Odoo's "not any"; one that leads nowhere is among them.
		static FDomain NoLinked(const std::string_view& Path, const FDomain& Linked)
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
		static FDomain In(const std::string_view& Field, std::initializer_list<FValue> Values)
		{
			FDomain Out;
			if (std::empty(Values))
			{
				Out = Not(FDomain()); // nothing is in an empty list
				return Out;
			}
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
		static FDomain NotIn(const std::string_view& Field, std::initializer_list<FValue> Values)
		{
			return Not(In(Field, Values));
		}
		// gcc says of the next two that both sides are worked out, always: true, and harmless for conditions, which are only joined.
		// Its name for that says much more, which goes on stopping the build; cmake/warnings-shown.txt lets it be here alone.
#if defined(__GNUC__) && !defined(__clang__)
#	pragma GCC diagnostic push
#	pragma GCC diagnostic warning "-Weffc++"
#endif
		friend FDomain operator&&(const FDomain& Left, const FDomain& Right)
		{
			return All({Left, Right});
		}
		friend FDomain operator||(const FDomain& Left, const FDomain& Right)
		{
			return Any({Left, Right});
		}
#if defined(__GNUC__) && !defined(__clang__)
#	pragma GCC diagnostic pop
#endif
		FDomain operator!() const
		{
			return Not(*this);
		}

		// The order of the result: stored fields of the model, or "id". Without one,
		// the model's own order applies. Records that tie come in id order.
		FDomain& OrderBy(const std::string_view& Field, bool bDescending)
		{
			Orders.push_back(st_order{.field = Detail::MakePermanentName(Field), .desc = bDescending ? 1U : 0U});
			return *this;
		}
		// The same, written as Odoo does: "name desc, id". `Named` turns a field's text into its name.
		FDomain& OrderBy(const std::string_view& Spec, st_name (*Named)(std::string_view) = &Detail::MakePermanentName)
		{
			std::string_view Rest = Spec;
			while (!Rest.empty())
			{
				const size_t Comma = Rest.find(',');
				std::string_view Part = Rest.substr(0, Comma);
				Rest = Comma == std::string_view::npos ? std::string_view() : Rest.substr(Comma + 1);
				while (!Part.empty() && Part.front() == ' ')
				{
					Part.remove_prefix(1);
				}
				while (!Part.empty() && Part.back() == ' ')
				{
					Part.remove_suffix(1);
				}
				const size_t Space = Part.find(' ');
				std::string Direction = Ascii::Lower(Space == std::string_view::npos ? std::string_view() : Part.substr(Space + 1));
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
				Orders.push_back(st_order{.field = RequirePointed(Named)(Part.substr(0, Space)), .desc = Direction == "desc" ? 1U : 0U});
			}
			return *this;
		}
		FDomain& Limit(uint32_t Count) noexcept
		{
			MaxRows = Count;
			return *this;
		}
		// A model with an "active" field hides the records where it is off, unless
		// the conditions name "active" themselves or this is asked for.
		FDomain& WithArchived()
		{
			Terms.push_back(st_term{.field = 0, .op = ST_WITH_ARCHIVED, .value = st_value{}});
			return *this;
		}
		// Skips this many records from the start of the result.
		FDomain& Offset(uint32_t Count) noexcept
		{
			Skip = Count;
			return *this;
		}
		static FDomain FromRaw(st_domain Domain)
		{
			FDomain Conditions;
			for (const st_term& Term : Detail::ListOf(Domain.terms, Domain.n))
			{
				Conditions.Terms.push_back(st_term{.field = Term.field, .op = Term.op, .value = Conditions.Kept(Term.value)});
			}
			const auto Orders = Detail::ListOf(Domain.order, Domain.norder);
			Conditions.Orders.assign(Orders.begin(), Orders.end());
			Conditions.MaxRows = Domain.limit;
			Conditions.Skip = Domain.offset;
			return Conditions;
		}
		[[nodiscard]] st_domain Raw() const
		{
			return st_domain{.terms = Terms.data(), .n = NumberAs<uint32_t>(Terms.size()), .limit = MaxRows, .offset = Skip, .norder = NumberAs<uint32_t>(Orders.size()), .order = Orders.data()};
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

		static FCommand Create(const FVals& Values) noexcept
		{
			return Make(ST_CMD_CREATE, 0, Values.Raw());
		}
		static FCommand Update(st_id Id, const FVals& Values) noexcept
		{
			return Make(ST_CMD_UPDATE, Id, Values.Raw());
		}
		// Deletes the record itself.
		static FCommand Delete(st_id Id) noexcept
		{
			return Make(ST_CMD_DELETE, Id, nullptr);
		}
		// Takes the record out of the list; the record stays. For a user, only one they may see is taken out: the link to any
		// other stays, without a word. Under Sudo() every one. The same for Clear and Set, which replace what the user is shown.
		static FCommand Unlink(st_id Id) noexcept
		{
			return Make(ST_CMD_UNLINK, Id, nullptr);
		}
		static FCommand Link(st_id Id) noexcept
		{
			return Make(ST_CMD_LINK, Id, nullptr);
		}
		static FCommand Clear() noexcept
		{
			return Make(ST_CMD_CLEAR, 0, nullptr);
		}
		static FCommand Set(std::initializer_list<st_id> Ids STRATA_NOT_COPIED)
		{
			FCommand Command = Make(ST_CMD_SET, 0, nullptr);
			Command.Raw.ids = Ids.begin();
			Command.Raw.n = NumberAs<uint32_t>(Ids.size());
			return Command;
		}
		// The value to write to the field. The list is not copied here: pass it on (into vals) in the same statement.
		static FValue List(std::initializer_list<FCommand> Commands STRATA_NOT_COPIED)
		{
			static_assert(sizeof(FCommand) == sizeof(st_command));
			return {Detail::PointerValue<ST_COMMANDS>(Commands.begin(), NumberAs<uint32_t>(Commands.size()))};
		}

	private:
		static FCommand Make(uint32_t OperatorCode, st_id Id, st_vals* Values) noexcept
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
		FContextScope(st_env* RawEnv, uint32_t Token) noexcept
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
		FContextScope& operator=(FContextScope&&) = delete;
		~FContextScope()
		{
			if (Env != nullptr)
			{
				GApi->context_pop(Env, Pushed);
			}
		}
	};

	class FEnv
	{
		st_env* Ptr;

	public:
		explicit FEnv(st_env* Env) noexcept
			: Ptr(Env)
		{
		}

		// Texts are taken by reference all over these classes: a small class passed by value is worked out by cl in an order of
		// its own (its warnings C4866 and C4868), also where C++ says that what stands to the left comes first.
		FRecordset operator[](const std::string_view& Model) const
		{
			return At(Detail::MakePermanentName(Model));
		}
		FRecordset operator[](const FName& Model) const
		{
			return At(Model.NameNumber());
		}
		[[nodiscard]] FRecordset At(st_name Model) const
		{
			st_cache* Cache = GApi->env_cache(Ptr, Model);
			if (Cache == nullptr)
			{
				Detail::Raise(Ptr);
			}
			return FRecordset(Ptr, st_rs{.cache = Cache, .rows = nullptr, .n = 0, .reserved = 0});
		}
		// Whether an installed app has a model of this name: for code that works with another app's records when they are
		// there. Whether a user may see any is another question.
		[[nodiscard]] bool HasModel(const std::string_view& Model) const // since 18
		{
			const bool bHas = GApi->env_cache(Ptr, Detail::MakePermanentName(Model)) != nullptr;
			if (!bHas)
			{
				GApi->clear_error(Ptr);
			}
			return bHas;
		}
		// How a field is declared, as whoever this environment works for may know it: no value for one that is not there for them,
		// the same whether it is hidden or was never declared. Sudo() is told of every field, which is not to be passed on.
		// Ask once for each piece of work, not once for each record: the texts stay in memory as long as the environment.
		[[nodiscard]] std::optional<FDeclaredField> DeclaredField(const std::string_view& Model, const std::string_view& Field) const // since 19
		{
			st_declared_field Said{};
			int There = 0;
			if (GApi->declared_field(Ptr, Model.data(), Model.size(), Field.data(), Field.size(), &Said, &There) == 0) // untested (never so): only after a failure of the database
			{
				Detail::Raise(Ptr); // untested: as above
			}
			return There != 0 ? std::optional(Detail::FieldFrom(Said)) : std::nullopt;
		}
		// The same of a model, with what they may do to its records by their roles.
		[[nodiscard]] std::optional<FDeclaredModel> DeclaredModel(const std::string_view& Model) const // since 19
		{
			st_declared_model Said{};
			int There = 0;
			if (GApi->declared_model(Ptr, Model.data(), Model.size(), &Said, &There) == 0) // untested (never so): only after a failure of the database
			{
				Detail::Raise(Ptr); // untested: as above
			}
			return There != 0 ? std::optional(Detail::ModelFrom(Said)) : std::nullopt;
		}
		// What this app declared out of records and is not there now, each with the reason. Only the system and administrators may
		// ask: anybody else gets an FAccessError.
		[[nodiscard]] std::vector<FPartLeftOut> LeftOutOf(const std::string_view& App) const // since 19
		{
			const st_left_out* Parts = nullptr;
			uint32_t Count = 0;
			if (GApi->left_out(Ptr, App.data(), App.size(), &Parts, &Count) == 0)
			{
				Detail::Raise(Ptr);
			}
			std::vector<FPartLeftOut> Out;
			for (const st_left_out& One : Detail::ListOf(Parts, Count))
			{
				Out.push_back({.Model = Detail::OwnText(One.model), .Field = Detail::OwnText(One.field), .Why = Detail::OwnText(One.why)});
			}
			return Out;
		}
		// Has a route made with FApp::RouteThatChangesClasses called by a background job once this transaction is saved, for whoever
		// works here and in their companies: for more rows than a request may fill, or for later. Only an administrator may ask for
		// it, and no agent.
		void ChangeClassesAfterThis(const std::string_view& Path, const std::string_view& Body) const // since 20
		{
			if (GApi->change_classes_after(Ptr, Path.data(), Path.size(), Body.data(), Body.size()) == 0)
			{
				Detail::Raise(Ptr);
			}
		}
		[[nodiscard]] FVals Vals(std::initializer_list<std::pair<std::string_view, FValue>> Items = {}) const
		{
			FVals Vals(GApi->vals_new(Ptr));
			for (const auto& NameAndValue : Items)
			{
				Vals.Set(NameAndValue.first, NameAndValue.second);
			}
			return Vals;
		}
		// Copies text into request memory, so a string_view of it can be returned from a method.
		[[nodiscard]] std::string_view Hold(const std::string_view& Text) const
		{
			char* const Pointer = static_cast<char*>(Detail::TakeMemory(Ptr, Text.size() + 1));
			*std::ranges::copy(Text, Detail::ListOf(Pointer, Text.size() + 1).begin()).out = 0;
			return {Pointer, Text.size()};
		}
		// Conditions as a value a method can return: they and the values in them are copied into request memory. Only the
		// conditions: they become part of another search (a field's search method), where a limit, an offset or an order of
		// their own would mean nothing.
		[[nodiscard]] FValue Hold(const FDomain& Conditions) const
		{
			const st_domain Given = Conditions.Raw();
			auto* const Kept = static_cast<st_domain*>(Detail::TakeMemory(Ptr, sizeof(st_domain)));
			const TListView<const st_term> From = Detail::ListOf(Given.terms, Given.n);
			auto* const Terms = static_cast<st_term*>(Detail::TakeMemory(Ptr, sizeof(st_term) * (From.size() + 1)));
			const TListView<st_term> Copied = Detail::ListOf(Terms, From.size());
			std::ranges::copy(From, Copied.begin());
			for (st_term& Term : Copied)
			{
				st_value& Value = Term.value;
				if (Detail::ViewsBytes(Value))
				{
					const uint32_t Kind = Value.type;
					Value = Detail::TextValue(Hold(Detail::TextIn(Value)));
					Value.type = Kind;
				}
				else if (Value.type == ST_IDS)
				{
					const TListView<const st_id> Listed = Detail::IdsIn(Value);
					auto* const Ids = static_cast<st_id*>(Detail::TakeMemory(Ptr, sizeof(st_id) * (Listed.size() + 1)));
					std::ranges::copy(Listed, Detail::ListOf(Ids, Listed.size()).begin());
					Value = Detail::IdsValue(Ids, Value.len);
				}
			}
			*Kept = st_domain{.terms = Terms, .n = Given.n, .limit = 0, .offset = 0, .norder = 0, .order = nullptr};
			return {Detail::PointerValue(Kept)};
		}
		template <class ServiceType>
		[[nodiscard]] ServiceType& Service(const std::string_view& Name) const
		{
			void* const Pointer = GApi->service(Ptr, Detail::MakePermanentName(Name));
			if (!Pointer)
			{
				Detail::Raise(Ptr);
			}
			return *static_cast<ServiceType*>(Pointer);
		}
		void Emit(const std::string_view& Event, std::initializer_list<FValue> Args = {}) const
		{
			GApi->emit(Ptr, Detail::MakePermanentName(Event), std::empty(Args) ? nullptr : &Args.begin()->Raw, NumberAs<uint32_t>(Args.size()));
			if (Detail::Failed(Ptr))
			{
				Detail::Raise(Ptr);
			}
		}
		// The value of a setting an app declared (a field of res.config.settings or res.users.settings,
		// by its name): the one kept for the company the work is done for, else its parent company's,
		// else the one every company starts with. A user's setting is the one of the user at work.
		//   Env().Setting("default_credit").AsFloat()      Env().Setting(Sale::DefaultCredit)
		[[nodiscard]] FValue Setting(const std::string_view& Key) const
		{
			st_value Value = Detail::NoValue();
			if (GApi->setting_get(Ptr, Detail::MakePermanentName(Key), &Value) == 0)
			{
				Detail::Raise(Ptr);
			}
			return {Value};
		}
		template <class T>
		T Setting(const TField<T>& SettingKey) const;
		// Sets one, for the same company or user. Outside sudo, only for someone who may change it on the screen.
		void SetSetting(const std::string_view& Key, const FValue& Value) const
		{
			if (GApi->setting_set(Ptr, Detail::MakePermanentName(Key), Value.Raw) == 0)
			{
				Detail::Raise(Ptr);
			}
		}

		// Who sent the request a public route answers, as a name that says nothing else of them: the same for whoever comes from
		// the same network, on every server of the database, until the day (UTC) ends. To count in the database how much one
		// sender sent. Empty where it is not known, and outside a public route.
		[[nodiscard]] std::string RouteSender() const
		{
			st_str Name{};
			if (GApi->route_sender(Ptr, &Name) == 0)
			{
				Detail::Raise(Ptr);
			}
			return (Name.ptr != nullptr) ? std::string(Name.ptr, Name.len) : std::string();
		}

		// What travels with the work being done, as Odoo's context does: the company,
		// a date, whether archived records show ("active_test"). Null when not set.
		[[nodiscard]] FValue Context(const std::string_view& Key) const
		{
			st_value Value = Detail::NoValue();
			if ((GApi->context_get(Ptr, Detail::MakePermanentName(Key), &Value) == 0) && (Ptr->main->error != 0U))
			{ // refused, not unset: a company the context names that is not one of the user's
				Detail::Raise(Ptr);
			}
			return {Value};
		}
		// Sets context values for as long as the result is kept:
		//   auto Scope = Env().WithContext({{"active_test", false}});
		// Everything called until Scope goes away sees them, then the earlier values are back.
		[[nodiscard]] FContextScope WithContext(std::initializer_list<std::pair<std::string_view, FValue>> Items) const
		{
			return {Ptr, GApi->context_push(Ptr, Vals(Items).Raw())};
		}
		// The same, for the company the work is done for.
		[[nodiscard]] FContextScope WithCompany(const FRecordset& Company) const
		{
			return WithContext({{"company_id", FValue(Company.IsEmpty() ? st_id{0} : Company.Id())}});
		}
		// The record a data file made, by the id the file gave it, as Odoo's env.ref():
		//   Env().Ref("base.USD")        "<app>.<id>"
		// Throws when there is none, or gives an empty recordset if asked not to throw.
		[[nodiscard]] FRecordset Ref(const std::string_view& ExternalId, bool bRaiseIfNotFound = true) const;
		// The language of the work being done ("fr", "fr_BE"); empty when none is set.
		[[nodiscard]] std::string Lang() const
		{
			const FValue Value = Context("lang");
			return Value.IsNull() ? std::string() : std::string(Value.AsStr());
		}
		// The company the work is being done for: the one set with WithCompany, or
		// else the first company there is. Empty when there are no companies.
		[[nodiscard]] FRecordset Company() const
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
		void LockKey(const std::string_view& Key) const
		{
			if (GApi->lock_key(Ptr, Key.data(), Key.size()) == 0)
			{
				Detail::Raise(Ptr);
			}
		}
		// Works out every stored value that waits for it, now rather than when the work is saved.
		void WorkOutStored() const // since 19
		{
			if (GApi->flush(Ptr) == 0)
			{
				Detail::Raise(Ptr);
			}
		}
		void Commit() const
		{
			if (GApi->commit(Ptr) == 0)
			{
				Detail::Raise(Ptr);
			}
		}
		void Rollback() const
		{
			if (GApi->rollback(Ptr) == 0)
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
				std::forward<F>(Body)();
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
		[[nodiscard]] st_env* Raw() const noexcept
		{
			return Ptr;
		}

		// The user the work is done for (a res.users id), the same under sudo.
		[[nodiscard]] st_id Uid() const noexcept
		{
			return Ptr->uid;
		}
		// That user's record, read under sudo as Odoo's env.user is, so code can always read who it works for.
		[[nodiscard]] FRecordset User() const
		{
			return Sudo()["res.users"].Browse({Uid()});
		}
		// Whether the user holds the role with this external id, directly or through a role built on
		// it, as Odoo's has_group("sale.group_sale_manager"). False for a role that does not exist.
		[[nodiscard]] bool HasGroup(const std::string_view& Xmlid) const
		{
			const int Holds = GApi->has_group(Ptr, Detail::MakePermanentName(Xmlid));
			if (Detail::Failed(Ptr))
			{
				Detail::Raise(Ptr);
			}
			return Holds != 0;
		}
		// This environment with checks skipped (On) or applied (Off): see FRecordset::Sudo.
		[[nodiscard]] FEnv Sudo(bool bOn = true) const noexcept
		{
			return FEnv(GApi->env_sudo(Ptr, bOn ? 1 : 0));
		}
		[[nodiscard]] bool IsSudo() const noexcept
		{
			return HasFlag(Ptr->flags, ST_ENV_SU);
		}
	};

	inline FRecordset FRecordset::TakeFree(const FDomain& Conditions) const
	{
		const st_rs Taken = GApi->take_free(Through(), RawRecords, Conditions.Raw());
		if (Detail::Failed(EnvPtr))
		{
			Detail::Raise(EnvPtr);
		}
		return {EnvPtr, Taken};
	}
	inline FRecordset FRecordset::Seen() const
	{
		return IsEmpty() || IsSudo() ? *this : AllowedFor(Env().Uid());
	}
	inline FEnv FRecordset::Env() const
	{
		return FEnv(Through());
	}

} // namespace Strata
