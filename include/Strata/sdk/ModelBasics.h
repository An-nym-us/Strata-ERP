// What the model classes of Model.h are built from: how a model object comes to life and is set up for a call,
// Super(...), and the rules of a model. Apps include Model.h (or BaseModels.h), never this file.
#pragma once

#include "Strata/Base.h" // IWYU pragma: export

#include <algorithm>
#include <atomic>
#include <concepts>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iterator>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <tuple>
#include <vector>

// The small steps of setting up a model object must not become function calls.
#ifdef _MSC_VER
#	define STRATA_INLINE __forceinline
#else
#	define STRATA_INLINE inline __attribute__((always_inline))
#endif

namespace Strata
{
	template <class T>
	class TModel;
	template <class ModelType>
	ModelType Cast(const FRecordset& Records);

	namespace Detail
	{
		// What a field member of a model class points at: one per member, made
		// once and kept as long as its library is loaded.
		struct FMemberKeyBase
		{
			size_t Offset = 0; // where the member sits inside its model object
			const char* Text = nullptr;
		};
		template <class ValueType>
		struct TMemberKey : FMemberKeyBase
		{
			TField<ValueType> Field;
			explicit TMemberKey(const char* FieldName)
				: Field(FieldName)
			{
				Text = FieldName;
				Field.Bind();
			}
		};

		// What the model classes of one library leave behind: made as the first of them names its fields, and given back when the
		// library is let go or the program ends. One lock for all of them: naming the fields of a class may name those of others.
		// review: that EndClasses runs when a library is let go, not only at the end of the program (atexit of a library's own).
		struct FClassesOfLibrary
		{
			std::recursive_mutex Mutex{};
			std::vector<std::shared_ptr<const void>> Kept{};

			FClassesOfLibrary() = default;
			FClassesOfLibrary(const FClassesOfLibrary&) = delete;
			FClassesOfLibrary& operator=(const FClassesOfLibrary&) = delete;
			FClassesOfLibrary(FClassesOfLibrary&&) = delete;
			FClassesOfLibrary& operator=(FClassesOfLibrary&&) = delete;
			~FClassesOfLibrary() = default;
		};

		inline void EndClasses() noexcept
		{
			const std::unique_ptr<FClassesOfLibrary> Ended(GClasses.exchange(nullptr));
		}
		inline FClassesOfLibrary& ClassesOfLibrary()
		{
			FClassesOfLibrary* Now = GClasses.load();
			if (Now == nullptr)
			{
				std::unique_ptr<FClassesOfLibrary> Made = std::make_unique<FClassesOfLibrary>();
				if (GClasses.compare_exchange_strong(Now, Made.get())) // untested (always so): two threads may be the first at once
				{
					Now = Made.release();
					static_cast<void>(std::atexit(&EndClasses)); // untested: only the address sanitizer sees memory that is lost with a library; refused, it stays to the end
				}
			}
			return *Now;
		}

		// What a model class knows of itself: it stands ready in the library, and what it points to is the library's.
		struct FClassInfo
		{
			std::atomic<bool> bReady{false};
			bool bPreparing = false;
			TListView<const FMemberKeyBase* const> Fields{};
			std::vector<const FMemberKeyBase*>* Found = nullptr; // the same, as they are found
			const void* Proto = nullptr;                         // an object of the class that is never used for records: its members name the fields

			constexpr FClassInfo() = default;
			FClassInfo(const FClassInfo&) = delete;
			FClassInfo& operator=(const FClassInfo&) = delete;
			FClassInfo(FClassInfo&&) = delete;
			FClassInfo& operator=(FClassInfo&&) = delete;
			~FClassInfo() = default;

			// Makes something this library keeps, where it is, as long as it is loaded.
			template <class T, class... ArgumentTypes>
			static T& Keep(ArgumentTypes&&... Arguments)
			{
				std::shared_ptr<T> Made = std::make_shared<T>(std::forward<ArgumentTypes>(Arguments)...);
				T& There = *Made;
				ClassesOfLibrary().Kept.push_back(std::move(Made));
				return There;
			}
			static const char* KeepName(const char* Name)
			{
				return Keep<std::string>(Name).c_str();
			}
		};

		// The part of a model object that does not depend on its class.
		class FModelCore : public FRecordset
		{
			FModelBuilder* Builder = nullptr;
			FClassInfo* DeclareFor = nullptr;
			FClassInfo* CollectFor = nullptr;

		public:
			// These hold for the class whose members are being set up right now:
			// a class that extends another is set up in two steps, base first.
			FModelBuilder* Declaring = nullptr;
			FClassInfo* SettingUp = nullptr;
			uint32_t NextField = 0;
			bool bCollecting = false;

			STRATA_INLINE FModelCore() noexcept
			{
				if (GBirth.bSet)
				{
					const FBirth Birth = GBirth;
					GBirth = FBirth{};
					static_cast<FRecordset&>(*this) = FRecordset(Birth.Env, Birth.RawRecords);
					Builder = Birth.Builder;
					DeclareFor = Birth.DeclareFor;
					CollectFor = Birth.CollectFor;
				}
			}
			FModelCore(const FModelCore&) = delete;
			FModelCore& operator=(const FModelCore&) = delete;
			FModelCore(FModelCore&&) = delete;
			FModelCore& operator=(FModelCore&&) = delete;
			~FModelCore() = default;

			// The members that follow belong to the class `Level` describes.
			STRATA_INLINE void EnterLevel(FClassInfo* Level) noexcept
			{
				SettingUp = Level;
				NextField = 0;
				bCollecting = CollectFor == Level;
				Declaring = DeclareFor == Level ? Builder : nullptr;
			}
			// Points this object at other records. (Assigning one model object to another is not possible: use this, or a new variable.)
			STRATA_INLINE void Rebind(const FRecordset& Records) noexcept
			{
				static_cast<FRecordset&>(*this) = Records;
			}
		};

		// The first object of a class in a program names its fields and methods, once.
		template <class ClassType>
		void PrepareClass(FClassInfo& Info)
		{
			const std::scoped_lock<std::recursive_mutex> ClassLock(ClassesOfLibrary().Mutex);
			if (Info.bReady.load() || Info.bPreparing)
			{
				return;
			}
			Info.Found = &FClassInfo::Keep<std::vector<const FMemberKeyBase*>>(); // before the mark: without memory for it, the next one tries again
			Info.bPreparing = true;
			GBirth = FBirth{};
			GBirth.CollectFor = &Info;
			GBirth.bSet = true;
			try
			{
				Info.Proto = &FClassInfo::Keep<ClassType>();
			}
			catch (...)
			{
				GBirth = FBirth{};
				Info.bPreparing = false;
				throw;
			}
			Info.bPreparing = false;
			Info.bReady.store(true);
		}

		// Walks records one at a time, as objects of the model class C.
		struct FRowEnd
		{
		};
		template <class ClassType>
		class TRowIterator
		{
			ClassType Row{};
			FRecordset All;
			uint32_t Index = 0;

		public:
			explicit TRowIterator(const FRecordset& Records)
				: All(Records)
			{
				if (All.Num() > 0)
				{
					Row.Rebind(All[0]);
				}
			}
			TRowIterator(const TRowIterator&) = delete;
			TRowIterator& operator=(const TRowIterator&) = delete;
			TRowIterator(TRowIterator&&) = delete;
			TRowIterator& operator=(TRowIterator&&) = delete;
			~TRowIterator() = default;
			ClassType& operator*() noexcept
			{
				return Row;
			}
			TRowIterator& operator++()
			{
				if (++Index < All.Num())
				{
					Row.Rebind(All[Index]);
				}
				return *this;
			}
			bool operator!=(FRowEnd /*unused*/) const noexcept
			{
				return Index < All.Num();
			}
		};

		template <class Accessor>
		struct TFieldDecl
		{
			FModelCore* Owner;
			const char* Name;
			std::unique_ptr<FFieldSpec> Spec; // only while the class is being declared

			STRATA_INLINE TFieldDecl(FModelCore* Core, const char* Text, std::unique_ptr<FFieldSpec> Made) noexcept
				: Owner(Core), Name(Text), Spec(std::move(Made))
			{
			}
			TFieldDecl(const TFieldDecl&) = delete;
			TFieldDecl(TFieldDecl&&) noexcept = default;
			TFieldDecl& operator=(const TFieldDecl&) = delete;
			TFieldDecl& operator=(TFieldDecl&&) = delete;
			~TFieldDecl() = default;

			// The options Odoo's fields take, under the same names where C++ allows.
			STRATA_INLINE TFieldDecl& Required(bool bOn = true)
			{
				if (Spec)
				{
					Spec->Required(bOn);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& Readonly(bool bOn = true)
			{
				if (Spec)
				{
					Spec->Readonly(bOn);
				}
				return *this;
			}
			// The label people see (Odoo: string="...").
			STRATA_INLINE TFieldDecl& String(std::string_view Text)
			{
				if (Spec)
				{
					Spec->Label(Text);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& Help(std::string_view Text)
			{
				if (Spec)
				{
					Spec->Help(Text);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& Default(FValue GivenValue)
			{
				if (Spec)
				{
					Spec->Default(GivenValue);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& OnDelete(st_ondelete What)
			{
				if (Spec)
				{
					Spec->OnDelete(What);
				}
				return *this;
			}
			// A method that gives the default: DefaultFrom("_default_date").
			STRATA_INLINE TFieldDecl& DefaultFrom(std::string_view Method)
			{
				if (Spec)
				{
					Spec->DefaultFrom(Method);
				}
				return *this;
			}
			// For a computed field that is not stored: the method that turns a condition on it into conditions on
			// other fields, FValue(int64_t Comparison, FValue Wanted): Search("_search_is_late").
			STRATA_INLINE TFieldDecl& Search(std::string_view Method)
			{
				if (Spec)
				{
					Spec->Search(Method);
				}
				return *this;
			}
			// A method that gives the columns of a board grouped by this link: GroupExpand("_read_group_stage_ids").
			STRATA_INLINE TFieldDecl& GroupExpand(std::string_view Method)
			{
				if (Spec)
				{
					Spec->GroupExpand(Method);
				}
				return *this;
			}
			// What the field was called in older versions of the app, the latest name first: an upgrade moves its values.
			STRATA_INLINE TFieldDecl& RenamedFrom(std::initializer_list<std::string_view> Names)
			{
				if (Spec)
				{
					Spec->RenamedFrom(Names);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& Digits(int Decimals)
			{
				if (Spec)
				{
					Spec->Digits(Decimals);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& Size(int Characters)
			{
				if (Spec)
				{
					Spec->Size(Characters);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& Index(bool bOn = true)
			{
				if (Spec)
				{
					Spec->Index(bOn);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& TextIndex(bool bOn = true)
			{
				if (Spec)
				{
					Spec->TextIndex(bOn);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& Copy(bool bOn = true)
			{
				if (Spec)
				{
					Spec->Copy(bOn);
				}
				return *this;
			}
			// Never sent, searched or written from outside: a password, a key, a token's hash.
			STRATA_INLINE TFieldDecl& Secret(bool bOn = true)
			{
				if (Spec)
				{
					Spec->Secret(bOn);
				}
				return *this;
			}
			// The roles that see the field (Odoo's groups=); for everyone else it is not there.
			STRATA_INLINE TFieldDecl& Groups(std::string_view Roles)
			{
				if (Spec)
				{
					Spec->Groups(Roles);
				}
				return *this;
			}
			// A link held to records that every one of the record's companies shares (Odoo's check_company).
			STRATA_INLINE TFieldDecl& CheckCompany(bool bOn = true)
			{
				if (Spec)
				{
					Spec->CheckCompany(bOn);
				}
				return *this;
			}
			// On a mixin's One2many: a table of its own for each model that takes the mixin.
			STRATA_INLINE TFieldDecl& ModelsWith(std::string_view Mixin)
			{
				if (Spec)
				{
					Spec->ModelsWith(Mixin);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& OwnTable(bool bOn = true)
			{
				if (Spec)
				{
					Spec->OwnTable(bOn);
				}
				return *this;
			}
			// The record's chatter tells every change of the field (Odoo's tracking=True).
			STRATA_INLINE TFieldDecl& Tracking(bool bOn = true)
			{
				if (Spec)
				{
					Spec->Tracking(bOn);
				}
				return *this;
			}
			// The people this link to res.users names follow the record, and the newly named are told.
			STRATA_INLINE TFieldDecl& Assigns(bool bOn = true)
			{
				if (Spec)
				{
					Spec->Assigns(bOn);
				}
				return *this;
			}
			// Kept beside the record: writing nothing else leaves its write_date and write_uid as they are.
			STRATA_INLINE TFieldDecl& Aside(bool bOn = true)
			{
				if (Spec)
				{
					Spec->Aside(bOn);
				}
				return *this;
			}
			// A setting with one value for the whole database, not one per company.
			STRATA_INLINE TFieldDecl& ForDatabase(bool bOn = true)
			{
				if (Spec)
				{
					Spec->ForDatabase(bOn);
				}
				return *this;
			}
			// The ir.config_parameter key a setting takes the place of.
			STRATA_INLINE TFieldDecl& Replaces(std::string_view ReplacedKey)
			{
				if (Spec)
				{
					Spec->Replaces(ReplacedKey);
				}
				return *this;
			}
			// The role name everyone passes while a yes-or-no setting is on (Odoo's implied_group).
			STRATA_INLINE TFieldDecl& ImpliedGroup(std::string_view Role)
			{
				if (Spec)
				{
					Spec->ImpliedGroup(Role);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& CurrencyField(std::string_view Field)
			{
				if (Spec)
				{
					Spec->CurrencyField(Field);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& Domain(std::string_view Text)
			{
				if (Spec)
				{
					Spec->Domain(Text);
				}
				return *this;
			}
			// The method that works the value out, by its Odoo name: "_compute_total".
			STRATA_INLINE TFieldDecl& Compute(std::string_view Method)
			{
				if (Spec)
				{
					Spec->Attr("compute", FValue(Method));
				}
				return *this;
			}
			// The method that carries a value given for a computed field over to what it is worked out from.
			STRATA_INLINE TFieldDecl& Inverse(std::string_view Method)
			{
				if (Spec)
				{
					Spec->Inverse(Method);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& DependsContext(std::initializer_list<std::string_view> Keys)
			{
				if (Spec)
				{
					Spec->DependsContext(Keys);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& DependsOnModels(std::initializer_list<std::string_view> Models) // since 19
			{
				if (Spec)
				{
					Spec->DependsOnModels(Models);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& Depends(std::initializer_list<std::string_view> Paths)
			{
				if (Spec)
				{
					Spec->Depends(Paths);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& Store(bool bOn = true)
			{
				if (Spec)
				{
					Spec->Stored(bOn);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& SumOf(std::string_view Children, std::string_view Number)
			{
				if (Spec)
				{
					Spec->SumOf(Children, Number);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& CountOf(std::string_view Children)
			{
				if (Spec)
				{
					Spec->CountOf(Children);
				}
				return *this;
			}
			// The value of a field on a linked record: Related("partner_id.email").
			TFieldDecl& Related(std::string_view Path)
			{
				if (Spec)
				{
					Spec->Type = ST_F_RELATED; // whatever it was declared as, its kind is that of the field it shows
					Spec->Attr("related", FValue(Path));
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& Relation(std::string_view Table, std::string_view Column1 = {}, std::string_view Column2 = {})
			{
				if (Spec)
				{
					Spec->Relation(Table, Column1, Column2);
				}
				return *this;
			}
			STRATA_INLINE TFieldDecl& SelectionAdd(std::initializer_list<std::pair<std::string_view, std::string_view>> Items)
			{
				if (Spec)
				{
					Spec->SelectionAdd(Items);
				}
				return *this;
			}
		};

		// Shared by every field member: finds its key, and declares the field when asked to.
		template <class ValueType>
		class TFieldMember
		{
		protected:
			const TMemberKey<ValueType>* Key = nullptr;

			template <class Accessor>
			STRATA_INLINE explicit TFieldMember(TFieldDecl<Accessor> Declaration)
			{
				FModelCore& Core = *Declaration.Owner;
				const uint32_t Index = Core.NextField++;
				if (Core.bCollecting)
				{
					auto& Made = FClassInfo::Keep<TMemberKey<ValueType>>(FClassInfo::KeepName(Declaration.Name));
					Made.Offset = BytesBetween(&Core, this);
					Core.SettingUp->Found->push_back(&Made);
					Core.SettingUp->Fields = *Core.SettingUp->Found;
				}
				Key = static_cast<const TMemberKey<ValueType>*>(Core.SettingUp->Fields.at(Index));
				if (Declaration.Spec)
				{
					Core.Declaring->Field(Declaration.Name, *Declaration.Spec);
					Declaration.Spec.reset();
				}
			}

			// The record this member belongs to.
			[[nodiscard]] const FModelCore& Owner() const noexcept
			{
				return HolderOf<FModelCore>(this, Key->Offset);
			}

		public:
			TFieldMember(const TFieldMember&) = delete;

			[[nodiscard]] const TField<ValueType>& FieldKey() const noexcept
			{
				return Key->Field;
			}
			[[nodiscard]] const char* FieldName() const noexcept
			{
				return Key->Text;
			}
		};

		// A method is written with plain C++ types; text crosses to the host as a view of it.
		template <class OtherType>
		struct TWire
		{
			using FType = OtherType;
		};
		template <>
		struct TWire<std::string>
		{
			using FType = std::string_view;
		};

		// What Super() may be handed, as the type the host passes on.
		template <class OtherType>
		struct TSuperArg
		{
			using FType = std::conditional_t<std::is_same_v<OtherType, bool>, bool,
			                                 std::conditional_t<std::is_integral_v<OtherType>, int64_t,
			                                                    std::conditional_t<std::is_floating_point_v<OtherType>, double,
			                                                                       std::conditional_t<std::is_convertible_v<OtherType, std::string_view>, std::string_view,
			                                                                                          std::conditional_t<std::is_base_of_v<FRecordset, OtherType>, FRecordset, OtherType>>>>>;
		};

		// What a method is handed, as it came; a text written out in the code as the pointer to its first letter.
		template <class OtherType>
		constexpr decltype(auto) AsHanded(OtherType&& Value) noexcept
		{
			using FHanded = std::remove_cvref_t<OtherType>;
			if constexpr (std::is_array_v<FHanded>)
			{
				return std::data(Value);
			}
			else if constexpr (std::is_same_v<FHanded, std::string_view>)
			{
				return std::string_view(Value); // a view is handed on as itself, not as where it stands
			}
			else if constexpr (std::is_base_of_v<FRecordset, FHanded>)
			{
				return static_cast<const FRecordset&>(Value); // of an object of a model's class the records alone: what it is made of stays here
			}
			else
			{
				return std::forward<OtherType>(Value);
			}
		}
	} // namespace Detail

	// What Super(...) gives back inside a method. It turns into whatever the
	// method returns, so it is written without naming a type:
	//   return Super(Vals);      std::string Text = Super();      Super();
	// Give a number a name before doing sums with it:  int64_t Before = Super(Count);
	template <class... ArgumentTypes>
	class TSuperResult
	{
		st_call* Frame;
		uint64_t MethodSignature;
		std::tuple<ArgumentTypes...> Args;
		bool bRan = false;

		template <class WireType>
		STRATA_INLINE WireType Run()
		{
			if (MethodSignature != Detail::Signature<WireType, ArgumentTypes...>())
			{
				throw FError("Super() is used as another type than the method returns, or with other arguments than it takes");
			}
			bRan = true;
			return std::apply([this](const ArgumentTypes&... Each)
			{
				return TCall<WireType(ArgumentTypes...)>(Frame).Super(Each...);
			}, Args);
		}
		// The result is not used: run it all the same, whatever it gives back.
		void RunDiscarded()
		{
			const uint64_t ResultCode = MethodSignature & 15U;
			if (ResultCode == TAbi<void>::Code)
			{
				Run<void>();
			}
			else if (ResultCode == TAbi<bool>::Code)
			{
				std::ignore = Run<bool>();
			}
			else if (ResultCode == TAbi<int64_t>::Code)
			{
				std::ignore = Run<int64_t>();
			}
			else if (ResultCode == TAbi<double>::Code)
			{
				std::ignore = Run<double>();
			}
			else if (ResultCode == TAbi<std::string_view>::Code)
			{
				std::ignore = Run<std::string_view>();
			}
			else if (ResultCode == TAbi<FValue>::Code)
			{
				std::ignore = Run<FValue>();
			}
			else if (ResultCode == TAbi<FVals>::Code)
			{
				std::ignore = Run<FVals>();
			}
			else
			{
				std::ignore = Run<FRecordset>();
			}
		}

	public:
		template <class... ArgTypes>
		STRATA_INLINE TSuperResult(st_call* Call, uint64_t Code, ArgTypes&&... Values) noexcept(std::is_nothrow_constructible_v<std::tuple<ArgumentTypes...>, ArgTypes...>)
			: Frame(Call), MethodSignature(Code), Args(std::forward<ArgTypes>(Values)...)
		{
		}
		TSuperResult(const TSuperResult&) = delete;
		TSuperResult(TSuperResult&&) = delete;
		TSuperResult& operator=(const TSuperResult&) = delete;
		TSuperResult& operator=(TSuperResult&&) = delete;
		STRATA_INLINE ~TSuperResult() noexcept(false)
		{
			if (!bRan && std::uncaught_exceptions() == 0)
			{
				RunDiscarded();
			}
		}
		template <class ResultType>
			requires requires { TAbi<typename Detail::TWire<ResultType>::FType>::Code; }
		STRATA_INLINE operator ResultType()
		{
			using FWire = Detail::TWire<ResultType>::FType;
			if constexpr (std::is_same_v<ResultType, std::string>)
			{
				return ResultType(Run<FWire>()); // the host passes on a view of a text
			}
			else
			{
				return Run<FWire>();
			}
		}
		// Text joins straight on:  return Super() + "!";
		friend std::string operator+(TSuperResult&& Left, const char* Right)
		{
			std::string Out = std::move(Left);
			return Out.append(Right);
		}
		friend std::string operator+(TSuperResult&& Left, const std::string& Right)
		{
			std::string Out = std::move(Left);
			return Out.append(Right);
		}
		friend std::string operator+(const char* Left, TSuperResult&& Right)
		{
			std::string Out = std::move(Right);
			return Left + Out;
		}
		friend std::string operator+(const std::string& Left, TSuperResult&& Right)
		{
			std::string Out = std::move(Right);
			return Left + Out;
		}
	};

	// A method that takes an FSuper can run the version of itself that it
	// replaced, as super() does in Odoo:
	//   std::string Greeting_Implementation(FSuper Super) { return Super() + "!"; }
	class FSuper
	{
		st_call* Frame;
		uint64_t MethodSignature;

	public:
		FSuper(st_call* Call, uint64_t Code) noexcept
			: Frame(Call), MethodSignature(Code)
		{
		}
		template <class... ArgTypes>
		STRATA_INLINE TSuperResult<typename Detail::TSuperArg<std::decay_t<ArgTypes>>::FType...> operator()(ArgTypes&&... Args) const noexcept(std::is_nothrow_constructible_v<TSuperResult<typename Detail::TSuperArg<std::decay_t<ArgTypes>>::FType...>, st_call*, uint64_t, ArgTypes...>)
		{
			return TSuperResult<typename Detail::TSuperArg<std::decay_t<ArgTypes>>::FType...>(Frame, MethodSignature, std::forward<ArgTypes>(Args)...);
		}
	};

	namespace Detail
	{
		template <class MethodSignature>
		struct TMemberSig;
		template <class ClassType, class ResultType, class... ArgumentTypes>
		struct TMemberSig<ResultType (ClassType::*)(ArgumentTypes...)>
		{
			using FClass = ClassType;
			using FResult = ResultType;
			using FKey = TMethod<typename TWire<ResultType>::FType(typename TWire<ArgumentTypes>::FType...)>;
		};
		template <class ClassType, class ResultType, class... ArgumentTypes>
		struct TMemberSig<ResultType (ClassType::*)(FSuper, ArgumentTypes...)> : TMemberSig<ResultType (ClassType::*)(ArgumentTypes...)>
		{
		};

		// The key of a method declared with STRATA_METHOD, made when its class is first used.
		template <auto FunctionPointer>
		struct TMethodSlot
		{
			static inline typename TMemberSig<decltype(FunctionPointer)>::FKey* Key = nullptr;
		};

		// One object of each model class per thread, used for every method call on that thread.
		template <class ClassType>
		STRATA_INLINE ClassType& ThreadObject()
		{
			static thread_local ClassType Object;
			return Object;
		}
		// Points the thread's object at the records of one call, and back afterwards:
		// a method may call another method of the same class on other records.
		struct FCallScope
		{
			FModelCore& Core;
			FRecordset Saved;
			STRATA_INLINE FCallScope(FModelCore& Object, st_call* Call) noexcept
				: Core(Object), Saved(Object.RawEnv(), Object.Raw())
			{
				Core.Rebind(FRecordset(Call->env, Call->self));
			}
			STRATA_INLINE ~FCallScope()
			{
				Core.Rebind(Saved);
			}
			FCallScope(const FCallScope&) = delete;
			FCallScope(FCallScope&&) = delete;
			FCallScope& operator=(const FCallScope&) = delete;
			FCallScope& operator=(FCallScope&&) = delete;
		};
		template <class ClassType, class ResultType, class Body>
		STRATA_INLINE TWire<ResultType>::FType RunMember(st_call* Frame, const Body& Call)
		{
			auto& Object = ThreadObject<ClassType>();
			const FCallScope Scope(Object, Frame);
			if constexpr (std::is_void_v<ResultType>)
			{
				Call(Object);
			}
			else if constexpr (std::is_same_v<ResultType, std::string>)
			{
				return FEnv(Frame->env).Hold(Call(Object)); // kept until the request ends
			}
			else
			{
				return Call(Object);
			}
		}

		// What the host calls for such a method.
		template <auto FunctionPointer, class MethodSignature = decltype(FunctionPointer)>
		struct TMemberCall;
		template <auto FunctionPointer, class ClassType, class ResultType, class... ArgumentTypes>
		struct TMemberCall<FunctionPointer, ResultType (ClassType::*)(ArgumentTypes...)>
		{
			using FWireResult = TWire<ResultType>::FType;
			FWireResult operator()(TCall<FWireResult(typename TWire<ArgumentTypes>::FType...)>& Self, TWire<ArgumentTypes>::FType... Args) const
			{
				return RunMember<ClassType, ResultType>(Self.Frame, [&](ClassType& Object) -> ResultType
				{
					return (Object.*FunctionPointer)(static_cast<ArgumentTypes>(Args)...);
				});
			}
		};
		template <auto FunctionPointer, class ClassType, class ResultType, class... ArgumentTypes>
		struct TMemberCall<FunctionPointer, ResultType (ClassType::*)(FSuper, ArgumentTypes...)>
		{
			using FWireResult = TWire<ResultType>::FType;
			FWireResult operator()(TCall<FWireResult(typename TWire<ArgumentTypes>::FType...)>& Self, TWire<ArgumentTypes>::FType... Args) const
			{
				static constexpr uint64_t MethodSignature = Signature<FWireResult, typename TWire<ArgumentTypes>::FType...>();
				return RunMember<ClassType, ResultType>(Self.Frame, [&](ClassType& Object) -> ResultType
				{
					return (Object.*FunctionPointer)(FSuper(Self.Frame, MethodSignature), static_cast<ArgumentTypes>(Args)...);
				});
			}
		};

		struct FMethodMember
		{
		};
		struct FConstraintMember
		{
		};

		// A record rule being declared: Rule(...) gives one, its options follow, and the
		// FRecordRule member it is assigned to hands it to the model (when the class is declared).
		struct FRuleDecl
		{
			FModelBuilder* Declaring;
			std::string_view Key;
			FLocText Sentence;
			FDomain Domain;
			EPerm Ops = EPerm::All;
			bool bGlobal = false;
			std::vector<std::pair<std::string_view, st_rule_mode>> Switches;
			std::string_view Former = {};

			// The rule "<app>.<key>" it was until now: see FModelBuilder::RuleFormerly.
			FRuleDecl& Formerly(std::string_view Id) noexcept // since 19
			{
				Former = Id;
				return *this;
			}
			// Holds for every user (Odoo's global rule): typically the company rule.
			FRuleDecl& Global() noexcept
			{
				bGlobal = true;
				return *this;
			}
			// The operations it applies to; all four unless said (Odoo).
			FRuleDecl& Perms(EPerm Which) noexcept
			{
				Ops = Which;
				return *this;
			}
			// Switched on as an allow for these roles (external ids): their users see what it lets through.
			FRuleDecl& OnFor(std::initializer_list<std::string_view> Roles)
			{
				for (std::string_view const Role : Declaring ? Roles : std::initializer_list<std::string_view>())
				{
					Switches.emplace_back(Role, ST_RULE_ALLOW);
				}
				return *this;
			}
			// Switched on as a forbid for these roles: their users, and those of every role built on them, never see it.
			FRuleDecl& ForbidFor(std::initializer_list<std::string_view> Roles)
			{
				for (std::string_view const Role : Declaring ? Roles : std::initializer_list<std::string_view>())
				{
					Switches.emplace_back(Role, ST_RULE_FORBID);
				}
				return *this;
			}
		};
	} // namespace Detail

	// A record rule (Odoo's ir.rule), declared as a member of its model's class next to the fields:
	//   FRecordRule CompanyRule = Rule("sale_order_comp_rule", LOCTEXT("RuleCompany", "Orders of the user's companies"),
	//                                  FDomain{{"company_id", ST_IN, Strata::UserCompanies}}).Global();
	//   FRecordRule Personal = Rule("sale_order_personal_rule", LOCTEXT("RulePersonal", "The user's own orders"),
	//                               FDomain{{"user_id", ST_EQ, Strata::UserId}}).OnFor({"sale.group_sale_salesman"});
	// The key is the rule's external id within the app; the sentence is what administrators read
	// and switch the rule on by. The member itself holds nothing.
	class FRecordRule
	{
	public:
		STRATA_INLINE FRecordRule(const Detail::FRuleDecl& Declaration)
		{
			if (Declaration.Declaring != nullptr)
			{
				Declaration.Declaring->Rule(Declaration.Key, Declaration.Sentence, Declaration.Domain, Declaration.Ops, Declaration.bGlobal);
				for (const auto& Switch : Declaration.Switches)
				{
					Declaration.Declaring->RuleOn(Declaration.Key, Switch.first, Switch.second);
				}
				if (!Declaration.Former.empty())
				{
					Declaration.Declaring->RuleFormerly(Declaration.Key, Declaration.Former);
				}
			}
		}
	};

	// A rule the database keeps for a model, declared as a member of its class:
	//   FConstraint NameUnique = Unique("name_uniq", {"name"}, "That name is taken");
	//   FConstraint NotNegative = Check("amount_positive", FDomain{{"amount", ST_GE, 0.0}}, "The amount cannot be negative");
	//   FConstraint QuantKey = UniqueKey("quant_key", {"product_id", "location_id", "lot_id"}, "One quant a place");
	//   FConstraint OpenMoves = Index("open_moves", {"product_id", "location_id"}, FDomain{{"state", ST_NOT_IN, ...}});
	using FConstraint = Detail::FConstraintMember;

} // namespace Strata
