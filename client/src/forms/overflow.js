// What a phone's bar shows of a form's buttons, and what its one menu holds: every action of the computer's top row and
// of the view's header that has no room in the bar. Nothing is left out.
import { t } from '../shared/texts.js'

const withItems = (parts) => parts.filter((part) => part && Array.isArray(part.items) && part.items.length > 0)

export const IN_BAR = 2 // buttons of the view's header that stand in the bar; the others are in the menu

// The buttons of a header, the ones the view marks as the main ones before the others, else in the view's order.
export function mainFirst(nodes) {
  const isMain = (node) => (node.attrs.class || '').split(/\s+/u).some((name) => ['btn-primary', 'oe_highlight'].includes(name))
  return [...nodes.filter(isMain), ...nodes.filter((node) => !isMain(node))]
}

// `buttons`: the header's buttons that are not in the bar; `add`: the item for a new record or null; `steps`: the record
// pager ({ text, previous, next }) or null; `remove`: the Delete item or null, which stands last; `gear`: the gear menu's
// parts ([{ title, items: [{ label, run }] }]); `busy`: something is under way, so nothing here can be pressed.
// Returns parts in the same shape, for the one overflow menu (GearMenu.vue) to draw; empty parts are left out.
export function formOverflow({ buttons = [], add = null, steps = null, remove = null, gear = [], busy = false } = {}) {
  const parts = [{ title: '', items: buttons }]
  if (steps) {
    parts.push({
      title: steps.text,
      items: [
        { label: t('Previous record'), run: steps.previous },
        { label: t('Next record'), run: steps.next },
      ],
    })
  }
  const all = withItems([...parts, { title: '', items: add ? [add] : [] }, ...gear, { title: '', items: remove ? [remove] : [] }])
  return busy ? all.map((part) => ({ ...part, items: part.items.map((item) => ({ ...item, disabled: true })) })) : all
}
