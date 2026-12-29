// Lists and records the editor reads again and again: only what was asked for last is shown.
import { questions } from 'studio-kit'

// One of them. Gives a function: `take` is given what `question` (a promise) brings, unless it was asked for once more
// meanwhile, and whoever asked gets it either way.
export function newestAnswer() {
  const asked = questions()
  return async (question, take) => {
    const isWanted = asked.begin()
    const brought = await question
    if (isWanted()) {
      take(brought)
    }
    return brought
  }
}
