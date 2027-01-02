// The printed documents of the model a menu opens: which there are, the one that is arranged now with the record it is shown with, and
// making or deleting one of Studio's own. It is a part of Studio's side for screens (side.js), as a document is one more kind of view.
import { computed, reactive } from 'vue'

import { api, session } from '@client/server/api.js'
import { fieldsOf } from '@client/shared/exchange.js'
import { t } from '@client/shared/texts.js'
import { sentences } from './changes.js'
import { isTotals, wordsOf } from './paper.js'
import { saidApart, saidOnPaper, shortened, withoutGone } from './paperchanges.js'
import { isTable, parentsOf } from './places.js'
import { sheetReader } from './sheet.js'

// `call`: asks a method of studio.screen.
export function documentsOf(screen, call) {
  let reader = null
  const ask = (model, action, body) => api.model(model, action, body, true)

  // The column's table, the field in the view, on the paper as it is now or as the app ships it; null for any other part.
  const tableAround = (node) => {
    const list = [screen.arch, screen.shipped].map((arch) => parentsOf(arch).get(node)).find(Boolean)
    return list?.tag === 'list' ? [screen.arch, screen.shipped].map((arch) => parentsOf(arch).get(list)).find(Boolean) : null
  }

  const documents = reactive({
    list: null, // [{ view, name, own, published, down: whether it was taken out of the Print menu }], null where there are no records to print
    // The document that is arranged now.
    current: computed(() => (screen.kind === 'document' && documents.list?.find((one) => one.view === screen.draft.thing)) || null),
    // Nobody can print it: it was not published yet, or was taken out of the Print menu, where publishing puts it again.
    isNew: computed(() => Boolean(documents.current?.own) && (!screen.draft.published.number || Boolean(documents.current.down))),

    async learn(model, isKept = true) {
      documents.list = isKept ? JSON.parse(await call('printed_documents', [model])) : null
    },
    async make(name) {
      const view = await call('make_printed_document', [screen.model, name])
      location.hash = `#/screens/${screen.address.split('.')[0]}.paper.${view}`
    },
    async drop() {
      const { draft } = screen
      await draft.keep()
      if (draft.waiting) {
        throw new Error(t('Your last changes could not be kept, so this stays open. Undo them, or try again in a moment.'))
      }
      await call('drop_printed_document', [draft.thing])
      const [number] = screen.address.split('.')
      Object.assign(screen, { address: '', picked: null })
      location.hash = `#/screens/${number}`
    },

    // Another document, or the same one anew: what was read before may have changed.
    begin: () => (reader = sheetReader(ask, fieldsOf)),
    // What is drawn beside the view itself: the values, the head of the page and its foot.
    async sheetOf(arch, shipped, model, fields, record) {
      const [sheet, around] = await Promise.all([reader.read([arch, shipped], model, fields, record), reader.around(arch, record, session.user?.allowed_company_ids?.[0] || 0)])
      return { ...sheet, ...around }
    },
    // Shows the document with this record.
    async show(id) {
      const names = Object.keys(screen.fields).filter((name) => screen.fields[name].type !== 'binary')
      const [values] = (await ask(screen.model, 'read', { ids: [id], fields: names })).records
      if (!values) {
        throw new Error(t('It is not there any more.'))
      }
      await screen.show({ id, values })
    },

    fieldOf(node) {
      const table = tableAround(node)
      return (table ? screen.later.sheet.lines[table.attrs.name]?.fields : screen.fields)?.[node.attrs.name] || null
    },
    // The fields of the lines a table prints.
    fieldsIn: (table) => screen.later.sheet.lines[table.attrs.name]?.fields || {},
    tableAround,
    // What the panel calls a part, and its picture.
    kindOf(node) {
      switch (node.tag) {
        case 'document':
          return { name: t('Whole document'), icon: 'form' }
        case 'title':
          return { name: t('Title'), icon: 'tag' }
        case 'group':
          return isTotals(node) ? { name: t('Totals'), icon: 'number' } : { name: t('Facts'), icon: 'pairs' }
        case 'p':
          return { name: t('Words'), icon: 'words' }
        default:
          return isTable(node) ? { name: t('Table'), icon: 'bars' } : tableAround(node) ? { name: t('Column'), icon: 'compare' } : parentsOf(screen.arch).get(node) === screen.arch ? { name: t('Text'), icon: 'text' } : { name: t('Fact'), icon: 'tag' }
      }
    },
    nameOf(node, home) {
      if (!node) {
        // Taken off since: what it was a field of is not said any more.
        const known = [screen.fields, ...Object.values(screen.later.sheet.lines).map((one) => one.fields)].map((fields) => fields[home.name]).find(Boolean)
        return home.tag === 'field' ? known?.label || home.name : home.tag === 'p' ? t('Words') : t('Facts')
      }
      if (node.tag === 'p') {
        return shortened(wordsOf(node)) || t('Words')
      }
      return node.attrs.string || (node.tag === 'field' && (documents.fieldOf(node)?.label || node.attrs.name)) || documents.kindOf(node).name
    },

    // `nameOf`: what a part is called, by its home, also one that was taken off since.
    sentences(changes, published, nameOf) {
      const calledNow = (home) => (home.tag === 'p' && screen.nodeOf(home) ? screen.nameNow(home) : nameOf(home)) // words go by what they say now
      const tableOf = (home) => {
        const table = home.tag === 'field' && tableAround(screen.nodeOf(home))
        return table ? documents.nameOf(table) : ''
      }
      const said = saidOnPaper({ call: calledNow, tableOf, fields: screen.fields, shipped: screen.shipped })
      const lines = sentences(...saidApart([changes, withoutGone(published, changes, screen.shipped)], screen.shipped), calledNow, screen.roleName, undefined, said)
      if (!documents.isNew) {
        return lines
      }
      const name = screen.later.seen.attrs.string || documents.current.name
      return [documents.current.down ? t('{0} is in the Print menu again', name) : t('A new document: {0}', name), ...lines]
    },
  })
  return documents
}

