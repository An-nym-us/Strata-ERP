// Strata/Base.h
//
// Methods every model has. They are implemented by the host on the built-in
// "base" model, and any app can override them on any model.
#pragma once

#include "Sdk.h" // IWYU pragma: export

#include <algorithm>

namespace Strata::Base
{

	inline constexpr TMethod<FRecordset(FVals)> Create{"create"};
	inline constexpr TMethod<bool(FVals)> Write{"write"};
	inline constexpr TMethod<bool()> Unlink{"unlink"};
	inline constexpr TMethod<FRecordset(FDomain)> Search{"search"};
	inline constexpr TMethod<int64_t(FDomain)> SearchCount{"search_count"}; // how many records a search would find; with a limit, counting stops there
	inline constexpr TMethod<std::string_view()> DisplayName{"display_name"};
	// A copy of each record, with the given values in place of the copied ones. Fields
	// declared .Copy(false) start from their default; lines are copied when their field says .Copy(true).
	inline constexpr TMethod<FRecordset(FVals)> Copy{"copy"};
	// The values a new record starts with. A model that overrides this decides them for every create.
	inline constexpr TMethod<FVals()> DefaultGet{"default_get"};
	// The records whose name has this text in it, that also meet the conditions; at most `limit` of them (0: all).
	inline constexpr TMethod<FRecordset(std::string_view, FDomain, int64_t)> NameSearch{"name_search"};
	// What a form shows after the user changed a field: the values are put on the
	// record (a new one when called on the model), the methods watching that field
	// run, and what the record then holds comes back. Nothing is saved.
	inline constexpr TMethod<FVals(FVals, std::string_view)> Onchange{"onchange"};

	// The screen a client shows for this model, as Odoo's get_view(): the XML of
	// the view with every app's changes to it applied. Asked with a view's id, or
	// 0 and a type ("form", "list", "search", "kanban") for the model's own view
	// of that type; a model without one gets a plain view made from its fields.
	// Gives {"arch", "id" (0 for a made-up view), "type", "model"}.
	inline constexpr TMethod<FVals(int64_t, std::string_view)> GetView{"get_view"};
	// The same view before anything is taken out of it for a user: its parts still say which roles they are for (groups and
	// and_groups), and nothing is translated. For an app that edits views, and only on records under Sudo(): anyone else is
	// refused, as it tells what is kept from whom. Gives what GetView gives, and "left_out": as JSON, the changes that were
	// left out of it because they do not fit (a layer's, or written optional="1"), each {"view": id, "name": of the view,
	// "change": which of its changes, the first being 0, or -1 for all of them, "at": the element it is written as, "why"}.
	inline constexpr TMethod<FVals(int64_t, std::string_view)> WholeView{"_whole_view"}; // since 18

	// Defaults any field can take: Date("day").DefaultFrom("_default_today").
	inline constexpr TMethod<FValue()> DefaultToday{"_default_today"};     // today's date
	inline constexpr TMethod<FValue()> DefaultNow{"_default_now"};         // this moment
	inline constexpr TMethod<FValue()> DefaultCompany{"_default_company"}; // the company the work is being done for

} // namespace Strata::Base

namespace Strata
{
	inline FRecordset FEnv::Ref(const std::string_view& ExternalId, bool bRaiseIfNotFound) const
	{
		const size_t Dot = ExternalId.find('.');
		FRecordset Found;
		if (Dot != std::string_view::npos)
		{
			// Looked up under sudo, as Odoo's env.ref does: what an external id names is no secret, and the record is handed over unread.
			Found = Base::Search(Sudo()["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = ExternalId.substr(0, Dot)}, {.Field = "name", .OperatorCode = ST_EQ, .Value = ExternalId.substr(Dot + 1)}});
		}
		if (Found.IsEmpty() && bRaiseIfNotFound)
		{
			throw FError("there is no record with the external id '" + std::string(ExternalId) + "'");
		}
		return Found.IsEmpty() ? Found : (*this)[Found.Get("model").AsStr()].Browse({Found.Get("res_id").AsInt()});
	}

	inline FRecordset FRecordset::Exists() const
	{
		if ((RawRecords.cache == nullptr) || (RawRecords.n == 0U))
		{
			return *this;
		}
		const FRecordset Found = Base::Search(Browse(nullptr, 0), FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}}.WithArchived());
		return Filtered([&Found](const FRecordset& Record)
		{ return Found.Contains(Record.Id()); });
	}

	inline FRecordset FRecordset::CreateMany(const std::vector<FVals>& Values) const
	{
		std::vector<st_vals*> Raw;
		Raw.reserve(Values.size());
		for (const FVals& One : Values)
		{
			Raw.push_back(One.Raw());
		}
		const st_rs Made = GApi->create_many(Through(), RawRecords, Raw.data(), NumberAs<uint32_t>(Raw.size()));
		if (Detail::Failed(EnvPtr))
		{
			Detail::Raise(EnvPtr);
		}
		return {EnvPtr, Made};
	}

	inline std::vector<std::vector<FValue>> FRecordset::ReadGroup(const FDomain& Conditions, std::initializer_list<std::string_view> GroupBy,
	                                                              std::initializer_list<std::string_view> Aggregates) const
	{
		std::vector<st_name> Keys;
		std::vector<st_name> Totals;
		for (const std::string_view Name : GroupBy)
		{
			Keys.push_back(Detail::MakePermanentName(Name));
		}
		for (const std::string_view Name : Aggregates)
		{
			Totals.push_back(Detail::MakePermanentName(Name));
		}
		const st_domain Raw = Conditions.Raw();
		const st_value* Cells = nullptr;
		uint32_t Rows = 0;
		if (GApi->read_group(Through(), RawRecords, &Raw, Keys.data(), NumberAs<uint32_t>(Keys.size()), Totals.data(), NumberAs<uint32_t>(Totals.size()), &Cells, &Rows) == 0)
		{
			Detail::Raise(EnvPtr);
		}
		const size_t Width = Keys.size() + Totals.size();
		std::vector<std::vector<FValue>> Out;
		Out.reserve(Rows);
		for (TListView<const st_value> Left = Detail::ListOf(Cells, Rows * Width); Out.size() < Rows; Left = Left.subspan(Width))
		{
			const TListView<const st_value> Row = Left.first(Width);
			Out.emplace_back(Row.begin(), Row.end());
		}
		return Out;
	}

	template <class F>
	void FRecordset::ForEachBatch(const FDomain& Conditions, uint32_t BatchSize, F&& Body) const
	{
		using FBody = std::remove_reference_t<F>;
		struct FTramp
		{
			FBody* Called;

			static int STRATA_CALL FunctionPointer(st_env* Env, st_rs Records, void* User) noexcept
			{
				int Done = 1; // said at the end: after a body that always throws, a return here could not be reached
				try
				{
					const FTramp& Tramp = RequirePointed(static_cast<const FTramp*>(User));
					(*Tramp.Called)(FRecordset(Env, Records));
				}
				catch (const std::exception& Exception)
				{
					Detail::Fail(Env, &Exception);
					Done = 0;
				}
				catch (...)
				{
					Detail::Fail(Env, nullptr);
					Done = 0;
				}
				return Done;
			}
		};
		auto&& Each = std::forward<F>(Body); // one function for every call, wherever it came from: what it notes in itself stays noted
		FTramp Tramp{&Each};
		const st_domain Raw = Conditions.Raw();
		if (!GApi->for_each_batch(Through(), RawRecords, &Raw, BatchSize, &FTramp::FunctionPointer, &Tramp))
		{
			Detail::Raise(EnvPtr);
		}
	}

	namespace Detail
	{
		// The values of a row's keys as whole numbers: a link is its id, none is 0 (AddByKey).
		inline std::vector<int64_t> KeyOfRow(const FVals& Row, std::initializer_list<std::string_view> Keys)
		{
			std::vector<int64_t> Key;
			for (const std::string_view Field : Keys)
			{
				const FValue Value = Row.Get(Field);
				const bool bNone = Value.IsNull() || (Value.Raw.type == ST_BOOL && !Value.AsBool()); // a link left empty, as Odoo's False
				if (!bNone && Value.Raw.type != ST_INT && Value.Raw.type != ST_REF)
				{
					throw FError("AddByKey's keys are links or whole numbers: '" + std::string(Field) + "' is not");
				}
				Key.push_back(bNone ? 0 : Value.AsInt());
			}
			return Key;
		}
	} // namespace Detail

	inline FRecordset FRecordset::AddByKey(std::initializer_list<std::string_view> Keys, std::initializer_list<std::string_view> Amounts, const std::vector<FVals>& Rows) const
	{
		const FEnv Where = Env();
		// Each row's key, and the rows in the order of their keys:
		// two who add to the same keys take them in one order, and neither waits for the other in a circle.
		std::vector<std::pair<std::vector<int64_t>, size_t>> Ordered;
		Ordered.reserve(Rows.size());
		for (const FVals& Row : Rows)
		{
			Ordered.emplace_back(Detail::KeyOfRow(Row, Keys), Ordered.size());
		}
		std::ranges::stable_sort(Ordered);
		std::vector<st_id> Made(Rows.size(), 0);
		for (const auto& [Key, Row] : Ordered)
		{
			std::string Name = "add by key: " + Model();
			FDomain Same;
			auto Next = Key.begin();
			for (const std::string_view Field : Keys)
			{
				Name += " " + std::to_string(*Next);
				Same = Same && FDomain{{.Field = Field, .OperatorCode = ST_EQ, .Value = ((*Next) != 0) ? FValue(*Next) : FValue()}};
				++Next;
			}
			// The order things are held in: a record that is there is only added to, which holds its row (AddTo); the key is held
			// only to make one, and looked for again under it, as whoever made one meanwhile has saved it. So who holds the row
			// of a key and adds to it never waits for the key while the key's holder waits for that row.
			// review: two keys held in opposite orders across calls still wait for each other in turn, as any two rows do
			// access: a key's record is looked for as the system, archived too, so that one hidden from the caller is not made twice
			const FDomain Looked = Same.WithArchived().Limit(1);
			std::vector<st_id> Found = Base::Search(Sudo(), Looked).Ids();
			if (Found.empty())
			{
				Where.LockKey(Name); // whoever adds to this key after it finds what it made
				Found = Base::Search(Sudo(), Looked).Ids();
			}
			if (Found.empty())
			{
				Made.at(Row) = Base::Create(*this, Rows.at(Row)).Ids().at(0);
				continue;
			}
			for (const std::string_view Amount : Amounts)
			{
				const FValue Value = Rows.at(Row).Get(Amount);
				Browse(Found.data(), 1).AddTo(Amount, {Value.IsNull() ? 0.0 : Value.AsFloat()});
			}
			Made.at(Row) = Found.at(0);
		}
		return Browse(Made);
	}
} // namespace Strata
