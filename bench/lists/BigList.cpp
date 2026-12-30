// The table of the list benchmark (lists.mjs): the same entries as bench/BigTable.cpp and bench/odoo, as an app with a screen,
// and with the two indexes a search box wants.
#include <Strata/Model.h>

using namespace Strata;

struct FBigEntry : TModel<FBigEntry>
{
	STRATA_MODEL_CLASS(FBigEntry)
	static constexpr auto _name = "big.entry";
	static constexpr auto _description = "Entry";

	FChar Name = Char("name").Required().TextIndex();
	FChar Journal = Char("journal").Index().TextIndex();
	FInteger Account = Integer("account").Index();
	FFloat Debit = Float("debit");
	FFloat Credit = Float("credit");
	FDate Day = Date("day").Index();
	FBoolean Reconciled = Boolean("reconciled");
};

STRATA_APP()
{
	App.Register<FBigEntry>();
}
