// Whether a thing on a screen is there, has to be filled in or can only be read: always, never, or only when its rules hold; and what
// else is set of it or of a whole screen. All of it is read from the changes that are wanted now, drawn by the server or not yet, so
// that the panel follows a press at once. An app says it with "1", "0" or a condition (client/src/views/pyexpr.js).
import { debugMode } from '@client/debug/debug-mode.js'
import { t } from '@client/shared/texts.js'
import { isAbout, saidOnScreens, whenAt, withAttribute, withWhen } from './changes.js'
import { shippedOf } from './naming.js'
import { appWords } from './rules.js'

const isYes = (value) => ['1', 'True'].includes(value)
const isNo = (value) => ['', '0', 'False'].includes(value)
export const isCondition = (value) => !isYes(value) && !isNo(value)

// What Studio set an attribute to, undefined where it says nothing of it.
export const setTo = (screen, home, attribute) => screen.wanted().find((one) => one.do === 'set' && one.attribute === attribute && isAbout(one, home))?.value
export const valueOf = (screen, home, attribute) => setTo(screen, home, attribute) ?? shippedOf(screen, home, attribute)

// ---- always, never, at times ----

// A column of lines is taken off by one attribute more, which only an app writes: Studio can take it back.
export const isColumnOff = (screen, home) => Boolean(home.lines) && isYes(valueOf(screen, home, 'column_invisible'))

// 'yes', 'no', or 'when' for one that hangs on something: on rules of Studio's, or on what the app wrote. Rules of Studio's that stand
// beside a yes of the app change nothing.
export function stateOf(screen, home, attribute) {
  const when = whenAt(screen.wanted(), home, attribute)
  const value = when && !when.beside ? '' : valueOf(screen, home, attribute)
  if (isYes(value) || (attribute === 'invisible' && isColumnOff(screen, home))) {
    return 'yes'
  }
  return when || isCondition(value) ? 'when' : 'no'
}
export const isHidden = (screen, home) => stateOf(screen, home, 'invisible') === 'yes'

// Whether the client asks for the thing with this home while nothing is in it, so that "Has to be filled in" does something: it asks for no
// yes or no, which is never empty.
// It waits for the client to ask for lists of records and for the columns of lines as well (missingFields in client/src/forms/editing.js):
// once it does, only the first of the three stays here.
export const isAskedFor = (home, field) => field?.type !== 'boolean' && !['one2many', 'many2many'].includes(field?.type) && !home.lines

// These give what makes new changes of those there are, for screen.change and screen.takeAway.
export const withColumnThere = (screen, home) => (changes) => (isColumnOff(screen, home) ? withAttribute(changes, home, 'column_invisible', '0', shippedOf(screen, home, 'column_invisible')) : changes)
export const withNo = (screen, home, attribute) => (changes) => {
  const shipped = shippedOf(screen, home, attribute)
  return withAttribute(attribute === 'invisible' ? withColumnThere(screen, home)(changes) : changes, home, attribute, isNo(shipped) ? shipped : '0', shipped)
}
export const withYes = (screen, home, attribute) => (changes) => {
  const [shipped, column] = [attribute, 'column_invisible'].map((one) => shippedOf(screen, home, one))
  if (attribute === 'invisible' && home.lines && isYes(column)) {
    return withWhen(withAttribute(changes, home, 'column_invisible', column, column), home, attribute, null) // the app hides it already
  }
  return withAttribute(changes, home, attribute, isYes(shipped) ? shipped : '1', shipped)
}
// A column that is hidden is there again: at times, where the app has it so.
export const withColumnShown = (screen, home) => (changes) => (isCondition(shippedOf(screen, home, 'invisible')) ? withWhen(withColumnThere(screen, home)(changes), home, 'invisible', null) : withNo(screen, home, 'invisible')(changes))

// ---- in words ----

// "Reason is shown only when Status is Cancelled"; `when` as whenAt gives it.
export const whenWords = (screen, home, attribute, when) => saidOnScreens({ call: screen.nameNow, fieldsFor: screen.fieldsAt, fields: screen.fields })().when({ what: home, attribute, ...when })

const APPS = {
  invisible: (when) => t('The app hides it when {0}.', when),
  column_invisible: (when) => t('The app takes the column off when {0}.', when),
  required: (when) => t('The app wants it filled in when {0}.', when),
  readonly: (when) => t('The app lets nobody type in it when {0}.', when),
}
// What the condition an app wrote says, '' where it wrote none.
export function appSays(screen, home, attribute) {
  const text = shippedOf(screen, home, attribute)
  if (!isCondition(text)) {
    return ''
  }
  const { when, from } = appWords(text, screen.fieldsAt(home), home.lines ? screen.fields : {})
  const said = when ? APPS[attribute](when) : from ? t('The app decides this from: {0}.', from) : t('The app decides this for each record.')
  return debugMode.on ? `${said} (${text})` : said
}

// ---- what can be done on a whole screen, or with the lines in a table ----

const TAKEN_OFF = ['0', 'false', 'False'] // as `offered` in client/src/views/views.js reads it
export const canBeDone = (screen, home, deed) => !TAKEN_OFF.includes(valueOf(screen, home, deed))
export const withDeed = (screen, home, deed, on) => (changes) => {
  const shipped = shippedOf(screen, home, deed)
  return withAttribute(changes, home, deed, on ? (TAKEN_OFF.includes(shipped) ? '' : shipped) : '0', shipped)
}
