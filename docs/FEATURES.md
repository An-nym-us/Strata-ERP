# Email, printing, files and the help desk

What the server does for every app.

## Email

Written and answered from the record it is about, in its chatter (app `mail`), for every model with `mail.thread`. A letter waits 10 seconds (it can be
taken back), then goes from the writer's own mailbox, else the company's server. An answer goes on its record; a letter to an address that makes records
makes one; from somebody known it goes to Emails to Sort; a stranger is told in a few fixed words that it was not delivered.

| What | Where it is set |
|---|---|
| the company's sender address, for "Ada (Your Company)" | Settings |
| servers that send (SMTP), tried by priority | Settings, Mail Servers |
| mailboxes letters are fetched from (IMAP), and addresses that make records | Settings, Incoming Mailboxes and Email Addresses |
| signing in with Google or Microsoft instead of a password | Settings, Mail Providers: the form says step by step how Strata is registered there |
| texts to use again, with fields of the record, in several languages | Settings, Email Texts |
| one's own mailbox, signature, and whether news comes by email or inside Strata | Preferences |
| who sorts what fits nowhere | the role "Sorts incoming emails" |

- Whoever may see a record may write to its customer. Nobody is added unasked. A letter shows nothing its writer may not see.
- Passwords and permissions are sealed (AES-256-GCM) with a key in the file `secrets.key`, in the data folder of the account the server runs as
  (or where `--secrets` says), not in the database. **A backup needs both.**
- A letter is shown as its words only: no pictures are fetched and nothing in it runs.
- A letter over 50 MB stays in the mailbox. More than 20 letters in two hours from one address go to the emails to sort.
- A stranger's notice carries none of the stranger's words. An address gets one a day (whatever stands behind a `+` in it), a domain five a
  day, all together sixty an hour; over that the letter goes to the emails to sort and no notice is sent. Lists, machines, `noreply` and
  `postmaster` are never answered. Who really sent a letter is not checked (no SPF, DKIM or DMARC): a notice can reach somebody who never wrote.
- What a provider permitted is sent to the mail server the provider's own form names and to no other.

A model whose records are made of letters takes `mail.alias.mixin` and says what to fill in:

```cpp
static constexpr auto _inherit = "mail.thread, mail.alias.mixin";
STRATA_METHOD("_message_new", MakeFromLetter)
int64_t MakeFromLetter_Implementation(Strata::FSuper Super, std::string_view Letter, std::string_view Defaults);
```

After the letter stands on the record, `_message_made(Letter)` is called. `Mail::SendAutomatic` (`apps/mail/MailOut.h`) sends a letter by itself: from the
company, in the customer's language, with buttons that lead to a page; one address gets ten in two hours at the most, and the addresses nobody
here has written to thirty an hour together.

### Pages opened from an email

The **only page without a login** is the one behind a secret link in an email: `/open/<secret>/<choice>`, for one record and some days. Opening it changes
nothing; what is pressed on it does. A wrong link, an old one and a deleted record are answered alike. A model has such a page with the mixin
`ir.open.page` (`base/models/ir_open_page.h`): `_open_page` says what stands on it, `_open_answer` takes the answer, and `Base::OpenLinkTo(Record, Days)` makes the link.
There is none until an administrator has logged in over an encrypted connection, or `web.base.url` was written down.

`Base::Worded(Record, "partner_id.name")` (`base/models/ir_wording.h`) writes a field out as a person reads it: in the language and on the clock of the
work, and empty where the user may not see it.

## Help Desk

The app `helpdesk`: an email to a team's address becomes a ticket on a board of stages, and the conversation goes on there.

| | |
| --- | --- |
| Handing out | off, everybody gets as many, everybody has as many open ones, or by tag |
| Time promises | "urgent tickets reach Solved within 8 hours": in the team's working hours, without the time in stages such as On Hold |
| Silent tickets | closed after so many days without a word, if the team wants it |
| Ratings | the letter that says "solved" has three faces; the page behind them takes a comment, for 30 days, once |
| Reports | tickets, promises kept, ratings, as charts and pivot tables |

Two roles: User works on tickets and cannot delete them, Administrator also keeps teams, stages and promises. A team can be for its members only;
whoever a ticket is assigned to sees it in any case. **Working hours** are in the app `resource` (Settings, Working Hours); `apps/resource/WorkingTime.h` counts with them.

## Printed documents

The server makes the PDF itself. An app describes a document as a view whose outermost element is `<document>`, changed by others as screens are:

```xml
<document string="Quotation / Order" address="partner_id" lang="partner_id.lang">
    <title string="Quotation" domain="[('state', '=', 'draft')]"><field name="name"/></title>
    <group><field name="date_order" string="Date" widget="date"/><field name="user_id"/></group>
    <field name="line_ids"><list><field name="name"/><field name="price" widget="monetary"/></list></field>
    <group class="totals"><field name="amount_total" string="Total" widget="monetary"/></group>
    <field name="note"/>
    <p>Thank you for your order.</p>
</document>
```

| Element | On the paper |
|---|---|
| `<title>` | what it is called, and the file with it; of several the last whose `domain` the record meets |
| `<group>` | facts side by side; with `class="totals"` sums at the right end, the last one the sum of all |
| `<field>` with a `<list>` in it | a table, its headings repeated on every page |
| `<field>`, `<p>` | a text under its label (`nolabel="1"`: without), and words for everybody |

Any of them takes a `domain`; what is empty is left out. `address` names the link to whom it goes to, `lang` whose language it is in. Every model with such a view
has Print in its gear menu and on its form, and the document goes along with an email at one click. It shows only what whoever prints it may see.

A company's look is on its form, under Documents: one of four looks, two colours, the letters, the paper (any size from 5 cm to 1.20 m), a tagline, a
footer; the logo is a PNG or JPEG up to 4 MB. The fonts have the Latin, Greek and Cyrillic letters; others print as empty boxes.

A document can also go straight to a printer on another machine. A Settings administrator adds the printer (Settings, Printers) and names the account
of the machine beside it, which works in the printer's company; that machine keeps the Print Station screen open in Chrome or Edge in its silent printing mode (or runs `tools/print-helper`
where no browser stays open), and prints what comes. Only that account takes the printer's documents, at most 50 wait, and a document is deleted with
its PDF as soon as the machine says that it printed. Several stations may be open for one account: each takes one document at a time for itself (`claim_job`),
for two minutes or until it says how it went (`end_claim`); one that did not print waits a minute.

## Files and pictures

```cpp
FMany2one Photo = Image("photo");       // a picture
FMany2one Contract = File("contract");  // one file
FMany2many Papers = Files("papers");    // any number
```

- Whoever may see the field of the record may open its files; whoever may change the record may add and remove them. Nobody has a right to the rows of
  `ir.attachment` themselves. A file nobody's record takes within a day goes, and so do those of a deleted record.
- A file can be 2 GB, sent in pieces of up to 8 MB that go on from where they stopped. What it is is told from its first bytes: PNG, JPEG, GIF and WebP
  pictures, PDFs, MP4 video and UTF-8 text are shown where nothing in them can run; sound files are not recognised and are only downloaded, as is all else.
- Every model with the chatter has a place for files (`attachment_ids`). `widget="avatar"` draws a picture round, `widget="attachment_image"` across a card,
  `class="oe_avatar"` puts it in the corner of a form.
- The bytes are in the folder given with `--files` (`strata-files` where the server runs, unless said), the rest in the database. **A backup needs both.** When the
  folder is away or full, adding a file is refused and everything else goes on.
