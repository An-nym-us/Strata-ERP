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

#include "sdk/ModelFields.h"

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
			using FIterator = Detail::TRowIterator<Self>;
			FIterator begin() const
			{
				return FIterator(*this);
			}
			Detail::FRowEnd end() const
			{
				return {};
			}
			Self Create(std::initializer_list<std::pair<std::string_view, FValue>> Values) const
			{
				return Cast<Self>(Base::Create(*this, this->Env().Vals(Values)));
			}
			Self Search(const FDomain& Domain) const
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
				FRecordset::ForEachBatch(Conditions, BatchSize, [&Body](const FRecordset& Batch)
				{
					Self Typed = Cast<Self>(Batch);
					Body(Typed);
				});
			}
			// A copy of every record: Order.Copy({{"name", "Again"}}).
			Self Copy(std::initializer_list<std::pair<std::string_view, FValue>> Values = {}) const
			{
				return Cast<Self>(Base::Copy(*this, this->Env().Vals(Values)));
			}
			Self Browse(std::initializer_list<st_id> Ids) const
			{
				return Cast<Self>(FRecordset::Browse(Ids));
			}
			Self Exists() const
			{
				return Cast<Self>(FRecordset::Exists());
			}
			Self NameSearch(std::string_view Name, const FDomain& Conditions = FDomain(), int64_t Limit = 100) const
			{
				return Cast<Self>(Base::NameSearch(*this, Name, Conditions, Limit));
			}
			// The records the function says yes to: Orders.Filtered([](FSaleOrder& Order) { return Order.State == "draft"; }).
			template <class F>
			Self Filtered(F&& Keep) const
			{
				std::vector<st_id> Kept;
				for (auto Row = begin(); Row != end(); ++Row)
				{
					if (Keep(*Row))
					{
						Kept.push_back((*Row).Id());
					}
				}
				return Cast<Self>(FRecordset::Browse(Kept.data(), static_cast<uint32_t>(Kept.size())));
			}
			// In the order of what the function gives: Orders.Sorted([](FSaleOrder& Order) { return Order.AmountTotal.Get(); }).
			template <class F>
				requires std::is_invocable_v<F&, Self&>
			Self Sorted(F&& Key, bool bDescending = false) const
			{
				using FKeyType = std::decay_t<std::invoke_result_t<F&, Self&>>;
				std::vector<std::pair<FKeyType, st_id>> Keyed;
				for (auto Row = begin(); Row != end(); ++Row)
				{
					Keyed.emplace_back(Key(*Row), (*Row).Id());
				}
				std::stable_sort(Keyed.begin(), Keyed.end(), [bDescending](const auto& Left, const auto& Right)
				{ return bDescending ? Right.first < Left.first : Left.first < Right.first; });
				std::vector<st_id> Ordered;
				for (const auto& Entry : Keyed)
				{
					Ordered.push_back(Entry.second);
				}
				return Cast<Self>(FRecordset::Browse(Ordered.data(), static_cast<uint32_t>(Ordered.size())));
			}
			Self Sorted(std::string_view Field, bool bDescending = false) const
			{
				return Cast<Self>(FRecordset::Sorted(Field, bDescending));
			}
			// What the function gives for each record, in order: Orders.Mapped([](FSaleOrder& Order) { return Order.Name.Get(); }).
			template <class F>
				requires std::is_invocable_v<F&, Self&>
			auto Mapped(F&& Value) const
			{
				std::vector<std::decay_t<std::invoke_result_t<F&, Self&>>> Out;
				for (auto Row = begin(); Row != end(); ++Row)
				{
					Out.push_back(Value(*Row));
				}
				return Out;
			}
			FRecordset Mapped(std::string_view Path) const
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
		static inline Detail::FClassInfo SharedInfo;

		template <class Accessor>
		STRATA_INLINE Detail::TFieldDecl<Accessor> Declaration(const char* Name, FFieldSpec (*Make)())
		{
			return Detail::TFieldDecl<Accessor>(this, Name, Declaring ? new FFieldSpec(Make()) : nullptr);
		}

	public:
		using ThisClass = T;

		STRATA_INLINE TModelBase()
		{
			EnterLevel(&SharedInfo);
			if (!SharedInfo.bReady.load(std::memory_order_acquire) && !bCollecting)
			{
				Detail::PrepareClass<T>(SharedInfo);
			}
		}

		static Detail::FClassInfo& LevelInfo()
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

		STRATA_INLINE Detail::TFieldDecl<FChar> Char(const char* Name)
		{
			return Declaration<FChar>(Name, &::Strata::Char);
		}
		STRATA_INLINE Detail::TFieldDecl<FText> Text(const char* Name)
		{
			return Declaration<FText>(Name, &::Strata::Text);
		}
		STRATA_INLINE Detail::TFieldDecl<FInteger> Integer(const char* Name)
		{
			return Declaration<FInteger>(Name, &::Strata::Integer);
		}
		STRATA_INLINE Detail::TFieldDecl<FFloat> Float(const char* Name)
		{
			return Declaration<FFloat>(Name, &::Strata::Float);
		}
		STRATA_INLINE Detail::TFieldDecl<FBoolean> Boolean(const char* Name)
		{
			return Declaration<FBoolean>(Name, &::Strata::Boolean);
		}
		STRATA_INLINE Detail::TFieldDecl<FDate> Date(const char* Name)
		{
			return Declaration<FDate>(Name, &::Strata::Date);
		}
		STRATA_INLINE Detail::TFieldDecl<FDatetime> Datetime(const char* Name)
		{
			return Declaration<FDatetime>(Name, &::Strata::Datetime);
		}
		STRATA_INLINE Detail::TFieldDecl<FMonetary> Monetary(const char* Name)
		{
			return Declaration<FMonetary>(Name, &::Strata::Monetary);
		}
		STRATA_INLINE Detail::TFieldDecl<FHtml> Html(const char* Name)
		{
			return Declaration<FHtml>(Name, &::Strata::Html);
		}
		STRATA_INLINE Detail::TFieldDecl<FBinary> Binary(const char* Name)
		{
			return Declaration<FBinary>(Name, &::Strata::Binary);
		}
		STRATA_INLINE Detail::TFieldDecl<FJson> Json(const char* Name)
		{
			return Declaration<FJson>(Name, &::Strata::Json);
		}
		STRATA_INLINE Detail::TFieldDecl<FSelection> Selection(const char* Name, std::initializer_list<std::pair<std::string_view, std::string_view>> Items)
		{
			return Detail::TFieldDecl<FSelection>(this, Name, Declaring ? new FFieldSpec(::Strata::Selection(Items)) : nullptr);
		}
		// A selection another app defined, to add choices to: Selection("kind").SelectionAdd({...})
		STRATA_INLINE Detail::TFieldDecl<FSelection> Selection(const char* Name)
		{
			return Detail::TFieldDecl<FSelection>(this, Name, Declaring ? new FFieldSpec(ST_F_SELECTION) : nullptr);
		}
		STRATA_INLINE Detail::TFieldDecl<FReference> Reference(const char* Name, std::initializer_list<std::pair<std::string_view, std::string_view>> Models)
		{
			return Detail::TFieldDecl<FReference>(this, Name, Declaring ? new FFieldSpec(::Strata::Reference(Models)) : nullptr);
		}
		// A reference another app defined, to add models to: Reference("about").SelectionAdd({...})
		STRATA_INLINE Detail::TFieldDecl<FReference> Reference(const char* Name)
		{
			return Detail::TFieldDecl<FReference>(this, Name, Declaring ? new FFieldSpec(ST_F_REFERENCE) : nullptr);
		}
		STRATA_INLINE Detail::TFieldDecl<FMany2one> Many2one(const char* Name, std::string_view Comodel)
		{
			return Detail::TFieldDecl<FMany2one>(this, Name, Declaring ? new FFieldSpec(::Strata::Many2one(Comodel)) : nullptr);
		}
		// Files: a picture, one file, any number of them (base/models/ir_attachment.h). The record's rights are the files' rights.
		STRATA_INLINE Detail::TFieldDecl<FMany2one> Image(const char* Name)
		{
			return Detail::TFieldDecl<FMany2one>(this, Name, Declaring ? new FFieldSpec(::Strata::Image()) : nullptr);
		}
		STRATA_INLINE Detail::TFieldDecl<FMany2one> File(const char* Name)
		{
			return Detail::TFieldDecl<FMany2one>(this, Name, Declaring ? new FFieldSpec(::Strata::File()) : nullptr);
		}
		STRATA_INLINE Detail::TFieldDecl<FMany2many> Files(const char* Name)
		{
			return Detail::TFieldDecl<FMany2many>(this, Name, Declaring ? new FFieldSpec(::Strata::Files()) : nullptr);
		}
		STRATA_INLINE Detail::TFieldDecl<FOne2many> One2many(const char* Name, std::string_view Comodel, std::string_view Inverse = {})
		{
			return Detail::TFieldDecl<FOne2many>(this, Name, Declaring ? new FFieldSpec(::Strata::One2many(Comodel, Inverse)) : nullptr);
		}
		STRATA_INLINE Detail::TFieldDecl<FMany2many> Many2many(const char* Name, std::string_view Comodel)
		{
			return Detail::TFieldDecl<FMany2many>(this, Name, Declaring ? new FFieldSpec(::Strata::Many2many(Comodel)) : nullptr);
		}

		// ---- rules the records must keep ----

		STRATA_INLINE FConstraint Unique(std::string_view Name, std::initializer_list<std::string_view> Fields, std::string_view Message)
		{
			if (Declaring)
			{
				Declaring->Unique(Name, Fields, Message);
			}
			return {};
		}
		STRATA_INLINE FConstraint UniqueKey(std::string_view Name, std::initializer_list<std::string_view> Fields, std::string_view Message)
		{
			if (Declaring)
			{
				Declaring->UniqueKey(Name, Fields, Message);
			}
			return {};
		}
		template <class DerivedType = FDomain>
		STRATA_INLINE FConstraint Index(std::string_view Name, std::initializer_list<std::string_view> Fields, DerivedType&& Among = FDomain())
		{
			if (Declaring)
			{
				Declaring->Index(Name, Fields, FDomain(std::forward<DerivedType>(Among)));
			}
			return {};
		}
		template <class DerivedType>
		STRATA_INLINE FConstraint Check(std::string_view Name, DerivedType&& MustHold, std::string_view Message)
		{
			if (Declaring)
			{
				Declaring->Check(Name, FDomain(std::forward<DerivedType>(MustHold)), Message);
			}
			return {};
		}
		STRATA_INLINE Detail::FRuleDecl Rule(std::string_view Key, const FLocText& Sentence, FDomain LetsThrough)
		{
			return Detail::FRuleDecl{Declaring, Key, Sentence, Declaring ? std::move(LetsThrough) : FDomain(), EPerm::All, false, {}};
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
		STRATA_INLINE Detail::FMethodMember DeclareMethod(const char* Name)
		{
			using FSig = Detail::TMemberSig<decltype(FunctionPointer)>;
			if (bCollecting)
			{
				auto* Made = new typename FSig::FKey(Info->Names.emplace_back(Name).c_str());
				Made->Bind();
				Detail::TMethodSlot<FunctionPointer>::Key = Made;
			}
			if (Declaring)
			{
				Declaring->Method(*Detail::TMethodSlot<FunctionPointer>::Key, Detail::TMemberCall<FunctionPointer>{});
			}
			return {};
		}
		// Calls the method on these records: the newest override runs first.
		template <auto FunctionPointer, class... ArgTypes>
		typename Detail::TMemberSig<decltype(FunctionPointer)>::FResult CallMethod(ArgTypes&&... Args) const
		{
			using FResult = typename Detail::TMemberSig<decltype(FunctionPointer)>::FResult;
			if (!Detail::TMethodSlot<FunctionPointer>::Key)
			{
				Detail::TMemberSig<decltype(FunctionPointer)>::FClass::Prototype();
			}
			const auto* Key = Detail::TMethodSlot<FunctionPointer>::Key;
			if (!Key)                                                           // untested (never so): see below
			{                                                                   // untested: every method STRATA_METHOD declares has its key once the prototype is made
				throw FError("that method is not declared with STRATA_METHOD"); // untested: every method STRATA_METHOD declares has its key once the prototype is made
			}
			if constexpr (std::is_void_v<FResult>)
			{
				(*Key)(*this, std::forward<ArgTypes>(Args)...);
			}
			else
			{
				return FResult((*Key)(*this, std::forward<ArgTypes>(Args)...));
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
		int64_t SearchCount(const FDomain& Domain) const
		{
			return Base::SearchCount(*this, Domain);
		}
		std::string DisplayName() const
		{
			return std::string(Base::DisplayName(*this));
		}
	};

	// The base of a model class: struct FSaleOrder : TModel<FSaleOrder>.
	template <class T>
	class TModel : public Detail::TTyped<T, TModelBase<T>>
	{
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
		static inline Detail::FClassInfo SharedInfo;

	public:
		using ThisClass = DerivedType;
		using FExtends = BuiltUponType;

		STRATA_INLINE TExtend()
		{
			this->EnterLevel(&SharedInfo);
			if (!SharedInfo.bReady.load(std::memory_order_acquire) && !this->bCollecting)
			{
				Detail::PrepareClass<DerivedType>(SharedInfo);
			}
		}
		static Detail::FClassInfo& LevelInfo()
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
		const char* ModelNameOf()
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

		// Sends the options a model class states (_description, _order, ...) to the host.
		template <class ModelType>
		void DeclareOptions(FModelBuilder& Builder)
		{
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
			if constexpr (requires { ModelType::_by_code; })
			{
				Builder.ByCode(ModelType::_by_code);
			}
			if constexpr (requires { ModelType::_about_field; })
			{
				Builder.AboutField(ModelType::_about_field);
			}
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
				const std::string_view Name = ModelType::_name;
				const std::vector<std::string_view> Parents = NamesIn(ModelType::_inherit);
				// its own name among them: it adds to that model (_inherit = "res.partner, mail.thread")
				const bool bExtends = std::find(Parents.begin(), Parents.end(), Name) != Parents.end();
				FModelBuilder Builder = bExtends ? App.Extend(Name) : App.Model(Name);
				for (const std::string_view Parent : Parents)
				{
					if (Parent != Name)
					{
						Builder.Inherit(Parent);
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

		// Sends a model class's name, options, fields and methods to the host.
		template <class ModelType>
		void DeclareModel(FApp& App)
		{
			FModelBuilder Builder = BuilderFor<ModelType>(App);
			// A class made with TExtend sees the options of the class it extends: those are not its own.
			if constexpr (!requires { typename ModelType::FExtends; })
			{
				DeclareOptions<ModelType>(Builder);
			}
			ModelType::Prototype();
			GBirth = FBirth{};
			GBirth.Builder = &Builder;
			GBirth.DeclareFor = &ModelType::LevelInfo();
			GBirth.bSet = true;
			ModelType Declared; // its members declare themselves
			(void)Declared;
		}
	} // namespace Detail

	template <class... ModelType>
	FApp& FApp::Register()
	{
		(Detail::DeclareModel<ModelType>(*this), ...);
		return *this;
	}

} // namespace Strata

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
#define STRATA_METHOD(OdooName, Func)                                                                                         \
	::Strata::Detail::FMethodMember Func##Member = this->template DeclareMethod<&ThisClass::Func##_Implementation>(OdooName); \
	template <class... ArgTypes>                                                                                              \
	auto Func(ArgTypes&&... Args) const                                                                                       \
	{                                                                                                                         \
		return this->template CallMethod<&ThisClass::Func##_Implementation>(std::forward<ArgTypes>(Args)...);                 \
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
#define STRATA_CONSTRAINS(OdooName, Func, ...)                                                      \
	::Strata::Detail::FMethodMember Func##Watch = this->DeclareConstrains(OdooName, {__VA_ARGS__}); \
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
#define STRATA_ONCHANGE(OdooName, Func, ...)                                                      \
	::Strata::Detail::FMethodMember Func##Watch = this->DeclareOnchange(OdooName, {__VA_ARGS__}); \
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
#define STRATA_AFTER_CHANGE(OdooName, Func, ...)                                                     \
	::Strata::Detail::FMethodMember Func##Watch = this->DeclareAfterChange(OdooName, {__VA_ARGS__}); \
	STRATA_METHOD(OdooName, Func)
