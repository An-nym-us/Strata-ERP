// Unit tests of the question asked before leaving a screen with unsaved edits, and of the four
// ways that replace the screen: logging out, changing the password, the language and the companies.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { sourceOf } from './component.js'
import { rememberValues } from './waiting.js'

const kept = new Map()
Object.defineProperty(globalThis, 'localStorage', {
  configurable: true,
  value: { getItem: (key) => (kept.has(key) ? kept.get(key) : null), setItem: (key, value) => kept.set(key, String(value)) },
})

const { api, session } = await import('../src/server/api.js')
const { answerUnsaved, registerUnsaved, unsavedQuestion } = await import('../src/forms/leaving.js')
const { appsChanged, logOut, setLanguage, startPasswordChange, state, workIn } = await import('../src/shared/store.js')
const { activityKinds } = await import('../src/chatter/chatter.js')

const sourceIn = (file) => sourceOf(new URL(file, import.meta.url))

// Puts the shared state back as if Ada had just logged in, and counts what each action asks of the
// server. The test at the end of each case checks what did not happen found nothing.
function arrange() {
  session.user = {
    uid: 7,
    login: 'ada',
    name: 'Ada',
    allowed_company_ids: [1],
    companies: [{ id: 1, name: 'One' }, { id: 2, name: 'Two' }],
    settings: {},
  }
  session.lang = ''
  session.changing = false
  state.epoch = 0
  state.names = {}
  state.menus = []
  state.ready = true
  kept.clear()
  unsavedQuestion.answer = null
  const sent = { logout: 0, menus: 0, companies: [] }
  api.logout = async () => {
    sent.logout += 1
  }
  api.menus = async () => {
    sent.menus += 1
    return [{ id: 1, name: 'Sales', children: [] }]
  }
  api.screens = async () => [{ tag: 'map', name: 'Map' }]
  api.companies = async (ids) => {
    sent.companies.push(ids)
    return { ...session.user, allowed_company_ids: ids }
  }
  return sent
}

// The four ways that replace or remount the screen, and how to see that one went on.
const ways = [
  {
    name: 'logging out',
    run: () => logOut(),
    wentOn: (sent) => sent.logout === 1 && session.user === null,
  },
  {
    name: 'changing the password',
    run: () => startPasswordChange(),
    wentOn: () => session.changing === true,
  },
  {
    name: 'switching the language',
    run: () => setLanguage('fr'),
    wentOn: (sent) => session.lang === 'fr' && kept.get('strata.lang') === 'fr' && sent.menus === 1,
  },
  {
    name: 'switching the companies',
    run: () => workIn([2]),
    wentOn: (sent) => sent.companies.length === 1 && sent.companies[0][0] === 2 && session.user.allowed_company_ids[0] === 2 && state.epoch === 1,
  },
]

for (const way of ways) {
  test(`${way.name} with no unsaved edits goes on without asking`, async () => {
    const sent = arrange()
    const stop = registerUnsaved(() => false, async () => true)
    try {
      assert.equal(await way.run(), true)
    } finally {
      stop()
    }
    assert.equal(unsavedQuestion.answer, null)
    assert.equal(way.wentOn(sent), true)
  })

  test(`${way.name}: staying keeps the screen and does nothing`, async () => {
    const sent = arrange()
    let saves = 0
    const stop = registerUnsaved(() => true, async () => {
      saves += 1
      return true
    })
    try {
      const done = way.run()
      assert.equal(typeof unsavedQuestion.answer, 'function')
      answerUnsaved('stay')
      assert.equal(await done, false)
    } finally {
      stop()
    }
    assert.equal(saves, 0)
    assert.equal(way.wentOn(sent), false)
    assert.equal(unsavedQuestion.answer, null)
  })

  test(`${way.name}: discarding goes on without saving`, async () => {
    const sent = arrange()
    let saves = 0
    const stop = registerUnsaved(() => true, async () => {
      saves += 1
      return true
    })
    try {
      const done = way.run()
      assert.equal(typeof unsavedQuestion.answer, 'function')
      answerUnsaved('discard')
      assert.equal(await done, true)
    } finally {
      stop()
    }
    assert.equal(saves, 0)
    assert.equal(way.wentOn(sent), true)
  })

  test(`${way.name}: saving saves first and then goes on`, async () => {
    const sent = arrange()
    let saves = 0
    let wentOnWhileSaving = null
    const stop = registerUnsaved(() => true, async () => {
      saves += 1
      wentOnWhileSaving = Boolean(way.wentOn(sent))
      return true
    })
    try {
      const done = way.run()
      assert.equal(typeof unsavedQuestion.answer, 'function')
      answerUnsaved('save')
      assert.equal(await done, true)
    } finally {
      stop()
    }
    assert.equal(saves, 1)
    assert.equal(wentOnWhileSaving, false)
    assert.equal(way.wentOn(sent), true)
  })

  test(`${way.name}: a save that fails keeps the action from going on`, async () => {
    const sent = arrange()
    let saves = 0
    const stop = registerUnsaved(() => true, async () => {
      saves += 1
      return false
    })
    try {
      const done = way.run()
      assert.equal(typeof unsavedQuestion.answer, 'function')
      answerUnsaved('save')
      assert.equal(await done, false)
    } finally {
      stop()
    }
    assert.equal(saves, 1)
    assert.equal(way.wentOn(sent), false)
    assert.equal(unsavedQuestion.answer, null)
  })
}

test('a screen that is gone asks nothing', async () => {
  const sent = arrange()
  let saves = 0
  const stop = registerUnsaved(() => true, async () => {
    saves += 1
    return true
  })
  stop()
  assert.equal(await logOut(), true)
  assert.equal(saves, 0)
  assert.equal(unsavedQuestion.answer, null)
  assert.equal(ways[0].wentOn(sent), true)
})

test('more than one screen with edits asks once and saves each in turn', async () => {
  const sent = arrange()
  const saved = []
  const stopFirst = registerUnsaved(() => true, async () => {
    saved.push('first')
    return true
  })
  const stopClean = registerUnsaved(() => false, async () => {
    saved.push('clean')
    return true
  })
  const stopLast = registerUnsaved(() => true, async () => {
    saved.push('last')
    return true
  })
  try {
    const done = logOut()
    assert.equal(typeof unsavedQuestion.answer, 'function')
    answerUnsaved('save')
    assert.equal(await done, true)
  } finally {
    stopFirst()
    stopClean()
    stopLast()
  }
  assert.deepEqual(saved, ['first', 'last'])
  assert.equal(ways[0].wentOn(sent), true)
})

test('a failing save stops the screens after it and keeps the action from going on', async () => {
  const sent = arrange()
  const saved = []
  const stopFirst = registerUnsaved(() => true, async () => {
    saved.push('first')
    return false
  })
  const stopLast = registerUnsaved(() => true, async () => {
    saved.push('last')
    return true
  })
  try {
    const done = logOut()
    assert.equal(typeof unsavedQuestion.answer, 'function')
    answerUnsaved('save')
    assert.equal(await done, false)
  } finally {
    stopFirst()
    stopLast()
  }
  assert.deepEqual(saved, ['first'])
  assert.equal(ways[0].wentOn(sent), false)
})

test('changing the language, logging out or changing apps forgets names and activity kinds', async () => {
  const sent = arrange()
  const putBack = rememberValues(api, 'model', 'whoami', 'info')
  let asked = 0
  api.model = async () => {
    asked += 1
    return { records: [{ id: asked, name: `Kind ${asked}`, icon: 'clock', delay_count: 0 }] }
  }
  api.whoami = async () => ({ ...session.user, settings: {} })
  api.info = async () => ({ languages: ['de'], inbox: false })
  const nameSomeone = () => {
    state.names = { 'res.partner': { 4: 'Someone' } }
  }
  const nameNobody = () => {
    state.names = {}
  }
  const stop = registerUnsaved(() => false, async () => true)
  try {
    const first = await activityKinds()
    assert.equal(asked, 1)
    assert.deepEqual(first.map((one) => one.name), ['Kind 1'])
    nameSomeone()
    assert.equal(await setLanguage('fr'), true)
    assert.deepEqual(state.names, {})
    assert.deepEqual((await activityKinds()).map((one) => one.name), ['Kind 2'])
    assert.equal(asked, 2)

    nameSomeone()
    assert.equal(state.ownScreens.length, 1) // each in the language chosen
    assert.equal(await logOut(), true)
    assert.deepEqual(state.ownScreens, [])
    assert.deepEqual(state.names, {})
    assert.deepEqual((await activityKinds()).map((one) => one.name), ['Kind 3'])
    assert.equal(asked, 3)

    nameSomeone()
    await appsChanged()
    assert.equal(session.lang, '') // the language there is may differ now
    assert.deepEqual((await activityKinds()).map((one) => one.name), ['Kind 4'])
    assert.equal(asked, 4)
    assert.equal(sent.menus, 3)
  } finally {
    stop()
    putBack()
    nameNobody()
  }
})

test('the app frame draws the one unsaved-changes question with save, stay and discard', () => {
  const app = sourceIn('../src/app/App.vue')
  assert.match(app, /<dialog-box v-if="unsavedQuestion\.answer" question middle :title="t\('Unsaved changes'\)" @close="answerUnsaved\('stay'\)">/u, 'closed in any other way, it stays')
  assert.match(app, /<p>\{\{ t\('Would you like to save your changes\?'\) \}\}<\/p>/u)
  for (const [answer, label] of [['save', 'Save'], ['stay', 'Stay Here'], ['discard', 'Discard']]) {
    assert.ok(app.includes(`@click="answerUnsaved('${answer}')">{{ t('${label}') }}</button>`), `${label} answers the question`)
  }
  assert.doesNotMatch(sourceIn('../src/settings/SettingsView.vue'), /Would you like to save your changes\?/u, 'the settings screen uses the shared question')
})

test('the bar puts the language and company boxes back when the action does not go on', () => {
  const app = sourceIn('../src/app/App.vue')
  assert.match(app, /@change="chooseLanguage"/u)
  assert.match(app, /await setLanguage\(target\.value\)[^]*?Object\.assign\(target, \{ value: session\.lang \}\)/u)
  const picker = sourceIn('../src/app/CompanyPicker.vue')
  assert.match(picker, /@change="tick\(company, \$event\)"/u)
  assert.ok(picker.includes('Object.assign(target, { checked: working.value.includes(company.id) })'))
})

test('every screen with unsaved edits signs up for the question', () => {
  for (const file of ['../src/forms/FormView.vue', '../src/settings/SettingsView.vue', '../src/lists/rowediting.js']) {
    assert.match(sourceIn(file), /registerUnsaved\(/u, file)
  }
  for (const file of ['../src/app/App.vue', '../src/people/AccountScreen.vue', '../src/people/UserAccess.vue']) {
    assert.doesNotMatch(sourceIn(file), /session\.changing\s*=\s*true/u, `${file} asks the shared guard before changing the password screen`)
  }
})
