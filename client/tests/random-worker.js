// Runs one of the client's readers on the inputs random.test.js made, in a thread of its own so that
// an input that never finishes can be stopped. Before each input it says which one it starts; an
// input that ends in anything but a result or the reader's own refusal is sent back as a find.
import { parentPort, workerData } from 'node:worker_threads'

import { and, or, single, textSearch } from '../src/shared/domain.js'
import { evaluate, holds } from '../src/views/pyexpr.js'
import { fieldNames, listColumns, searchParts } from '../src/views/views.js'
import { findAll, parseXml, unescapeXml } from '../src/views/xml.js'

// A refusal a reader writes itself is a plain Error with its own wording; a TypeError, a
// RangeError (a stack run out) or a plain Error worded otherwise is a find.
const refusal = (pattern) => (failure) => failure && failure.constructor === Error && pattern.test(failure.message)
const xmlRefusal = refusal(/^the view is not well-formed XML: /u)
const exprRefusal = refusal(/^cannot read |ends too soon|is missing$|is not expected there$|there is more after the expression$|is nested too deep$/u)
const domainRefusal = refusal(/^a search condition is a list/u)
const never = () => false

const FIELDS = {
  name: { name: 'name', type: 'char', label: 'Name', searchable: true, sortable: true },
  state: { name: 'state', type: 'selection', label: 'State', searchable: true, sortable: true },
  amount: { name: 'amount', type: 'float', label: 'Amount' },
  partner_id: { name: 'partner_id', type: 'many2one', label: 'Customer', searchable: true, sortable: true },
  line_ids: { name: 'line_ids', type: 'one2many', label: 'Lines' },
}
const VALUES = { state: 'draft', amount: 120.5, active: true, partner_id: { id: 3, name: 'Ada' }, tag_ids: [1, 2], note: null, nested: { inner: 1 } }

// Each reader: what it is given an input to do, and which errors are its own refusals.
const READERS = {
  parseXml: { run: (text) => parseXml(text), own: xmlRefusal },
  unescapeXml: { run: (text) => unescapeXml(text), own: never },
  evaluate: { run: (text) => evaluate(text, VALUES), own: exprRefusal },
  holds: { run: (text) => holds(text, VALUES), own: never },
  views: {
    // A view the server sent, as the screens read it. Only parseXml may refuse.
    run: (text) => {
      let arch
      try {
        arch = parseXml(text)
      } catch (failure) {
        if (xmlRefusal(failure)) {
          return null
        }
        throw failure
      }
      return [fieldNames(arch), listColumns(arch, FIELDS), searchParts(arch, FIELDS), findAll(arch, 'field', ['field'])]
    },
    own: never,
  },
  domain: {
    // Conditions as JSON brings them: from an action, a filter, the search box.
    run: (text) => {
      const [first, second, words] = JSON.parse(text)
      return [and(first, second), or(first, second), single(first), textSearch(String(words), Array.isArray(second) ? second.map(String) : ['name'])]
    },
    own: domainRefusal,
  },
}

const reader = READERS[workerData.reader]
workerData.inputs.forEach((input, index) => {
  parentPort.postMessage({ start: index })
  try {
    reader.run(input)
  } catch (failure) {
    if (!reader.own(failure)) {
      parentPort.postMessage({ find: index, error: `${failure && failure.constructor && failure.constructor.name}: ${failure && failure.message}` })
    }
  }
})
parentPort.postMessage({ done: true })
