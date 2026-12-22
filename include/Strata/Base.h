// Strata/Base.h
//
// Methods every model has. They are implemented by the host on the built-in
// "base" model, and any app can override them on any model.
#pragma once

#include "Sdk.h"

namespace Strata::Base
{

	inline TMethod<FRecordset(FVals)> Create{"create"};
	inline TMethod<bool(FVals)> Write{"write"};
	inline TMethod<bool()> Unlink{"unlink"};
	inline TMethod<FRecordset(FDomain)> Search{"search"};
	inline TMethod<int64_t(FDomain)> SearchCount{"search_count"}; // how many records a search would find; with a limit, counting stops there
	inline TMethod<std::string_view()> DisplayName{"display_name"};
	// A copy of each record, with the given values in place of the copied ones. Fields
	// declared .Copy(false) start from their default; lines are copied when their field says .Copy(true).
	inline TMethod<FRecordset(FVals)> Copy{"copy"};
	// The values a new record starts with. A model that overrides this decides them for every create.
	inline TMethod<FVals()> DefaultGet{"default_get"};
	// The records whose name has this text in it, that also meet the conditions; at most `limit` of them (0: all).
	inline TMethod<FRecordset(std::string_view, FDomain, int64_t)> NameSearch{"name_search"};
	// What a form shows after the user changed a field: the values are put on the
	// record (a new one when called on the model), the methods watching that field
	// run, and what the record then holds comes back. Nothing is saved.
	inline TMethod<FVals(FVals, std::string_view)> Onchange{"onchange"};

	// The screen a client shows for this model, as Odoo's get_view(): the XML of
	// the view with every app's changes to it applied. Asked with a view's id, or
	// 0 and a type ("form", "list", "search", "kanban") for the model's own view
	// of that type; a model without one gets a plain view made from its fields.
	// Gives {"arch", "id" (0 for a made-up view), "type", "model"}.
	inline TMethod<FVals(int64_t, std::string_view)> GetView{"get_view"};

	// Defaults any field can take: Date("day").DefaultFrom("_default_today").
	inline TMethod<FValue()> DefaultToday{"_default_today"};     // today's date
	inline TMethod<FValue()> DefaultNow{"_default_now"};         // this moment
	inline TMethod<FValue()> DefaultCompany{"_default_company"}; // the company the work is being done for

} // namespace Strata::Base

namespace Strata
{
	inline FRecordset FEnv::Ref(std::string_view ExternalId, bool bRaiseIfNotFound) const
	{
		const size_t Dot = ExternalId.find('.');
		FRecordset Found;
		if (Dot != std::string_view::npos)
		{
			// Looked up under sudo, as Odoo's env.ref does: what an external id names is no secret, and the record is handed over unread.
			Found = Base::Search(Sudo()["ir.model.data"], FDomain{{"module", ST_EQ, ExternalId.substr(0, Dot)}, {"name", ST_EQ, ExternalId.substr(Dot + 1)}});
		}
		if (Found.IsEmpty())
		{
			if (bRaiseIfNotFound)
			{
				throw FError("there is no record with the external id '" + std::string(ExternalId) + "'");
			}
			return Found;
		}
		return (*this)[Found.Get("model").AsStr()].Browse({Found.Get("res_id").AsInt()});
	}

	inline FRecordset FRecordset::Exists() const
	{
		if (!RawRecords.cache || !RawRecords.n)
		{
			return *this;
		}
		const FRecordset Found = Base::Search(Browse(nullptr, 0), FDomain{{"id", ST_IN, FValue::Ids(*this)}}.WithArchived());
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
		const st_rs Made = GApi->create_many(EnvPtr, RawRecords, Raw.data(), static_cast<uint32_t>(Raw.size()));
		if (Detail::Failed(EnvPtr))
		{
			Detail::Raise(EnvPtr);
		}
		return FRecordset(EnvPtr, Made);
	}

	inline std::vector<std::vector<FValue>> FRecordset::ReadGroup(const FDomain& Conditions, std::initializer_list<std::string_view> GroupBy,
	                                                              std::initializer_list<std::string_view> Aggregates) const
	{
		std::vector<st_name> Keys, Totals;
		for (std::string_view Name : GroupBy)
		{
			Keys.push_back(Detail::MakePermanentName(Name));
		}
		for (std::string_view Name : Aggregates)
		{
			Totals.push_back(Detail::MakePermanentName(Name));
		}
		const st_domain Raw = Conditions.Raw();
		const st_value* Cells = nullptr;
		uint32_t Rows = 0;
		if (!GApi->read_group(EnvPtr, RawRecords, &Raw, Keys.data(), static_cast<uint32_t>(Keys.size()), Totals.data(), static_cast<uint32_t>(Totals.size()), &Cells, &Rows))
		{
			Detail::Raise(EnvPtr);
		}
		const size_t Width = Keys.size() + Totals.size();
		std::vector<std::vector<FValue>> Out(Rows);
		for (uint32_t Row = 0; Row < Rows; ++Row)
		{
			Out[Row].reserve(Width);
			for (size_t Column = 0; Column < Width; ++Column)
			{
				Out[Row].push_back(FValue(Cells[Row * Width + Column]));
			}
		}
		return Out;
	}

	template <class F>
	void FRecordset::ForEachBatch(const FDomain& Conditions, uint32_t BatchSize, F&& Body) const
	{
		using FBody = std::remove_reference_t<F>;
		struct FTramp
		{
			static int STRATA_CALL FunctionPointer(st_env* Env, st_rs Records, void* User) noexcept
			{
				int Done = 1; // said at the end: after a body that always throws, a return here could not be reached
				try
				{
					(*static_cast<FBody*>(User))(FRecordset(Env, Records));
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
		const st_domain Raw = Conditions.Raw();
		if (!GApi->for_each_batch(EnvPtr, RawRecords, &Raw, BatchSize, &FTramp::FunctionPointer, const_cast<void*>(static_cast<const void*>(&Body))))
		{
			Detail::Raise(EnvPtr);
		}
	}

	inline FRecordset FRecordset::AddByKey(std::initializer_list<std::string_view> Keys, std::initializer_list<std::string_view> Amounts, const std::vector<FVals>& Rows) const
	{
		const FEnv Where = Env();
		// Each row's key, its values as whole numbers (a link is its id, none is 0), and the rows in the order of their keys:
		// two who add to the same keys take them in one order, and neither waits for the other in a circle.
		std::vector<std::pair<std::vector<int64_t>, size_t>> Ordered;
		for (size_t Row = 0; Row < Rows.size(); ++Row)
		{
			std::vector<int64_t> Key;
			for (std::string_view Field : Keys)
			{
				const FValue Value = Rows[Row].Get(Field);
				const bool bNone = Value.IsNull() || (Value.Raw.type == ST_BOOL && !Value.AsBool()); // a link left empty, as Odoo's False
				if (!bNone && Value.Raw.type != ST_INT && Value.Raw.type != ST_REF)
				{
					throw FError("AddByKey's keys are links or whole numbers: '" + std::string(Field) + "' is not");
				}
				Key.push_back(bNone ? 0 : Value.AsInt());
			}
			Ordered.emplace_back(std::move(Key), Row);
		}
		std::ranges::sort(Ordered);
		std::vector<st_id> Made(Rows.size(), 0);
		for (const auto& [Key, Row] : Ordered)
		{
			std::string Name = "add by key: " + Model();
			FDomain Same;
			size_t Place = 0;
			for (std::string_view Field : Keys)
			{
				Name += " " + std::to_string(Key[Place]);
				Same = Same && FDomain{{Field, ST_EQ, Key[Place] ? FValue(Key[Place]) : FValue()}};
				++Place;
			}
			Where.LockKey(Name); // whoever adds to this key after it finds what it made
			const FRecordset Found = Base::Search(*this, Same.Limit(1));
			if (Found.Ids().empty())
			{
				Made[Row] = Base::Create(*this, Rows[Row]).Ids().at(0);
				continue;
			}
			for (std::string_view Amount : Amounts)
			{
				const FValue Value = Rows[Row].Get(Amount);
				Found.AddTo(Amount, {Value.IsNull() ? 0.0 : Value.AsFloat()});
			}
			Made[Row] = Found.Ids().at(0);
		}
		return Browse(Made.data(), static_cast<uint32_t>(Made.size()));
	}
} // namespace Strata
