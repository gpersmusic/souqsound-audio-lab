/**
 * Room correction for listening in the Lab (monitoring only).
 *
 * The filters of the chosen room profile are applied to what the player sends
 * to the speakers, through Web Audio peaking filters (the same RBJ biquads the
 * engine designed them with). They never touch a stored file, a render, a
 * master or an export.
 *
 * The choice is kept per browser (localStorage): the correction belongs to the
 * room and speakers this computer plays through.
 */
export type RoomFilter = { type: 'peaking'; freq_hz: number; gain_db: number; q: number }
export type Monitoring = { profileId: string; name: string; enabled: boolean; channels: Record<string, RoomFilter[]> }

const KEY = 'souqlab:room-correction'
const EVENT = 'souqlab:monitoring'

export function readMonitoring(): Monitoring | null {
  if (typeof window === 'undefined') return null
  try {
    const v = JSON.parse(localStorage.getItem(KEY) ?? 'null')
    return v && typeof v.profileId === 'string' && v.channels ? (v as Monitoring) : null
  } catch {
    return null
  }
}

export function saveMonitoring(m: Monitoring | null) {
  if (m) localStorage.setItem(KEY, JSON.stringify(m))
  else localStorage.removeItem(KEY)
  window.dispatchEvent(new Event(EVENT))
}

export function onMonitoringChange(cb: () => void): () => void {
  const storage = (e: StorageEvent) => { if (e.key === KEY) cb() }
  window.addEventListener(EVENT, cb)
  window.addEventListener('storage', storage)
  return () => { window.removeEventListener(EVENT, cb); window.removeEventListener('storage', storage) }
}

const MAX_FILTERS = 10
let ctx: AudioContext | null = null
// one filter bank per routed element: [left filters, right filters]
const routed = new WeakMap<HTMLMediaElement, BiquadFilterNode[][]>()
const banks = new Set<BiquadFilterNode[][]>()

function filtersFor(m: Monitoring | null, side: 0 | 1): RoomFilter[] {
  if (!m || !m.enabled) return []
  const ch = m.channels
  return (side === 0 ? ch.L : ch.R) ?? ch.M ?? []
}

function apply(bank: BiquadFilterNode[][], m: Monitoring | null) {
  bank.forEach((nodes, side) => {
    const fs = filtersFor(m, side as 0 | 1)
    nodes.forEach((n, i) => {
      const f = fs[i]
      // an unused filter is a peaking filter at 0 dB: it passes the sound unchanged
      n.frequency.value = f ? f.freq_hz : 1000
      n.Q.value = f ? f.q : 1
      n.gain.value = f ? f.gain_db : 0
    })
  })
}

let listening = false
function listen() {
  if (listening) return
  listening = true
  onMonitoringChange(() => { const m = readMonitoring(); banks.forEach((b) => apply(b, m)) })
}

/** Whether the element's audio can be read by Web Audio (otherwise routing it would play silence). */
function readable(el: HTMLMediaElement): boolean {
  if (el.crossOrigin === 'anonymous' || el.crossOrigin === 'use-credentials') return true
  try {
    return new URL(el.currentSrc || el.src, window.location.href).origin === window.location.origin
  } catch {
    return false
  }
}

/**
 * Routes a media element through the room correction, once. Called just before
 * it plays. Elements are routed only when a correction has been chosen on this
 * computer; switching it off afterwards sets every filter to 0 dB.
 */
export function routeThroughMonitoring(el: HTMLMediaElement) {
  if (typeof window === 'undefined' || routed.has(el)) return
  const m = readMonitoring()
  if (!m || !readable(el) || typeof AudioContext === 'undefined') return
  ctx = ctx ?? new AudioContext()
  if (ctx.state === 'suspended') void ctx.resume()
  const src = ctx.createMediaElementSource(el)
  // mono files are spread to both speakers before the split, so each side gets its own filters
  const up = new GainNode(ctx, { channelCount: 2, channelCountMode: 'explicit', channelInterpretation: 'speakers' })
  const split = ctx.createChannelSplitter(2)
  const merge = ctx.createChannelMerger(2)
  src.connect(up).connect(split)
  const bank = [0, 1].map((side) => {
    const nodes = Array.from({ length: MAX_FILTERS }, () => new BiquadFilterNode(ctx!, { type: 'peaking' }))
    let prev: AudioNode = split
    nodes.forEach((n, i) => {
      if (i === 0) split.connect(n, side)
      else prev.connect(n)
      prev = n
    })
    prev.connect(merge, 0, side)
    return nodes
  })
  merge.connect(ctx.destination)
  routed.set(el, bank)
  banks.add(bank)
  apply(bank, m)
  listen()
}

export function resumeMonitoring() {
  if (ctx && ctx.state === 'suspended') void ctx.resume()
}
