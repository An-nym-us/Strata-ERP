# The format of printed documents

A printed document is a view whose outermost element is `<document>`. It is filled with one record's values and drawn as a PDF
(`src/documents`). This page is all there is of the format: every tag, where it may stand, and every value its attributes take. The lists are
closed. There is no style sheet, no code and no address of another server in a document.

- A tag that is not listed for a place prints nothing. A size, a colour, a number, a `format` or an order that is not as listed is refused in words
  that name the attribute and what it takes. A `widget` or `class` nobody knows changes nothing.
- What is empty is left out, unless `empty="…"` says what stands there.
- Every element inside `<document>` takes `domain` (it is printed when the record meets it), but for `<col>` and the columns of a `<list>`,
  and `groups` (it is there for whoever holds the role).

## The sheet: `<document>`

| Attribute | Values | Without it |
|---|---|---|
| `string` | the name in the Print menu, and the title where no `<title>` gives one | |
| `address` | a link of the record to a contact: whom it is written to | nobody |
| `lang` | a path to a language, as `partner_id.lang` | the language of whoever prints, also where they may not see that field |
| `paper` | `100x150`: width and height in whole millimetres, 50 to 1200 (labels: 10 to 1200) | the company's paper |
| `orientation` | `portrait`, `landscape` | as the paper is |
| `margins` | `15x20`: beside, and above and below, in whole millimetres, 0 to 100; never more than a third of the width or a quarter of the height, and less above and below where the company's head and foot need the room | by the size of the paper; on a low sheet less above and below, so that there is room for a few lines |
| `bare` | `1`: a sheet without the company's head and foot | with both |
| `labels`, `copies` | `4x12`: so many labels beside and below each other; the whole number that says how many of each | one document on a sheet |

`orientation`, `margins` and `bare` mean nothing for labels. On a label everything stands below each other in the middle, in letters of one size and colour
(headings bold, the title a little larger too, `class="large"` larger still), without the looks of words, lists and notes, and as far as there is room: what does not fit is left out, a `<hr/>` and the line of a `<sign>` as well. A table is refused.

## Parts

They stand in `<document>`, one below the other. Those marked *text* stand in a `<column>` and a `<note>` as well.

| Tag | What it is | Attributes |
|---|---|---|
| `<title>` | what the document is called | `string` |
| `<group>` | facts side by side; `class="totals"`: sums at the right end | `class` |
| `<field>` | a value under its label | `name`, `string`, `nolabel="1"`, `class="large"` (labels) and those of a value, below |
| `<field>` with a `<list>` | a table of the records the field lists | below |
| `<table>` | a table of one's own | below |
| `<p>` *text* | a paragraph | `align`, `size`, `color`, `ground` |
| `<h1>` `<h2>` `<h3>` *text* | a heading, which stays on the page where what follows it begins | `align`, `size`, `color`, `ground` |
| `<ul>` `<ol>` *text* | a list with dots or with numbers, made of `<li>`; one inside a `<li>` is a list in it, four deep at the most | |
| `<hr/>` *text* | a line from side to side | `color` |
| `<note>` | a coloured note: *text* parts, or words | `color` (its edge), `ground` |
| `<sign>` *text* | a line to sign on, with its words below it | `align` |
| `<picture/>` *text* | a stored picture | `file`, `width`, `height`, `align` |
| `<columns>` | two to four `<column>` beside each other; they share the width, those that are left where one is for a role | |
| `<pagebreak/>` | what follows begins a page; nothing before the first part, where a page has just begun, or where nothing follows (`<title>` is no part) | |

`<field widget="picture">` and `<field widget="qrcode">` stand wherever *text* parts do.

## Words

`<p>`, `<h1>` to `<h3>`, `<li>` (which takes what a `<p>` does), `<sign>`, `<td>` and `<th>` hold words, and in them, inside each other eight deep at the most:

| Tag | What it is |
|---|---|
| `<b>` `<i>` `<u>` | bold, italic, underlined |
| `<span>` | words with a `size`, `color` or `ground` of their own |
| `<field/>` | a value in the sentence |
| `<br/>` | a new line; a line end in the text is one, too, however it was typed |

| Attribute | Values |
|---|---|
| `size` | `small`, `normal`, `large`, `larger`, `largest` |
| `align` | `left`, `middle`, `right` |
| `color`, `ground` | six digits, `#1f4e79`: of the words, and of what is behind them |

A blank that stands alone between two tags is lost when a view is read. Write it inside one of them: `<b>Net </b><i>30 days</i>`.

## How a value is written

On every `<field>`, in the language of the document:

| Attribute | Values |
|---|---|
| `widget` | `monetary` (an amount in its currency), `date` (the day), `time` (the time of a moment), `percentage` (0.15 is 15%), `barcode`, `qrcode`, `picture` |
| `format` | of `widget="date"`: `short`, `medium`, `long`, `full` (with the day of the week) |
| `digits` | `0` to `6` decimals, of a number or a percentage |
| `empty` | what stands there when the field holds nothing: always words, also where the value would be a barcode, a QR code or a picture |

A `widget` or `digits` that does not go with what the field holds changes nothing: `widget="date"` of a name is the name.
Formatted text (HTML), files that are no pictures and secrets are not printed.

A field may be one of a linked record, along links to one record: `product_id.list_price`. Its value is read from the record at the end of the path,
and an amount is in that record's currency. `monetary` on a field of the record itself or of a line is in the currency of the document.
In a sentence, a cell and a group, `barcode`, `qrcode` and `picture` are printed as words; in a `<list>`, `barcode` is drawn as bars.

A part of a number reads as another number. So one in a table, below it as a sum, or in a sentence is never broken: it goes to the next line whole, and where its
column has no room for it, `###` stands there instead. On a label that holds for a number in a sentence with a blank before it: elsewhere there, keep the label wide enough.

## Tables

`<field name="line_ids"><list>…</list></field>` has a line for each record, `<list>` says which and in which order:

| Attribute of `<list>` | Values |
|---|---|
| `domain` | only the records that meet it |
| `default_order` | `price desc, name`: at most three stored fields of the lines |
| `default_group_by` | one field: the lines stand under its values, in the order those come first |

| Attribute of its `<field>` | Values |
|---|---|
| `width` | whole hundredths of the table's width, 1 to 100; the others share the rest, and more than there is is made to fit |
| `sum` | the words for a sum of the column, under each group and at the end. Of numbers only |
| `hide_empty` | `1`: left out where nothing stands in it, or nothing but 0 and what `empty` says; a 0 in it is not printed |

A sum adds up the decimals as they are kept, to fifteen places and exactly, for amounts and sums below 10,000,000,000,000. It is left blank where no line holds
a value, where they are in several currencies, and where one is larger. Its words stand in the first column that is printed where that adds up nothing itself, and
before the sum otherwise: they and it take two lines at the most, and `###` stands for both where that is too little. Of the name of a group two lines are printed at
the most, of the heading of a column three.

`<table>` holds `<col width="30"/>` for each column that has a width (as above), then `<tr>` with `<td>` and `<th>` (a heading), which hold words and take
`align`, `size`, `color` and `ground`. At most 12 columns and 500 rows. A cell whose `domain` is not met stays empty; one that `groups` takes away
is gone, and those behind it move up: give the whole column's cells the same `groups`. A row none of whose cells is left is gone, too.

A table goes on over the pages between two lines of writing. No table is wider than the page.

## Pictures and codes

A picture is a PNG or a JPEG of up to 4 MB, one the record has in a picture field (`<field name="image_1920" widget="picture"/>`) or a stored one by its
number (`<picture file="%(app.picture)d"/>`). A stored one is printed when whoever prints may see the field of the record it is on, and left out without a word otherwise.
`width` and `height` are whole millimetres, 1 to 1200: the picture keeps its shape inside them, and is made smaller where the page or the column is. At most
50 different pictures go into a file; those that cannot be printed are not counted.

`widget="barcode"` draws an EAN or a Code 128, `widget="qrcode"` a QR code of up to 600 bytes; its `width` is 10 to 100 millimetres, 25 without one. A text that is too long for its
code, or that no scanner could give back, is printed as words.

## Whose eyes

A document shows only what whoever prints it may see. That holds wherever a field is named: as a part, in a sentence, in a condition, an order, a group, a sum, a picture,
and as the language of the paper. Of a field they may not see, one step away too, neither the value nor the name is printed: a condition on it is not
met, an order by it is as if it were not written, a column of it is not there, and `empty` says nothing of it. The same holds for every field of a
model they have no right to read, and of a secret, whoever prints.

The company, its paper and the currency of an amount are read as the system: they are part of how the paper looks.

## Limits

2,000 parts; 10,000 records in the field of a table, before its `domain`, and 100 columns; 2,000 pages in a file; 200 records at once, or 5,000 labels.

The letters are Latin, Greek and Cyrillic. Others print as empty boxes, and nothing is written from right to left.

## For example

```xml
<document string="Offer" address="partner_id" lang="partner_id.lang" margins="20x15">
    <title string="Offer"><field name="name"/></title>
    <p>Dear <field name="partner_id" empty="customer"/>, this offer holds until <b><field name="validity_date" widget="date" format="long"/></b>.</p>
    <field name="line_ids">
        <list default_order="price desc" domain="[('price', '&gt;', 0)]">
            <field name="name" width="60"/>
            <field name="product_id.list_price" string="List price"/>
            <field name="price" widget="monetary" sum="Total"/>
        </list>
    </field>
    <note color="#1f4e79" ground="#eef3f8"><p>Prices are <u>without</u> tax.</p></note>
    <columns>
        <column><sign>For us</sign></column>
        <column><sign>For <field name="partner_id"/></sign></column>
    </columns>
</document>
```
