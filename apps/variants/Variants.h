// The Variants app's models: what a product can be chosen by (product.attribute, product.attribute.value), which of it one
// product has (product.family.value), its pictures (product.picture), and what they add to the one product model.
//
// A product with choices is called a family here. Each combination of its values is a product of its own, made when it is
// first used, with stock and a code of its own; the family itself is never moved. On the screen neither word is used.
//
// Other apps ask a product two things (Variants::ChoicesFor, Variants::CombinationOf).
#pragma once

#include <stock/Stock.h>

#include <string>
#include <string_view>

#define LOCTEXT_NAMESPACE "Variants"

namespace Variants
{
	// What can be chosen of a product now, as a JSON text. `Chosen`: values (product.attribute.value) that were chosen or are
	// wished for; one that is not possible with what stands above it is replaced, and a value the product does not have is
	// passed over. `OnlyThese` with `bOnlyThese`: these combinations alone, such as those a shop has in stock.
	//   {"attributes": [{"id", "name", "shown", "chosen", "values": [{"id", "name", "color", "color2", "extra", "possible", "why"}]}],
	//    "chosen": [ids], "complete": bool, "changes": [sentences], "price": number, "product": id or null}
	// "complete" is false only when nothing at all can be had. "product" is null for a combination nobody used yet:
	// CombinationOf makes it. A product without choices has no attributes, is complete, and is its own "product".
	inline constexpr Strata::TMethod<std::string_view(Strata::FRecordset, Strata::FRecordset, bool)> ChoicesFor{"_choices_for"};
	// The product of a whole choice, made if nobody used it yet: one value of each attribute, and all of them go together. Of a
	// product without choices, itself. The caller asks beforehand whether the user may do what the product is wanted for.
	inline constexpr Strata::TMethod<Strata::FRecordset(Strata::FRecordset)> CombinationOf{"_combination_of"};

	// For the record rules of what is part of a product: those of every company's products, and of the user's companies.
	inline Strata::FDomain OfSeenProduct(std::string_view Link)
	{
		const std::string Company = std::string(Link) + ".company_id";
		return Strata::FDomain{{.Field = Company, .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = Company, .OperatorCode = ST_IN, .Value = Strata::UserCompanies}};
	}
} // namespace Variants

// class ProductAttribute(models.Model):
//     _name = 'product.attribute'
//
// What products can be chosen by, such as color or size. `create_variant` is there for the day some choices make no product of
// their own: until then it has one value and is shown nowhere.
struct FProductAttribute : Strata::TModel<FProductAttribute>
{
	STRATA_MODEL_CLASS(FProductAttribute)
	static constexpr auto _name = "product.attribute";
	static constexpr auto _description = "Product Choice";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FInteger Sequence = Integer("sequence").String("Order").Default(10).Help("The lowest number is asked first. What is chosen first decides what is left to choose after it.");
	Strata::FSelection DisplayType = Selection("display_type", {{"pills", "Words"}, {"color", "Colors"}, {"image", "Pictures"}, {"select", "A List"}}).String("Shown As").Required().Default("pills").Help("How the values look where a product is chosen.");
	Strata::FSelection CreateVariant = Selection("create_variant", {{"dynamic", "When First Used"}}).String("Makes Products").Required().Default("dynamic").Readonly();
	Strata::FOne2many ValueIds = One2many("value_ids", "product.attribute.value", "attribute_id").String("Values").Copy();

	Strata::FConstraint UniqueName = Unique("product_attribute_name_uniq", {"name"}, "There is a choice of this name already.");

	// A copy has a name of its own, as no two choices may be called the same.
	STRATA_METHOD("copy", OnCopy)
	Strata::FRecordset OnCopy_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class ProductAttributeValue(models.Model):
//     _name = 'product.attribute.value'
//
// One value, such as Red. Its full name says of what it is one ("Color: Red"), so that lists of values can be read.
struct FProductAttributeValue : Strata::TModel<FProductAttributeValue>
{
	STRATA_MODEL_CLASS(FProductAttributeValue)
	static constexpr auto _name = "product.attribute.value";
	static constexpr auto _description = "Value of a Product Choice";
	static constexpr auto _rec_name = "full_name";
	static constexpr auto _order = "attribute_id, sequence, id";

	Strata::FMany2one AttributeId = Many2one("attribute_id", "product.attribute").String("Choice").Required().Index().OnDelete(Strata::Cascade);
	Strata::FChar Name = Char("name").String("Value").Required();
	Strata::FChar FullName = Char("full_name").String("Full Name").Compute("_compute_full_name").Depends({"name", "attribute_id", "attribute_id.name"}).Store();
	Strata::FInteger Sequence = Integer("sequence").String("Order").Default(10);
	Strata::FChar HtmlColor = Char("html_color").String("Color").Size(7).Help("Such as #C0392B.");
	Strata::FChar HtmlColor2 = Char("html_color2").String("Second Color").Size(7).Help("For a value of two colors.");
	Strata::FOne2many FamilyLineIds = One2many("family_line_ids", "product.family.value", "value_id").String("Products with This Value");

	Strata::FConstraint UniqueName = Unique("product_attribute_value_name_uniq", {"attribute_id", "name"}, "This choice has a value of this name already.");

	STRATA_METHOD("_compute_full_name", ComputeFullName)
	void ComputeFullName_Implementation();
	STRATA_CONSTRAINS("_check_colors", CheckColors, "html_color", "html_color2")
	void CheckColors_Implementation();
	// A value a product has stays with its attribute: products of one color would else become products of one size.
	STRATA_METHOD("write", KeepAttributeOnWrite)
	bool KeepAttributeOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class ProductFamilyValue(models.Model):
//     _name = 'product.family.value'
//
// A value one product can be had in: what it costs more, and which other values it does not go with. One that is not `active`
// is not offered any more; the products made with it stay.
struct FProductFamilyValue : Strata::TModel<FProductFamilyValue>
{
	STRATA_MODEL_CLASS(FProductFamilyValue)
	static constexpr auto _name = "product.family.value";
	static constexpr auto _description = "Value a Product Comes In";
	static constexpr auto _order = "attribute_sequence, attribute_id, sequence, id";

	Strata::FMany2one FamilyId = Many2one("family_id", "product.product").String("Product").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one ValueId = Many2one("value_id", "product.attribute.value").String("Value").Required().Index().OnDelete(Strata::Restrict);
	Strata::FMany2one AttributeId = Many2one("attribute_id", "product.attribute").String("Choice").Related("value_id.attribute_id").Store().Readonly();
	Strata::FInteger AttributeSequence = Integer("attribute_sequence").String("Order of the Choice").Related("value_id.attribute_id.sequence").Store().Readonly();
	Strata::FChar Name = Char("name").Related("value_id.full_name").Store().Readonly();
	Strata::FMonetary PriceExtra = Monetary("price_extra").String("Costs More").Default(0.0).Help("Added to the sales price of the product. A minus takes something off.");
	Strata::FInteger Sequence = Integer("sequence").String("Order").Default(10).Help("The lowest number comes first among the values of its choice, and is chosen when nobody chose another.");
	Strata::FBoolean Active = Boolean("active").String("Offered").Default(true).Help("While off, nobody can choose it. Products made with it stay.");
	Strata::FMany2many ExcludedValueIds = Many2many("excluded_value_ids", "product.attribute.value").String("Does Not Go With").Domain("[('family_line_ids.family_id', '=', family_id), ('attribute_id', '!=', attribute_id)]");
	Strata::FChar ExcludedWords = Char("excluded_words").String("Does Not Go With").Compute("_compute_excluded_words").Depends({"excluded_value_ids", "excluded_value_ids.full_name"});

	Strata::FConstraint OncePerProduct = Unique("product_family_value_uniq", {"family_id", "value_id"}, "The product has this value already. It may stand among those not offered.");
	Strata::FRecordRule CompanyRule = Rule("product_family_value_comp_rule", LOCTEXT("RuleFamilyValue", "Values of the products the user sees"), Variants::OfSeenProduct("family_id")).Global();

	STRATA_METHOD("_compute_excluded_words", ComputeExcludedWords)
	void ComputeExcludedWords_Implementation();
	// Whoever changes the values changes the product: its right is asked, and what follows from them is brought in line.
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super);
};

// class ProductPicture(models.Model):
//     _name = 'product.picture'
//
// A further picture of a product. One that belongs to a value is for whoever chose that value.
struct FProductPicture : Strata::TModel<FProductPicture>
{
	STRATA_MODEL_CLASS(FProductPicture)
	static constexpr auto _name = "product.picture";
	static constexpr auto _description = "Product Picture";
	static constexpr auto _rec_name = "alt";
	static constexpr auto _order = "sequence, id";

	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one Picture = Image("picture").String("Picture").Required();
	Strata::FMany2one ValueId = Many2one("value_id", "product.attribute.value").String("Belongs To").Domain("[('family_line_ids.family_id', '=', product_id)]").Index().OnDelete(Strata::Restrict).Help("Shown when this is chosen. Empty: always shown.");
	Strata::FInteger Sequence = Integer("sequence").String("Order").Default(10);
	Strata::FChar Alt = Char("alt").String("What It Shows").Size(200).Help("In a few words, for people who cannot see the picture.");

	Strata::FRecordRule CompanyRule = Rule("product_picture_comp_rule", LOCTEXT("RulePicture", "Pictures of the products the user sees"), Variants::OfSeenProduct("product_id")).Global();

	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("copy", OnCopy)
	Strata::FRecordset OnCopy_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_CONSTRAINS("_check_picture", CheckPicture, "picture")
	void CheckPicture_Implementation();
};

// class ProductProduct(models.Model):
//     _inherit = 'product.product'
//
// A class of its own beside Inventory's, not built on it (TExtend): the bodies of FProductProduct's methods are in Inventory's
// library, and an app does not link to another one's.
struct FVariantProduct : Strata::TModel<FVariantProduct>
{
	STRATA_MODEL_CLASS(FVariantProduct)
	static constexpr auto _inherit = "product.product";

	Strata::FBoolean IsFamily = Boolean("is_family").String("Has Choices").Default(false).Readonly().Copy(false);
	Strata::FMany2one FamilyId = Many2one("family_id", "product.product").String("Made From").Readonly().Copy(false).Index().OnDelete(Strata::Restrict).Help("The product with the choices this one is a combination of. Its name, unit and price come from there.");
	Strata::FOne2many FamilyValueIds = One2many("family_value_ids", "product.family.value", "family_id").String("Choices").Copy();
	Strata::FMany2many CombinationValueIds = Many2many("combination_value_ids", "product.attribute.value").String("Chosen Values").Readonly().Copy(false);
	Strata::FChar CombinationKey = Char("combination_key").String("Combination").Readonly().Copy(false);
	Strata::FChar CombinationWords = Char("combination_words").String("Combination").Compute("_compute_combination_words").Depends({"combination_value_ids", "combination_value_ids.name", "combination_value_ids.attribute_id", "combination_value_ids.attribute_id.sequence"}).Search("_search_combination_words");
	Strata::FOne2many CombinationIds = One2many("combination_ids", "product.product", "family_id").String("Products Made").Readonly();
	Strata::FOne2many PictureIds = One2many("picture_ids", "product.picture", "product_id").String("Pictures").Copy();
	Strata::FInteger CombinationCount = Integer("combination_count").String("Products").Compute("_compute_choice_counts");
	Strata::FInteger HiddenValueCount = Integer("hidden_value_count").String("Not Offered").Compute("_compute_choice_counts");

	Strata::FConstraint OnePerCombination = Unique("product_combination_uniq", {"family_id", "combination_key"}, "This combination is there already.");

	STRATA_METHOD("_compute_combination_words", ComputeCombinationWords)
	void ComputeCombinationWords_Implementation();
	// "Red, M" finds what is made of a value with "red" and one with "m" in its name; nothing asked for, what is no combination.
	STRATA_METHOD("_search_combination_words", SearchCombinationWords)
	Strata::FValue SearchCombinationWords_Implementation(int64_t Comparison, Strata::FValue Wanted);
	STRATA_METHOD("_compute_choice_counts", ComputeChoiceCounts)
	void ComputeChoiceCounts_Implementation();

	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super);
	STRATA_METHOD("copy", OnCopy)
	Strata::FRecordset OnCopy_Implementation(Strata::FSuper Super, Strata::FVals Vals);

	// A combination says what it is one of: "City bike (Red, M)".
	STRATA_METHOD("display_name", NameWithChoice)
	std::string_view NameWithChoice_Implementation(Strata::FSuper Super);
	// On orders too. What was said of the prices of the product it was made of holds for it as well, after what was said of it
	// alone. The product with the choices is refused there: a line is of one combination.
	STRATA_METHOD("_name_on_papers", NameOnPapers)
	std::string NameOnPapers_Implementation(Strata::FSuper Super, std::string_view Called);
	STRATA_METHOD("_priced_as", PricedAs)
	Strata::FRecordset PricedAs_Implementation(Strata::FSuper Super);
	STRATA_METHOD("_check_may_be_ordered", CheckMayBeOrdered)
	void CheckMayBeOrdered_Implementation(Strata::FSuper Super);
	// Typing "bike red" finds it too.
	STRATA_METHOD("name_search", SearchWithChoice)
	Strata::FRecordset SearchWithChoice_Implementation(Strata::FSuper Super, std::string_view Asked, Strata::FDomain Conditions, int64_t Limit);

	STRATA_METHOD("_choices_for", ChoicesFor)
	std::string_view ChoicesFor_Implementation(Strata::FRecordset Chosen, Strata::FRecordset OnlyThese, bool bOnlyThese);
	STRATA_METHOD("_combination_of", CombinationOf)
	Strata::FRecordset CombinationOf_Implementation(Strata::FRecordset Values);
	// From one combination to the product with all the choices.
	STRATA_METHOD("action_open_family", OpenFamily)
	Strata::FVals OpenFamily_Implementation();
	// Opens the window that asks for one value after the other and ends at the product of that combination.
	STRATA_METHOD("action_choose_combination", ChooseCombination)
	Strata::FVals ChooseCombination_Implementation();
};

// class ProductChoice(models.TransientModel):
//     _name = 'product.choice'
//
// The window that finds the product of a combination, or makes it: one question at a time, each with what is still possible.
struct FProductChoice : Strata::TModel<FProductChoice>
{
	STRATA_MODEL_CLASS(FProductChoice)
	static constexpr auto _name = "product.choice";
	static constexpr auto _description = "Choose a Combination";
	static constexpr auto _rec_name = "words";
	static constexpr bool _transient = true;

	Strata::FMany2one FamilyId = Many2one("family_id", "product.product").String("Product").Required().Readonly().OnDelete(Strata::Cascade);
	Strata::FMany2many ChosenIds = Many2many("chosen_ids", "product.attribute.value").Relation("product_choice_chosen_rel").String("Chosen So Far").Readonly();
	Strata::FMany2many PossibleIds = Many2many("possible_ids", "product.attribute.value").Relation("product_choice_possible_rel").String("Possible").Readonly();
	Strata::FMany2one ValueId = Many2one("value_id", "product.attribute.value").String("Your Choice").Domain("[('id', 'in', possible_ids)]").OnDelete(Strata::Cascade);
	Strata::FText Words = Text("words").String("Not Possible").Readonly();

	Strata::FRecordRule OwnRule = Rule("product_choice_own_rule", LOCTEXT("RuleOwnChoice", "Combinations the user is choosing"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	// On to the next question, or to the product when there is none left.
	STRATA_METHOD("action_next", Next)
	Strata::FVals Next_Implementation();
};

// Where goods are counted, and what is said of goods of one product: their lots, the shelf they are put on, how many of them it
// holds and when more are ordered. None of these takes a product that has choices: goods are of one combination.
struct FVariantMove : Strata::TModel<FVariantMove>
{
	STRATA_MODEL_CLASS(FVariantMove)
	static constexpr auto _inherit = "stock.move";
	STRATA_CONSTRAINS("_check_product_is_one", CheckProduct, "product_id")
	void CheckProduct_Implementation();
};
struct FVariantMoveLine : Strata::TModel<FVariantMoveLine>
{
	STRATA_MODEL_CLASS(FVariantMoveLine)
	static constexpr auto _inherit = "stock.move.line";
	STRATA_CONSTRAINS("_check_product_is_one", CheckProduct, "product_id")
	void CheckProduct_Implementation();
};
struct FVariantQuant : Strata::TModel<FVariantQuant>
{
	STRATA_MODEL_CLASS(FVariantQuant)
	static constexpr auto _inherit = "stock.quant";
	STRATA_CONSTRAINS("_check_product_is_one", CheckProduct, "product_id")
	void CheckProduct_Implementation();
};
struct FVariantLot : Strata::TModel<FVariantLot>
{
	STRATA_MODEL_CLASS(FVariantLot)
	static constexpr auto _inherit = "stock.lot";
	STRATA_CONSTRAINS("_check_product_is_one", CheckProduct, "product_id")
	void CheckProduct_Implementation();
};
struct FVariantPutawayRule : Strata::TModel<FVariantPutawayRule>
{
	STRATA_MODEL_CLASS(FVariantPutawayRule)
	static constexpr auto _inherit = "stock.putaway.rule";
	STRATA_CONSTRAINS("_check_product_is_one", CheckProduct, "product_id")
	void CheckProduct_Implementation();
};
struct FVariantStorageCapacity : Strata::TModel<FVariantStorageCapacity>
{
	STRATA_MODEL_CLASS(FVariantStorageCapacity)
	static constexpr auto _inherit = "stock.storage.category.capacity";
	STRATA_CONSTRAINS("_check_product_is_one", CheckProduct, "product_id")
	void CheckProduct_Implementation();
};
struct FVariantReorderingRule : Strata::TModel<FVariantReorderingRule>
{
	STRATA_MODEL_CLASS(FVariantReorderingRule)
	static constexpr auto _inherit = "stock.warehouse.orderpoint";
	STRATA_CONSTRAINS("_check_product_is_one", CheckProduct, "product_id")
	void CheckProduct_Implementation();
};

#undef LOCTEXT_NAMESPACE
