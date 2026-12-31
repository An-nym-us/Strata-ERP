// Tests how the pages of the website look, where no browser is needed for it: that words can be read on any picture, by the
// numbers in the stylesheet, that nothing is wider than its place, and when the menu goes behind its button (Script.cpp).
// Run by itself: node --import ./client/tests/client-loader.mjs --test tests/apps/website-look.test.mjs
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { registerHooks } from 'node:module'
import { test } from 'node:test'
import { compileFunction } from 'node:vm'

import { moduleOf } from '../../client/tests/component.js'
import { pageOf } from './small-page.mjs'

const kit = moduleOf('export const t = (words) => words')
registerHooks({ resolve: (name, context, next) => (name === 'studio-kit' ? { url: kit, shortCircuit: true } : next(name, context)) })
const { contrast } = await import('../../apps/website/editor/src/looks.js')
const { foldHeader } = await import('../../apps/website/editor/src/header-room.js')

const source = (name) => readFileSync(new URL(`../../apps/website/${name}`, import.meta.url), 'utf8')
const STYLES = ['Stylesheet.cpp', 'StylesheetSections.h', 'StylesheetPieces.h', 'StylesheetWords.h', 'StylesheetPictures.h', 'StylesheetControls.h', 'StylesheetGrounds.h'].flatMap((name) => [...source(name).matchAll(/R"css\(([\s\S]*?)\)css"/gu)].map(([, text]) => text)).join('')
const has = (...rules) => rules.forEach((rule) => assert.ok(STYLES.includes(rule), rule))

// A shade over a picture of one colour, as a browser mixes them: "0 0 0/.62" on "#ffffff".
function shadeOver(picture, shade) {
  const [colour, share] = shade.split('/')
  const parts = colour.split(' ').map(Number)
  return `#${parts.map((part, at) => Math.round((part * Number(share)) + (parseInt(picture.slice(1 + (2 * at), 3 + (2 * at)), 16) * (1 - Number(share)))).toString(16).padStart(2, '0')).join('')}`
}
const shadeIn = (rule) => new RegExp(`${rule}[^}]*?rgb\\(([\\d ]+/[\\d.]+)\\)`, 'u').exec(STYLES)[1]

test('words over a picture can be read whether it is white or black', () => {
  for (const [words, rule, worst] of [['#ffffff', '\\.ink-light\\{', '#ffffff'], ['#15120c', '\\.ink-dark\\{', '#000000'], ['#ffffff', '\\.film a\\{', '#ffffff'], ['#ffffff', '\\.film a:hover\\{', '#ffffff'], ['#ffffff', '\\.slides h2\\{', '#ffffff']]) {
    const behind = shadeOver(worst, shadeIn(rule))
    assert.ok(contrast(words, behind) >= 4.5, `${rule} ${contrast(words, behind)}`)
  }
  // All of the shade is there from the first column of the words to the last, and on a phone as far down as they go.
  has('var(--shade) calc(50% + (var(--words-from) - 7)*var(--column) - 24px) calc(50% + (var(--words-to) - 6)*var(--column) + 24px)')
  has('.shaded::after{background:linear-gradient(var(--shade) calc(100% - 62vw),', '.bg-art{padding-bottom:62vw}')
  // The first words of a slide begin 70 pixels down.
  has('.slides h2{position:absolute;left:0;right:0;bottom:0;padding:70px 32px 46px;background:linear-gradient(transparent,rgb(0 0 0/.62) 62px)')
})

test('on a phone the picture fills a high section, and its shade lies behind the words wherever they stand, not above them', () => {
  const onPhone = STYLES.slice(STYLES.indexOf('.arranged{--screen:700px}'))
  const high = '.shaded[class*=" high-"]:not(.shade-full)'
  for (const rule of ['[class*=" high-"] .backdrop{height:100%;mask-image:none}', `${high}::after{content:none}`, `${high}>.grid{position:relative}`]) {
    assert.ok(onPhone.includes(rule), rule)
  }
  // It reaches out of the words by more than it needs to grow to its whole strength, and no further to the sides than the section.
  const [, out, aside, full, end] = /:not\(\.shade-full\)>\.grid::before\{content:'';position:absolute;inset:-(\d+)px -(\d+)px;z-index:-1;background:linear-gradient\(transparent,var\(--shade\) (\d+)px calc\(100% - (\d+)px\),transparent\)/u.exec(onPhone).map(Number)
  assert.deepEqual([full < out, end < out, aside], [true, true, 16])
  has('.section{padding:calc(var(--room)*.6) 16px}')
  // What reaches out above is not seen on the section before; the first and the last row of pixels stay whole.
  assert.ok(onPhone.includes(`${high}{clip-path:inset(-1px 0 -9px)}`))
})

test('no line is seen below the lower edge of a section with a picture: only the picture is cut off, never the section at its end', () => {
  has('.sight{position:absolute;inset:0;z-index:-2;clip-path:inset(0)}', '.edge{position:absolute;left:0;bottom:-2px;')
  const cut = [...STYLES.matchAll(/([^{}\n]+)\{[^{}]*clip-path:inset\(0\)/gu)].map(([, where]) => where)
  assert.deepEqual(cut, ['.sight'])
})

test('marked words have the colour of words on the bright one wherever words are pale', () => {
  has('mark{padding:0 .1em;background:var(--marked,linear-gradient(', 'color:var(--on-marked,inherit)}')
  has(':is(.bg-main,.bg-dark,.bg-art:not(.ink-dark),.fill-main,.price.best){--marked:var(--spark);--on-marked:var(--on-spark)}')
  // A page that is dark itself has pale words everywhere.
  const [light, dark] = ['OnLight', 'OnDark'].map((name) => new RegExp(`${name} = "([^"]*)"`, 'u').exec(source('Stylesheet.cpp'))[1])
  assert.ok(dark.includes('--marked:var(--spark);--on-marked:var(--on-spark)') && !light.includes('--marked'))
})

test('on the bright colour marked words have the ground of the page behind them, and on a card there the bright colour again', () => {
  has(':is(.bg-spark,.fill-spark){--marked:var(--ground);--on-marked:var(--ink)}', '.bg-spark .card:not(.fill-spark){--marked:var(--spark);--on-marked:var(--on-spark)}')
})

test('the opened menu keeps to the column of the header, and a long word in it breaks', () => {
  has('.head>div{display:flex;align-items:center;gap:22px;max-width:1144px;', 'padding:8px 28px}', 'grid-template-columns:minmax(0,1fr);gap:14px;padding:14px max(28px,50% - 544px) 24px;', '.sheet nav>.button{justify-self:start;width:min(100%,360px)}', 'overflow-wrap:break-word;display:flex')
  assert.equal((1144 / 2) - 28, 544)
})

test('nothing is wider than its place, a round picture and long words in a narrow one neither', () => {
  has('.round-room{flex:1;display:flex;min-height:3rem;container-type:size}', '.round-room>.frame{flex:none;width:min(100cqw,100cqh)', 'repeat(auto-fill,minmax(min(210px,100%),1fr))')
  has(':is(.ticks li,.tick,.quote figcaption)>span:not(.frame){min-width:0}', '.pairs dt{min-width:0}', ':is(.form,.question,.stage){grid-template-columns:minmax(0,1fr)}')
})

test('what stands in a row begins at one height, and a short page is filled to its end', () => {
  has('.in-row>.card{justify-content:flex-start}', '.in-row>.number{margin:0 0 auto}')
  // One that stands alone keeps its own place in a high row: words on a colour at the bottom, a number in the middle.
  has('.fill-main{background:var(--main);color:var(--on-main);justify-content:flex-end}', '.number{display:flex;flex-direction:column;gap:4px;margin:auto 0}')
  assert.ok(STYLES.indexOf('.fill-spark{') < STYLES.indexOf('.in-row>.card') && STYLES.indexOf('.number{') < STYLES.indexOf('.in-row>.number'))
  has('min-height:100svh}', '.arranged{min-height:400px}', 'main>.section:not(:has(~.section:not([data-window]))){flex:1 0 auto}') // the editor makes its frame as high as the page: there it must not ask for the frame's height
})

test('a running line that may not move is read in lines, once, and shared buttons go to the start on a phone', () => {
  const still = STYLES.slice(STYLES.indexOf('@media(prefers-reduced-motion:reduce)'))
  for (const rule of ['.running{white-space:normal}', '.running span{flex:0 1 auto;min-width:0;padding:0}', '.running [aria-hidden]{display:none}']) {
    assert.ok(still.includes(rule), rule)
  }
  assert.ok(STYLES.indexOf('.social.align-right{justify-content:flex-start}') > STYLES.indexOf('@media(max-width:640px){\n.grid{display:flex'))
})

// A header with a name, a menu and a button, `needs` pixels wide in a line. The name may take two lines beside them, which makes the
// header no higher; what has no room then goes to a second row. In the middle the name has a row of its own.
function headerWith(needs, inMiddle = false) {
  const header = pageOf(`<header class="head${inMiddle ? ' head-middle' : ''}"><div><a class="brand"><img></a><nav class="line"></nav></div></header>`).querySelector('header')
  const bar = header.querySelector('div')
  const nameAlone = () => (header.classes.has('measured') || needs.name <= header.clientWidth ? 25 : 50)
  const inOneRow = () => header.classes.has('measured') || needs.rest + (inMiddle ? 0 : needs.name / 2) <= header.clientWidth
  header.querySelector('.brand').getBoundingClientRect = () => ({ height: nameAlone() })
  bar.getBoundingClientRect = () => ({ height: (inOneRow() ? 68 : 110) + (inMiddle ? nameAlone() : 0) })
  Object.defineProperties(bar, { clientWidth: { get: () => header.clientWidth }, scrollWidth: { get: () => Math.max(header.clientWidth, needs.word || 0) } })
  return header
}
// The part of the page's script that looks after the menu. It gives what to do when the width has changed.
function menuOf(header) {
  const [, script] = /R"js\(([\s\S]*)\)js"/u.exec(source('Script.cpp'))
  const part = script.slice(script.indexOf("const header = document.querySelector('.head')"), script.indexOf('// What the menu opened closes'))
  assert.ok(part.length > 100)
  let look = null
  const ResizeObserver = function ResizeObserver(work) {
    look = work
    return { observe() {} }
  }
  compileFunction(part, ['document', 'window', 'ResizeObserver'])({ querySelector: () => header }, { ResizeObserver }, ResizeObserver)
  return look
}

test('the menu goes behind its button where the header would be higher with it, for a visitor and in the editor', () => {
  const folded = (needs, inMiddle, widths) =>
    [menuOf, (header) => () => foldHeader(header)].map((lookAfter) => {
      const header = headerWith(needs, inMiddle)
      const look = lookAfter(header)
      return widths.filter((width) => {
        header.clientWidth = width
        look()
        assert.ok(!header.classes.has('measured'))
        return header.classes.has('folded')
      })
    })
  const both = (widths) => [widths, widths]
  assert.deepEqual(folded({ name: 200, rest: 800 }, false, [1144, 900, 899, 700, 901]), both([899, 700]))
  assert.deepEqual(folded({ name: 900, rest: 300 }, false, [1144, 800, 740]), both([740]), 'a long name takes two lines and nothing goes')
  assert.deepEqual(folded({ name: 900, rest: 700 }, true, [1144, 800, 690]), both([690]), 'a name on a row of its own takes nothing away')
  assert.deepEqual(folded({ name: 100, rest: 300, word: 760 }, false, [1144, 750]), both([750]), 'what sticks out has no room either')
  // On a phone it is so from the start, by the same rules.
  assert.ok(source('Stylesheet.cpp').includes('WriteFolded(To, ".head")') && source('Stylesheet.cpp').includes('WriteFolded(To, ".folded")'))
  has('& nav.line,&>div>:is(.button,.languages){display:none}', '& .sheet{display:block}')
})

test('the menu is looked at again once the picture beside the name is there, which takes room', () => {
  const needs = { name: 200, rest: 800 }
  const header = headerWith(needs)
  header.clientWidth = 1144
  const look = menuOf(header)
  look()
  needs.name = 700
  look()
  assert.ok(!header.classes.has('folded'), 'the width is the same, so nothing is looked at')
  header.querySelector('img').listeners.load()
  assert.ok(header.classes.has('folded') && !header.classes.has('measured'))
})
