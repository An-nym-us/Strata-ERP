// Who is told when somebody writes with a form, in the website's editor: the list in the panel (FormPeople.vue), which asks who may
// read messages only once it is opened, and what is said to look at before publishing (form-people.js, looking-over.js).
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { beginWorld, drawn, editorFile, settle, vue, withOpen } from './website-world.mjs'

const { reactive } = await import(vue)
const { peopleOfForms } = await import(editorFile('form-people.js').href)
const { lookingOver } = await import(editorFile('looking-over.js').href)

let asked = []

// A side with a page open, on which a form tells `tell`, and the server, which knows these colleagues.
function sideTelling(tell, known = [{ id: 4, name: 'Mia' }, { id: 5, name: 'Bob' }]) {
  asked = []
  globalThis.answer = async (...what) => {
    asked.push(what)
    return JSON.stringify(known)
  }
  const sections = [{ id: 's', name: 'Contact', items: [{ id: 'f', type: 'form', list: [], tell }] }]
  const draft = { page: { content: { sections } }, shared: { content: { footer: [] } } }
  const site = reactive({ page: { id: 7 }, pages: [], people: {}, kit: { letters: true }, picked: { section: 's', item: 'f' }, draft, inFooter: () => false, nameOf: () => 'Form' })
  return Object.assign(site, peopleOfForms(site), lookingOver(site))
}
const strangersIn = (found) => found.map(({ said }) => said).filter((said) => said.includes('no longer'))

beforeEach(beginWorld)

test('a form tells nobody at first; who can be told is asked once the list is opened, and nobody left is nothing said', async () => {
  const given = []
  const site = sideTelling(undefined)
  const { made, says, wrong } = await drawn('FormPeople.vue', withOpen(site, { label: 'Who is told', 'onUpdate:modelValue': (people) => given.push(people) }))
  assert.deepEqual([made.note.value, asked], ['Nobody', []])
  made.isOpen.value = true
  await settle()
  assert.deepEqual(asked, [['website.page', [7], 'form_people', []]])
  assert.deepEqual(made.choices.value.slice(1), [['4', 'Mia'], ['5', 'Bob']])
  assert.match(says(), /They get a bell and an e-mail when somebody writes, at most every 15 minutes\./u)
  site.kit.letters = false
  await settle()
  assert.match(says(), /E-mail is not set up, so they get the bell alone\./u)
  made.add('5')
  const one = await drawn('FormPeople.vue', withOpen(site, { label: 'Who is told', modelValue: [5], 'onUpdate:modelValue': (people) => given.push(people) }))
  one.made.add('4')
  one.made.remove(5)
  assert.deepEqual([given, one.made.note.value, wrong(), one.wrong()], [[[5], [5, 4], null], 'Bob', [], []])
})

test('before publishing it is said who stands in a form and may no longer read messages', async () => {
  const site = sideTelling([4, 9])
  assert.deepEqual(strangersIn(await site.toLookAt()), ['Form: res.users 9 can no longer read messages. Choose somebody else.'])
  assert.equal(asked.length, 1)
  const none = sideTelling(undefined)
  assert.deepEqual([strangersIn(none.toLookAt()), asked], [[], []], 'nobody is asked for where no form tells anybody')
})
