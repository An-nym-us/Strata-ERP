// The words people look for when they mean a kind of field or a part of a screen, and finding fields by them too.
// To translate: write what people would type in your language, as many words as you like, with commas. It need not say the same.
import { t } from '@client/shared/texts.js'
import { finds } from './finding.js'

// By the type of a field.
export const kindWords = () => ({
  char: t('text, line, words'),
  text: t('text, note, description, several lines'),
  html: t('formatted text, letter'),
  integer: t('number, amount, quantity'),
  float: t('number, amount, quantity'),
  monetary: t('money, price, amount, currency'),
  boolean: t('tick, checkbox, yes or no, switch'),
  date: t('date, day, calendar'),
  datetime: t('date, time, moment, appointment'),
  selection: t('choice, dropdown, options, status'),
  many2one: t('link, choose a record, connection'),
  many2many: t('tags, labels, several'),
  one2many: t('lines, table, list, positions'),
  binary: t('file, document, upload, attachment'),
  image: t('picture, photo, image, logo'),
})

// By the tag of a part that can be put on a form.
export const partWords = () => ({
  separator: t('heading, title, divider'),
  group: t('group, box, frame, columns'),
  page: t('tab, tabs, page, notebook'),
  button: t('button, action, click'),
})

// Those of `fields` that fit what was typed, by what they are called: first the ones whose own name fits, then those of such a kind.
export function foundFields(asked, fields) {
  const words = kindWords()
  const isCalledSo = (field) => finds(asked, field.label, field.name)
  const byLabel = (one, other) => one.label.localeCompare(other.label)
  const called = fields.filter(isCalledSo)
  const alike = fields.filter((field) => !isCalledSo(field) && finds(asked, field.label, field.name, words[field.type]))
  return [...called.sort(byLabel), ...alike.sort(byLabel)]
}
