// Unit tests of the file viewer's state: what it shows of an open file, and that a text answer which
// arrives after the viewer closed or moved on is dropped.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { effectScope } from 'vue'
import { loadComponent } from './component.js'
import { nextTurn } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { state } = await import('../src/shared/store.js')

const viewerFile = new URL('../src/files/FileViewer.vue', import.meta.url)

const FileViewer = await loadComponent(viewerFile)
// The browser's document is only read for the element that had focus; the runtime is already loaded without it.
globalThis.document = { activeElement: null }

// setup() outside a mounted component warns about its lifecycle hooks; the tests drive the state
// those hooks would not change. A scope stops the watcher when a test ends.
function openViewer(files, at = 0) {
  state.viewing = { files, at }
  const scope = effectScope()
  const {warn} = console
  console.warn = () => {}
  try {
    return { view: scope.run(() => FileViewer.setup()), stop: () => scope.stop() }
  } finally {
    console.warn = warn
  }
}

const textFile = (id, name = `${id}.txt`) => ({ id, name, kind: 'text/plain', size: 12 })

test('a file without a type is drawn as another, and closing leaves nothing to draw', async () => {
  const plain = { id: 1, name: 'README', size: 3 }
  const fetched = []
  globalThis.fetch = async (address) => {
    fetched.push(address)
    return { ok: true, text: async () => 'words' }
  }
  const { view, stop } = openViewer([plain])
  try {
    assert.equal(view.file.value.id, 1)
    assert.equal(view.sort.value, 'other')
    assert.deepEqual(fetched, [])
    state.viewing = null
    assert.equal(view.file.value, null)
    assert.equal(view.sort.value, 'other')
  } finally {
    stop()
    state.viewing = null
    delete globalThis.fetch
  }
})

test('a text answer that arrives after the viewer closed is not shown', async () => {
  const answers = []
  globalThis.fetch = () => new Promise((done) => {
    answers.push(done)
  })
  const { view, stop } = openViewer([textFile(7)])
  try {
    assert.equal(answers.length, 1)
    state.viewing = null
    answers[0]({ ok: true, text: async () => 'late words' })
    await nextTurn()
    assert.equal(view.text.value, '')
    assert.equal(view.file.value, null)
  } finally {
    stop()
    state.viewing = null
    delete globalThis.fetch
  }
})

test('a text answer for a file left behind does not overwrite the one now shown', async () => {
  const answers = []
  globalThis.fetch = () => new Promise((done) => {
    answers.push(done)
  })
  const first = textFile(1, 'one.txt')
  const second = textFile(2, 'two.txt')
  const { view, stop } = openViewer([first, second])
  try {
    assert.equal(answers.length, 1)
    state.viewing.at = 1
    await nextTurn()
    assert.equal(answers.length, 2)
    answers[0]({ ok: true, text: async () => 'first words' })
    await nextTurn()
    assert.equal(view.text.value, '')
    answers[1]({ ok: true, text: async () => 'second words' })
    await nextTurn()
    assert.equal(view.text.value, 'second words')
    assert.equal(view.file.value.id, 2)
  } finally {
    stop()
    state.viewing = null
    delete globalThis.fetch
  }
})
