// Strata/Base.h
//
// Methods every model has. They are implemented by the host on the built-in
// "base" model, and any app can override them on any model.
#pragma once

#include "Sdk.h" // IWYU pragma: export

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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
	// Whether window actions (ir.actions.act_window) are there for the user of their environment: each still exists, they may
	// read what it opens, and its domain names no field kept from them. No for none. For an app that names windows to somebody
	// or lets them choose one: the client gets no other. Under Sudo() every window that exists is there.
	inline constexpr TMethod<bool()> IsWindowThere{"_is_window_there"};
	// Whether the user holds one of these roles (res.groups) in any company they work in, as a menu, a screen or an action kept
	// for roles asks it: what it opens is checked record by record. FEnv::HasGroup asks more: that the role counts in every one.
	// No for none. True under Sudo().
	inline constexpr TMethod<bool()> IsRoleHeldAnywhere{"_is_role_held_anywhere"};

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
		// The values of a row's keys, or of a record's, as whole numbers: a link is its id, none is 0 (AddByKey).
		template <class T>
		std::vector<int64_t> KeyOfRow(const T& Row, const std::vector<std::string_view>& Keys)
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
		using FKeyOfRow = std::vector<int64_t>;
		// "The key fields hold these values."
		inline FDomain HoldsKey(const std::vector<std::string_view>& Keys, const FKeyOfRow& Key)
		{
			FDomain Same;
			auto Next = Key.begin();
			for (const std::string_view Field : Keys)
			{
				Same = Same && FDomain{{.Field = Field, .OperatorCode = ST_EQ, .Value = ((*Next) != 0) ? FValue(*Next) : FValue()}};
				++Next;
			}
			return Same.WithArchived();
		}
		// The record of each key, the first of several, looked for together: those that have, in each field, the value of some key.
		// review: which key a record found has is read as it may have been read before: another transaction that gives a record another
		// key meanwhile, one that is asked for here too, is noticed by nobody. Nothing in Strata changes the key of such a record
		inline std::map<FKeyOfRow, st_id> RecordsByKey(const FRecordset& All, const std::vector<std::string_view>& Keys, const std::set<FKeyOfRow>& Wanted)
		{
			std::map<FKeyOfRow, st_id> Found;
			if (Wanted.size() == 1)
			{
				for (const st_id Id : Base::Search(All, HoldsKey(Keys, *Wanted.begin()).Limit(1)).Ids())
				{
					Found.emplace(*Wanted.begin(), Id);
				}
				return Found;
			}
			FDomain Near;
			size_t At = 0;
			for (const std::string_view Field : Keys)
			{
				std::set<st_id> Values;
				for (const FKeyOfRow& Key : Wanted)
				{
					Values.insert(Key.at(At));
				}
				const FDomain None{{.Field = Field, .OperatorCode = ST_EQ, .Value = FValue()}};
				const bool bNone = Values.erase(0) != 0;
				const FDomain Some{{.Field = Field, .OperatorCode = ST_IN, .Value = FValue::Ids(std::vector<st_id>(Values.begin(), Values.end()))}};
				Near = Near && (bNone ? None || Some : Some);
				++At;
			}
			for (const FRecordset&& Record : Base::Search(All, Near.WithArchived()))
			{
				const FKeyOfRow Key = KeyOfRow(Record, Keys);
				if (Wanted.contains(Key))
				{
					Found.emplace(Key, Record.Id());
				}
			}
			return Found;
		}

		// One call of AddByKey: the rows, their keys, and the record of each key as far as it is known.
		class FAddingByKey
		{
		public:
			FAddingByKey(const FRecordset& InModel, std::initializer_list<std::string_view> InKeys, std::initializer_list<std::string_view> InAmounts, const std::vector<FVals>& InRows)
				: Model(InModel), Keys(InKeys), Amounts(InAmounts), Rows(InRows)
			{
				KeyOf.reserve(Rows.get().size());
				for (const FVals& Row : Rows.get())
				{
					KeyOf.push_back(KeyOfRow(Row, Keys));
				}
				const std::set<FKeyOfRow> Wanted(KeyOf.begin(), KeyOf.end());
				for (auto Next = Wanted.begin(); Next != Wanted.end();)
				{
					std::set<FKeyOfRow> Some;
					for (; Next != Wanted.end() && Some.size() < KeysAtOnce; ++Next)
					{
						Some.insert(*Next);
					}
					// access: a key's record is looked for as the system, archived too, so that one hidden from the caller is not made twice
					const std::map<FKeyOfRow, st_id> Found = RecordsByKey(Model.Sudo(), Keys, Some);
					Known.insert(Found.begin(), Found.end());
				}
			}
			// Records that are there are only added to, which holds their rows (AddTo), before any key is held.
			// review: whoever finds under a key a record made meanwhile waits for its row holding that key; one who holds the
			// row and wants an earlier key waits in turn. PostgreSQL ends such a circle, and the request is done again
			std::vector<st_id> Run()
			{
				std::vector<size_t> ToAdd;
				std::map<FKeyOfRow, std::vector<size_t>> Missing; // in the order of the keys: two who make the same ones take them in one order
				for (size_t Row = 0; Row < KeyOf.size(); ++Row)
				{
					if (Known.contains(KeyOf.at(Row)))
					{
						ToAdd.push_back(Row);
					}
					else
					{
						Missing[KeyOf.at(Row)].push_back(Row);
					}
				}
				AddRows(ToAdd);
				AddRows(MakeMissing(Missing));
				std::vector<st_id> Ids;
				Ids.reserve(KeyOf.size());
				for (const FKeyOfRow& Key : KeyOf)
				{
					Ids.push_back(Known.at(Key));
				}
				return Ids;
			}

		private:
			// Each amount to all of their records in one step of the database, which takes them in the order of their ids.
			void AddRows(const std::vector<size_t>& Which) const
			{
				std::vector<st_id> Ids;
				Ids.reserve(Which.size());
				for (const size_t Row : Which)
				{
					Ids.push_back(Known.at(KeyOf.at(Row)));
				}
				for (const std::string_view Amount : Ids.empty() ? std::vector<std::string_view>{} : Amounts)
				{
					std::vector<double> Added;
					Added.reserve(Which.size());
					for (const size_t Row : Which)
					{
						const FValue Value = Rows.get().at(Row).Get(Amount);
						Added.push_back(Value.IsNull() ? 0.0 : Value.AsFloat());
					}
					Model.Browse(Ids).AddTo(Amount, Added);
				}
			}
			// Makes a record for each key that has none. The key is held for it, and its record looked for again under it, as
			// whoever made one meanwhile has saved it. Gives the rows that are still to be added.
			std::vector<size_t> MakeMissing(const std::map<FKeyOfRow, std::vector<size_t>>& Missing)
			{
				std::vector<size_t> ToAdd;
				std::vector<FVals> ToMake;
				std::vector<FKeyOfRow> Made;
				for (const auto& [Key, Which] : Missing)
				{
					std::string Name = "add by key: " + Model.Model();
					for (const int64_t Value : Key)
					{
						Name += " " + std::to_string(Value);
					}
					Model.Env().LockKey(Name); // whoever adds to this key after it finds what it made
					const std::map<FKeyOfRow, st_id> Found = RecordsByKey(Model.Sudo(), Keys, {Key});
					Known.insert(Found.begin(), Found.end());
					if (Found.empty())
					{
						ToMake.push_back(Rows.get().at(Which.front()));
						Made.push_back(Key);
					}
					ToAdd.insert(ToAdd.end(), std::next(Which.begin(), Found.empty() ? 1 : 0), Which.end());
				}
				const std::vector<st_id> New = ToMake.empty() ? std::vector<st_id>{} : Model.CreateMany(ToMake).Ids();
				for (size_t Index = 0; Index < New.size(); ++Index)
				{
					Known.emplace(Made.at(Index), New.at(Index));
				}
				return ToAdd;
			}

			static constexpr size_t KeysAtOnce = 100; // records that have parts of several keys are read along: at the most the square of it

			FRecordset Model;
			std::vector<std::string_view> Keys, Amounts;
			std::reference_wrapper<const std::vector<FVals>> Rows;
			std::vector<FKeyOfRow> KeyOf{};
			std::map<FKeyOfRow, st_id> Known{};
		};
	} // namespace Detail

	inline FRecordset FRecordset::AddByKey(std::initializer_list<std::string_view> Keys, std::initializer_list<std::string_view> Amounts, const std::vector<FVals>& Rows) const
	{
		return Browse(Rows.empty() ? std::vector<st_id>{} : Detail::FAddingByKey(*this, Keys, Amounts, Rows).Run());
	}
} // namespace Strata
