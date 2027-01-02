// The printed documents of the model a menu opens: which there are, the one that is arranged now with the record it is shown with, and
// making or deleting one of Studio's own. It is a part of Studio's side for screens (side.js), as a document is one more kind of view.
import { computed, reactive } from 'vue'

import { api, session } from '@client/server/api.js'
import { fieldsOf } from '@client/shared/exchange.js'
import { t } from '@client/shared/texts.js'
import { sentences } from './changes.js'
import { calledAlong, isPath, isTotals } from './paper.js'
import { isOffMenu, menuSaid, saidApart, saidOnPaper, shortened, withoutGone } from './paperchanges.js'
import { codeOf, isTable, parentsOf } from './places.js'
import { WORDED, isPoints, plainWords, runsOf } from './runs.js'
import { sheetReader, usualPaper } from './sheet.js'

// What the panel calls a part that is no field, and its picture.
function kindOfPart(node) {
  switch (node.tag) {
    case 'document':
      return { name: t('Whole document'), icon: 'form' }
    case 'title':
      return { name: t('Title'), icon: 'tag' }
    case 'group':
      return isTotals(node) ? { name: t('Totals'), icon: 'number' } : { name: t('Facts'), icon: 'pairs' }
    case 'p':
      return { name: t('Words'), icon: 'words' }
    case 'hr':
      return { name: t('Line'), icon: 'line' }
    case 'pagebreak':
      return { name: t('New page'), icon: 'copy' }
    default:
      return isPoints(node.tag) ? { name: t('Points'), icon: 'dots' } : WORDED.includes(node.tag) ? { name: t('Heading'), icon: 'size' } : null
  }
}

// `call`: asks a method of studio.screen.
export function documentsOf(screen, call) {
  let reader = null
  const ask = (model, action, body) => api.model(model, action, body, true)
  const goTo = (view) => {
    location.hash = `#/screens/${screen.address.split('.')[0]}.paper.${view}`
  }

  const holderOf = (node) => [screen.arch, screen.shipped].map((arch) => parentsOf(arch).get(node)).find(Boolean) || null
  // The column's table, the field in the view, on the paper as it is now or as the app ships it; null for any other part.
  const tableAround = (node) => {
    const list = holderOf(node)
    return list?.tag === 'list' ? holderOf(list) : null
  }
  const linesOf = (table) => screen.later.sheet.lines[table.attrs.name] || { fields: {}, linked: {} }
  const linkedNow = () => screen.later.sheet?.linked || {} // none before a sheet was read

  const documents = reactive({
    // [{ view, name, own, published: whether an app ships it or a version of it was published, offered: whether it stands in the Print
    // menu, model: whose records it prints, labels: how its sheet is divided, "4x12", '' for a letter }], null where there are no
    // records to print
    list: null,
    // Whether it prints records of another model than the menu opens: those a window makes that is opened for one of these.
    isOfWindow: computed(() => screen.kind === 'document' && screen.model !== screen.action?.res_model),
    // The document that is arranged now.
    current: computed(() => (screen.kind === 'document' && documents.list?.find((one) => one.view === screen.draft.thing)) || null),
    // It stands nowhere yet though nobody took it out of the Print menu here: it was not published, or was put aside elsewhere. Publishing
    // it as it is puts it there.
    isNew: computed(() => {
      const { current } = documents
      return Boolean(current?.own) && (!screen.draft.published.number || (!current.offered && !isOffMenu(screen.draft.published.content)))
    }),

    async learn(model, isKept = true) {
      documents.list = isKept ? JSON.parse(await call('printed_documents', [model])) : null
    },
    // Whose records a document of this list prints, and their fields: { model, fields }. `usual`: the model of the menu, and `known`: its
    // fields. The records a window makes have others.
    async recordsOf(view, usual, known) {
      const one = documents.list?.find((row) => row.view === view)
      if (!one) {
        throw new Error(t('This document is not there any more.'))
      }
      const isUsual = !one.model || one.model === usual
      return isUsual ? { model: usual, fields: known } : { model: one.model, fields: Object.fromEntries((await fieldsOf(one.model)).map((field) => [field.name, field])) }
    },
    // Makes one that begins with its title, or a copy of the one that is open, and goes to it. `sheet`: of a sheet of labels how it is
    // divided, { across, down, paper: of a roll its two sides }, null for a letter.
    make: async (name, sheet = null) => goTo(await call('make_printed_document', [screen.action.res_model, name, sheet ? JSON.stringify(sheet) : ''])),
    // The paper of the company the person works in: { sides, isKnown } (usualPaper).
    async paperNow() {
      const fields = ['paper_format', 'paper_width', 'paper_height']
      const { records } = await ask('res.company', 'read', { ids: [session.user.allowed_company_ids[0]], fields })
      return usualPaper(records[0] || {})
    },
    copy: async (name) => goTo(await call('copy_printed_document', [screen.draft.thing, name])),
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
      const [sheet, around] = await Promise.all([reader.read([arch, shipped], model, fields, record), reader.around(arch, record, session.user?.allowed_company_ids?.[0] || 0, screen.papers.chosen)])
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
      const { fields, linked } = table ? linesOf(table) : { fields: screen.fields, linked: linkedNow() }
      return fields[node.attrs.name] || linked?.[node.attrs.name] || null
    },
    // The fields of the lines a table prints.
    fieldsIn: (table) => linesOf(table).fields,
    tableAround,
    // What the panel calls a part, and its picture.
    kindOf(node) {
      const code = { barcode: { name: t('Barcode'), icon: 'barcode' }, qrcode: { name: t('QR code'), icon: 'qrcode' } }[codeOf(node)]
      return kindOfPart(node) || (isTable(node) ? { name: t('Table'), icon: 'bars' } : tableAround(node) ? { name: t('Column'), icon: 'compare' } : code || (parentsOf(screen.arch).get(node) === screen.arch ? { name: t('Text'), icon: 'text' } : { name: t('Fact'), icon: 'tag' }))
    },
    // What a field in a sentence is called.
    nameInWords: (name) => calledAlong(name, screen.fields, linkedNow()),
    nameOf(node, home) {
      if (!node) {
        // Taken off since: what it was a field of is not said any more.
        const known = [screen.fields, ...Object.values(screen.later.sheet.lines).map((one) => one.fields)].map((fields) => fields[home.name]).find(Boolean)
        const field = () => known?.label || (isPath(home.name) ? documents.nameInWords(home.name) : home.name)
        return home.tag === 'field' ? field() : home.tag === 'group' ? t('Facts') : kindOfPart({ ...home, attrs: {} })?.name || t('Words')
      }
      if (WORDED.includes(node.tag)) {
        return shortened(plainWords(runsOf(node), documents.nameInWords)) || documents.kindOf(node).name
      }
      if (node.tag === 'list' && holderOf(node)) {
        return documents.nameOf(holderOf(node)) // it is picked as its table
      }
      const table = node.tag === 'field' && tableAround(node)
      const called = () => documents.fieldOf(node)?.label || (isPath(node.attrs.name) ? t('A field of a linked record') : node.attrs.name)
      return node.attrs.string || (node.tag === 'field' && (table || !isPath(node.attrs.name) ? called() : documents.nameInWords(node.attrs.name))) || documents.kindOf(node).name
    },

    // `nameOf`: what a part is called, by its home, also one that was taken off since.
    sentences(changes, published, nameOf) {
      const calledNow = (home) => (WORDED.includes(home.tag) && screen.nodeOf(home) ? screen.nameNow(home) : nameOf(home)) // words go by what they say now
      const tableOf = (home) => {
        const table = home.tag === 'field' && tableAround(screen.nodeOf(home))
        return table ? documents.nameOf(table) : ''
      }
      const linesAt = (home) => {
        const table = screen.nodeOf(home) && holderOf(screen.nodeOf(home))
        return table ? linesOf(table).fields : {}
      }
      const said = saidOnPaper({ call: calledNow, tableOf, fields: screen.fields, linesOf: linesAt, nameOf: documents.nameInWords, shipped: screen.shipped })
      const lines = sentences(...saidApart([changes, withoutGone(published, changes, screen.shipped)], screen.shipped), calledNow, screen.roleName, undefined, said)
      const name = screen.later.seen.attrs.string || documents.current.name
      const isPutBack = documents.isNew && screen.draft.published.number
      const isMade = documents.isNew && !isPutBack
      return [...(isMade ? [t('A new document: {0}', name)] : []), ...(isPutBack && !isOffMenu(changes) ? [t('{0} is in the Print menu again', name)] : menuSaid(changes, published, name)), ...lines]
    },
  })
  return documents
}
