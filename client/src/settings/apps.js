// What the Apps screen works out about the apps the server listed: [{ name, state, version, newer, depends, ... }].

// "project_demo" as people read it: "Project demo".
export const titleOf = (name) => (name.charAt(0).toUpperCase() + name.slice(1)).replaceAll('_', ' ')

// Switched off is still installed: it only does not run.
export const inUse = (app) => app.state === 'installed' || app.state === 'off'

// The apps that are installed along with this one: what it needs and is not there yet, followed through.
export function broughtAlong(app, apps) {
  const all = new Map(apps.map((one) => [one.name, one]))
  const out = []
  const follow = (one) => {
    for (const name of one.depends || []) {
      const need = all.get(name)
      if (need && need.state === 'uninstalled' && !out.includes(name)) {
        out.push(name)
        follow(need)
      }
    }
  }
  follow(app)
  return out
}

// Whether what was typed names the app: its own name, in small or capital letters.
export const namesApp = (typed, name) => typed.trim().toLowerCase() === name.toLowerCase()

// The name that is typed before what is left of a field, or of a whole model, is deleted.
export const leftName = (left) => left.field || left.model
