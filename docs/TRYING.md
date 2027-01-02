# Trying what phase two added

This guide is for trying phase two on the demo, in a browser on a computer and on a phone. It was written from the code,
not by clicking through the running demo. A step I could not confirm there says "(not checked)".

A few names used throughout:

- The grid of dots at the top left opens the home screen, where the apps are.
- "Open Settings" means: go home, open the **Settings** app, then click the item named in the top bar.
- The gear at the right end of the bar above a list or a record is the **Actions** menu. On a phone's record form it is **⋯ More actions**.
- The starting administrator (`admin`) holds the roles named below when their app is installed. Other people get a role in **Settings → Users** by opening the person and using the **Roles** tab.

## Print a document as PDF

**Where:** in a list, tick rows first, then **Actions → Print**. On a record form, use the printer-icon **Print** button or **Actions → Print**. The documents in the code today are Sales → Orders (**Quotation / Order**), Contacts (**Contact Card**), Project → Tasks → My Tasks or All Tasks (**Task Sheet**), and Helpdesk → Tickets → My Tickets or All Tickets (**Ticket**). No other model has a document. The company's look is under **Settings → Companies →** open the company **→ Documents**: four looks, two colours, letters, paper, tagline, footer and logo.

**Who:** any Internal User who may open the record. The company's document look and logo are set by **Administration / Settings**.

**Steps:**

1. Open a list with a document: Sales → Orders, Contacts, Project → Tasks → All Tasks, or Helpdesk → Tickets → All Tickets.
2. Tick between 1 and 200 rows. Print only appears in **Actions** after a row is picked. Or open one saved record instead.
3. Click **Actions** (on a phone form, **⋯ More actions**) and open **Print**.
4. Click the document name, for example **Quotation / Order**. A form with exactly one document also has the printer-icon button.
5. The browser downloads a PDF named after the record.

**What you should see:**

- A downloaded PDF such as `Quotation S00012.pdf`, or `Quotation / Order (3).pdf` for several records. It carries the record's fields, tables and totals, with the company's colours and logo.
- Records you may not read are left out. More than 200 rows, or none, says "Choose between 1 and 200 records to print at once."

**Why it may not work:**

- No rows are ticked, or the model is not one of the four above, so there is no Print section. A form with unsaved changes or a new record has the button disabled.
- The browser blocked the download.
- The company has no logo, or the file was refused: only PNG and JPEG up to 4 MB are taken.
- A record missing from the PDF is one you may not read.

## Print straight to another machine (Print Station)

**Where:** an administrator adds a printer in **Settings → General Settings → Printers → Printers → New**. On the machine that prints, open the server's address ending in `/#/print-station` in Chrome or Edge, logged in as that printer's account. The page is headed **Print Station** and has no menu item. Pending items are under **Settings → Documents to Print**.

**Who:** **Administration / Settings** adds the printer and names its printing account. A printer is offered to Internal Users of its company: everyone if **Who may print on it** is empty, otherwise only the named people (and the printing account). Only the printing account receives its documents.

**Steps:**

1. As Settings: **Settings → General Settings → Printers → Printers → New**. Give a **Name**, choose the **Printing account** (the account that will stay logged in on the printing machine), and optionally **Who may print on it** and **Company**. Save.
2. On the printing machine, start Chrome or Edge with `--kiosk-printing` so it prints without a dialog, log in as the printing account, and open the address ending `/#/print-station`. Leave this page open.
3. The page should say **Waiting for documents**. Reload it after adding or renaming a printer.
4. On your own computer, tick rows in a list or open a form, then **Actions → Print → "{document} on {printer}"**. The printer's entry ends with "(off)" when its station has not asked for a minute.
5. You should see "Sent to {printer}." and the station briefly says **Printing...**, then lists the document with a ✓ and the time.
6. **Settings → Documents to Print** lists what is still waiting. A printed document is removed, with its PDF, once the station has taken it.

**What you should see:**

- The toast "Sent to {printer}."; if the printer was off, "It prints once its machine is on."
- The station shows **Waiting for documents** or **Printing...**, and "For {printer}. Leave this page open; what is sent here prints at once."
- Up to 50 documents may wait. The 51st is refused with "The printer has 50 documents waiting: send this again once it has printed some." One sender has at most 25 of these places.
- **Undo** in the toast takes the document back, as long as no station is printing it. One nobody prints is deleted after a week.
- In a copied or restored database, documents that waited are marked **Put aside** in **Settings → Documents to Print** and do not print: tick them, then **Actions → Print again**.

**Why it may not work:**

- The station says "No printer names this account as its machine..." when it is logged in as another account, or the printer's **Printing account** is somebody else.
- The printer ends "(off)" while the station page is closed, asleep, or over a minute quiet. The document waits.
- "This browser did not print ... Use Chrome or Edge." means that browser refused to print the PDF; it is tried again after a minute, and the documents after it have their turn meanwhile.
- A station that was closed while it printed keeps its document for two minutes; then another station, or the same page opened again, prints it.
- Without `--kiosk-printing`, the browser's print window appears instead of printing. A list or form opened before the printer was added has to be reloaded.

## Picking rows of a list, with a mouse and on a phone

**Where:** the left column of any list that offers something to do with picked rows. A tick shows on the row under the mouse; once one row is picked, ticks show on every row and in the header (the header tick is **Select all**). On a phone the tick column appears only after a row is picked.

**Who:** an Internal User who may do something with picked rows: delete, export (**Export / Access to export feature**), or change, duplicate, archive or run a list action. Without any of those, a list has no tick column.

**Steps:**

1. With a mouse, move over a row and click its tick (or the blank tick cell). Clicking the row's text opens the record. With a finger, press and hold a row for about half a second (500 ms).
2. The row is picked. Ticks now show on every row and the header, and picked rows are tinted. On a phone a short tap now picks or drops a row instead of opening it.
3. Tick more rows, or click the header tick to pick all records that match the search. Grouped lists have no Select all.
4. With rows picked you can use what you are allowed to: **Delete (N)**, or **Actions → The N picked → Export**, **Change a field**, **Duplicate**, **Archive** / **Unarchive**, a server action, or **Print**. **Actions → All of them** still has **Import records** and **Export all**.
5. Untick the last picked row to leave picking mode. On a phone a short tap on the last ticked row does it; the tick column hides again.

**What you should see:**

- Tinted rows, ticks on every row, **Delete (N)** when you may delete, and the picked rows under **Actions** ("The N picked").
- **Change a field** opens "Change N record(s)", then says "N record(s) changed" with **Undo**.
- Duplicate and Archive say "N record(s) duplicated", "archived" or "brought back".

**Why it may not work:**

- No tick column at all means you have none of delete, export or an action here.
- With a mouse the tick is invisible until you hover the row or reach it by keyboard. Clicking row text opens the record instead of picking it. On a phone a short press opens the record; hold longer.
- A new search, filter, sort or reload clears the selection. In a grouped list there is no header tick.

## Connect a mailbox

**Where:** a person's own mailbox is in their name menu at the top right **→ Preferences → Messages → Own mailbox**. An administrator sets up sending in **Settings → General Settings → Email**: **Sender address**, and **Email screens → Mail Servers**. A Mail Server is opened to personal mailboxes by ticking **People may connect their own mailbox**.

**Who:** any Internal User may connect their own mailbox, but only at a Mail Server an administrator opened that way. **Administration / Settings** sets the sender address and the Mail Servers.

**Steps:**

1. As Settings: **Settings → General Settings**, choose **Email**, set **Sender address**, and under **Mail Servers** click **New**. Fill **Name**, **Server**, **Encryption**, **Port**, **Login**, **Password**. Tick **People may connect their own mailbox** if people should use it for their own mail. Save, then click **Try it**.
2. **Try it** should say "It works: the server lets Strata in." It only checks the login; nothing is sent. **Send a test letter** sends one to your own email address (set it on your user first) through this server. The same button stands under **How email stands** at the top of the **Email** settings, which shows at a glance whether sending and fetching work, when they last did, what went wrong, and how many letters wait, failed or are to sort.
3. As any Internal User: click your name at the top right **→ Preferences**.
4. Under **Messages**, find **Own mailbox** and click **Connect my mailbox**.
5. Choose the **Server** if you are offered several. Enter **Email address**, **Login** and **Password of the mailbox**, then click **Connect**. Some providers want an app password made in your account there; it is kept sealed and never shown. If the server is set to sign in with Google or Microsoft, the button reads **Sign in with {provider}** instead; you sign in on the provider's page.
6. On success it says "Connected. What you write to customers goes out from {email}." To test, open a record with chatter, click **Comment**, tick or add a recipient under **By email to**, click **Send**, and wait 10 seconds. While it waits you can still take it back with **Undo**.

**What you should see:**

- The connected address with a tick, the server's name, and **Change** and **Disconnect**.
- A comment sent by email shows "On its way to ..." and later its delivery status under the message: sent, waiting, or not sent with **Try again**.
- Only mail to customers goes from your own mailbox. Colleague notices and automatic mail still use the company's sender.

**Why it may not work:**

- "No mail server is open for own mailboxes..." means no Mail Server has **People may connect their own mailbox** ticked.
- "It does not work yet. {server's message}" is the provider's refusal: wrong server, port, encryption, login or password, or the provider wants an app password or has sending turned off. The line below it says what to look at. "Could not connect to the server" is always said in the same words, whatever the cause: that stands in the server's log. A server inside your own network must be named by whoever runs Strata, in the settings file under `mail_inside_addresses`. "A password is not sent over a connection that is not encrypted. Choose TLS or STARTTLS for this server." means exactly that.
- A comment box says "Email is not set up yet..." when the company has no sender address or no Mail Server that sends for it. An administrator reads which of them is missing, with a link **Set it up**.
- Connecting a personal mailbox is for sending only. Incoming mail is the next section.

## Mail coming in to a record or the catch-all

**Where:** **Settings → General Settings → Email → Incoming Mailboxes** holds the mailbox that catches incoming mail (the "catch-all"); there is no switch with that name. **Email Addresses** holds addresses that make new records, and a Helpdesk team has an **Email Address** of its own. Mail from a customer that answers a record's email goes on that record's chatter, marked **By email**. Mail that fits no record and no address is in the **Emails to Sort** app on the home screen.

**Who:** **Administration / Settings** sets up Incoming Mailboxes and Email Addresses. A **Helpdesk / Administrator** may also set a team's Email Address. Anyone who may open a record may reply on it or write to its customer. **Emails to Sort** is for **Email / Sorts incoming emails** and **Administration / Settings**.

**Steps:**

1. As Settings: **Settings → General Settings → Email → Incoming Mailboxes → New**. Fill **Name**, **Address**, **Server**, **Encryption**, **Port**, **Login**, **Password**; Save, then click **Try it**. It should say "It works: the mailbox is open to Strata."
2. Wait until **Last looked** has a time. The background job **Fetch emails** runs every minute. The first fetch only records a starting point and skips what was already in the mailbox; then send a new test message.
3. To put an answer on a record: open a record with chatter, send its customer an email from the record (see **Connect a mailbox**), then reply to that email from the customer's mail program. The reply should appear on the same record, marked **By email**.
4. To make a new record from an email: add its address under **Email Addresses** (with **Address**, **Makes a**, **Company**), or set a Helpdesk team's **Email Address**. Send a new email with that address in To or Cc. A new record is made (with the demo apps, a Helpdesk ticket); a Helpdesk team thanks the sender.
5. For the catch-all tray: send mail to the Incoming Mailbox from an address already saved as a Contact, with no matching reply and no address in To or Cc. Open **Emails to Sort** from the home screen and find it under **To sort**.
6. Open the letter. Set **Put it on** to a record and click **Put it there**; or choose **Or make a new** and click **Make it**. **Put aside** keeps it for later; **Send it back** sends a notice that nobody reads that address.

**What you should see:**

- A time under **Last looked**; failures under **What went wrong**; replies shown as comments marked **By email**; tickets or other new records; the tray list with **To sort** and **Put aside** filters.
- After **Put it there** or **Make it**, the letter leaves the tray and sits on that record.
- A new mail from a stranger that matches no address is not kept in the tray: the stranger gets a short "Your message was not delivered" notice.

**Why it may not work:**

- No old mail appears after setup: only mail arriving after the first fetch is read. Mail is fetched by a background job every minute; if the server's jobs are not running, nothing is fetched.
- Changing the server or login resets the starting point. **Look into it** may warn that earlier mail was skipped.
- No reply is attached unless it answers a message sent from the record and keeps the usual reply headers. Only the first incoming mailbox in order gets the automatic Reply-To.
- No new record unless the address is in an alias or a team's Email Address, exactly as written.
- A letter over 50 MB stays in the mailbox. Very many from one address in a short time go to the tray with **Why it is here**. **Emails to Sort** is missing from the home screen if you lack its role from the Who line.

## Help Desk

**Where:** the **Helpdesk** app on the home screen. Its menus are **Overview**; **Tickets → My Tickets / All Tickets**; **Reporting → Ticket Analysis / Time Promises / Customer Ratings**; **Configuration → Helpdesk Teams / Stages / Time Promises / Tags**. The shipped team is **Customer Care**, with the stages **New**, **In Progress**, **On Hold**, **Solved** and **Cancelled**.

**Who:** **Helpdesk / User** works on tickets of the teams open to every Help Desk user and of teams they belong to. **Helpdesk / Administrator** also sees every team and keeps teams, stages, time promises and tags. A ticket assigned to someone is always visible to them. The starting administrator is a Helpdesk Administrator.

**Steps:**

1. Go to **Helpdesk → Tickets → All Tickets → New**. Fill **Subject**, **Helpdesk Team** (**Customer Care**), **Customer Name**, **Customer Email** and **Description**; Save. The ticket gets a number such as `00001` and comes in at **New**; its card is on the All Tickets board.
2. Click **Assign to me**, set **Priority** or **Tags**, and click a stage such as **In Progress**, then **Solved**, in the header bar.
3. As Helpdesk Administrator, open **Configuration → Helpdesk Teams → Customer Care**. Tick **Hand out new tickets** and choose **How**; set **Email Address**; tick **Time Promises** and/or **Customer Ratings** as wanted; Save. **Visibility** can be **Members of the team only**.
4. Send a new email to the team's **Email Address** (with Incoming Mailboxes set up). Wait a minute. A ticket should appear in the team's **New** stage, given to someone by itself when handing out is on, and the sender gets "We got your request...".
5. For a time promise: create it under **Helpdesk → Configuration → Time Promises → New** (**Team**, **Priority**, **Tags**, **Customers**, **Reach Stage**, **Within**, **Except in**), then make a new ticket that matches. The ticket shows **Promised until** and **Promise** (In Time, Kept or Late), and its **Time Promises** tab lists each promise.
6. Move a ticket to **Solved**. With **Customer Ratings** on, the customer's "Ticket: solved" email has three faces. Open its link without logging in: **How did we do?**, choose **Satisfied**, **Okay** or **Dissatisfied**, add a comment, **Send**. It should say "Thank you for telling us."; the ticket's **Rating** tab shows it.

**What you should see:**

- A board of tickets by stage and a list; Overview tiles (**My open tickets**, **Unassigned**, **Urgent**, **Late**, **Hours to close, 30 days**, **Satisfied, 30 days**).
- Ticket cards with stage, assignee, priority and promise badge, plus the three reports.
- A new email ticket uses the email's subject as **Subject**, or "(no subject)".

**Why it may not work:**

- No email ticket: Incoming Mailboxes unset, the team has no **Email Address**, the address is a duplicate ("This address makes records already."), or the mail was there before the first fetch.
- Handing out is off, nobody is eligible, or the ticket is already assigned or closed. **By tag** only uses rows under **Who takes which tag**. Configuration menus are for Helpdesk Administrator, and a Helpdesk User cannot delete tickets.
- A time promise needs the team switch on, a rule for that exact team and priority (and any listed tag or customer), and the rule has to exist before the test ticket. Promises are attached when a ticket is made. **Late** may take the next 5-minute check.
- Ratings need the team switch, the stage's **Email to the customer** and **Asks for a rating** ticked, a **Customer Email**, and a working sender.
- A rating link is good 30 days and once only: "This link does not work any more" or "This was answered already." The link uses the server's own web address; on a phone that address must be reachable from the phone.

## Files and pictures on records

**Where:** pictures are the tile at the top of a contact (**Image**), a user (**Settings → Users**) and **My account**; also **Company Logo** on **Settings → Companies** and the required **Picture** on **Settings → Home Screen Pictures**. Files are under the chatter, under the heading **Files**, on any record with chatter: contact records, sales orders, projects and tasks, helpdesk tickets and teams. Project task cards show a read-only **Cover Image**. Attachments on an email in **Emails to Sort** show under **Files**, read-only.

**Who:** any Internal User who may open the record may see and download its files and pictures. Whoever may change the record may add, replace or remove them. **My account** is each person's own picture. Changing another user's picture in **Settings → Users** needs user management (**Administration / Access Rights** or **Administration / Settings**). The company logo and Home Screen Pictures gallery need **Administration / Settings**. Contacts are changed by holders of **Contact Creation**, which those roles include.

**Steps:**

1. Open a contact (**Contacts**), a sales order, a project task or a helpdesk ticket. A contact has a picture at the top; all of them have a chatter and **Files** below it.
2. For a picture: click the pencil **Choose a picture** (or drop an image on the tile), or on a phone use the ◉ **Take a photo** button, allow the camera, then **Take the photo**. Click **Save** on the form. On **My account** the picture is kept as soon as it arrives.
3. For files: in **Files** click **+ Add files, or drop them here**, or drop files there. The paperclip in the comment writer is titled **Add files**. Files under the chatter are saved as soon as they arrive; a new record must be saved before its chatter opens.
4. A ring shows how far an upload has got. Up to 3 files go at once, with **Stop** on each. A failed one shows why, with **Try again**.
5. Click a picture or file tile to open the viewer: pictures, video, sound, PDFs and text are shown there (text only its first 512 KB). Other kinds say "This kind of file is not shown here. Download it to open it." Use the arrows or ← and →, **Download**, or × (**Close**).
6. Remove a file with its × (**Remove**) before saving; for a saved one, remove it and Save. Removing a chatter file asks "Delete ...? This cannot be undone." A picture's × is **Remove the picture**.

**What you should see:**

- A thumbnail or tile with the file's name and size, the upload ring filling, ✓ Saved after saving a form, and the viewer opening over the screen.
- A file may be 2 GB. The camera asks the browser's permission and makes `Photo.jpg`.

**Why it may not work:**

- The form refuses to save with "A file did not arrive: try it again, or take it off". Retry or remove the failed upload.
- A picture must be PNG, JPEG, WebP or GIF: "Choose a picture: a PNG, JPEG, WebP or GIF file".
- The camera button is absent without camera support, or says "The camera cannot be used. Allow it in the browser, or choose a picture instead." A browser also needs HTTPS or localhost for a camera.
- Adding or removing needs write access; a read-only form only lets you view. Files you cannot see belong to a record you may not read, or are unsaved files of someone else.
- Over 2 GB gives "a file may be 2 GB at the most." Too many unsaved files gives "you have added many files without saving them: save the records they are for, or wait a day". The allowance is **Settings → General Settings → Users → Files not yet saved, per person (MB)**. A server without a files folder says "this server keeps no files: whoever runs it starts it with --files <folder>".

## Background jobs and the Background Jobs page

**Where:** the ring in the top bar, titled **Background jobs**, appears while you have a job from the last day, or a failure to show. Hover or click it for your jobs; click one to open its window. **Show all** (administrators) and **Settings → Background Jobs** open the full list. Jobs start by themselves for an import over 500 rows, an export over 20,000 records, a delete larger than **Records deleted in one go** (default 10,000), and scheduled actions such as fetching mail.

**Who:** any Internal User sees and stops their own jobs in the top bar. **Administration / Settings** sees every job in **Background Jobs** and the failed count. Import needs **Import / Access to import feature**; export needs **Export / Access to export feature**; delete needs the right to delete those records.

**Steps:**

1. Start a long job: import more than 500 rows (**Actions → Import records**, with import rights), export more than 20,000 records (see **Big exports**), or tick more rows than **Records deleted in one go** and press **Delete (N)**. Deletion is real: lower **Settings → General Settings → Screens → Records deleted in one go** first if you want to try it.
2. Watch the ring in the top bar fill. Hover it: your jobs are listed under **Background jobs**. Click one to open its window.
3. The window shows the job's name, a ring, "done of total" and about how long is left, with **Stop it**. You may close the window: "You can close this window: the work goes on, and the top bar shows how far it is." A stopped export says "Stopped. Nothing of it was saved."; a stopped delete says "Stopped. What was done so far is saved." and offers **Go on**.
4. Wait for the ring's tick. A notice says "{name}: done"; an export's window shows "N lines written to FILE" with **Download** and "SIZE, kept for a day".
5. As Settings: **Settings → Background Jobs**. Use the filters **Failed, nobody looked yet**, **Failed**, **Waiting or running** and **Started by people**. Open a job for **Try again**, **Put aside** or **Stop**, and **What went wrong**.
6. A job that fails while still able to retry shows "It did not work: {problem}" and "It is tried again at {time}." After 5 tries (about 1, 5, 30 and 120 minutes apart) it turns red. **Try again** resets it; **Put aside** only clears the red mark.

**What you should see:**

- Rings that fill, ticks for done, a red **!** and count for failed, a pause mark for stopped, and a clock for waiting.
- The Background Jobs list shows name, **Started by**, date, progress and problem. Its form shows **Started by**, **Failed tries**, **Not before**, **Started**, **Ended**, **What went wrong** and **What runs** (Model, Method, Scheduled Action).
- Failed jobs also put a notice under the bell and **Settings → Notices**.

**Why it may not work:**

- No ring means nothing of yours is waiting, running or recently done, and no failure is waiting for you.
- A job stuck at "It starts as soon as its turn comes." usually means the server runs no job workers, or they are all busy (two at a time by default). A job started by an archived user fails with "Whoever started this does not work here any more."
- A download is only for the person who started the export, and only for a day.
- The Background Jobs page is only in Settings, so non-administrators only see the top-bar list of their own jobs.

## Big exports

**Where:** on a list or board, the gear **Actions** at the right end of the bar above the view. With nothing ticked it has **Export all**; with rows ticked, **The N picked → Export** and **All of them → Export all**. The dialog is titled **Export**. For more than 20,000 records, the file is made as a background job.

**Who:** **Export / Access to export feature**. The starting administrator holds it; Settings alone does not give it. Give it in **Settings → Users →** the person **→ Roles**.

**Steps:**

1. Open a list whose search finds more than 20,000 records. If none does, open a project under **Project → Projects** and click **Add 10,000 Tasks** in its header twice (a Settings administrator; each press asks to confirm; needs the Project demo app). Then use **Project → Tasks → All Tasks**.
2. With nothing ticked, click **Actions → Export all** (or tick some rows and use **Actions → The N picked → Export**).
3. In **Export**, tick the fields the file is to hold on the left; use **+** to go into a linked record. Order them under **Columns of the file (N)** by dragging or with ↑ ↓, and pick **Excel** or **CSV**.
4. Leave **to be imported again** off unless the file should go back in: it changes the headings to field names and adds **ID**. Click **Export**.
5. If there are 20,000 or fewer records, the browser downloads the file at once and a notice says "N lines written to NAME". If there are more, the dialog closes and says "The export goes on in the background. The top bar says when the file is ready."
6. When the top-bar ring finishes, open the job from **Background jobs** and click **Download**. The window shows "N lines written to FILE" and "SIZE, kept for a day".

**What you should see:**

- For a big export, a job named **Export of {title}** with a ring, then a **Download** button.
- Exactly 20,000 records is still immediate; more than 20,000 runs in the background. The export contains only records you may read.

**Why it may not work:**

- **Export** and **Export all** are missing without the export role. The server says "You may not export records. Ask your administrator for the role 'Access to export feature'." **Export** stays disabled until a field is chosen.
- "This would be more than 10485760 values. Choose fewer records or fewer fields." means the rows times the fields are too many; pick fewer. A file or picture cannot go in a sheet.
- Too many unsaved files gives "you have added many files without saving them..." — save or remove files, or raise **Settings → General Settings → Users → Files not yet saved, per person (MB)**.
- The download is only for the person who started the export and is gone after a day; the job's result is cleared after 7 days.

## Custom filters and groupings

**Where:** the small ▾ at the right end of the search box (its name is **Filters**) on a list or another view. The panel has **Filters**, **Saved** and **Group By**, with **Add Custom Filter** and **Add Custom Group**. On a phone the same ▾ is below the title in a one-column bar.

**Who:** any Internal User may build and use custom filters, group by fields and keep a search of their own. Shared searches reach only people in one of the owner's companies who may read the model and every field the search looks at. Fields a person may not see are neither offered nor accepted.

**Steps:**

1. Open a list, for example **Sales → Orders**. Click the ▾ at the right of the search box, then **Add Custom Filter**.
2. Choose **All of these**, **Any of these** or **None of these** for the first group. Pick a field, an operator (such as **contains**, **is equal to**, **is greater than**, **is after**, **is set**, **is in**), and a value or ticked choices.
3. Use **+ Rule** for another condition and **+ Group** for a branch. A link field offers **matches** and **matches none of**, which open a rule group about the linked records. **Add** stays disabled until every rule is complete.
4. Click **Add**. The rule shows as a removable facet in the search box and the list reloads with matching records only.
5. Click the ▾ again, choose **Add Custom Group**, and pick a field. The rows are grouped with counts, and the grouping shows as a facet.
6. In the **Saved** column click **Save current search**, type a **Name**, click **Save**. The name appears under **Saved**. Next to your own saved search, click the share arrow (titled **Share**): choose **People** and/or **Everyone in**, then **Save**. Received searches have no delete or share buttons.

**What you should see:**

- The sentence of the rule as a facet, fewer records (or more, with any/none), group rows with counts, and the saved name in the **Saved** column.
- The **Share {name}** box says "Only people who may see everything this search looks at receive it." A recipient finds it under **Saved** in the same view.

**Why it may not work:**

- The **Saved** column fills when the panel is opened, so close and reopen the ▾ after saving or receiving one. A field you cannot see is not offered, and the server refuses it.
- A shared search is not shown to someone who is missing any field it uses, or who is working in another company than the one it was shared with.
- "Not everybody chosen may use this filter, which looks at what they cannot see: {names}." names the people left out; "A filter is shared only with a company you work in." explains a company you cannot share to.
- A duplicate name says "A filter of that name is there already: choose another name."
- On a phone, typing and pressing Enter only runs the text search; custom filters start at the ▾.

## Server actions

**Where:** an action bound to a model appears in a list's **Actions** menu under **The N picked** after rows are picked, and in a saved record's **Actions** menu (a phone form: **⋯ More actions**). A server action put in a menu appears as a button in the top bar of the app whose menu holds it. There is **no screen that creates server actions**, and no app or demo data ships one; an app's data files or the server's API adds them. Only **Administration / Settings** may create or change one.

**Who:** an action is run as the person who presses it, with that person's rights. An empty **Allowed Groups** means anyone who may change those records; otherwise only people holding one of the listed roles. On a list or form the person must also be able to write the records, and a called method must be public.

**Steps:**

1. First there has to be one for the model. The three kinds are **Update Record** (set one field of each record to a value), **Call a Method** (run a named method of the model) and **Multi Actions** (several in order). A list or form action needs **Binding Model** set to the model, **Binding Type** Action, and **Binding View Types** including **list** and/or **form**. (not checked: whether your demo has one — none ships and there is no screen to make one.)
2. Open that model's list, tick one or more rows, click **Actions**, and look under **The N picked** for the action's own name. Or open a saved record with no unsaved changes and click **Actions** (phone: **⋯ More actions**); its name is in the menu.
3. Click the action's name. Wait for the screen to reload or for a notice.
4. For **Update Record**, read the changed field on the records. For **Call a Method**, if the method returns words they appear as a notice for a few seconds; a returned page, address or screen is followed. **Multi Actions** runs each in turn; if any fails, nothing is kept.
5. A server action placed in a menu runs from that top-bar button with no records picked. The other action kinds — **Action URL** (opens an address, in a new window, this window or as a download) and **Client Action** (such as **print_station** or **display_notification**) — also have no creation screen and show only as menu entries.

**What you should see:**

- The action's name in the **Actions** menu, the record's value changed after **Update Record**, or the method's message as a notice.
- **Update Record** shows no toast; the changed value is the sign.

**Why it may not work:**

- The action is not in the menu: the model is not bound to it, no rows are ticked in a list, the form is new or has unsaved changes, its **Binding View Types** leave out this view, its **Binding Type** is Report (not offered here), or you lack one of its **Allowed Groups** or the right to change the records. A screen already open when the action was added has to be reloaded.
- A save is refused when a value is not written as JSON (text needs its quotes), when an update names a field that is not a plain field of the model, when the method is missing or its name starts with an underscore, or when a **Multi Actions** list is empty, cyclic or mixes models.
- A wrong model, missing role or missing action answers "there is no server action ...".
- The URL action accepts only `http://`, `https://` or a Strata path starting with a single `/`; `javascript:` and the like are refused.

## Home screen background

**Where:** on the home screen, the small round picture button at the bottom right, titled **Home screen background**. Its panel of the same name offers **As my company has it**, **Moving waves**, **Picture** and **Plain**. Under **Moving waves**: **Colours** (**Dreaming City**, **Copper**, **Ocean**, **Aurora**), **Speed** (**Calm**, **Normal**, **Lively**) and **The waves follow the mouse**. Under **Picture**: **Rock strata**, **Copper glow**, **Dusk** and the company's gallery pictures. An administrator's company choices are in **Settings → General Settings → Home screen** (**Home screen background**, **Picture**, **The same for everyone**), and gallery pictures in **Settings → Home Screen Pictures**.

**Who:** any Internal User may pick and save their own background, colours, speed and mouse setting. **Administration / Settings** sets the company's default background and picture, uploads gallery pictures, and may force one background on everyone. Pictures in the gallery are read-only to everyone else.

**Steps:**

1. Go to the home screen (the grid of dots at the top left) and click the round picture button at the bottom right.
2. Pick **Moving waves**, choose a colour and speed, and tick or untick **The waves follow the mouse**. Or pick **Picture** and click **Rock strata**, **Copper glow**, **Dusk** or a gallery picture. Or pick **Plain**. The home screen behind the panel previews it at once.
3. Click **Save**; **Cancel** goes back to what you had. **As my company has it** takes the company's choice.
4. As Settings: **Settings → General Settings → Home screen**. Set **Home screen background** (for a gallery picture, choose **A picture of the company's**), choose the **Picture**, then **Save**. Tick **The same for everyone** and **Save**; the warning reads "Everyone gets the same background and nobody may pick their own. That is boring and no fun. Do it anyway?" Use **Save anyway** or **Cancel**.
5. Upload a gallery picture: **Settings → General Settings → Home Screen Pictures → New**, give a **Name**, add the **Picture** (PNG, JPEG, WebP or GIF) and a **Company** if several are on; Save.
6. Reopen the home background panel to see the new gallery picture and click it.

**What you should see:**

- The preview changes at once. After **Save** it stays after a reload, and the waves roll slowly with the chosen colours and speed, following the mouse if ticked.
- A forced company background shows a text-only panel: "Your company shows everyone the same background." with **Close**, on every home screen of that company.
- The playful warning appears only when turning the same-for-everyone switch on.

**Why it may not work:**

- The panel offers only **Close** because the company forces the background. Turn **The same for everyone** off in Settings and save. A changed choice is lost if you used **Cancel**.
- After changing the company setting, other people's already-open home screens keep the old look until they reload. A newly uploaded gallery picture is not in an open panel: close and reopen it.
- If a chosen picture was deleted or belongs to another company, the home screen falls back to moving waves.
- **The waves follow the mouse** only works where there is a mouse; on a phone there is none. Without the browser's drawing support the waves show as a still gradient. A non-administrator cannot upload gallery pictures or change the company choice.

## The database manager

**Where:** the address of the server ending in `/web#/databases`. It exists only when the server runs with several databases (`dbfilter` in `strata.conf`); a normal one-database demo has no manager there. It answers the server's own computer alone, at an address with a key that is new at each start, unless `db_manager_everywhere = True`; `list_db = False` turns it off. No person logs in: it opens with a master password, set once on the server with `strata master-password` (at least 12 characters).

**Who:** no group and no login: whoever knows the master password. It is not the `admin` login password. The gate stays open for an hour without use; every change asks for the master password again.

**Steps:**

1. Check that the server was started with several databases and that a master password was set with `strata master-password`. (not checked whether the running demo is set up this way.)
2. On the server's own computer, open the address the server wrote on its console when it started (`/databases?key=...`; also in `database-manager.txt` in `data_dir`). The gate asks for **Master password**; click **Continue**.
3. The **Databases** page lists a card per database, with **Open**, **Duplicate**, **Back up**, **Remove**; at the top are **Create database**, **Restore database** and **Change master password**.
   While something is being made, copied, backed up or brought back, its card has **Stop**: it says **Stopping...**, then "it was stopped, as somebody asked: nothing of it is left".
4. Back up: on a card click **Back up**, choose **With files** or **Without files**, type the **Master password**, click **Back up**. When it ends, "The backup is ready: {name}" appears with **Download**; the browser also downloads the zip. It is kept an hour.
5. Create: click **Create database**, fill **Database name**, **Administrator login**, **Administrator password** twice and **Master password**, click **Create database**. The card shows **Working** and **Creating...**, then **Ready**; **Open** opens it in a new tab.
6. Try **Duplicate** (new name, **A silent copy** on by default, master password), **Restore database** (backup file, database name, **This is a copy** / **This is the same one moved**, master password) or **Remove** (type the name again and the master password). Only one change runs at a time.

**What you should see:**

- Database cards with name, address, state, size and a progress line (**Copying...**, **Backing up...**, **Restoring...**, **Removing...**), and the green **Ready**.
- A copy is silent: it sends no mail, fetches none and starts no scheduled actions, and its screens say **Silent copy**.
- Errors appear in the page banner or on the card. Changing the master password ends every open gate, on every server, and returns to it.

**Why it may not work:**

- The address is not found, or opens no manager: the server has only one database, `list_db = False`, or you opened it from another computer while `db_manager_everywhere` is off.
- "no master password is set yet: whoever runs this server sets one with `strata master-password`" means exactly that. "That is not the master password." is shown for a wrong one. Repeated guesses are slowed with "others are trying at this moment: try again in a moment". The gate ends after an hour unused.
- Backup and restore need `pg_dump` and `pg_restore` on the server's computer (`pg_path` names their folder as a whole path; without it there is no backup). A backup with files is refused while files live in an S3 store. There must be room for the file. Only bring back a backup you trust.
- Restore needs a PostgreSQL user of its own in `strata.conf` (`db_restore_user`, `db_restore_password`): without one it says how to make it, in psql: `create role strata_restore login password '...'; grant strata_restore to strata; alter role strata_restore set temp_file_limit = '50GB'; alter role strata_restore set log_min_messages = 'fatal';`. It is also refused while Strata's own user (`db_user`) is a superuser, may make roles or replicate, or has one of PostgreSQL's own roles (`pg_...`), and for a backup with something in it that Strata never makes.
- When Strata's user may not make databases (no `createdb`), the manager cannot make its own, `strata manager <user>`: it says "the database manager cannot reach what it keeps", and the server's log has the statement that makes it.
- A second change while one runs says "one thing at a time: {name} is being worked on", also when another server sharing the same PostgreSQL runs it.
- With several servers behind one address any of them answers: the open gates, the work under way and the backups sent or made are kept in PostgreSQL, in a database of the manager's own (`strata manager <user>`, which no address opens), and their bytes in the S3 store or in the `passing` folder of the data folder, which the servers must then share. No pooler in front of PostgreSQL has been tried with that database yet. A backup is brought back from a copy on the computer that restores it, which needs room for it. The master password is in each server's `strata.conf`: changed on one, the others keep asking for the old one until their settings are changed too and they are started again.
- The manager makes that database itself when Strata's PostgreSQL user may make databases (`createuser --createdb`), and lets no other user connect to it. For a user that may not, nothing of the manager works, the gate included, until whoever runs PostgreSQL makes it once for that user; the server's log gives the statement for psql, with the names quoted as PostgreSQL reads them (`CREATE DATABASE "strata manager <user>" OWNER <user> ENCODING 'UTF8' TEMPLATE template0;`, the name shortened for a user's name of more than 48 bytes). It is refused while anything in it, the database itself included, belongs to another user of PostgreSQL, looked at on every new connection: the log then gives the statements that remove it and make it again for Strata's user, to be run together, or with CREATEDB taken from the other user first, who could otherwise make it again in between.
- Servers of one installation carry the same `admin_passwd` line: a pass, and a link to a backup, are kept under the sealed master password they were given for, and a server knows only those of its own. A pass ends an hour after it was last used, and a day after it was given however often it is.
- `strata master-password` changes the password in the settings file, makes nothing, and ends the passes given for the old one, on every server where the manager's database is there; when PostgreSQL cannot be reached it warns and still succeeds. A server that runs lets the old password in until it is started again; what it gives then is known by no server started with the new one.

## Who else has a record open

**Where:** on a saved record's form, round user faces at the top right, just before the pager, Delete, Print and **Actions**. Their group has the name **Also here**, and each face's tooltip is "{name} has this record open". There is no heading, and nothing shows when nobody else is there. On a phone the faces sit before **⋯ More actions**.

**Who:** any user who may open the record. The faces show only other people you may see who may also read that record. Your own account in another tab or browser is never shown. **Administration / Settings** keeps the switch on: **Settings → General Settings → Screens → Live Screens** (on at first); it is for the whole database.

**Steps:**

1. As Settings, check **Settings → General Settings → Screens → Live Screens** is on. Reload any screen that was open when it was turned on.
2. On one computer or browser, sign in as one user and open a saved record, for example a sales order.
3. In another browser (or a private window, or on a phone), sign in as a different user who may open the same record, and open that record too.
4. Look at the top right of either form. Within a few seconds the other person's round face should appear; hover it to read "{name} has this record open".
5. Change and save something in one form. The other form should show "{name} saved this record just now." and **Show the new version**. If it has unsaved typing, it first asks "What you typed here and did not save is lost."
6. Close the other tab or switch away from it. After about 12 seconds the face should go.

**What you should see:**

- One or more round faces beside **Actions**, changing as people open and leave the record. A face lasts about 12 seconds after the other person's last check.
- In the other tab only while its screen is visible; a hidden tab or sleeping phone stops checking.
- The saved-by banner appears by itself. The new values do not replace what you are looking at until **Show the new version**. Your own save in another tab is treated as yours: no banner, and it updates quietly.

**Why it may not work:**

- **Live Screens** is off: there are no faces and no saved-by banner. Turning it back on needs a reload.
- The only other viewer is the same login as you: it never shows. The other person has not opened the saved record yet, has no right to read it, or is not someone you may see. A new record shows nothing to them either.
- Their tab is hidden or their phone is asleep, so they stop checking. A face you saw can outlast that by about 12 seconds.

## Two people at the same record

**Where:** the top of a saved record's form, where the saved-by note sits, when a save meets somebody else's. In a browser, open the same contact under **Contacts** in two windows signed in as two different people (use two browsers, or a normal window and a private window).

**Who:** two Internal Users who may change the record: for contacts, a role with **Contact Creation**.

**Steps:**

1. Sign in as two different people in two windows and open the same contact's form in both.
2. In the first window, change **Phone** and click **Save**.
3. In the second window, without reloading (and without clicking **Show the new version** if the saved-by note offers it), change **Phone** to a different number and click **Save**. The clash panel appears at the top of the form.
4. Click **Keep mine**. The panel closes and your number stays in **Phone**; click **Save** again. To see the other choice, repeat steps 2 and 3 and click **Take theirs** instead: your field takes their number and no longer needs saving. **Keep mine for all** and **Take theirs for all**, at the right of the panel's first line, make the same choice for every field listed.
5. To try a different field, open the contact again in both windows. In the first, change **Phone** and click **Save**. In the second, without reloading, change **Email** and click **Save**. No clash panel appears.

**What you should see:**

- After step 3, the second person's form still holds the number they typed, and a panel at the top says "{the first person's name} saved this record since it was shown here." Its **Phone** row has **Theirs** with the saved number, **Mine** with the typed number, and **Keep mine** and **Take theirs**. **Keep mine for all** and **Take theirs for all** sit at the right of the panel's first line. Nothing was saved yet.
- After step 4, **Keep mine** closes the panel and leaves the form with your unsaved number; clicking **Save** saves it. If somebody changes that field again before that save, the panel comes back with the newer value. **Take theirs** puts their number in the field and clears the unsaved change without saving.
- After step 5, there is no panel: the email saves at once, and the saved contact has both the first person's phone and the second person's email. A save only watches the fields it changes.

**Why it may not work:**

- No clash panel: the other person changed a different field, or you reloaded or clicked **Show the new version** and so already had the saved values. A save only compares the fields it changes with what its screen showed.
- The panel shows more than one field: each field this save changes that somebody else changed is listed; choose for each one, or for all.

## Details kept from the roadmap

- **Notices** (Settings, Notices, `ir.notice`): a job that fails for good, a scheduled action that comes round while its last run
  still runs, a request the server cannot carry out (one per kind, counted), a certificate that ends within 30 days. Each goes to
  the bell of whoever holds Settings, and by mail to "Notices go to" (Settings, Email).
- **What an app changes** (Apps, Changes on an app; administrators only): the other apps' models it extends, each method it
  overrides with every app's version in running order, and the screens of other apps it changes, each with the element it
  is anchored on. A change whose element is not there is refused when the app is installed.
- **Deleting very many records:** more than "Records deleted in one go" (10,000) are hidden for everybody at once and removed
  by a job, lot by lot, which can be stopped and goes on after a restart, on any server. It cannot be undone. Until the job has
  run, a unique value stays taken and totals kept on other records still count the hidden ones.
- **Certificates by themselves (ACME)** are tested against Pebble (`STRATA_PEBBLE`), never against Let's Encrypt.
