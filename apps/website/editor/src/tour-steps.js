// What the window "Help" tells of the website's side, and the steps of the first look around (`help` in Studio's kit.js): the keys it
// has of its own, [[keys, words], ...], sentences that are good to know, and the steps, [{ title, words, at, begin, isDone }, ...].
import { same, t } from 'studio-kit'

const KEYS = [
  [t('Arrow keys'), t('Move the picked piece')],
  [t('Shift+Arrow keys'), t('Make the picked piece larger or smaller')],
  [t('Alt+Up, Alt+Down'), t('Move the picked section up or down')],
  [t('Enter'), t('Type in what is picked')],
  [t('Tab'), t('While you type: go on to the next words')],
  [t('Delete'), t('Remove what is picked')],
  [t('Escape'), t('Stop typing, then pick the section around a piece, then nothing')],
  [t('Ctrl+C, Ctrl+X, Ctrl+V'), t('Copy, cut and paste, also on another page')],
]

const NOTES = [
  t('Nobody sees what you change on a page before you press "Review and publish".'),
  t('Everything is kept by itself. You can close this at any time and go on later.'),
  t('Click a thing to change it at the side. Click its words once more to type in them.'),
  t('Click the header or the footer to change what stands on every page.'),
  t('The search under "Add" knows many words: try video, faq or map.'),
  t('Under "Page", "To look at" says what is not finished.'),
]

const contentsOf = ({ draft }) => [draft.page.content, draft.shared.content]
// A change puts a new content in the place of the one before, so what each says is only compared once there is another one.
const isAnother = (before, now) => now.some((one, at) => one !== before[at]) && !same(before, now)
const sectionsOf = ({ draft }) => [...draft.page.content.sections, ...draft.shared.content.footer]
// Which sections there are, in their order, and where each piece stands: { sections: their ids, pieces: texts }.
const standing = (site) => ({
  sections: sectionsOf(site).map(({ id }) => id),
  pieces: sectionsOf(site).flatMap((section) => section.items.map(({ id, col, row }) => `${id} ${section.id} ${col} ${row}`)),
})
// Whether something came or stands elsewhere since `before`. That something went is no such thing.
const hasMoved = (before, now) => now.pieces.some((piece) => !before.pieces.includes(piece)) || !same(before.sections.filter((id) => now.sections.includes(id)), now.sections)

// helpOf(site): the steps look at the side to see whether they are done.
export const helpOf = (site) => ({
  keys: KEYS,
  notes: NOTES,
  tour: {
    key: 'website',
    steps: [
      {
        title: t('Click something'),
        words: t('Click a heading or a picture on the page. What can be changed about it appears at the side.'),
        at: '.ws-page',
        begin: () => site.picked,
        isDone: (before) => Boolean(site.picked) && site.picked !== before,
      },
      {
        title: t('Type'),
        words: t('Double-click any words on the page and write your own.'),
        at: '.ws-page',
        begin: () => contentsOf(site),
        isDone: (before) => isAnother(before, contentsOf(site)),
      },
      {
        title: t('Add something'),
        words: t('Choose "Add" at the side. Then drag a piece onto the page, or click a ready section.'),
        at: '.st-panel',
        // The panel opens where it is folded away, but goes on showing what it shows: somebody may be at work in it.
        begin() {
          site.panelAsked += 1
          return standing(site)
        },
        isDone: (before) => hasMoved(before, standing(site)),
      },
      {
        title: t('Show it to everybody'),
        words: t('So far only you see what you did. "Review and publish" shows it to everybody, and you are asked first.'),
        at: '.st-bar .main',
      },
    ],
  },
})
