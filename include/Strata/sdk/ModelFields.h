// The fields of a model class as its members: they read like the value they hold and are assigned like one.
// Apps include Model.h (or BaseModels.h), never this file.
#pragma once

#include "ModelBasics.h" // IWYU pragma: export

namespace Strata
{

	// ---- field members -------------------------------------------------------------

	// A field holding one plain value. Reads like the value and is assigned like one:
	//   if (Order.Amount > 100.0) { Order.State = "sale"; }
	template <class ValueType, uint32_t Kind>
	class TValueField : public Detail::TFieldMember<ValueType>
	{
	public:
		STRATA_INLINE TValueField(Detail::TFieldDecl<TValueField>& Declaration)
			: Detail::TFieldMember<ValueType>(std::move(Declaration))
		{
		}
		STRATA_INLINE TValueField(Detail::TFieldDecl<TValueField>&& Declaration)
			: Detail::TFieldMember<ValueType>(std::move(Declaration))
		{
		}
		TValueField(const TValueField&) = delete;
		TValueField(TValueField&&) = delete;
		~TValueField() = default;
		[[nodiscard]] ValueType Get() const
		{
			return this->Owner().Get(this->Key->Field);
		}
		operator ValueType() const
		{
			return Get();
		}
		const TValueField& operator=(std::type_identity_t<ValueType> NewValue) const
		{
			this->Owner().Set(this->Key->Field, NewValue);
			return *this;
		}
		template <Detail::CNoValueOf<ValueType> OtherType>
		const TValueField& operator=(const OtherType& Value) const = delete;
		// Between two of the same field. Where the record's variable is const, the first one above takes the value.
		TValueField& operator=(const TValueField& Other)
		{
			this->operator=(Other.Get()); // onto itself too: that is a write, as in Odoo
			return *this;
		}
		TValueField& operator=(TValueField&& Other) noexcept(false)
		{
			return *this = std::as_const(Other);
		}
		template <class OtherType>
			requires(!std::derived_from<OtherType, Detail::TFieldMember<ValueType>>) && requires(ValueType Mine, const OtherType& Theirs) { Mine == Theirs; }
		friend bool operator==(const TValueField& Left, const OtherType& Right)
		{
			return Detail::IsExactly(Left.Get(), Right);
		}
		friend bool operator==(const TValueField& Left, const TValueField& Right)
		{
			return Detail::IsExactly(Left.Get(), Right.Get());
		}

		// Text fields join with text:  "Hello " + Partner.Name
		operator std::string() const
			requires std::same_as<ValueType, std::string_view>
		{
			return std::string(Get());
		}
		friend std::string operator+(std::string Left, const TValueField& Right)
			requires std::same_as<ValueType, std::string_view>
		{
			Left.append(Right.Get());
			return Left;
		}
		friend std::string operator+(const TValueField& Left, std::string_view Right)
			requires std::same_as<ValueType, std::string_view>
		{
			std::string Out(Left.Get());
			Out.append(Right);
			return Out;
		}
		friend std::string operator+(const TValueField& Left, const TValueField& Right)
			requires std::same_as<ValueType, std::string_view>
		{
			std::string Out(Left.Get());
			Out.append(Right.Get());
			return Out;
		}
	};
	using FBoolean = TValueField<bool, ST_F_BOOL>;
	using FInteger = TValueField<int64_t, ST_F_INT>;
	using FFloat = TValueField<double, ST_F_FLOAT>;
	using FChar = TValueField<std::string_view, ST_F_CHAR>;
	using FText = TValueField<std::string_view, ST_F_TEXT>;
	using FSelection = TValueField<std::string_view, ST_F_SELECTION>;
	using FDate = TValueField<FDateValue, ST_F_DATE>;             // Order.DateOrder = Today();
	using FDatetime = TValueField<FDatetimeValue, ST_F_DATETIME>; // Order.ConfirmedAt = Now();
	using FMonetary = TValueField<double, ST_F_MONETARY>;
	using FHtml = TValueField<std::string_view, ST_F_HTML>;
	using FBinary = TValueField<std::string_view, ST_F_BINARY>;
	using FJson = TValueField<std::string_view, ST_F_JSON>;

	// A link to one record of another model. Reads as that record (empty when there is none).
	class FMany2one : public Detail::TFieldMember<FRecordset>
	{
	public:
		STRATA_INLINE FMany2one(Detail::TFieldDecl<FMany2one>& Declaration)
			: Detail::TFieldMember<FRecordset>(std::move(Declaration))
		{
		}
		STRATA_INLINE FMany2one(Detail::TFieldDecl<FMany2one>&& Declaration)
			: Detail::TFieldMember<FRecordset>(std::move(Declaration))
		{
		}
		FMany2one(const FMany2one&) = delete;
		FMany2one(FMany2one&&) = delete;
		~FMany2one() = default;
		[[nodiscard]] FRecordset Get() const
		{
			return Owner().Get(Key->Field);
		}
		operator FRecordset() const
		{
			return Get();
		}
		// The linked record's id; 0 when there is none.
		[[nodiscard]] st_id Id() const
		{
			const FRecordset Linked = Get();
			return Linked.IsEmpty() ? 0 : Linked.Id();
		}
		explicit operator bool() const
		{
			return Id() != 0;
		}
		// The linked record as an object of a model class.
		template <class ModelType>
		ModelType As() const
		{
			return Cast<ModelType>(Get());
		}
		const FMany2one& operator=(const FRecordset& Record) const
		{
			if (!Record.IsEmpty())
			{
				Record.EnsureOne(); // two are not one: refused, as in Odoo
			}
			Owner().Set(Key->Text, Record.IsEmpty() ? FValue() : FValue::Ref(Record.Id()));
			return *this;
		}
		// Between two of the same field. Where the record's variable is const, the one above takes the value.
		FMany2one& operator=(const FMany2one& Other)
		{
			this->operator=(Other.Get()); // onto itself too: that is a write, as in Odoo
			return *this;
		}
		FMany2one& operator=(FMany2one&& Other) noexcept(false)
		{
			return *this = std::as_const(Other);
		}
	};

	// The same, knowing the class of the record it links to, so its fields and
	// methods follow with an arrow as in Odoo:  Order.PartnerId->CreditLimit
	template <class ModelType>
	class TMany2one : public FMany2one
	{
		struct FHolder
		{
			ModelType Record;

			explicit FHolder(const FRecordset& Linked)
				: Record(Cast<ModelType>(Linked))
			{
			}
			FHolder(const FHolder&) = delete;
			FHolder& operator=(const FHolder&) = delete;
			FHolder(FHolder&&) = delete;
			FHolder& operator=(FHolder&&) = delete;
			~FHolder() = default;
			ModelType* operator->() noexcept
			{
				return &Record;
			}
		};

	public:
		STRATA_INLINE TMany2one(Detail::TFieldDecl<FMany2one>& Declaration)
			: FMany2one(Declaration)
		{
		}
		STRATA_INLINE TMany2one(Detail::TFieldDecl<FMany2one>&& Declaration)
			: FMany2one(std::move(Declaration))
		{
		}
		TMany2one(const TMany2one&) = delete;
		TMany2one(TMany2one&&) = delete;
		~TMany2one() = default;
		FHolder operator->() const
		{
			return FHolder(Get());
		}
		using FMany2one::operator=;
		TMany2one& operator=(const TMany2one& Other)
		{
			this->operator=(Other.Get());
			return *this;
		}
		TMany2one& operator=(TMany2one&& Other) noexcept(false)
		{
			return *this = std::as_const(Other);
		}
	};

	// A link to one record of any of the models the field names. Reads as that record: empty when there
	// is none, or when it is gone. Its Model() says which model it is of.
	class FReference : public Detail::TFieldMember<FRecordset>
	{
	public:
		STRATA_INLINE FReference(Detail::TFieldDecl<FReference>& Declaration)
			: Detail::TFieldMember<FRecordset>(std::move(Declaration))
		{
		}
		STRATA_INLINE FReference(Detail::TFieldDecl<FReference>&& Declaration)
			: Detail::TFieldMember<FRecordset>(std::move(Declaration))
		{
		}
		FReference(const FReference&) = delete;
		FReference(FReference&&) = delete;
		~FReference() = default;
		[[nodiscard]] FRecordset Get() const
		{
			return Owner().Related(Key->Text);
		}
		operator FRecordset() const
		{
			return Get();
		}
		explicit operator bool() const
		{
			return !Get().IsEmpty();
		}
		const FReference& operator=(const FRecordset& Record) const
		{
			if (!Record.IsEmpty())
			{
				Record.EnsureOne();
			}
			const std::string To = Record.IsEmpty() ? std::string() : Record.Model() + "," + std::to_string(Record.Id());
			Owner().Set(Key->Text, To.empty() ? FValue() : FValue(std::string_view(To)));
			return *this;
		}
		// Between two of the same field. Where the record's variable is const, the one above takes the value.
		FReference& operator=(const FReference& Other)
		{
			this->operator=(Other.Get()); // onto itself too: that is a write, as in Odoo
			return *this;
		}
		FReference& operator=(FReference&& Other) noexcept(false)
		{
			return *this = std::as_const(Other);
		}
	};

	// The records linked to this one: a one2many or a many2many.
	template <uint32_t Kind>
	class TManyField : public Detail::TFieldMember<FRecordset>
	{
	public:
		STRATA_INLINE TManyField(Detail::TFieldDecl<TManyField>& Declaration)
			: Detail::TFieldMember<FRecordset>(std::move(Declaration))
		{
		}
		STRATA_INLINE TManyField(Detail::TFieldDecl<TManyField>&& Declaration)
			: Detail::TFieldMember<FRecordset>(std::move(Declaration))
		{
		}
		TManyField(const TManyField&) = delete;
		TManyField(TManyField&&) = delete;
		~TManyField() = default;
		[[nodiscard]] FRecordset Get() const
		{
			return Owner().Get(Key->Field);
		}
		operator FRecordset() const
		{
			return Get();
		}
		[[nodiscard]] uint32_t Num() const
		{
			return Get().Num();
		}
		[[nodiscard]] bool IsEmpty() const
		{
			return Get().IsEmpty();
		}
		// The linked records as objects of a model class.
		template <class ModelType>
		ModelType As() const
		{
			return Cast<ModelType>(Get());
		}
		// The total of one of their fields, by name: Order.LineIds.Sum("price")
		[[nodiscard]] double Sum(const std::string_view& Field) const
		{
			double Total = 0;
			for (const FRecordset&& Record : Get())
			{
				Total += Record.Get(Field).AsFloat();
			}
			return Total;
		}
		// Replaces the list.
		const TManyField& operator=(const FRecordset& Records) const
		{
			Owner().Set(Key->Text, FValue::Ids(Records));
			return *this;
		}
		// Between two of the same field. Where the record's variable is const, the one above takes the value.
		TManyField& operator=(const TManyField& Other)
		{
			this->operator=(Other.Get()); // onto itself too: that is a write, as in Odoo
			return *this;
		}
		TManyField& operator=(TManyField&& Other) noexcept(false)
		{
			return *this = std::as_const(Other);
		}
	};
	using FOne2many = TManyField<ST_F_ONE2MANY>;
	using FMany2many = TManyField<ST_F_MANY2MANY>;

	// The same, knowing the class of the records it lists:
	//   for (FSaleOrderLine& Line : Order.LineIds) { ... }
	//   Order.LineIds.Sum(&FSaleOrderLine::Price)
	template <class ModelType, uint32_t Kind>
	class TTypedMany : public TManyField<Kind>
	{
	public:
		STRATA_INLINE TTypedMany(Detail::TFieldDecl<TManyField<Kind>>& Declaration)
			: TManyField<Kind>(Declaration)
		{
		}
		STRATA_INLINE TTypedMany(Detail::TFieldDecl<TManyField<Kind>>&& Declaration)
			: TManyField<Kind>(std::move(Declaration))
		{
		}
		TTypedMany(const TTypedMany&) = delete;
		TTypedMany(TTypedMany&&) = delete;
		~TTypedMany() = default;
		[[nodiscard]] auto begin() const
		{
			return Detail::TRowIterator<ModelType>(this->Get());
		}
		[[nodiscard]] auto end() const noexcept
		{
			return Detail::FRowEnd{};
		}
		// Straight from the column: no record is visited one by one.
		[[nodiscard]] double Sum(FFloat ModelType::* Member) const
		{
			if (!static_cast<bool>(Member))
			{
				Detail::NothingPointedAt();
			}
			return this->Get().Sum((ModelType::Prototype().*Member).FieldKey());
		}
		using TManyField<Kind>::Sum;
		using TManyField<Kind>::operator=;
		TTypedMany& operator=(const TTypedMany& Other)
		{
			this->operator=(Other.Get());
			return *this;
		}
		TTypedMany& operator=(TTypedMany&& Other) noexcept(false)
		{
			return *this = std::as_const(Other);
		}
	};
	template <class ModelType>
	using TOne2many = TTypedMany<ModelType, ST_F_ONE2MANY>;
	template <class ModelType>
	using TMany2many = TTypedMany<ModelType, ST_F_MANY2MANY>;

} // namespace Strata
