// The tools' own unit tests for the promise kept between versions (tools/versions.mjs): what counts as a break, when one may be
// made, and what is taken out of a database before it is kept.
import assert from 'node:assert/strict'
import test from 'node:test'

import { between, changedIn, cleanDump, promiseProblems, thingOf, usedSettings, wordsFor } from '../versions.mjs'

const lines = ['model sale.order', 'field sale.order.name is char', 'method sale.order.confirm takes () and gives boolean', 'option http_port from 1', 'option http_port to 65535', 'option http_port unless said 8700', 'request GET /api answers .version: a text']
const version = (number, more = lines, released = '2026-01-01') => ({ version: number, released, lines: more })
const without = (part) => lines.filter((line) => !line.includes(part))
const say = (number, words) => `# What changed\n\n## ${number}: updating\n\n${words}\n\n## 0.0.1\n`
const today = '2027-06-01'

test('a line names what it is about', () => {
  assert.deepEqual(['request GET /api/files with {name: a text}', ...lines].map(thingOf), ['route /api/files', 'model sale.order', 'field sale.order.name', 'method sale.order.confirm', 'option http_port', 'option http_port', 'option http_port', 'route /api'])
})

test('a line that went or changed is a break; one that came, and a number that may be wider, is none', () => {
  assert.deepEqual(between(lines, [...lines, 'model new.one']), { lost: [], came: ['model new.one'] })
  assert.deepEqual(between(lines, [...without(' from 1'), 'option http_port from 0']).lost, [])
  assert.deepEqual(between(lines, [...without(' from 1'), 'option http_port from 2']).lost, ['option http_port from 1'])
  assert.deepEqual(between(lines, [...without('65535'), 'option http_port to 70000']).lost, [])
  assert.deepEqual(between(lines, [...without('65535'), 'option http_port to 9000']).lost, ['option http_port to 65535'])
  assert.deepEqual(between(lines, [...without('is char'), 'field sale.order.name is text']).lost, ['field sale.order.name is char'])
})

test('after a release from before the numbers, a break needs its word in CHANGES.md and no more', () => {
  const now = version('0.9.0', without('confirm'))
  const problems = promiseProblems([version('2026-12-22')], now, say('0.9.0', '- nothing'), today)
  assert.equal(problems.length, 1)
  assert.match(problems[0], /^CHANGES\.md: "method sale\.order\.confirm .* was so in 2026-12-22/u)
  assert.deepEqual(promiseProblems([version('2026-12-22')], now, say('0.9.0', '- `sale.order.confirm` is gone.'), today), [])
  assert.equal(promiseProblems([version('2026-12-22')], now, say('0.9.1', '- `sale.order.confirm` is gone.'), today).length, 1, 'said of another version')
})

test('a model that went speaks for its fields and methods', () => {
  const now = version('0.9.0', without('sale.order'))
  assert.deepEqual(promiseProblems([version('2026-12-22')], now, say('0.9.0', '- `sale.order` is gone.'), today), [])
  assert.equal(promiseProblems([version('2026-12-22')], now, say('0.9.0', '- `sale.order.name` is gone.'), today).length, 2)
})

test('a named part of a screen may go in any version with its word, and a screen that went speaks for its parts', () => {
  const screens = ['view sale.form', 'part sale.form/page/other', 'part sale.form/button/confirm', 'view sale.list', 'part sale.list/button/confirm']
  const after = (kept, words) => promiseProblems([version('1.0.0', screens)], version('1.1.0', kept), say('1.1.0', words), today)
  const lost = screens.filter((line) => !line.endsWith('other'))
  assert.equal(after(lost, '- nothing').length, 1)
  assert.match(after(lost, '- nothing')[0], /^CHANGES\.md: "part sale\.form\/page\/other" was so in 1\.0\.0/u)
  assert.deepEqual(after(lost, '- `sale.form/page/other` is gone.'), [])
  assert.deepEqual(after(screens.slice(3), '- `sale.form` is gone.'), [])
  assert.equal(after(screens.slice(0, 3), '- `sale.form` is gone.').length, 2, 'said of another screen')
  assert.deepEqual(['view sale.form', 'part sale.form/page/other'].map(thingOf), ['view sale.form', 'part sale.form/page/other'])
})

test('a released version stays as it was, a patch adds nothing and a minor may add', () => {
  const more = [...lines, 'model new.one']
  assert.deepEqual(promiseProblems([version('0.9.0')], version('0.9.0'), '', today), [])
  assert.match(promiseProblems([version('0.9.0')], version('0.9.0', more), '', today)[0], /needs a higher number/u)
  assert.match(promiseProblems([version('0.9.0')], version('0.8.0'), '', today)[0], /needs a higher number/u)
  assert.match(promiseProblems([version('0.9.0')], version('0.9.1', more), '', today)[0], /raise the middle number/u)
  assert.deepEqual(promiseProblems([version('0.9.0')], version('0.10.0', more), '', today), [])
  assert.deepEqual(promiseProblems([version('0.9.0')], version('0.9.1'), '', today), [])
})

test('only a major version takes away, a year after a release said so', () => {
  const said = [...lines, 'deprecated method sale.order.confirm until 2.0.0: use sale.order.accept']
  const words = (number) => say(number, '- `sale.order.confirm` is gone.')
  const after = (number, earlier) => promiseProblems(earlier, version(number, without('confirm')), words(number), today)
  assert.equal(after('1.2.0', [version('1.1.0', said)]).length, 1, 'a minor')
  assert.equal(after('2.0.0', [version('1.1.0')]).length, 1, 'never said')
  assert.equal(after('2.0.0', [version('1.1.0', said, '2026-06-02')]).length, 1, 'a day too soon')
  assert.deepEqual(after('2.0.0', [version('1.1.0', said, '2026-06-01')]), [])
  assert.deepEqual(after('2.0.0', [version('1.1.0', said, '2026-06-01'), version('1.2.0', said, '2027-05-01')]), [], 'said again since')
  assert.deepEqual(promiseProblems([version('1.1.0')], version('1.1.1', without('confirm')), say('1.1.1', '- **Security: a hole.** `sale.order.confirm` is gone.'), today), [], 'a hole does not wait')
})

test('a setting that is something else unless said needs its word, and may be so in a minor version', () => {
  const now = version('1.1.0', [...without('8700'), 'option http_port unless said 8800'])
  assert.equal(promiseProblems([version('1.0.0')], now, '', today).length, 1)
  assert.deepEqual(promiseProblems([version('1.0.0')], now, say('1.1.0', '- `http_port` is 8800 unless said.'), today), [])
})

test('what is said to go is there, and goes in a major version to come', () => {
  const going = (what, until) => promiseProblems([], version('1.1.0', [...lines, `deprecated ${what} until ${until}: use another`]), '', today)
  assert.deepEqual(going('field sale.order.name', '2.0.0'), [])
  assert.deepEqual(going('route /api', '2.0.0'), [])
  assert.match(going('field sale.order.nothing', '2.0.0')[0], /there is none/u)
  for (const wrong of ['1.2.0', '1.0.0', '2.1.0', 'soon']) {
    assert.match(going('option http_port', wrong)[0], /only a major version after 1\.1\.0/u)
  }
})

test('the page says what went, what changed, what will go and what is new, with the words of CHANGES.md', () => {
  const now = version('0.9.0', [...without('confirm').filter((line) => !line.includes('is char')), 'field sale.order.name is text', 'field sale.order.note is text', 'model new.one', 'field new.one.name is char', 'deprecated option http_port until 1.0.0: use https'])
  const text = changedIn(version('2026-12-22'), now, say('0.9.0', '- **The first login\n  needs a [code](docs/a.md), `a.b` says**: always. More.'), false)
  assert.match(text, /^## 0\.9\.0, not released yet\n\nSince 2026-12-22:/u)
  for (const part of ['- The first login needs a code, `a.b` says.\n\n', '**Gone**\n\n`sale.order.confirm`', '- was: field sale.order.name is char', '- option http_port, in 1.0.0: use https', '**New models**\n\n`new.one`', '**New fields**\n\n`sale.order` (`note`)\n']) {
    assert.ok(text.includes(part), part)
  }
  assert.equal(wordsFor('0.9', say('0.9.0', 'x')), '', 'the number of another version begins with it')
})

test('a database is kept without its comments, passwords and settings of the connection, and its texts as they are', () => {
  const dump = "\\restrict x\n-- a table\nSET row_security = off;\nSELECT pg_catalog.set_config('search_path', '', false);\nCREATE EXTENSION x;\nCREATE TABLE public.a (b text);\n\nINSERT INTO public.a VALUES ('first\n\n-- not a comment\nit''s'), ('made public.'), ('$argon2id$v=19$m=1$abc');\nSELECT pg_catalog.setval('public.a_id_seq', 1, false);\nSELECT pg_catalog.setval('public.a_id_seq', 7, true);\n"
  assert.equal(cleanDump(dump), "CREATE TABLE a (b text);\nINSERT INTO a VALUES ('first\n\n-- not a comment\nit''s'), ('made public.'), (NULL);\nSELECT pg_catalog.setval('a_id_seq', 7, true);\n")
  assert.equal(cleanDump("CREATE FUNCTION public.f() RETURNS trigger\n    SET search_path TO '$user', 'public'\nCREATE INDEX i ON public.a USING gin (b public.gin_trgm_ops);\nALTER TABLE ONLY public.a ALTER COLUMN id SET DEFAULT nextval('public.a_id_seq'::regclass);\n"), "CREATE FUNCTION f() RETURNS trigger\n    SET search_path FROM CURRENT\nCREATE INDEX i ON a USING gin (b public.gin_trgm_ops);\nALTER TABLE ONLY a ALTER COLUMN id SET DEFAULT nextval('a_id_seq'::regclass);\n")
})

test('of a settings file every line with a value is in use', () => {
  assert.equal(usedSettings('[options]\n\n# the port\n# http_port = 8700\n\n# a word\n# admin_passwd = \n'), '[options]\n\n# the port\nhttp_port = 8700\n\n# a word\n')
})
