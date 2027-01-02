// Getting a letter ready in the chatter: the customer it goes to, a ready-made text and the record's own document as a file.
// `letter` is the text being written, kept by the chatter; `change(letter, changes)` is how it is changed, also once the part
// that asked is off the screen.
import { api } from '../server/api.js'
import { addReceiver, sameReceiver } from './chatter.js'
import { printedFile } from '../documents/printing.js'
import { attempt, notify } from '../shared/store.js'
import { t } from '../shared/texts.js'

const isChosen = (letter, one) => letter.to.some((other) => sameReceiver(one, other))

// Says why a person cannot get it, or chooses them; one chosen before stays chosen.
export function chooseReceiver(letter, change, one) {
  if (one.id && !one.email) {
    notify(t('{0} has no email address. Add one to the contact first.', one.name))
  } else {
    change(letter, { to: addReceiver(letter.to, one) })
  }
}

// A ready-made text takes the place of nothing that was written: it stands below that.
export const useReadyText = (record, letter, change, id) =>
  attempt(async () => {
    const made = JSON.parse(await api.call(record.model, [record.id], 'message_text', [Number(id), letter.to.map((one) => one.id).filter(Boolean)]))
    change(letter, { text: [letter.text.trim(), made.text].filter(Boolean).join('\n\n'), subject: letter.subject || made.subject })
  })

// The record's own document beside the text, as the customer would get it printed. The letter waits for it: what is sent
// meanwhile would go without the document. The file
// remembers which document it is: once that is sent, the record goes on (Mail::DocumentSent).
export async function attachDocument(record, letter, change, document) {
  change(letter, { making: letter.making + 1 })
  const made = await attempt(() => printedFile(record.model, record.id, document))
  change(letter, { making: letter.making - 1, files: [...letter.files, ...(made ? [{ ...made, document }] : [])] })
}

// The whole letter a button of the form asks for (<button type="email">): `asked` is { text, document }. What was written
// before stays as it is, and what is there already is not put in twice.
export async function prepareLetter({ record, letter, change, offers }, asked) {
  offers.people.filter((one) => one.reason === 'customer' && !isChosen(letter, one)).forEach((one) => chooseReceiver(letter, change, one))
  await Promise.all([
    asked.text && !letter.text.trim() ? useReadyText(record, letter, change, asked.text) : null,
    asked.document && !letter.files.some((one) => one.document === asked.document) ? attachDocument(record, letter, change, asked.document) : null,
  ])
}
