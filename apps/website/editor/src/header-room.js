// Whether the menu of the drawn page stands in a line or behind its button. The page's own script (../../Script.cpp, "The menu
// stands in a line where it fits") does this for a visitor; nothing runs in the editor's frame, so it is done here by the same rule.
export function foldHeader(header) {
  const bar = header.querySelector('div')
  const above = header.matches('.head-middle') && header.querySelector('.brand')
  const high = () => bar.getBoundingClientRect().height - (above ? above.getBoundingClientRect().height : 0)
  header.classList.remove('folded')
  const now = high()
  const sticksOut = bar.scrollWidth > bar.clientWidth
  header.classList.add('measured')
  const least = high()
  header.classList.remove('measured')
  if (sticksOut || now > least + 1) {
    header.classList.add('folded')
  }
}
