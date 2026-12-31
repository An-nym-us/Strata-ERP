// Printed documents: a view whose outermost element is <document> says what a record's paper shows, and any app can change
// another's with a view that inherits from it, as with screens. Filled with the record's values and drawn as a PDF here.
//
//   <document string="Quotation" address="partner_id" lang="partner_id.lang">
//       <title string="Order" domain="[('state', '=', 'sale')]"><field name="name"/></title>
//       <group><field name="date_order" widget="date"/><field name="user_id"/></group>            facts, side by side
//       <field name="line_ids"><list><field name="name"/><field name="price" widget="monetary"/></list></field>
//       <group class="totals"><field name="total_amount" widget="monetary"/></group>
//       <field name="note"/>   <p>Thank you for your order.</p>
//   </document>
//
// What is empty is left out, and so is an element whose domain the record does not meet. There is no code in it. The whole
// format, with words of every look, notes, columns, pictures and tables of one's own, is in docs/DOCUMENTS.md.
#pragma once

#include "Strata/Sdk.h"
#include "documents/Document.h"
#include "documents/StoredPictures.h"

namespace Strata::Documents
{

	struct FLayout
	{
		int64_t Id = 0;
		std::string Name; // "Quotation", in the language of the work
	};

	// The documents there are of a model's records, for whoever may read them.
	std::vector<FLayout> LayoutsOf(const FRecordset& Model);

	struct FPrinted
	{
		std::string Name, Bytes; // "Quotation S00012.pdf"
	};

	// The records as one PDF, each on its company's paper beginning on a page of its own, as the user of their environment may see them.
	FPrinted Print(const FRecordset& Records, int64_t Layout);

	// One record's words before they are drawn, read in the language of whoever gets it.
	FDocument Fill(const FRecordset& Record, const std::string& Layout);
	// The same of one of several in a file, which share the pictures they show.
	FDocument Fill(const FRecordset& Record, const std::string& Layout, FPictureShelf& Shelf);

} // namespace Strata::Documents
