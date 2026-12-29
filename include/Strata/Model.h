// Strata/Model.h
//
// Models declared as classes, the way Odoo declares them:
//
//   struct FSaleOrder : TModel<FSaleOrder>
//   {
//       static constexpr auto _name = "sale.order";
//       static constexpr auto _description = "Sales order";
//
//       FChar                  Name      = Char("name").Required();
//       TMany2one<FResPartner> PartnerId = Many2one("partner_id", "res.partner").Required();
//       FFloat                 Amount    = Float("amount").Default(0.0);
//
//       STRATA_METHOD("action_confirm", Confirm)
//       bool Confirm_Implementation()
//       {
//           for (FSaleOrder& Order : *this)
//           {
//               if (Order.Amount > Order.PartnerId->CreditLimit) { throw FError("over the limit"); }
//           }
//           return Write({{"state", "sale"}});
//       }
//   };
//
// and in the app:   App.Register<FSaleOrder>();
//
// A class with _inherit and no _name adds to a model another app owns. A method
// it declares under a name that exists overrides it; give it an FSuper
// parameter and Super(...) runs the version it replaced:
//
//       STRATA_METHOD("greeting", Greeting)
//       std::string Greeting_Implementation(FSuper Super)
//       {
//           return Super() + "!";
//       }
//
// Everything here is built on the definitions in Sdk.h, so classes and
// App.Model(...) can be mixed, also on the same model.
//
// A model class holds field members and methods only: no members of other
// kinds, and no constructor. One object per thread is reused for every call.
#pragma once

#include <algorithm>

#include "sdk/ModelFields.h" // IWYU pragma: export

namespace Strata
{

	// ---- the records, as objects of their own class -----------------------------------

	namespace Detail
	{
		// What TModel and TExtend both give a model class: its records come back as that
		// class from create, search, copy, filtered, sorted and the set operators, and
		// for (FSaleOrder& Order : Orders) visits them one at a time.
		template <class Self, class Parent>
		class TTyped : public Parent
		{
		public:
			TTyped() noexcept(false) = default; // naming the fields of a class may fail, at its first object
			TTyped(const TTyped&) = delete;
			TTyped& operator=(const TTyped&) = delete;
			TTyped(TTyped&&) = delete;
			TTyped& operator=(TTyped&&) = delete;
			~TTyped() = default;

			using FIterator = Detail::TRowIterator<Self>;
			[[nodiscard]] FIterator begin() const
			{
				return FIterator(*this);
			}
			[[nodiscard]] Detail::FRowEnd end() const noexcept
			{
				return {};
			}
			Self Create(std::initializer_list<std::pair<std::string_view, FValue>> Values) const
			{
				return Cast<Self>(Base::Create(*this, this->Env().Vals(Values)));
			}
			[[nodiscard]] Self Search(const FDomain& Domain) const
			{
				return Cast<Self>(Base::Search(*this, Domain));
			}
			// Many records in one go; the rows are sent to the database together.
			Self CreateMany(const std::vector<FVals>& Values) const
			{
				return Cast<Self>(FRecordset::CreateMany(Values));
			}
			// Works through everything a search finds, a batch at a time, with flat memory:
			//   Orders.ForEachBatch(FDomain{{"state", ST_EQ, "draft"}}, 10000, [](FSaleOrder& Batch) { ... });
			template <class F>
			void ForEachBatch(const FDomain& Conditions, uint32_t BatchSize, F&& Body) const
			{
				auto&& Each = std::forward<F>(Body); // one function for every call, wherever it came from: what it notes in itself stays noted
				FRecordset::ForEachBatch(Conditions, BatchSize, [&Each](const FRecordset& Batch)
				{
					Self Typed = Cast<Self>(Batch);
					Each(Typed);
				});
			}
			// A copy of every record: Order.Copy({{"name", "Again"}}).
			Self Copy(std::initializer_list<std::pair<std::string_view, FValue>> Values = {}) const
			{
				return Cast<Self>(Base::Copy(*this, this->Env().Vals(Values)));
			}
			[[nodiscard]] Self Browse(std::initializer_list<st_id> Ids) const
			{
				return Cast<Self>(FRecordset::Browse(Ids));
			}
			[[nodiscard]] Self Exists() const
			{
				return Cast<Self>(FRecordset::Exists());
			}
			[[nodiscard]] Self NameSearch(const std::string_view& Name, const FDomain& Conditions = FDomain(), int64_t Limit = 100) const
			{
				return Cast<Self>(Base::NameSearch(*this, Name, Conditions, Limit));
			}
			// The records the function says yes to: Orders.Filtered([](FSaleOrder& Order) { return Order.State == "draft"; }).
			template <class F>
			Self Filtered(F&& Keep) const
			{
				auto&& IsKept = std::forward<F>(Keep); // as in ForEachBatch
				std::vector<st_id> Kept;
				for (auto Row = begin(); Row != end(); ++Row)
				{
					if (std::invoke(IsKept, *Row))
					{
						Kept.push_back((*Row).Id());
					}
				}
				return Cast<Self>(FRecordset::Browse(Kept));
			}
			// In the order of what the function gives: Orders.Sorted([](FSaleOrder& Order) { return Order.AmountTotal.Get(); }).
			template <class F>
				requires std::is_invocable_v<F&, Self&>
			Self Sorted(F&& SortKey, bool bDescending = false) const
			{
				using FKeyType = std::decay_t<std::invoke_result_t<F&, Self&>>;
				auto&& KeyOf = std::forward<F>(SortKey); // as in ForEachBatch
				std::vector<std::pair<FKeyType, st_id>> Keyed;
				for (auto Row = begin(); Row != end(); ++Row)
				{
					Keyed.emplace_back(std::invoke(KeyOf, *Row), (*Row).Id());
				}
				std::stable_sort(Keyed.begin(), Keyed.end(), [bDescending](const auto& Left, const auto& Right)
				{ return bDescending ? Right.first < Left.first : Left.first < Right.first; });
				std::vector<st_id> Ordered;
				Ordered.reserve(Keyed.size());
				for (const auto& Entry : Keyed)
				{
					Ordered.push_back(Entry.second);
				}
				return Cast<Self>(FRecordset::Browse(Ordered));
			}
			[[nodiscard]] Self Sorted(const std::string_view& Field, bool bDescending = false) const
			{
				return Cast<Self>(FRecordset::Sorted(Field, bDescending));
			}
			// What the function gives for each record, in order: Orders.Mapped([](FSaleOrder& Order) { return Order.Name.Get(); }).
			template <class F>
				requires std::is_invocable_v<F&, Self&>
			std::vector<std::decay_t<std::invoke_result_t<F&, Self&>>> Mapped(F&& Value) const
			{
				std::vector<std::decay_t<std::invoke_result_t<F&, Self&>>> Out;
				auto&& ValueOf = std::forward<F>(Value); // as in ForEachBatch
				for (auto Row = begin(); Row != end(); ++Row)
				{
					Out.push_back(ValueOf(*Row));
				}
				return Out;
			}
			[[nodiscard]] FRecordset Mapped(const std::string_view& Path) const
			{
				return FRecordset::Mapped(Path);
			}
			Self operator|(const FRecordset& Other) const
			{
				return Cast<Self>(FRecordset::operator|(Other));
			}
			Self operator&(const FRecordset& Other) const
			{
				return Cast<Self>(FRecordset::operator&(Other));
			}
			Self operator-(const FRecordset& Other) const
			{
				return Cast<Self>(FRecordset::operator-(Other));
			}
		};
	} // namespace Detail

	// ---- the base of every model class ----------------------------------------------

	// What a model class declares with: its fields, its rules and its methods.
	template <class T>
	class TModelBase : public Detail::FModelCore
	{
		static inline constinit Detail::FClassInfo SharedInfo;

		template <class Accessor>
		STRATA_INLINE Detail::TFieldDecl<Accessor> Declaration(const char* FieldName, FFieldSpec (&Make)())
		{
			return Detail::TFieldDecl<Accessor>(this, FieldName, Declaring ? std::make_unique<FFieldSpec>(Make()) : nullptr);
		}

	public:
		using ThisClass = T;

		STRATA_INLINE TModelBase() noexcept(false)
		{
			EnterLevel(&SharedInfo);
			if (!SharedInfo.bReady.load(std::memory_order_acquire) && !bCollecting)
			{
				Detail::PrepareClass<T>(SharedInfo);
			}
		}
		TModelBase(const TModelBase&) = delete;
		TModelBase& operator=(const TModelBase&) = delete;
		TModelBase(TModelBase&&) = delete;
		TModelBase& operator=(TModelBase&&) = delete;
		~TModelBase() = default;

		static Detail::FClassInfo& LevelInfo() noexcept
		{
			return SharedInfo;
		}
		// The object whose members name this class's fields; never used for records.
		static const T& Prototype()
		{
			if (!SharedInfo.bReady.load(std::memory_order_acquire))
			{
				Detail::PrepareClass<T>(SharedInfo);
			}
			return *static_cast<const T*>(SharedInfo.Proto);
		}

		// ---- declaring fields, as in Odoo: Name = Char("name").Required() ----

		STRATA_INLINE Detail::TFieldDecl<FChar> Char(const char* FieldName)
		{
			return Declaration<FChar>(FieldName, ::Strata::Char);
		}
		STRATA_INLINE Detail::TFieldDecl<FText> Text(const char* FieldName)
		{
			return Declaration<FText>(FieldName, ::Strata::Text);
		}
		STRATA_INLINE Detail::TFieldDecl<FInteger> Integer(const char* FieldName)
		{
			return Declaration<FInteger>(FieldName, ::Strata::Integer);
		}
		STRATA_INLINE Detail::TFieldDecl<FFloat> Float(const char* FieldName)
		{
			return Declaration<FFloat>(FieldName, ::Strata::Float);
		}
		STRATA_INLINE Detail::TFieldDecl<FBoolean> Boolean(const char* FieldName)
		{
			return Declaration<FBoolean>(FieldName, ::Strata::Boolean);
		}
		STRATA_INLINE Detail::TFieldDecl<FDate> Date(const char* FieldName)
		{
			return Declaration<FDate>(FieldName, ::Strata::Date);
		}
		STRATA_INLINE Detail::TFieldDecl<FDatetime> Datetime(const char* FieldName)
		{
			return Declaration<FDatetime>(FieldName, ::Strata::Datetime);
		}
		STRATA_INLINE Detail::TFieldDecl<FMonetary> Monetary(const char* FieldName)
		{
			return Declaration<FMonetary>(FieldName, ::Strata::Monetary);
		}
		STRATA_INLINE Detail::TFieldDecl<FHtml> Html(const char* FieldName)
		{
			return Declaration<FHtml>(FieldName, ::Strata::Html);
		}
		STRATA_INLINE Detail::TFieldDecl<FBinary> Binary(const char* FieldName)
		{
			return Declaration<FBinary>(FieldName, ::Strata::Binary);
		}
		STRATA_INLINE Detail::TFieldDecl<FJson> Json(const char* FieldName)
		{
			return Declaration<FJson>(FieldName, ::Strata::Json);
		}
		STRATA_INLINE Detail::TFieldDecl<FSelection> Selection(const char* FieldName, std::initializer_list<std::pair<std::string_view, std::string_view>> Items)
		{
			return Detail::TFieldDecl<FSelection>(this, FieldName, Declaring ? std::make_unique<FFieldSpec>(::Strata::Selection(Items)) : nullptr);
		}
		// A selection another app defined, to add choices to: Selection("kind").SelectionAdd({...})
		STRATA_INLINE Detail::TFieldDecl<FSelection> Selection(const char* FieldName)
		{
			return Detail::TFieldDecl<FSelection>(this, FieldName, Declaring ? std::make_unique<FFieldSpec>(ST_F_SELECTION) : nullptr);
		}
		STRATA_INLINE Detail::TFieldDecl<FReference> Reference(const char* FieldName, std::initializer_list<std::pair<std::string_view, std::string_view>> Models)
		{
			return Detail::TFieldDecl<FReference>(this, FieldName, Declaring ? std::make_unique<FFieldSpec>(::Strata::Reference(Models)) : nullptr);
		}
		// A reference another app defined, to add models to: Reference("about").SelectionAdd({...})
		STRATA_INLINE Detail::TFieldDecl<FReference> Reference(const char* FieldName)
		{
			return Detail::TFieldDecl<FReference>(this, FieldName, Declaring ? std::make_unique<FFieldSpec>(ST_F_REFERENCE) : nullptr);
		}
		STRATA_INLINE Detail::TFieldDecl<FMany2one> Many2one(const char* FieldName, std::string_view Comodel)
		{
			return Detail::TFieldDecl<FMany2one>(this, FieldName, Declaring ? std::make_unique<FFieldSpec>(::Strata::Many2one(Comodel)) : nullptr);
		}
		// Files: a picture, one file, any number of them (base/models/ir_attachment.h). The record's rights are the files' rights.
		STRATA_INLINE Detail::TFieldDecl<FMany2one> Image(const char* FieldName)
		{
			return Detail::TFieldDecl<FMany2one>(this, FieldName, Declaring ? std::make_unique<FFieldSpec>(::Strata::Image()) : nullptr);
		}
		STRATA_INLINE Detail::TFieldDecl<FMany2one> File(const char* FieldName)
		{
			return Detail::TFieldDecl<FMany2one>(this, FieldName, Declaring ? std::make_unique<FFieldSpec>(::Strata::File()) : nullptr);
		}
		STRATA_INLINE Detail::TFieldDecl<FMany2many> Files(const char* FieldName)
		{
			return Detail::TFieldDecl<FMany2many>(this, FieldName, Declaring ? std::make_unique<FFieldSpec>(::Strata::Files()) : nullptr);
		}
		STRATA_INLINE Detail::TFieldDecl<FOne2many> One2many(const char* FieldName, std::string_view Comodel, std::string_view Inverse = {})
		{
			return Detail::TFieldDecl<FOne2many>(this, FieldName, Declaring ? std::make_unique<FFieldSpec>(::Strata::One2many(Comodel, Inverse)) : nullptr);
		}
		STRATA_INLINE Detail::TFieldDecl<FMany2many> Many2many(const char* FieldName, std::string_view Comodel)
		{
			return Detail::TFieldDecl<FMany2many>(this, FieldName, Declaring ? std::make_unique<FFieldSpec>(::Strata::Many2many(Comodel)) : nullptr);
		}

		// ---- rules the records must keep ----

		STRATA_INLINE FConstraint Unique(std::string_view RuleName, std::initializer_list<std::string_view> Fields, std::string_view ErrorText)
		{
			if (Declaring)
			{
				Declaring->Unique(RuleName, Fields, ErrorText);
			}
			return {};
		}
		STRATA_INLINE FConstraint UniqueKey(std::string_view RuleName, std::initializer_list<std::string_view> Fields, std::string_view ErrorText)
		{
			if (Declaring)
			{
				Declaring->UniqueKey(RuleName, Fields, ErrorText);
			}
			return {};
		}
		template <class DerivedType = FDomain>
		STRATA_INLINE FConstraint Index(std::string_view RuleName, std::initializer_list<std::string_view> Fields, DerivedType&& Among = FDomain())
		{
			if (Declaring)
			{
				Declaring->Index(RuleName, Fields, FDomain(std::forward<DerivedType>(Among)));
			}
			return {};
		}
		template <class DerivedType>
		STRATA_INLINE FConstraint Check(std::string_view RuleName, DerivedType&& MustHold, std::string_view ErrorText)
		{
			if (Declaring)
			{
				Declaring->Check(RuleName, FDomain(std::forward<DerivedType>(MustHold)), ErrorText);
			}
			return {};
		}
		STRATA_INLINE Detail::FRuleDecl Rule(std::string_view RuleKey, const FLocText& Sentence, FDomain LetsThrough) noexcept
		{
			return Detail::FRuleDecl{Declaring, RuleKey, Sentence, Declaring ? std::move(LetsThrough) : FDomain(), EPerm::All, false, {}};
		}
		STRATA_INLINE Detail::FMethodMember DeclareOnchange(std::string_view Method, std::initializer_list<std::string_view> Fields)
		{
			if (Declaring)
			{
				Declaring->Onchange(Method, Fields);
			}
			return {};
		}
		STRATA_INLINE Detail::FMethodMember DeclareAfterChange(std::string_view Method, std::initializer_list<std::string_view> Fields)
		{
			if (Declaring)
			{
				Declaring->AfterChange(Method, Fields);
			}
			return {};
		}
		STRATA_INLINE Detail::FMethodMember DeclareConstrains(std::string_view Method, std::initializer_list<std::string_view> Fields)
		{
			if (Declaring)
			{
				Declaring->Constrains(Method, Fields);
			}
			return {};
		}

		// ---- methods (used through STRATA_METHOD) ----

		template <auto FunctionPointer>
		STRATA_INLINE Detail::FMethodMember DeclareMethod(const char* MethodName)
		{
			using FSig = Detail::TMemberSig<decltype(FunctionPointer)>;
			if (bCollecting)
			{
				auto& Made = Detail::FClassInfo::Keep<typename FSig::FKey>(Detail::FClassInfo::KeepName(MethodName));
				Made.Bind();
				Detail::TMethodSlot<FunctionPointer>::Key = &Made; // for as long as the program runs
			}
			if (Declaring)
			{
				Declaring->Method(*Detail::TMethodSlot<FunctionPointer>::Key, Detail::TMemberCall<FunctionPointer>{});
			}
			return {};
		}
		// Calls the method on these records: the newest override runs first.
		template <auto FunctionPointer, class... ArgTypes>
		[[nodiscard]] Detail::TMemberSig<decltype(FunctionPointer)>::FResult CallMethod(ArgTypes&&... Args) const
		{
			using FResult = Detail::TMemberSig<decltype(FunctionPointer)>::FResult;
			if (!Detail::TMethodSlot<FunctionPointer>::Key)
			{
				Detail::TMemberSig<decltype(FunctionPointer)>::FClass::Prototype();
			}
			const auto* MethodKey = Detail::TMethodSlot<FunctionPointer>::Key;
			if (!MethodKey)                                                     // untested (never so): see below
			{                                                                   // untested: every method STRATA_METHOD declares has its key once the prototype is made
				throw FError("that method is not declared with STRATA_METHOD"); // untested: every method STRATA_METHOD declares has its key once the prototype is made
			}
			if constexpr (std::is_void_v<FResult>)
			{
				(*MethodKey)(*this, Detail::AsHanded(std::forward<ArgTypes>(Args))...);
			}
			else if constexpr (std::is_same_v<FResult, std::string>)
			{
				return FResult((*MethodKey)(*this, Detail::AsHanded(std::forward<ArgTypes>(Args))...)); // the host passes on a view of a text
			}
			else
			{
				return (*MethodKey)(*this, Detail::AsHanded(std::forward<ArgTypes>(Args))...);
			}
		}

		// ---- what every model can do, whatever its class ----

		bool Write(std::initializer_list<std::pair<std::string_view, FValue>> Values) const
		{
			return Base::Write(*this, Env().Vals(Values));
		}
		bool Unlink() const
		{
			return Base::Unlink(*this);
		}
		[[nodiscard]] int64_t SearchCount(const FDomain& Domain) const
		{
			return Base::SearchCount(*this, Domain);
		}
		[[nodiscard]] std::string DisplayName() const
		{
			return std::string(Base::DisplayName(*this));
		}
	};

	// The base of a model class: struct FSaleOrder : TModel<FSaleOrder>.
	template <class T>
	class TModel : public Detail::TTyped<T, TModelBase<T>>
	{
	public:
		TModel() noexcept(false) = default;
		TModel(const TModel&) = delete;
		TModel& operator=(const TModel&) = delete;
		TModel(TModel&&) = delete;
		TModel& operator=(TModel&&) = delete;
		~TModel() = default;
	};

	// Adds to a model whose class another app publishes in a header. It is
	// _inherit with that class in hand: its fields and methods are members here
	// too, next to the ones this class adds.
	//
	//   struct FSalePartner : TExtend<FSalePartner, FResPartner>
	//   {
	//       FFloat CreditLimit = Float("credit_limit").Default(100.0);
	//
	//       STRATA_METHOD("greeting", Greeting)
	//       std::string Greeting_Implementation(FSuper Super)
	//       {
	//           return Super() + " (" + Email + ")";    // Email is declared by FResPartner
	//       }
	//   };
	template <class DerivedType, class BuiltUponType>
	class TExtend : public Detail::TTyped<DerivedType, BuiltUponType>
	{
		static inline constinit Detail::FClassInfo SharedInfo;

	public:
		using ThisClass = DerivedType;
		using FExtends = BuiltUponType;

		STRATA_INLINE TExtend() noexcept(false)
		{
			this->EnterLevel(&SharedInfo);
			if (!SharedInfo.bReady.load(std::memory_order_acquire) && !this->bCollecting)
			{
				Detail::PrepareClass<DerivedType>(SharedInfo);
			}
		}
		TExtend(const TExtend&) = delete;
		TExtend& operator=(const TExtend&) = delete;
		TExtend(TExtend&&) = delete;
		TExtend& operator=(TExtend&&) = delete;
		~TExtend() = default;
		static Detail::FClassInfo& LevelInfo() noexcept
		{
			return SharedInfo;
		}
		static const DerivedType& Prototype()
		{
			if (!SharedInfo.bReady.load(std::memory_order_acquire))
			{
				Detail::PrepareClass<DerivedType>(SharedInfo);
			}
			return *static_cast<const DerivedType*>(SharedInfo.Proto);
		}
	};

	// Records of any kind, as an object of the model class M:
	//   FResPartner Partners = Cast<FResPartner>(Env["res.partner"]);
	template <class ModelType>
	ModelType Cast(const FRecordset& Records)
	{
		static_assert(std::is_trivially_destructible_v<ModelType>, "a model class holds field members and methods only");
		Detail::GBirth = Detail::FBirth{};
		Detail::GBirth.Env = Records.RawEnv();
		Detail::GBirth.RawRecords = Records.Raw();
		Detail::GBirth.bSet = true;
		return ModelType();
	}

	namespace Detail
	{
		// The model a class is about: its own _name, or the one it adds to.
		template <class ModelType>
		constexpr const char* ModelNameOf() noexcept
		{
			if constexpr (requires { typename ModelType::FExtends; })
			{
				return ModelNameOf<typename ModelType::FExtends>();
			}
			else if constexpr (requires { ModelType::_name; })
			{
				return ModelType::_name;
			}
			else
			{
				return ModelType::_inherit;
			}
		}

		// The names in an _inherit that gives several, "mail.thread, portal.mixin", in their order.
		inline std::vector<std::string_view> NamesIn(std::string_view Inherit)
		{
			std::vector<std::string_view> Names;
			while (!Inherit.empty())
			{
				const size_t Comma = Inherit.find(',');
				std::string_view One = Inherit.substr(0, Comma);
				Inherit = Comma == std::string_view::npos ? std::string_view() : Inherit.substr(Comma + 1);
				while (!One.empty() && One.front() == ' ')
				{
					One.remove_prefix(1);
				}
				while (!One.empty() && One.back() == ' ')
				{
					One.remove_suffix(1);
				}
				Names.push_back(One);
			}
			return Names;
		}

		// The model a class declares, or the one it adds to, with the models it takes from.
		template <class ModelType>
		FModelBuilder BuilderFor(FApp& App)
		{
			constexpr bool bNamed = requires { ModelType::_name; };
			constexpr bool bInherits = requires { ModelType::_inherit; };
			if constexpr (requires { typename ModelType::FExtends; })
			{
				return App.Extend(ModelNameOf<ModelType>());
			}
			else if constexpr (bNamed && bInherits)
			{
				const std::string_view ModelName = ModelType::_name;
				const std::vector<std::string_view> Parents = NamesIn(ModelType::_inherit);
				// its own name among them: it adds to that model (_inherit = "res.partner, mail.thread")
				const bool bExtends = std::ranges::find(Parents, ModelName) != Parents.end();
				FModelBuilder Builder = bExtends ? App.Extend(ModelName) : App.Model(ModelName);
				for (const std::string_view ParentName : Parents)
				{
					if (ParentName != ModelName)
					{
						Builder.Inherit(ParentName);
					}
				}
				return Builder;
			}
			else if constexpr (bNamed)
			{
				return App.Model(ModelType::_name);
			}
			else if constexpr (bInherits)
			{
				return App.Extend(ModelType::_inherit);
			}
			else
			{
				throw FError("a model class says which model it is with _name, or which one it adds to with _inherit");
			}
		}

		// Those of its class's options that say who makes, changes and sees its records (_by_code, _insiders_only, ...).
		template <class ModelType>
		void PutAccessOptions(FModelBuilder& Builder) noexcept(false)
		{
			if constexpr (requires { ModelType::_by_code; })
			{
				Builder.ByCode(ModelType::_by_code);
			}
			if constexpr (requires { ModelType::_code_methods; })
			{
				Builder.CodeMethods(ModelType::_code_methods);
			}
			if constexpr (requires { ModelType::_about_field; })
			{
				Builder.AboutField(ModelType::_about_field);
			}
			if constexpr (requires { ModelType::_insiders_only; }) // since 19
			{
				static_assert(std::is_same_v<decltype(ModelType::_insiders_only), const FInsidersOnly>, "_insiders_only is an FInsidersOnly, like FInsidersOnly{\"kind=note\"}");
				Builder.InsidersOnly(ModelType::_insiders_only.Which);
			}
		}

		// The same, with the options its class states (_description, _order, ...).
		template <class ModelType>
		FModelBuilder BuilderWithOptions(FApp& App)
		{
			FModelBuilder Builder = BuilderFor<ModelType>(App);
			if constexpr (requires { ModelType::_description; })
			{
				Builder.Description(ModelType::_description);
			}
			if constexpr (requires { ModelType::_order; })
			{
				Builder.Order(ModelType::_order);
			}
			if constexpr (requires { ModelType::_rec_name; })
			{
				Builder.RecName(ModelType::_rec_name);
			}
			if constexpr (requires { ModelType::_table; })
			{
				Builder.Table(ModelType::_table); // untested: a table's name shows in the database alone, where an importer from Odoo will look for it
			}
			if constexpr (requires { ModelType::_abstract; })
			{
				Builder.Abstract(ModelType::_abstract);
			}
			if constexpr (requires { ModelType::_transient; })
			{
				Builder.Transient(ModelType::_transient);
			}
			PutAccessOptions<ModelType>(Builder);
			if constexpr (requires { ModelType::_log_access; })
			{
				Builder.LogAccess(ModelType::_log_access);
			}
			if constexpr (requires { ModelType::_parent_name; })
			{
				Builder.ParentName(ModelType::_parent_name);
			}
			if constexpr (requires { ModelType::_parent_store; })
			{
				Builder.ParentStore(ModelType::_parent_store);
			}
			if constexpr (requires { ModelType::_inherits; })
			{ // {parent model, link field}: part of each record is kept on a parent record
				Builder.Delegate(ModelType::_inherits.first, ModelType::_inherits.second);
			}
			return Builder;
		}

		// Sends a model class's name, options, fields and methods to the host.
		template <class ModelType>
		void DeclareModel(FApp& App)
		{
			FModelBuilder Builder = [&App]
			{
				if constexpr (requires { typename ModelType::FExtends; })
				{ // it sees the options of the class it extends: those are not its own
					return BuilderFor<ModelType>(App);
				}
				else
				{
					return BuilderWithOptions<ModelType>(App);
				}
			}();
			if constexpr (requires { ModelType::_optional; }) // since 18; also of a class that extends another's
			{
				Builder.Optional(ModelType::_optional);
			}
			ModelType::Prototype();
			GBirth = FBirth{};
			GBirth.Builder = &Builder;
			GBirth.DeclareFor = &ModelType::LevelInfo();
			GBirth.bSet = true;
			[[maybe_unused]] const ModelType Declared = ModelType(); // its members declare themselves
		}
	} // namespace Detail

	template <class... ModelType>
	FApp& FApp::Register()
	{
		(Detail::DeclareModel<ModelType>(*this), ...);
		return *this;
	}

} // namespace Strata

// The first line of a model class. It says what holds for every model class: an object of one is made empty or by the
// engine, and never copied. One that leaves the line out works the same; cl at its highest level then notes it (C4625, C4626).
#define STRATA_MODEL_CLASS(ClassType)                \
public:                                              \
	ClassType() = default;                           \
	~ClassType() = default;                          \
	ClassType(const ClassType&) = delete;            \
	ClassType& operator=(const ClassType&) = delete; \
	ClassType(ClassType&&) = delete;                 \
	ClassType& operator=(ClassType&&) = delete;

// A name with the line it stands on: what declares a method in a class is then another member than what declares the method
// it overrides in the class that one extends.
#define STRATA_JOIN_NAMES(Left, Right) Left##Right
#define STRATA_NAME_AT(Name, Line) STRATA_JOIN_NAMES(Name, Line)

// Put above a method of a model class, with the name Odoo knows it by:
//
//   STRATA_METHOD("action_confirm", Confirm)
//   bool Confirm_Implementation()
//   {
//       ...
//   }
//
// Order.Confirm() then runs the newest override first, as a method call does
// in Odoo; the body you write is Confirm_Implementation, the way Unreal splits
// native events. To override a method and still run what it replaced, take an
// FSuper as the first parameter and call it: Super(...).
#define STRATA_METHOD(OdooName, Func)                                                                                                                   \
	::Strata::Detail::FMethodMember STRATA_NAME_AT(Func##Member, __LINE__) = this->template DeclareMethod<&ThisClass::Func##_Implementation>(OdooName); \
	template <class... ArgTypes>                                                                                                                        \
	auto Func(ArgTypes&&... Args) const                                                                                                                 \
	{                                                                                                                                                   \
		return this->template CallMethod<&ThisClass::Func##_Implementation>(std::forward<ArgTypes>(Args)...);                                           \
	}

// A method that checks records, as @api.constrains does in Odoo. It is run
// when a record is created and when one of the named fields is written, and
// throws to refuse the change:
//
//   STRATA_CONSTRAINS("_check_dates", CheckDates, "date_start", "date_end")
//   void CheckDates_Implementation()
//   {
//       for (FTask& Task : *this)
//       {
//           if (Task.DateEnd.Get() < Task.DateStart.Get()) { throw FError("A task cannot end before it starts"); }
//       }
//   }
#define STRATA_CONSTRAINS(OdooName, Func, ...)                                                                                \
	::Strata::Detail::FMethodMember STRATA_NAME_AT(Func##Watch, __LINE__) = this->DeclareConstrains(OdooName, {__VA_ARGS__}); \
	STRATA_METHOD(OdooName, Func)

// A method run on the record a form is showing, when the user changes one of
// the named fields: @api.onchange in Odoo. It sets other fields of the record;
// nothing is saved until the user saves. It may also warn the person filling in
// the form: return FVals with title, message and, when it is not a dialog, type
// "notification"; what it set still applies, and an empty FVals is no warning.
//
//   STRATA_ONCHANGE("_onchange_partner", OnchangePartner, "partner_id")
//   FVals OnchangePartner_Implementation()
//   {
//       for (FSaleOrder& Order : *this)
//       {
//           Order.Note = Order.PartnerId->Comment;
//           if (Order.AmountTotal > Order.PartnerId->CreditLimit)
//           {
//               return Env().Vals({{"title", LOCTEXT("OverLimit", "Credit limit").ToString()},
//                                  {"message", LOCTEXT("OverLimitText", "This customer is over their credit limit.").ToString()}});
//           }
//       }
//       return Env().Vals();
//   }
#define STRATA_ONCHANGE(OdooName, Func, ...)                                                                                \
	::Strata::Detail::FMethodMember STRATA_NAME_AT(Func##Watch, __LINE__) = this->DeclareOnchange(OdooName, {__VA_ARGS__}); \
	STRATA_METHOD(OdooName, Func)

// A method told of the records on which one of the named fields has changed, whoever changed it and
// however: by a write, a create or a compute method. It runs once for all of them, at the latest before
// the next search or commit. Before("field") is what a record had before.
//
//   STRATA_AFTER_CHANGE("_after_state", AfterState, "state")
//   void AfterState_Implementation()
//   {
//       for (FSaleOrder& Order : *this)
//       {
//           if (Order.State == "sale" && Order.Before("state").AsStr() == "draft") { ... }
//       }
//   }
#define STRATA_AFTER_CHANGE(OdooName, Func, ...)                                                                               \
	::Strata::Detail::FMethodMember STRATA_NAME_AT(Func##Watch, __LINE__) = this->DeclareAfterChange(OdooName, {__VA_ARGS__}); \
	STRATA_METHOD(OdooName, Func)
