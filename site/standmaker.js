// The flat stand for the FM-1 and fm1buddy, made for your board, its side and which way its screen is: the stand's
// OpenSCAD file run in the browser (with the case maker's OpenSCAD and 3D view), and its STLs to download. Made once
// the stand is on screen
import { render, viewer } from './casemaker.js'

const FILE = 'fm1buddy-stand.scad'
const SIZES = { s3: '2.8', 's3-35': '3.5', 's3-4': '4' }

// the pieces of the view, and their colors (the installer page's)
const PIECES = [
  { piece: 'base', scad: 'whole', color: 0x7d818b },
  { piece: 'view_covers', color: 0x7d818b },
  { piece: 'view_fm1', color: 0x1c1c1f },
  { piece: 'view_case', color: 0x36b37e },
  { piece: 'view_board', color: 0x26262b }
]

let setBoard = () => {}

// the stand for a board (s3, s3-35, s3-4): the installer's switch picks it here too
export function pickStand(id) {
  setBoard(id)
}

export function init() {
  const box = document.getElementById('stand')
  if (!box) {
    return
  }
  const $ = (s) => box.querySelector(s)
  const status = $('.maker-status')
  const canvas = $('canvas')
  const still = $('.case-view img')
  // the parts to download (the whole stand in one piece too, and the channel's covers): each made when it's asked for
  const links = { fm1: $('.stand-fm1'), dock: $('.stand-dock'), whole: $('.stand-whole'), covers: $('.stand-covers') }
  let board = 's3'
  let side = 'right'
  let screen = 'portrait'
  let plug = 'right-angle'
  let adapter = 'straight'
  let view, timer, busy, again, started
  const urls = {}

  const say = (text, bad) => {
    status.textContent = text
    status.className = `note maker-status${bad ? ' bad' : ''}`
  }
  const defines = () => ({ board: `"${SIZES[board]}"`, side: `"${side}"`, screen: `"${screen}"`, plug: `"${plug}"`, adapter: `"${adapter}"` })
  const name = (part) => `fm1buddy-stand-${board}-${screen}-${side}-${plug}-${adapter}-${part}.stl`

  // the view of the stand as picked
  const make = async () => {
    if (busy) {
      again = true
      return
    }
    busy = true
    for (const [part, a] of Object.entries(links)) {
      if (urls[part]) {
        URL.revokeObjectURL(urls[part])
        delete urls[part]
      }
      a.removeAttribute('href')
      a.download = name(part)
      a.setAttribute('aria-disabled', 'true')
    }
    say(view ? 'Making it…' : 'Getting OpenSCAD (about 11 MB, once)…')
    try {
      view ||= await viewer(canvas)
      for (const p of PIECES) {
        const stl = await render({ ...defines(), piece: `"${p.scad || p.piece}"` }, FILE).catch((e) => {
          if (p.piece === 'base') {
            throw e
          }
          return null
        })
        view.set(p.piece, stl, p.color)
        if (p.piece === 'base') {
          urls.whole = URL.createObjectURL(new Blob([stl], { type: 'model/stl' }))
          links.whole.href = urls.whole
        }
      }
      view.fit()
      still.hidden = true
      canvas.hidden = false
      for (const a of Object.values(links)) {
        a.removeAttribute('aria-disabled')
      }
      say('Drag it to turn it.')
    } catch (e) {
      say(`It didn’t work: ${e.message}`, true)
    } finally {
      busy = false
      if (again) {
        again = false
        make()
      }
    }
  }
  const changed = () => {
    if (started) {
      clearTimeout(timer)
      timer = setTimeout(make, 300)
    }
  }

  // a part to print: made when it's asked for
  for (const [part, a] of Object.entries(links)) {
    a.onclick = async (e) => {
      if (urls[part] || a.getAttribute('aria-disabled')) {
        return
      }
      e.preventDefault()
      a.setAttribute('aria-disabled', 'true')
      const made = JSON.stringify(defines())
      try {
        const stl = await render({ ...defines(), piece: `"${part}"` }, FILE)
        a.removeAttribute('aria-disabled')
        if (made !== JSON.stringify(defines())) {
          return // (changed meanwhile)
        }
        urls[part] = URL.createObjectURL(new Blob([stl], { type: 'model/stl' }))
        a.href = urls[part]
        a.click()
      } catch (err) {
        say(`It didn’t work: ${err.message}`, true)
        a.removeAttribute('aria-disabled')
      }
    }
  }

  const radios = (sel, attr, set) => {
    const buttons = [...box.querySelectorAll(`${sel} button`)]
    const pick = (v) => {
      for (const b of buttons) {
        b.setAttribute('aria-checked', String(b.dataset[attr] === v))
      }
      set(v)
      changed()
    }
    for (const b of buttons) {
      b.onclick = () => pick(b.dataset[attr])
    }
    return pick
  }
  const pickBoard = radios('.stand-board', 'board', (v) => {
    board = v
  })
  radios('.stand-side', 'side', (v) => {
    side = v
  })
  radios('.stand-screen', 'screen', (v) => {
    screen = v
  })
  radios('.stand-plug', 'plug', (v) => {
    plug = v
  })
  radios('.stand-adapter', 'adapter', (v) => {
    adapter = v
  })
  setBoard = (id) => {
    if (SIZES[id] && id !== board) {
      pickBoard(id)
    }
  }

  new IntersectionObserver(
    (seen, o) => {
      if (seen.some((s) => s.isIntersecting)) {
        o.disconnect()
        started = true
        changed()
      }
    },
    { rootMargin: '300px' }
  ).observe(box)
}
