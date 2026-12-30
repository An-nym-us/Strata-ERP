// What the bug menu's entries and arrow keys do, with no screen around them.
// `entries`: [{ key, label, part, hint }]. Entries stay in the order given and are grouped by the part they first come under.
export function groupEntries(entries) {
  const groups = []
  const byPart = new Map()
  for (const entry of entries || []) {
    const part = entry.part || ''
    let group = byPart.get(part)
    if (!group) {
      group = { part, entries: [] }
      byPart.set(part, group)
      groups.push(group)
    }
    group.entries.push(entry)
  }
  return groups
}

// Where an arrow key goes among `count` menu items from `current`: one step on, wrapping, or the first/last when none has focus.
export function nextMenuItem(current, step, count) {
  if (count <= 0) {
    return -1
  }
  if (current < 0 || current >= count) {
    return step < 0 ? count - 1 : 0
  }
  return (current + step + count) % count
}

// The entries the bug menu shows on one screen: what any signed-in person sees (its fields, and on
// a form the record it holds), what only people in Settings see of the server's debug answer, and
// last leaving debug mode. `record`: the saved record a form holds, or null; `changes`: whether the screens are drawn with
// what was changed of them here. Nothing on when off.
export function bugEntries({ on = true, model = '', viewType = '', actionId = 0, record = null, isAdmin = false, changes = true } = {}) {
  if (!on) {
    return []
  }
  const entries = []
  if (model) {
    entries.push({ key: 'fields', label: 'View fields', part: 'View' })
    if (viewType === 'form' && record) {
      entries.push({ key: 'record', label: 'Record data', part: 'View' })
    }
    if (isAdmin) {
      entries.push({ key: 'view', label: `View: ${viewType}`, part: 'Technical' })
      entries.push({ key: 'edit', label: 'Change this view', part: 'Technical' })
      entries.push({ key: 'combined', label: 'Finished view', part: 'Technical' })
      entries.push({ key: 'inherited', label: 'Which app changed what', part: 'Technical' })
      entries.push({ key: 'search', label: 'Search view', part: 'Technical' })
      if (viewType !== 'form') {
        entries.push({ key: 'editsearch', label: 'Change the search', part: 'Technical' })
      }
      if (actionId) {
        entries.push({ key: 'action', label: 'Action', part: 'Technical' })
      }
      entries.push({ key: 'access', label: 'Access rights', part: 'Technical' })
      entries.push({ key: 'rules', label: 'Record rules', part: 'Technical' })
      entries.push({ key: 'changes', label: changes ? 'See the screens as the apps have them' : 'See the screens as changed here', part: 'Technical' })
    }
  }
  entries.push({ key: 'leave', label: 'Leave debug mode', part: '' })
  return entries
}
