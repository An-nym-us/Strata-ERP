// Printing records: the documents their model has (loadViews: `documents`, each { id, name }), made by the server as a PDF and
// saved as the browser saves downloads; and the same as a file for a message to carry.
import { api } from '../server/api.js'
import { saveFile } from '../shared/exchange.js'
import { attempt, offerUndo } from '../shared/store.js'
import { t } from '../shared/texts.js'

// Whether they were.
export const print = (model, ids, document) =>
  attempt(async () => {
    saveFile(await api.model(model, 'print', { ids, document }))
    return true
  })

// A record's document as a file nobody has yet: { id, name, kind, size }, as a file just added is.
export const printedFile = (model, id, document) => api.model(model, 'print', { ids: [id], document, keep: true })

// Prints records on another machine's printer (Print Station): the server makes the document and keeps it for that machine.
// Undo takes it back as long as it did not print; the server says when it is too late.
export const printOn = (model, ids, document, printer) =>
  attempt(async () => {
    const sent = await api.model(model, 'print', { ids, document, printer: printer.id })
    offerUndo(t('Sent to {0}.', sent.printer) + (printer.on ? '' : ` ${t('It prints once its machine is on.')}`), () => api.call('ir.printer.job', [sent.job], 'take_back', []))
  })

// What a menu offers for these records, under its own heading: each document, and each document on each printer the person
// may use; nothing where the model has no documents.
export const printing = (model, documents, ids, printers = []) => ({
  title: t('Print'),
  items: (documents || []).flatMap((one) => [
    { label: one.name, run: () => print(model, ids, one.id) },
    ...printers.map((printer) => ({ label: t('{0} on {1}', one.name, printer.name) + (printer.on ? '' : ` ${t('(off)')}`), run: () => printOn(model, ids, one.id, printer) })),
  ]),
})
