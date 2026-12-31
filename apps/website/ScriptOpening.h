// The part of the website's script for private pages (Script.cpp), before all else and by itself. /site knows no login: at an
// address where there is no page it asks a route that does (OpeningRoutes.h), and shows what that gives in the place of the words
// that there is none. Who came by a link of the website, which carries "?login", is asked to log in at once; who typed the
// address reads the words that everybody reads, with the way to log in below them (DrawDoor in Render.cpp). After the login
// nobody comes back with "?login", so no way leads round in a circle.
#pragma once

#include <string_view>

namespace Website
{
	inline constexpr std::string_view OpeningScript = R"js((() => {
'use strict'
// What the address asks beside "login": the route is never asked with that.
const askedOf = (search) => search.slice(1).split('&').filter((one) => one && !/^login(=|$)/.test(one))

// This page came from the route: its address is that of the page it is, with "?login" for who opens it later or is sent it.
const here = document.body?.dataset.here
if (here) {
  const { search, hash } = location
  history.replaceState(null, '', `${here}?${['login', ...askedOf(search)].join('&')}${hash}`)
  document.getElementById(hash.slice(1))?.scrollIntoView()
  // Who logged out meanwhile sees nothing of it by going back.
  addEventListener('pageshow', (event) => event.persisted && location.reload())
}

const openDoor = async (door) => {
  const main = door.closest('main')
  const words = door.querySelector('span')
  const link = door.querySelector('a')
  const { door: address, as, other, later } = door.dataset
  const { search, hash } = location
  const asked = askedOf(search)
  const wantsIn = search.slice(1).split('&').some((one) => /^login(=|$)/.test(one))
  const login = door.dataset.login + (/^#[A-Za-z0-9_-]+$/.test(hash) ? encodeURIComponent(hash) : '')
  const show = () => (main.style.animation = 'none') // the stylesheet lets everybody wait a moment for the answer
  link.href = login
  try {
    const got = await fetch(asked.length ? `${address}?${asked.join('&')}` : address, { headers: { Accept: 'text/html' }, redirect: 'error', cache: 'no-store' })
    if (got.status === 401 || got.status === 403) {
      if (wantsIn) location.replace(login)
      else show()
      return
    }
    if (got.status === 200 && /^text\/html\b/i.test(got.headers.get('Content-Type') ?? '') && /^\/api\/website\/page(\/|$)/.test(address)) {
      const page = await got.text()
      // review: the one place where a page is written into the document. It is what our own route gave, from this server and led
      // on by nobody, as the server drew it; the browser holds it to the policy of the page it takes the place of.
      document.open()
      document.write(page)
      document.close()
      return
    }
    if (got.status !== 404) throw new Error(address)
    const said = await got.json()
    if (wantsIn && typeof said.as === 'string') {
      words.textContent = as.replace('{0}', () => said.as)
      link.textContent = other
      link.href = `${login}&other=1`
    } else {
      door.remove()
    }
  } catch {
    words.textContent = later
  }
  show()
}
const door = document.querySelector('main > .door[data-door]')
if (door) openDoor(door)
})();
)js";
} // namespace Website
