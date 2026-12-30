// A phone's agenda as it opens: what is over is put away, and what still goes on stands under today.
import { formatDate } from '../server/moments.js'
import { t } from '../shared/texts.js'
import { agendaOf, dayOf, timeText } from './timeline.js'

// How long an event that began on an earlier day still goes on: today's hour, or the last day it has.
function goingOn({ stop, whole }, today) {
  const last = dayOf(stop - 1)
  return last > today ? t('until {0}', formatDate(new Date(last).toISOString())) : whole ? t('All day') : t('until {0}', timeText(stop))
}

// The days of agendaOf (timeline.js) for the time shown, `window`: where today is in it, an event that began before today and
// is not over stands first under today, and not on a day that is put away as over.
export function agendaAt(events, today, window) {
  const here = window.start <= today && today < window.stop
  const isGoing = (event) => here && event.start < today && event.stop > today
  const days = agendaOf(events.map((event) => (isGoing(event) ? { ...event, start: today, going: true } : event)))
  days.flatMap((one) => one.events).forEach((one) => one.event.going && (one.when = goingOn(one.event, today)))
  return days
}

// How many days at the head of an agenda (`days`, the soonest first) are over: the agenda opens after them, and a button above
// it shows them. None of another month's, which begins with its first day, and none where nothing is still to come.
export function daysOver(days, today, windowStart) {
  return windowStart > today ? 0 : Math.max(0, days.findIndex((one) => one.day >= today))
}
