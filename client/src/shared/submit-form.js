// What every small form does that asks the server for one thing (a login, a password, a key): it is busy until the answer is
// there, and what was refused stands on it as `problem`.
import { problemText } from './texts.js'

// Does `work()` for `form` ({ busy, problem }, reactive); nothing while an earlier one is not answered. `refused(failure)`
// comes after a refusal and may give words of its own for it.
export async function submitForm(form, work, refused = () => '') {
  if (form.busy) {
    return
  }
  const show = (seen) => Object.assign(form, seen)
  show({ busy: true, problem: '' })
  try {
    await work()
  } catch (failure) {
    show({ problem: refused(failure) || problemText(failure) })
  } finally {
    show({ busy: false })
  }
}
