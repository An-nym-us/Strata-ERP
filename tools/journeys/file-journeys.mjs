// What a person does with files, done once in a real browser: a contact gets a picture, a record gets files,
// they are looked at and taken off again, and what is seen is what was sent. Called by tools/journeys/journeys.mjs.
import { valueInCode } from '../lib.mjs'

// Gives a file made here to a file input, as choosing it would. `content`: the code of a Blob, or of a promise of one.
export const choose = (page, input, name, content) =>
  page.run(`(async () => {
    const bytes = await (${content})
    const given = new DataTransfer()
    given.items.add(new File([bytes], ${valueInCode(name)}, { type: bytes.type }))
    const input = document.querySelector(${valueInCode(input)})
    input.files = given.files
    input.dispatchEvent(new Event('change', { bubbles: true }))
  })()`)

// A picture too large for a small copy of itself, red and as wide as two of its heights.
export const PICTURE = `new Promise((done) => {
  const canvas = Object.assign(document.createElement('canvas'), { width: 1600, height: 800 })
  const draw = canvas.getContext('2d')
  draw.fillStyle = 'rgb(200, 30, 30)'
  draw.fillRect(0, 0, 1600, 800)
  canvas.toBlob(done, 'image/png')
})`

// Whether the picture shown at `place` is drawn, and how wide it came.
const widthOf = (page, place) => page.run(`(() => { const one = document.querySelector(${valueInCode(place)}); return one && one.complete ? one.naturalWidth : 0 })()`)

export async function addPicture({ page, contacts, until }) {
  page.at('a picture of a contact')
  await page.go(`/a/${contacts.id}?v=list`)
  await page.click('.record-row')
  await choose(page, '.form-body .picture input[type=file]', 'face.png', PICTURE)
  await until('the picture', async () => (await widthOf(page, '.form-body .picture img')) === 512)
  await page.click('.form-page .cp-left .btn.primary')
  await page.look('.saved-tick')
  await page.reload()
  await until('the picture after a reload', async () => (await widthOf(page, '.form-body .picture img')) === 512)
  await page.click('.picture-look')
  await until('the picture itself', async () => (await widthOf(page, '.viewer-picture')) === 1600)
  await page.look('.viewer')
  await page.press('Escape')
  await until('the viewer to close', async () => (await page.count('.viewer')) === 0)
  await page.go(`/a/${contacts.id}?v=kanban`)
  await until('the face on the card', async () => (await widthOf(page, '.card .fv-picture')) === 512)
  await page.look('.board')
}

export async function addFiles({ page, contacts, until }) {
  page.at('files of a record')
  const files = () => page.run(`[...document.querySelectorAll('.chatter-files .file:not(.going) .file-name')].map((one) => one.textContent)`)
  await page.go(`/a/${contacts.id}?v=list`)
  await page.click('.record-row')
  const input = '.chatter-files input[type=file]'
  await until('the place for files', () => page.count(input))
  await choose(page, input, 'words.txt', `new Blob(['<b>As it was written</b> é'], { type: 'text/plain' })`)
  await until('the first file', async () => (await files()).join() === 'words.txt')
  await choose(page, input, 'large.bin', `new Blob([new Uint8Array(3000000).fill(1)])`)
  await until('the second file', async () => (await files()).join() === 'words.txt,large.bin')
  await page.look('.chatter-files')
  await page.click('.chatter-files .file-look')
  await until('the text itself', () => page.run(`document.querySelector('.viewer-text')?.textContent === '<b>As it was written</b> é'`))
  await page.look('.viewer')
  await page.click('.viewer-go.next')
  await until('the next file', () => page.run(`document.querySelector('.viewer-name').textContent === 'large.bin'`))
  await page.press('Escape')
  await page.reload()
  await until('the files after a reload', async () => (await files()).join() === 'words.txt,large.bin')
  await page.click('.chatter-files .file-tools button')
  await page.click('.dialog .btn.danger')
  await until('one file', async () => (await files()).join() === 'large.bin')
}

// A long file is imported in the background: the window follows it, is closed while it goes on, and the top bar
// opens what came of it, with the one line that could not be saved.
export async function importInBackground({ page, contacts, boss, ask, until }) {
  page.at('an import in the background')
  const good = 3000
  const lines = Array.from({ length: good + 1 }, (_, at) => `Brought ${at},${at === 2500 ? 'a lot' : at}`)
  const press = (text) => page.run(`(() => { const one = [...document.querySelectorAll('button, .menu-item')].find((each) => each.offsetParent && each.textContent.trim().startsWith(${valueInCode(text)})); one && one.click(); return !!one })()`)
  const says = (text) => page.run(`!!document.querySelector('.dialog')?.textContent.replace(/[,.\\s]/g, '').includes(${valueInCode(text)})`)
  await page.go(`/a/${contacts.id}?v=list`)
  await until('the list', () => page.count('.record-row'))
  await page.click('.gear .btn')
  await until('the entry that imports', () => press('Import records'))
  await choose(page, '.dialog input[type=file]', 'brought.csv', `new Blob([${valueInCode(['Name,Credit Limit of Every Company', ...lines].join('\n'))}], { type: 'text/csv' })`)
  await until('a try', () => press('Try it out'))
  await until('the window that follows it', () => page.count('.dialog .job-mark.large'))
  await page.look('.dialog')
  await until('what the try found', () => says('1ofthelinescannotbesaved'))
  await until('the import', () => press('Save the'))
  await until('the window that follows it', () => page.count('.dialog .job-mark.large'))
  await page.click('.dialog-head .tag-x')
  await page.look('.bar')
  await until('its end', () => page.run(`!!document.querySelector('.notice .job-mark.done')`))
  await page.click('.bar-notice .notice')
  await until('what came of it', () => says('3000new0changed'))
  await until('the line left out', () => says('1line(s)wereleftout'))
  await page.look('.dialog')
  await page.press('Escape')
  const { ids } = await ask(boss, '/models/res.partner/search', { domain: [['name', '=like', 'Brought %']], limit: 0 })
  if (ids.length !== good) {
    page.wrong(`${ids.length} records were made, and not ${good}`)
  }
  await ask(boss, '/models/res.partner/unlink', { ids })
}

// Everybody chooses the picture of themselves, shown beside their name from then on.
export async function ownPicture({ page, until }) {
  page.at('a picture of oneself')
  await page.go('/account')
  await until('the place for it', () => page.count('.own-picture input[type=file]'))
  await choose(page, '.own-picture input[type=file]', 'me.png', PICTURE)
  await until('the face in the bar', async () => (await widthOf(page, '.bar-user img.face')) === 512 && (await widthOf(page, '.own-picture img')) === 512)
  await page.look('.own-picture img')
}
