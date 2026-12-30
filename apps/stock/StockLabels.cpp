// Opening the window labels are printed from, with what a transfer moves or the products that were chosen, and working out how
// many labels each item gets (StockLabels.h).
#include "StockLabels.h"
#include "StockEngineParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	constexpr size_t MostItems = 1000; // of one window: a whole table chosen by mistake is refused at once

	// One item of a window: a product, or a lot of it, and how many pieces of it are moved.
	struct FLabelItem
	{
		st_id Product = 0;
		std::string LotName{}; // empty: the product itself
		double Moved = 1;
	};

	// Pieces are counted, a part of one is none; what is weighed or measured gets one label however much of it there is.
	double PiecesIn(const FRecordset& Product, double Quantity)
	{
		if (Product.Related("uom_id").Related("category_id").Get("kind").AsStr() != "count")
		{
			return Quantity > 0 ? 1 : 0;
		}
		return std::floor(Quantity + (QuantityStep / 2));
	}

	void RequireFew(size_t Items)
	{
		if (Items == 0 || Items > MostItems)
		{
			throw FError(FLocText::Format(LOCTEXT("LabelItems", "Labels are printed for 1 to {0} items at once, and these are {1}."), std::to_string(MostItems), std::to_string(Items)));
		}
	}

	FVals ShowWindow(const FEnv& Env, const std::vector<FLabelItem>& Items, bool bOfTransfer)
	{
		RequireFew(Items.size());
		const bool bLots = std::ranges::any_of(Items, [](const FLabelItem& Item)
		{ return !Item.LotName.empty(); });
		st_id Opened = 0;
		Env.Atomic([&]
		{
			// access: the user's own new window, about products and transfers they were asked for (RequireSeen); what it is about is typed by nobody
			const FEnv System = Env.Sudo();
			const FRecordset Window = Base::Create(System["product.label.layout"], Env.Vals({{"has_transfer", bOfTransfer}, {"has_lots", bLots}, {"how_many", bOfTransfer ? "moved" : "custom"}}));
			std::vector<FVals> Lines;
			Lines.reserve(Items.size());
			for (const FLabelItem& Item : Items)
			{
				Lines.push_back(Env.Vals({{"layout_id", FValue::Ref(Window.Id())}, {"product_id", FValue::Ref(Item.Product)}, {"is_lot", !Item.LotName.empty()}, {"lot_name", FValue(std::string_view(Item.LotName))}, {"moved_pieces", NumberCutTo<int64_t>(Item.Moved)}, {"currency_id", Env.Company().Get("currency_id")}}));
			}
			System["product.label.layout.line"].CreateMany(Lines);
			Opened = Window.Id();
		});
		return Env.Vals({{"type", "ir.actions.act_window"}, {"name", LOCTEXT("LabelWindow", "Print Labels").ToString()}, {"res_model", "product.label.layout"}, {"view_mode", "form"}, {"target", "new"}, {"res_id", FValue::Ref(Opened)}});
	}

	// What the transfers move, each product once: what is held back or picked of it, or what is asked for while nothing is.
	void AddProducts(const FRecordset& Moves, std::vector<FLabelItem>& Items)
	{
		std::map<st_id, size_t> Places; // by product
		for (const FRecordset&& Move : Moves)
		{
			const FRecordset Product = Move.Related("product_id");
			const double Held = Move.Get("quantity").AsFloat();
			const double Moved = InProductUnit(Move, Held > 0 ? Held : Move.Get("product_uom_qty").AsFloat());
			const auto [Known, bNew] = Places.try_emplace(Product.Id(), Items.size());
			if (bNew)
			{
				Items.push_back({.Product = Product.Id(), .Moved = 0});
			}
			Items.at(Known->second).Moved += Moved;
		}
		for (FLabelItem& Item : Items)
		{
			Item.Moved = PiecesIn(Moves.Env()["product.product"].Browse({Item.Product}), Item.Moved);
		}
	}

	// Each lot or serial number of the lines once, those typed on a receipt too, which are made when that is done.
	void AddLots(const FRecordset& Lines, std::vector<FLabelItem>& Items)
	{
		std::map<std::pair<st_id, std::string>, double> Moved; // by product and name
		for (const FRecordset&& Line : Lines)
		{
			const FRecordset Lot = AllLinked(Line, "lot_id");
			std::string Name(Lot.IsEmpty() ? Line.Get("lot_name").AsStr() : Lot.Get("name").AsStr());
			if (!Name.empty())
			{
				Moved[{IdIn(Line, "product_id"), std::move(Name)}] += InProductUnit(Line, Line.Get("quantity").AsFloat());
			}
		}
		for (const auto& [Of, Quantity] : Moved)
		{
			Items.push_back({.Product = Of.first, .LotName = Of.second, .Moved = PiecesIn(Lines.Env()["product.product"].Browse({Of.first}), Quantity)});
		}
	}

	int64_t CopiesOf(const FRecordset& Window, const FRecordset& Line)
	{
		return Window.Get("how_many").AsStr() == "moved" ? Line.Get("moved_pieces").AsInt() : Window.Get("custom_quantity").AsInt();
	}

} // namespace

FVals FLabelledProduct::ActionOpenLabels_Implementation()
{
	RequireFew(Num()); // before anything of them is read
	RequireSeen(*this);
	std::vector<FLabelItem> Items;
	Items.reserve(Num());
	for (const st_id Product : Ids())
	{
		Items.push_back({.Product = Product});
	}
	return ShowWindow(Env(), Items, false);
}

FVals FLabelledTransfer::ActionOpenLabels_Implementation()
{
	RequireFew(Num());
	RequireSeen(*this);
	// access: how much of what the transfers move, which the user was asked for; a product they may not read is refused below
	const FRecordset Read = Sudo();
	const FRecordset Moves = AllLinked(Read, "move_ids").Filtered([](const FRecordset& Move)
	{ return StateOf(Move) != "cancel"; });
	RequireSeen(Env()["product.product"].Browse(Moves.Mapped("product_id").Ids()));
	std::vector<FLabelItem> Items;
	AddProducts(Moves, Items);
	if (Env().HasGroup("stock.group_production_lot"))
	{
		AddLots(AllLinked(Moves, "move_line_ids"), Items);
	}
	return ShowWindow(Env(), Items, true);
}

void FLabelWindow::ComputeChosen_Implementation()
{
	for (const FLabelWindow& Window : *this)
	{
		const bool bLots = Window.Get("kind").AsStr() == "lot";
		const FRecordset Lines = Window.Related("line_ids").Filtered([bLots](const FRecordset& Line)
		{ return Line.Get("is_lot").AsBool() == bLots; });
		int64_t Labels = 0;
		for (const FRecordset&& Line : Lines)
		{
			Labels += CopiesOf(Window, Line);
		}
		Window.Set("chosen_line_ids", FValue::Ids(Lines));
		Window.Set("label_count", Labels);
	}
}

double FLabelWindow::LabelPriceOf_Implementation(FRecordset Product)
{
	return Product.Get("list_price").AsFloat();
}

void FLabelLine::ComputeLabel_Implementation()
{
	for (const FLabelLine& Line : *this)
	{
		const FRecordset Window = Line.Related("layout_id");
		const FRecordset Product = Line.Related("product_id").Seen();
		Line.Set("copies", Window.IsEmpty() ? 0 : CopiesOf(Window, Line));
		Line.Set("price", Window.IsEmpty() || Product.IsEmpty() ? 0.0 : Window.Call(Stock::LabelPriceOf, Product));
	}
}

#undef LOCTEXT_NAMESPACE
