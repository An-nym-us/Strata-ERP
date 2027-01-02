// The count as a document: what it covers, who may do what to it, and its steps from draft to posted. How lines are counted
// is in StockCountLine.cpp, how a count is posted in StockCountPost.cpp.
#include "StockApproval.h"
#include "StockCountParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "base/models/ir_sequence.h"
#include "stock/StockCount.h"
#include "stock/StockEngineParts.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;
using namespace StockCounting;

#define LOCTEXT_NAMESPACE "Stock"

namespace StockCounting
{
	FRecordset LinesOf(const FRecordset& Count, const FDomain& Which)
	{
		return Base::Search(Count.Env().Sudo()["stock.count.line"], (FDomain{{.Field = "count_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Count.Id())}} && Which).OrderBy("id"));
	}
	FDomain Counted(bool bCounted)
	{
		return FDomain{{.Field = "counted_at", .OperatorCode = bCounted ? ST_NE : ST_EQ, .Value = FValue()}};
	}

	FDomain PlacesOf(const FRecordset& Count, const std::string& Link)
	{
		const FRecordset Own = Count.Sudo();
		const FRecordset Chosen = Own.Related("location_ids");
		const FRecordset Warehouse = Own.Related("warehouse_id");
		const FRecordset Tops = Chosen.IsEmpty() && !Warehouse.IsEmpty() ? Warehouse.Related("view_location_id") : Chosen;
		const std::string Of = Link.empty() ? "" : Link + ".";
		const std::string Id = Link.empty() ? "id" : Link;
		const std::string Usage = Of + "usage";
		const std::string Company = Of + "company_id";
		const FDomain Keeping = FDomain{{.Field = Usage, .OperatorCode = ST_EQ, .Value = "internal"}} || FDomain{{.Field = Usage, .OperatorCode = ST_EQ, .Value = "transit"}};
		const FDomain Theirs = FDomain{{.Field = Company, .OperatorCode = ST_EQ, .Value = Own.Get("company_id")}} || FDomain{{.Field = Company, .OperatorCode = ST_EQ, .Value = FValue()}};
		return FDomain{{.Field = Id, .OperatorCode = ST_CHILD_OF, .Value = FValue::Ids(Tops)}} && Keeping && Theirs;
	}

	bool MayKnowStock(const FRecordset& CountOrLine)
	{
		return !CountOrLine.Sudo().Get("hides_stock").AsBool() || CountOrLine.Env().HasGroup(Administrator);
	}
	void HideOrShowStock(const FRecordset& Count)
	{
		// access: asked of the count by whoever changes it; the system's own field, which no request writes
		const FRecordset Own = Count.Sudo();
		const FVals Hides = Own.Env().Vals({{"hides_stock", Own.Get("blind").AsBool() && StateOf(Own) != "posted"}});
		Base::Write(LinesOf(Count), Hides);
		Base::Write(Own, Hides);
	}
	void RequireAdministrator(const FEnv& Env)
	{
		if (!Env.IsSudo() && !Env.HasGroup(Administrator))
		{
			throw FAccessError(LOCTEXT("CountAdministrator", "Only an Inventory administrator does this."));
		}
	}
	void RequireCounting(const FRecordset& Records)
	{
		for (const FRecordset&& One : Records)
		{
			if (StateOf(One) != "in_progress")
			{
				throw FError(LOCTEXT("NotCounting", "Lines are counted while their count is under way: this one was not started yet, or is finished."));
			}
		}
	}

	void SetState(const FRecordset& Count, std::string_view State)
	{
		// access: asked of the count by each step, before it is kept
		const FRecordset Own = Count.Sudo();
		const FRecordset Lines = LinesOf(Count);
		const FEnv System = Own.Env();
		const bool bOpen = State == "in_progress" || State == "to_approve";
		if (bOpen)
		{
			Base::Write(Lines, System.Vals({{"state", State}}));
		}
		else
		{
			Base::Write(Lines, System.Vals({{"state", State}, {"open_slot", FValue(Count.Id())}}));
		}
		Base::Write(Own, System.Vals({{"state", State}}));
	}

	void Begin(const FRecordset& Count, const FOnHand& Stock)
	{
		SetState(Count, "in_progress");
		// access: the user may change the count, asked by whoever starts it
		Base::Write(Count.Sudo(), Count.Env().Vals({{"date_start", FValue(Now())}}));
		MakeLines(Count, Stock);
	}
} // namespace StockCounting

namespace
{
	constexpr auto CountLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"company_id", "res.company"}, {"warehouse_id", "stock.warehouse"}, {"location_ids", "stock.location"}, {"product_ids", "product.product"}, {"categ_ids", "product.category"}, {"user_id", "res.users"}});
	// What a count covers: chosen while it is a draft.
	constexpr auto CountScope = std::to_array<std::string_view>({"company_id", "warehouse_id", "kind", "location_ids", "product_ids", "categ_ids"});

	// Of its company, and with a time that can be when its sheet was counted.
	void RequireSound(const FRecordset& Counts)
	{
		RequireOneCompany(Counts, {"warehouse_id", "location_ids", "product_ids"});
		for (const FRecordset&& Count : Counts)
		{
			const FValue Sheet = Count.Get("counted_at");
			const FValue Started = Count.Get("date_start");
			// review: compared with this server's clock, and the lines' dates later with a person's: the SDK gives apps no
			// database clock (FEnv::DatabaseNow, asked of the engine)
			if (!Sheet.IsNull() && (Sheet.AsDatetime() > Now() || (!Started.IsNull() && Sheet.AsDatetime() < Started.AsDatetime())))
			{
				throw FError(LOCTEXT("SheetTime", "The sheet was counted between the start of the count and now."));
			}
		}
	}

	// What may be changed on a count depends on how far it is.
	void RequireChangeable(const FRecordset& Count, const FVals& Vals)
	{
		const std::string State = StateOf(Count);
		const bool bScope = std::ranges::any_of(CountScope, [&](std::string_view Field)
		{ return Vals.Has(Field); });
		if (bScope && State != "draft")
		{
			throw FError(LOCTEXT("CountScopeFixed", "What a count covers is chosen before it is started. Cancel it and make another."));
		}
		if (State == "posted" || State == "cancel")
		{
			throw FError(LOCTEXT("CountClosed", "A count that is posted or cancelled stays as it is."));
		}
		if (Vals.Has("blind") && (State != "draft" || Count.Get("blind").AsBool()))
		{
			RequireAdministrator(Count.Env()); // whoever counts would switch it off to look
		}
		if (Vals.Has("counted_at") && State == "to_approve")
		{
			RequireCounting(Count);
		}
	}

	bool GivesCountField(const FVals& Vals)
	{
		return std::ranges::any_of(CountScope, [&](std::string_view Field)
		{ return Vals.Has(Field); }) ||
		       Vals.Has("blind") || Vals.Has("counted_at") || Vals.Has("user_id");
	}

	// Which stock a count covers: that of its places, and of its products and categories when it names any.
	FDomain StockOf(const FRecordset& Count)
	{
		const FRecordset Own = Count.Sudo();
		const FRecordset Products = Own.Related("product_ids");
		const FRecordset Categories = Own.Related("categ_ids");
		const FDomain Here = PlacesOf(Count, "location_id") && FDomain{{.Field = "quantity", .OperatorCode = ST_NE, .Value = 0.0}};
		return Products.IsEmpty() && Categories.IsEmpty() ? Here : Here && (FDomain{{.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Products)}} || FDomain{{.Field = "product_id.categ_id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ids(Categories)}});
	}

	FValue FirstWarehouseOf(const FEnv& Env, const FValue& Company)
	{
		return LinkOrNone(Base::Search(Env["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Company}}.Limit(1)).Id());
	}

	// The user may read and change the counts; then they are kept, and read as they are now.
	void TakeCounts(const FRecordset& Counts)
	{
		RequireSeen(Counts);
		Counts.CheckAccess(EPerm::Write);
		Counts.LockForChange();
	}
} // namespace

FValue FStockCount::DefaultCompany_Implementation()
{
	return FValue::Ref(Env().Company().Id());
}
FValue FStockCount::DefaultWarehouse_Implementation()
{
	return FirstWarehouseOf(Env(), DefaultCompany());
}
FValue FStockCount::DefaultUser_Implementation()
{
	return FValue::Ref(Env().Uid());
}

FRecordset FStockCount::NumberOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, CountLinks);
	if (!Vals.Has("name") || Vals.Get("name").AsStr() == "/")
	{
		Vals.Set("name", Env().Hold(FIrSequence::Next(Env(), "stock.count")));
	}
	if (Vals.Has("company_id") && !Vals.Has("warehouse_id")) // the default is of the company one works in
	{
		Vals.Set("warehouse_id", FirstWarehouseOf(Env(), Vals.Get("company_id")));
	}
	FRecordset Made;
	Env().Atomic([&]
	{
		Made = Super(Vals);
		RequireSound(Made);
		HideOrShowStock(Made);
	});
	return Made;
}

bool FStockCount::GuardOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (IsSudo() || !GivesCountField(Vals)) // the steps below, or what every record with a chatter has
	{
		return Super(Vals);
	}
	RequireGivenSeen(Env(), Vals, CountLinks);
	bool bDone = false;
	Env().Atomic([&]
	{
		TakeCounts(*this);
		for (const FRecordset& Count : *this)
		{
			RequireChangeable(Count, Vals);
		}
		bDone = Super(Vals);
		RequireSound(*this);
		for (const FRecordset& Count : *this)
		{
			HideOrShowStock(Count);
		}
	});
	return bDone;
}

bool FStockCount::GuardOnUnlink_Implementation(FSuper Super)
{
	for (const FRecordset& Count : *this)
	{
		const std::string Reached = StateOf(Count);
		if (!IsSudo() && Reached != "draft" && Reached != "cancel")
		{
			throw FError(LOCTEXT("CountKept", "A count that was started is history: cancel it instead of deleting it. One that is posted stays."));
		}
	}
	return Super();
}

// Lines are made with one question about the stock the user sees, and stored in batches.
std::string FStockCount::Start_Implementation()
{
	size_t Lines = 0;
	Env().Atomic([&]
	{
		TakeCounts(*this);
		for (const FRecordset& Count : *this)
		{
			if (StateOf(Count) == "in_progress")
			{
				continue; // somebody else started it a moment ago
			}
			if (StateOf(Count) != "draft")
			{
				throw FError(LOCTEXT("CountStartedOnce", "Only a draft count is started."));
			}
			if (Count.Related("location_ids").IsEmpty() && Count.Related("warehouse_id").IsEmpty())
			{
				throw FError(LOCTEXT("CountNowhere", "Choose the warehouse or the locations to count."));
			}
			const FOnHand Stock = OnHand(Env(), StockOf(Count));
			Begin(Count, Stock);
			Lines += Stock.size();
		}
	});
	return FLocText::Format(LOCTEXT("CountStarted", "{0} lines to count."), std::to_string(Lines));
}

std::string FStockCount::ZeroRest_Implementation()
{
	size_t Lines = 0;
	Env().Atomic([&]
	{
		TakeCounts(*this);
		RequireCounting(*this);
		for (const FRecordset& Count : *this)
		{
			const FRecordset Rest = LinesOf(Count, Counted(false));
			Rest.LockForChange(); // speed: one question for each line, as LockForChange keeps them one by one
			const FRecordset Still = Rest.Filtered([](const FRecordset& Line)
			{ return Line.Get("counted_at").IsNull(); }); // not those somebody counted meanwhile
			WriteCounted(Env()["stock.count.line"].Browse(Still.Ids()), [](const FRecordset&, double) noexcept
			{ return 0.0; });
			Lines += Still.Num();
		}
	});
	return FLocText::Format(LOCTEXT("RestZeroed", "{0} lines are now counted as none there."), std::to_string(Lines));
}

namespace
{
	std::string PostedWords(const std::string& Said)
	{
		return LOCTEXT("CountPosted", "The count is posted.").ToString() + " " + Said;
	}

	// Posts a count its counter may post alone. When stock refuses it, whoever may know stock is told why; else the count
	// waits for an administrator like one that differs by more, since the reason would tell what stock says.
	std::string PostAlone(const FRecordset& Count)
	{
		std::string Said;
		try
		{
			Count.Env().Atomic([&]
			{ Said = Post(Count, false); });
		}
		catch (const FFault&)
		{
			throw; // a fault of the server is no reason to wait for an administrator, who would only meet it again
		}
		// review: a clash is caught here too; the server sees that there was one, and does the whole request again
		catch (const FError&)
		{
			if (MayKnowStock(Count))
			{
				throw;
			}
		}
		return Said;
	}
} // namespace

std::string FStockCount::Finish_Implementation()
{
	bool bWaits = false;
	std::string Said;
	Env().Atomic([&]
	{
		TakeCounts(*this);
		for (const FRecordset& Count : *this)
		{
			// One that waited when its company switched approvals off is posted by whoever counted, too.
			const bool bWaitsForNobody = StateOf(Count) == "to_approve" && !StockApproval::IsSwitchedOn(Count.Sudo().Related("company_id"));
			if (StateOf(Count) == "in_progress" || bWaitsForNobody)
			{
				SetState(Count, "to_approve"); // from here on nobody writes a number down
				if (LinesOf(Count, Counted(true)).IsEmpty())
				{
					throw FError(LOCTEXT("NothingCounted", "Nothing was counted yet."));
				}
				if (MayPostAlone(Count))
				{
					Said += PostAlone(Count) + " ";
				}
			}
			else if (StateOf(Count) != "to_approve" && StateOf(Count) != "posted") // finished by somebody else a moment ago
			{
				RequireCounting(Count);
			}
			bWaits = bWaits || StateOf(Count) == "to_approve";
		}
	});
	return bWaits ? LOCTEXT("CountWaits", "Thank you. An Inventory administrator looks at the count before it is posted.").ToString() : PostedWords(Said);
}

std::string FStockCount::Approve_Implementation()
{
	RequireSeen(*this);
	RequireAdministrator(Env());
	std::string Said;
	Env().Atomic([&]
	{
		TakeCounts(*this);
		for (const FRecordset& Count : *this)
		{
			if (StateOf(Count) == "posted")
			{
				continue; // somebody else approved it a moment ago
			}
			if (StateOf(Count) != "to_approve")
			{
				throw FError(LOCTEXT("ApproveFinished", "A count is approved once its counting is finished."));
			}
			Said += Post(Count, true) + " ";
		}
	});
	return PostedWords(Said);
}

void FStockCount::SendBack_Implementation()
{
	RequireSeen(*this);
	RequireAdministrator(Env());
	Env().Atomic([&]
	{
		TakeCounts(*this);
		for (const FRecordset& Count : *this)
		{
			if (StateOf(Count) != "to_approve")
			{
				throw FError(LOCTEXT("SendBackFinished", "Only a count that waits for approval is sent back."));
			}
			SetState(Count, "in_progress");
			// access: the user may change the count (TakeCounts). What is counted now is counted now, not when the sheet was.
			Base::Write(Count.Sudo(), Env().Vals({{"counted_at", FValue()}}));
		}
	});
}

// Once finished only an administrator cancels it: whoever counted could else count again until nobody asks.
bool FStockCount::Cancel_Implementation()
{
	Env().Atomic([&]
	{
		TakeCounts(*this);
		for (const FRecordset& Count : *this)
		{
			const std::string Now = StateOf(Count);
			if (Now == "posted")
			{
				throw FError(LOCTEXT("CancelPosted", "A posted count stays. Count again to change what stock says."));
			}
			if (Now == "to_approve")
			{
				RequireAdministrator(Env());
			}
			SetState(Count, "cancel");
		}
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

void FStockCount::ComputeProgress_Implementation()
{
	const FDomain Own{{.Field = "count_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}};
	std::map<st_id, std::pair<int64_t, int64_t>> Lines; // all of a count, and those counted
	for (const bool bCounted : {false, true})
	{
		for (const std::vector<FValue>& Row : Env()["stock.count.line"].ReadGroup(Own && Counted(bCounted), {"count_id"}, {"__count"}))
		{
			auto& [All, Done] = Lines[Row.at(0).AsInt()];
			All += Row.at(1).AsInt();
			Done += bCounted ? Row.at(1).AsInt() : 0;
		}
	}
	for (const FStockCount& Count : *this)
	{
		const auto [All, Done] = Lines[Count.Id()];
		Count.LineCount = All;
		Count.CountedCount = Done;
		Count.Progress = (All != 0) ? 100.0 * static_cast<double>(Done) / static_cast<double>(All) : 0.0;
	}
}

void FStockCount::ComputeDifferences_Implementation()
{
	const FRecordset Known = FRecordset::Filtered(&MayKnowStock);
	// Whoever may not know a blind count's is not told by way of another count a form gives its lines to.
	const FDomain Shown = Env().HasGroup(Administrator) ? FDomain() : FDomain{{.Field = "hides_stock", .OperatorCode = ST_EQ, .Value = false}};
	std::map<st_id, FDifferences> Differences = DifferencesOf(Known, Shown);
	for (const FRecordset& Count : *this)
	{
		const bool bKnown = Known.Contains(Count.Id());
		const FDifferences& Own = Differences[Count.Id()];
		// Posted, the count keeps what its differences were worth then.
		const double Value = StateOf(Count) == "posted" ? Count.Get("value_lost").AsFloat() + Count.Get("value_found").AsFloat() : Own.Missing + Own.Found;
		Count.Set("difference_count", bKnown ? FValue(Own.Lines) : FValue());
		Count.Set("difference_value", bKnown ? FValue(Value) : FValue());
	}
}

#undef LOCTEXT_NAMESPACE
