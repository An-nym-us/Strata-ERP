// The step between the login and a private page of the website: the screen "website.open" (views/website_open.xml). The way in on a
// missing page leads here (DrawDoor in Render.cpp); whoever is not logged in sees the login of the client first, and then this, which
// goes on to the page. It is asked for by itself and takes nothing from Studio. It decides nothing: whether somebody may open the
// page is the server's to say.
const PAGE = /^\/site(\/[A-Za-z0-9_/-]*)?(#[A-Za-z0-9_-]+)?$/u

// What the address of this screen says behind its "?": where to go, and whether as somebody else.
// review: `to` is what anybody can write into a link. Only an address of the website is taken, with a part of the page at the most,
// and never "//..." or another server; anything else leads to the front page.
export function askedIn(hash) {
  const mark = hash.indexOf('?')
  const said = new URLSearchParams(mark < 0 ? '' : hash.slice(mark + 1))
  const to = said.get('to') ?? ''
  return { to: PAGE.test(to) ? to : '/site', isOther: said.get('other') === '1' }
}

const make = (tag, more) => Object.assign(document.createElement(tag), more)
async function answerTo(address, more) {
  const got = await fetch(address, { headers: { Accept: 'application/json', 'Content-Type': 'application/json' }, cache: 'no-store', ...more })
  if (!got.ok) {
    throw new Error(`${got.status}`)
  }
  return got.json()
}

// Who is logged in, and the button that ends that. The client is loaded anew after it, so that nothing of theirs stays, and shows its
// login; the address no longer asks for somebody else, or the next one would be asked the same again.
async function askWhoElse(element, to) {
  const { name } = await answerTo('/api/session')
  const words = make('p', { className: 'empty-title', textContent: `You are logged in as ${name}.` })
  const problem = make('p', { textContent: 'Logging out did not work. Try again in a while, please.', hidden: true })
  const button = make('button', { type: 'button', className: 'btn primary', textContent: 'Log out, and log in as somebody else' })
  problem.setAttribute('role', 'alert')
  button.addEventListener('click', async () => {
    button.disabled = true
    problem.hidden = true
    try {
      await answerTo('/api/session/logout', { method: 'POST', body: '{}' })
    } catch {
      button.disabled = false
      problem.hidden = false
      return
    }
    history.replaceState(null, '', `#/s/website.open?to=${encodeURIComponent(to)}`)
    location.reload()
  })
  const all = make('div', { className: 'empty' })
  all.append(words, button, problem)
  element.append(all)
}

export async function mount(element) {
  const { to, isOther } = askedIn(location.hash)
  if (isOther) {
    await askWhoElse(element, to)
  } else {
    location.replace(to) // in the place of this step, so that the browser's own "back" works too
  }
}
