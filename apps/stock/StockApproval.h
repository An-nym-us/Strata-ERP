// Approvals (StockApproval.cpp): transfers of the operation types that say so are validated by an Inventory administrator, and
// everybody else asks for it. One switch for each company turns this on and off, together with the approval of counts.
#pragma once

#include "StockBatch.h"
#include "StockCount.h"

#include <string>

#define LOCTEXT_NAMESPACE "Stock"

namespace StockApproval
{
	// Whether the company has its approvals switched on, asked on the server where it matters.
	bool IsSwitchedOn(const Strata::FRecordset& Company);
	// Refuses unless each of the open moves needs no approval, or the person at work may give it. Every way of moving goods goes
	// through this one place (FStockMove::ActionDone). It asks who the person is, also when the work is done as the system, and
	// never whether approval was asked for or given: no mark on a transfer lets goods go.
	void RequireApproval(const Strata::FRecordset& Moves);
	// Whether the person at work asks for approval of one of the transfers instead of validating it.
	bool MustAskAny(const Strata::FRecordset& Transfers);
	// Marks the transfers as waiting for an administrator, with who asked and when; one that waits already stays as it is.
	// The user may change them. No goods move.
	void AskFor(const Strata::FRecordset& Transfers);
	// Takes the mark off every transfer that needs no approval any more, once a switch was turned off.
	void ForgetUnneeded(const Strata::FEnv& Where);
} // namespace StockApproval

// class ResConfigSettings(models.TransientModel):
//     _inherit = 'res.config.settings'
struct FStockApprovalSettings : Strata::TExtend<FStockApprovalSettings, FStockSettings>
{
	STRATA_MODEL_CLASS(FStockApprovalSettings)
	Strata::FBoolean StockApprovals = Boolean("stock_approvals").String("Approvals").Help("An Inventory administrator approves counts whose differences are worth too much, and the transfers of operation types that need approval. Off: whoever counts or picks finishes alone.").Default(true);
};

// class StockPickingType(models.Model):
//     _inherit = 'stock.picking.type'
struct FStockApprovalType : Strata::TExtend<FStockApprovalType, FStockPickingType>
{
	STRATA_MODEL_CLASS(FStockApprovalType)
	Strata::FBoolean NeedsApproval = Boolean("needs_approval").String("Needs Approval").Default(false).Help("Only an Inventory administrator validates these transfers. Everybody else prepares them and asks for approval.");
	Strata::FBoolean UsesApprovals = Boolean("uses_approvals").String("Uses Approvals").Compute("_compute_uses_approvals").Depends({"company_id"}).Help("Whether its company has approvals switched on.");

	STRATA_METHOD("_compute_uses_approvals", ComputeUsesApprovals)
	void ComputeUsesApprovals_Implementation();
	// Transfers that waited are validated the ordinary way once their type needs no approval.
	STRATA_METHOD("write", ForgetOnWrite)
	bool ForgetOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class StockPicking(models.Model):
//     _inherit = 'stock.picking'
//
// Whether an administrator was asked for the transfer, and who approved it. The state stays what the moves make it.
struct FStockApprovalPicking : Strata::TExtend<FStockApprovalPicking, FStockPicking>
{
	STRATA_MODEL_CLASS(FStockApprovalPicking)
	Strata::FSelection ApprovalState = Selection("approval_state", {{"to_approve", "To Approve"}, {"approved", "Approved"}}).String("Approval").Readonly().Copy(false).Index().Help("To Approve: an Inventory administrator was asked to validate it. Empty: nobody was asked.");
	Strata::FMany2one ApprovalAskedById = Many2one("approval_asked_by_id", "res.users").String("Approval Asked By").Readonly().Copy(false);
	Strata::FDatetime ApprovalAskedOn = Datetime("approval_asked_on").String("Approval Asked On").Readonly().Copy(false);
	Strata::FMany2one ApprovedById = Many2one("approved_by_id", "res.users").String("Approved By").Readonly().Copy(false);
	Strata::FDatetime ApprovedOn = Datetime("approved_on").String("Approved On").Readonly().Copy(false);
	// For whoever reads it: what the buttons show. The server asks again (RequireApproval).
	Strata::FBoolean MustAskApproval = Boolean("must_ask_approval").String("Must Ask for Approval").Compute("_compute_must_ask_approval").Depends({"state", "company_id", "picking_type_id", "picking_type_id.needs_approval"}).Help("The reader does not validate this transfer, but asks an Inventory administrator to.");

	STRATA_METHOD("_compute_must_ask_approval", ComputeMustAskApproval)
	void ComputeMustAskApproval_Implementation();
	// The approval is written by its buttons alone, and nobody takes a confirmed transfer out of it by naming another type.
	STRATA_METHOD("create", RefuseTypedOnCreate)
	Strata::FRecordset RefuseTypedOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", GuardApprovalOnWrite)
	bool GuardApprovalOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);

	STRATA_METHOD("action_ask_approval", ActionAskApproval)
	std::string ActionAskApproval_Implementation();
	// An administrator gives the transfer back to those who prepare it.
	STRATA_METHOD("action_send_approval_back", ActionSendBack)
	bool ActionSendBack_Implementation();

	// Done, a transfer that waited is approved by whoever validated it; cancelled, it waits for nobody.
	STRATA_AFTER_CHANGE("_approval_after_state", SettleApproval, "state")
	void SettleApproval_Implementation();
};

// class StockMove(models.Model):
//     _inherit = 'stock.move'
struct FStockApprovalMove : Strata::TExtend<FStockApprovalMove, FStockMove>
{
	STRATA_MODEL_CLASS(FStockApprovalMove)
	// Nor is a confirmed move taken out of its approval by naming another transfer or type.
	STRATA_METHOD("write", GuardApprovalOnWrite)
	bool GuardApprovalOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class StockPickingBatch(models.Model):
//     _inherit = 'stock.picking.batch'
struct FStockApprovalBatch : Strata::TExtend<FStockApprovalBatch, FStockPickingBatch>
{
	STRATA_MODEL_CLASS(FStockApprovalBatch)
	Strata::FBoolean MustAskApproval = Boolean("must_ask_approval").String("Must Ask for Approval").Compute("_compute_must_ask_approval").Depends({"state", "company_id", "picking_type_id", "picking_type_id.needs_approval"}).Help("The reader finishes this round by asking an Inventory administrator to approve its transfers.");

	STRATA_METHOD("_compute_must_ask_approval", ComputeMustAskApproval)
	void ComputeMustAskApproval_Implementation();
};

// class StockCount(models.Model):
//     _inherit = 'stock.count'
struct FStockApprovalCount : Strata::TExtend<FStockApprovalCount, FStockCount>
{
	STRATA_MODEL_CLASS(FStockApprovalCount)
	Strata::FBoolean UsesApprovals = Boolean("uses_approvals").String("Uses Approvals").Compute("_compute_uses_approvals").Depends({"company_id"}).Help("Whether its company has approvals switched on.");

	STRATA_METHOD("_compute_uses_approvals", ComputeUsesApprovals)
	void ComputeUsesApprovals_Implementation();
};

#undef LOCTEXT_NAMESPACE
