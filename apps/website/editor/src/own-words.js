// The website's own small words ("Close", "Send"), which the server says on every page in its language (OwnWords.h): what each
// is called in a language there, and what this website says for it.
import { t } from 'studio-kit'

export const LONGEST = 150 // letters: whatever the language, the server keeps as many (Content.cpp, `LongestOwn`)

// Where a word stands that does not say so itself: "On" is no switch, and "Leave" closes no page.
const [SHARING, COUNTDOWN] = [t('Where visitors share the page'), t('Below a number of a countdown')]
const FILM = t('Below a film. {0} is the website that has it.', '{0}')
const NO_PAGE = t('Where there is no page, once one of yours is only for people who log in')
const CHOICE = t('Above a question of a form. {1} is the answer it waits for.', '', '{1}')
export const NOTES = {
  Close: t('Closes a window, or the notice above the page'),
  Leave: t('In a window that has to be agreed to first: goes back to where the visitor came from'),
  'I am old enough': t('In a window that has to be agreed to first: goes on to the page'),
  Menu: t('Read out for the menu at the top of every page'),
  Yes: t('Read out for a "+" in a table; also what a ticked box says in the messages you get'),
  No: t('Read out for a "-" in a table'),
  Back: t('Goes to the picture before, or to the step before in a form'),
  On: t('Goes to the next picture'),
  'How much of each picture shows': t('Read out for the slider over two pictures that are compared'),
  'Plays at {0} in a new tab. {0} then knows of your visit.': FILM,
  days: COUNTDOWN,
  hours: COUNTDOWN,
  minutes: COUNTDOWN,
  seconds: COUNTDOWN,
  Copied: t('Where visitors share the page, once the link was copied'),
  'Copy the link': SHARING,
  'E-mail': SHARING,
  Choose: t('Stands in a list of a form until something is chosen'),
  'Only if your answer to "{0}" is "{1}".': CHOICE,
  'Only if your answer to "{0}" is not "{1}".': CHOICE,
  'Step {0}': t('Read out for a step of a form that has no name'),
  Next: t('Goes to the next step of a form'),
  Send: t('The button of a form that has no words of its own'),
  'Thank you. We have your message.': t('Once a form was sent that has no words of its own for it'),
  'opens in a new tab': t('Read out after a link that opens a new tab'),
  'Some pages are only for people who log in.': NO_PAGE,
  'Log in': NO_PAGE,
  'You are logged in as {0}. There is no page here for you.': t('Where there is no page for somebody who is logged in. {0} is their name.', '{0}'),
  'Log in as somebody else': NO_PAGE,
  'This cannot be looked up at the moment. Try again in a while, please.': NO_PAGE,
}

export function ownWordsIn(site, code) {
  const { en, ...others } = { ...site.kit.own_words, en: site.kit.own_words.en || [] }
  const known = code === 'en' ? en : others[code] || others[code.split('_')[0]]
  return en.map((words, nth) => {
    const said = site.ownWord(words, code)
    const usual = known ? known[nth] : ''
    const marks = said ? words.match(/\{\d\}/gu) || [] : []
    return { words, note: NOTES[words] || '', said, usual, isOpen: !said && !usual, lost: [...new Set(marks)].filter((mark) => !said.includes(mark)) }
  })
}
