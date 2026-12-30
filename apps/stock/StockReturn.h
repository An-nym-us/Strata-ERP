// Returns: goods of a done transfer sent back, by lot and package, never more than was done; and an exchange, which sends
// others in their place.
#pragma once

#include "StockEngineParts.h"

#include <map>
#include <vector>

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// Makes the return transfer of a filled in return, and with it the transfer that sends other goods in exchange.
	inline constexpr Strata::TMethod<bool()> CreateReturn{"action_create_returns"};
	inline constexpr Strata::TMethod<bool()> CreateExchange{"action_create_exchanges"};
} // namespace Stock

namespace StockEngine
{
	// Goods a done move brought somewhere: which move, in which lot and package there, and whose.
	struct FBroughtKey
	{
		st_id Move = 0, Lot = 0, Package = 0, Owner = 0;
		auto operator<=>(const FBroughtKey&) const = default;
	};
	// What of done moves can still be returned: what their lines did, less what their returns took or ask for, those not
	// done yet too, each as it was corrected since. In the product's own unit. What a return asks for beyond its lines is of no lot yet: it lessens what is
	// left of the move, whichever lot is asked after. Read as the system: only quantities come out of it.
	class FStillReturnable
	{
	public:
		explicit FStillReturnable(const Strata::FRecordset& DoneMoves);
		// The goods there were, by what they are; what is left of each is asked with Of.
		[[nodiscard]] const std::map<FBroughtKey, double>& Goods() const noexcept
		{
			return Left;
		}
		[[nodiscard]] double Of(const FBroughtKey& Key) const;
		void Take(const FBroughtKey& Key, double Quantity);
		void GiveBack(const FBroughtKey& Key, double Quantity);

	private:
		std::map<FBroughtKey, double> Left{};
		std::map<st_id, double> LeftOfMove{};
	};
	// Keeps the transfer and its done moves to this work before what is left of them is read: whoever returns or corrects
	// goods of the same transfer waits, then reads what the one before left. With them the moves after them and all before those, as a reservation
	// of the return keeps them (WithWhatTheyRead), so that nobody waits in a circle.
	void KeepForReturn(const Strata::FRecordset& Transfer, const Strata::FRecordset& DoneMoves);
	// The done moves whose goods a transfer brought: its own, and those its corrections added.
	Strata::FRecordset DoneMovesOf(const Strata::FRecordset& Transfer);
	// Refuses unless the transfer, which the user sees, is done.
	void RequireDoneTransfer(const Strata::FRecordset& Transfer);
	// The transfer a new return or correction is given (`picking_id`, or what its action starts new ones with), which the
	// user sees and which is done. None when it is given none, which its own create refuses, or when the system prepares
	// one for a transfer still open: the step that makes the moves asks again.
	Strata::FRecordset DoneTransferGiven(const Strata::FEnv& Env, const Strata::FVals& Vals);
} // namespace StockEngine

// class ReturnPicking(models.TransientModel):
//     _name = 'stock.return.picking'
//
// A return being filled in: what can still be returned of a done transfer, each at nothing until somebody says how much.
// Only then is a transfer made. It goes by itself after an hour, and only who began it sees it.
struct FStockReturnPicking : Strata::TModel<FStockReturnPicking>
{
	STRATA_MODEL_CLASS(FStockReturnPicking)
	static constexpr auto _name = "stock.return.picking";
	static constexpr auto _description = "Return Picking";
	static constexpr auto _order = "id desc";
	static constexpr bool _transient = true;

	Strata::FChar Name = Char("name").String("Name").Related("picking_id.name").Readonly();
	Strata::FMany2one PickingId = Many2one("picking_id", "stock.picking").String("Transfer").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("Return Location").Domain("[('usage', '!=', 'view')]").Required().OnDelete(Strata::Cascade).Help("Where the goods go back to.");
	Strata::FOne2many LineIds = One2many("line_ids", "stock.return.picking.line", "wizard_id").String("Goods");
	Strata::FMany2one NewPickingId = Many2one("new_picking_id", "stock.picking").String("Return Transfer").Readonly().Copy(false).OnDelete(Strata::SetNull);
	Strata::FMany2one ExchangePickingId = Many2one("exchange_picking_id", "stock.picking").String("Exchange Transfer").Readonly().Copy(false).OnDelete(Strata::SetNull);

	Strata::FRecordRule OwnRule = Rule("stock_return_picking_own_rule", LOCTEXT("RuleOwnReturns", "Returns the user is filling in"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	// Made from a done transfer, it starts with a line for each lot and package that can still be returned.
	STRATA_METHOD("create", FillOnCreate)
	Strata::FRecordset FillOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// The place the goods go back to, before anything is saved.
	STRATA_ONCHANGE("_onchange_picking_id", OnchangePicking, "picking_id")
	void OnchangePicking_Implementation();

	// Every line at what can still be returned of it.
	STRATA_METHOD("action_return_all", ActionReturnAll)
	bool ActionReturnAll_Implementation();
	STRATA_METHOD("action_create_returns", ActionCreateReturns)
	bool ActionCreateReturns_Implementation();
	STRATA_METHOD("action_create_exchanges", ActionCreateExchanges)
	bool ActionCreateExchanges_Implementation();
};

// class ReturnPickingLine(models.TransientModel):
//     _name = 'stock.return.picking.line'
struct FStockReturnPickingLine : Strata::TModel<FStockReturnPickingLine>
{
	STRATA_MODEL_CLASS(FStockReturnPickingLine)
	static constexpr auto _name = "stock.return.picking.line";
	static constexpr auto _description = "Return Picking Line";
	static constexpr auto _order = "id";
	static constexpr bool _transient = true;

	Strata::FMany2one WizardId = Many2one("wizard_id", "stock.return.picking").String("Return").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one MoveId = Many2one("move_id", "stock.move").String("Move").Required().OnDelete(Strata::Cascade);
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Related("move_id.product_id").Readonly();
	Strata::FMany2one LotId = Many2one("lot_id", "stock.lot").String("Lot/Serial").Groups("stock.group_production_lot").OnDelete(Strata::Cascade);
	Strata::FMany2one PackageId = Many2one("package_id", "stock.package").String("Package").Groups("stock.group_tracking_lot").OnDelete(Strata::Cascade);
	Strata::FMany2one OwnerId = Many2one("owner_id", "res.partner").String("Owner").OnDelete(Strata::Cascade);
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Required().OnDelete(Strata::Cascade);
	Strata::FFloat QuantityReturnable = Float("quantity_returnable").String("Can Be Returned").Digits(Stock::QuantityDigits).Readonly().Help("What was done, less what was returned before. It is worked out again when the return is made.");
	Strata::FFloat Quantity = Float("quantity").String("Quantity to Return").Digits(Stock::QuantityDigits).Default(0.0).Required();
	Strata::FBoolean ToRefund = Boolean("to_refund").String("Update quantities on SO/PO").Default(true).Help("The return lowers what its order line delivered or received.");

	Strata::FConstraint QuantityNotNegative = Check("quantity_not_negative", Strata::FDomain{{.Field = "quantity", .OperatorCode = ST_GE, .Value = 0.0}}, "You cannot return less than nothing.");

	Strata::FRecordRule OwnRule = Rule("stock_return_picking_line_own_rule", LOCTEXT("RuleOwnReturnLines", "Lines of the returns the user is filling in"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("create", CheckOnCreate)
	Strata::FRecordset CheckOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

#undef LOCTEXT_NAMESPACE
