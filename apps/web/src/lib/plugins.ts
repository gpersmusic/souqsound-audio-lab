'use client'
import { api } from './api'
import { tk } from './i18n/translate'

const API_URL = process.env.NEXT_PUBLIC_API_URL ?? 'http://localhost:8000'
const PENDING = 'souqlab:pending-plugin'

export type PluginId = 'master' | 'mix_doctor' | 'room' | 'vocal_styles' | 'keys' | 'beats' | 'strings' | 'chop' | 'synth' | 'pads'
export type Product = PluginId | 'bundle'
export type Access = 'lifetime' | 'subscription' | 'se' | null

export type Catalog = {
  plugins: { id: PluginId; name: string; released: boolean; price_cents: number; souqsound_price_cents: number }[]
  bundle: { name: string; price_cents: number; souqsound_price_cents: number; separately_cents: number }
  included_in: { bundle: string[]; master_se: string[] }
  max_activations: number; souqsound_discount_pct: number; payments_open: boolean
}
export type Installer = { available: boolean; version: string | null; url: string | null }
export type MyPlugins = {
  plan: string; access: Record<PluginId, Access>; subscription_until: string | null
  downloads: { allowed: boolean; installers: { windows: Installer; macos: Installer } }
}

/** What each plugin does, and where it stands. English text as translation keys. */
export type PluginCategory = 'mastering' | 'mix' | 'monitoring' | 'vocal' | 'instrument'
export const PLUGIN_INFO: Record<PluginId, {
  name: string; short: string; category: PluginCategory; tagline: string; blurb: string; features: string[]; ready: boolean
}> = {
  master: { name: 'SouqSound Master', short: 'Master', category: 'mastering', ready: true,
    tagline: tk('Mastering'),
    blurb: tk('The Lab’s mastering in your DAW: 12 genre profiles, glue compression, mono bass, true-peak limiter and an Auto mode that listens and reaches your loudness target on its own.'),
    features: [tk('12 genre profiles, the same as the Lab'), tk('Auto: listens while your song plays and keeps it on your loudness target, with one Intensity knob'), tk('True-peak limiter with look-ahead'), tk('A/B at matched loudness')] },
  mix_doctor: { name: 'SouqSound Mix Doctor', short: 'Mix Doctor', category: 'mix', ready: true,
    tagline: tk('Mix diagnosis'),
    blurb: tk('Listens to your mix on the master bus and gives the same diagnosis as the Lab: boomy bass, muddy low mids, harsh highs, off-centre low end, clipping. One click switches on the correction chain.'),
    features: [tk('The Lab’s diagnosis rules, measured in real time'), tk('Spectrum against your mix’s own trend'), tk('Each correction can be switched on or off'), tk('Loudness, true peak and stereo at a glance')] },
  room: { name: 'SouqSound Room', short: 'Room', category: 'monitoring', ready: true,
    tagline: tk('Room correction'),
    blurb: tk('Loads the room correction you measured in the Lab and corrects your monitoring on the master bus. It switches itself off while you export.'),
    features: [tk('Opens the correction file exported from Room Calibration'), tk('Separate filters for the left and right speakers'), tk('Correction amount from 0 to 100 %'), tk('Bypassed automatically during offline export')] },
  vocal_styles: { name: 'SouqSound Vocal Styles', short: 'Vocal Styles', category: 'vocal', ready: true,
    tagline: tk('Vocal chain'),
    blurb: tk('A complete vocal chain with seven mix styles: automatic pitch correction, doubles, delays locked to the tempo and reverbs, with a few big knobs.'),
    features: [tk('Seven styles, from Neon Night to Raï Street'), tk('Pitch correction in your key and scale'), tk('Doubles, tempo delays and reverb in one plugin'), tk('De-esser, compression and warmth built in')] },
  keys: { name: 'SouqSound Keys', short: 'Keys', category: 'instrument', ready: true,
    tagline: tk('Oriental keyboards'),
    blurb: tk('The keyboards of raï, chaabi and Arabic pop: organ, electric piano, oriental lead and accordion, tuned to the maqam you choose, quarter tones included.'),
    features: [tk('Organ, electric piano, oriental lead and accordion'), tk('Nine maqamat with quarter tones: Rast, Bayati, Saba, Sikah, Hijaz…'), tk('Lead with glide and a sung, delayed vibrato'), tk('Twelve presets, built-in chorus, warmth and reverb')] },
  beats: { name: 'SouqSound Beats', short: 'Beats', category: 'instrument', ready: true,
    tagline: tk('808 and percussion'),
    blurb: tk('Deep 808 bass and oriental percussion (darbuka, bendir, riq, claps) with grooves ready to play: maqsum, baladi, chaabi 6/8, raï, trap.'),
    features: [tk('Tuned 808 with glide and drive'), tk('Darbuka, bendir, riq and claps, synthesised'), tk('Grooves ready to play, locked to your tempo'), tk('Each sound tuned and shaped on its own')] },
  strings: { name: 'SouqSound Strings', short: 'Strings', category: 'instrument', ready: false,
    tagline: tk('Plucked strings'),
    blurb: tk('Oud, qanun, saz and guitar by physical modelling: plucked strings and a wooden body, in quarter tones.'),
    features: [tk('Oud, qanun, saz and nylon guitar'), tk('Physical modelling: every note is played, not replayed'), tk('Maqam tuning with quarter tones'), tk('Tremolo picking for the qanun and the oud')] },
  chop: { name: 'SouqSound Chop', short: 'Chop', category: 'instrument', ready: false,
    tagline: tk('Chromatic sampler'),
    blurb: tk('Drop in a sound, a voice or an instrument: it is cut into slices and played across the whole keyboard, in tune.'),
    features: [tk('Drag and drop any audio file'), tk('Automatic slicing on the attacks'), tk('Played chromatically with the formants kept'), tk('Reverse, stretch and filter per slice')] },
  synth: { name: 'SouqSound Synth', short: 'Synth', category: 'instrument', ready: false,
    tagline: tk('Synthesiser'),
    blurb: tk('A versatile synthesiser with four macros and presets for each style: leads, basses, plucks and chords.'),
    features: [tk('Two oscillators, a sub and noise'), tk('Four macros that move several settings at once'), tk('Presets for trap, raï, Arabic pop and afro'), tk('Maqam tuning with quarter tones')] },
  pads: { name: 'SouqSound Pads', short: 'Pads', category: 'instrument', ready: false,
    tagline: tk('Pads and textures'),
    blurb: tk('Atmospheres and textures made from grains of sound, to lay a mood under a voice or a beat.'),
    features: [tk('Granular textures that keep moving'), tk('One Mood knob from calm to wide'), tk('Built-in shimmer and reverb'), tk('Maqam tuning with quarter tones')] },
}
export const CATEGORY_LABEL: Record<PluginCategory, string> = {
  mastering: tk('Mastering'), mix: tk('Mix'), monitoring: tk('Monitoring'), vocal: tk('Vocals'), instrument: tk('Instruments'),
}
export const PLUGIN_IDS = Object.keys(PLUGIN_INFO) as PluginId[]
/** The four effects, fanned out on the studio headers. */
export const EFFECT_IDS: PluginId[] = ['master', 'mix_doctor', 'room', 'vocal_styles']

export async function publicPlugins(): Promise<Catalog> {
  const r = await fetch(`${API_URL}/v1/plugins`)
  if (!r.ok) throw new Error('plugins')
  return r.json()
}

export const myPlugins = () => api<MyPlugins>('/v1/plugins/me')

export async function startPluginCheckout(product: Product, memberCode?: string) {
  const { url } = await api<{ url: string }>('/v1/plugins/checkout', {
    method: 'POST', body: JSON.stringify({ product, member_code: memberCode || undefined }),
  })
  clearPendingPlugin()
  window.location.assign(url)
}

/** A purchase chosen on the home page before signing in. */
export function savePendingPlugin(p: Product) { localStorage.setItem(PENDING, p) }
export function readPendingPlugin(): Product | null {
  const v = localStorage.getItem(PENDING)
  return v === 'bundle' || (v && v in PLUGIN_INFO) ? (v as Product) : null
}
export function clearPendingPlugin() { localStorage.removeItem(PENDING) }

// ------------------------------------------------------------ sign-in from a plugin
export type Machine = { id: string; name: string; activated_at: string; last_seen_at: string }
export type Machines = { machines: Machine[]; max_activations: number }
export type PendingCode = {
  user_code: string; machine_name: string; plugin: PluginId; status: 'pending' | 'approved' | 'consumed' | 'used'
} & Machines

export const describeCode = (code: string) => api<PendingCode>(`/v1/plugin-auth/codes/${encodeURIComponent(code)}`)
export const approveCode = (code: string) =>
  api<{ approved: boolean; machine_name: string }>('/v1/plugin-auth/approve', { method: 'POST', body: JSON.stringify({ user_code: code }) })
export const myMachines = () => api<Machines>('/v1/plugin-auth/machines')
export const removeMachine = (id: string) => api<Machines>(`/v1/plugin-auth/machines/${id}`, { method: 'DELETE' })
