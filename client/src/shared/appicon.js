// An app's icon: its first letter on a colour of its own.
const COLORS = ['#0ea5a4', '#6366f1', '#f59e0b', '#ef4444', '#10b981', '#3b82f6', '#ec4899', '#8b5cf6', '#f97316', '#84cc16']

// The first letters of a person's first two names: "Ann Lee" is AL.
export const initialsOf = (name) => name.split(/\s+/u).slice(0, 2).map((word) => word[0] || '').join('').toUpperCase()

// An app keeps its colour from one visit to the next: it comes from its name.
export const colorOf = (name) => COLORS[[...String(name)].reduce((sum, letter) => sum + letter.codePointAt(0), 0) % COLORS.length]
