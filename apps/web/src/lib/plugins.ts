'use client'
import { api } from './api'
import { tk } from './i18n/translate'

const API_URL = process.env.NEXT_PUBLIC_API_URL ?? 'http://localhost:8000'
const PENDING = 'souqlab:pending-plugin'

export type PluginId = 'master' | 'mix_doctor' | 'room' | 'vocal_styles'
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
export type PluginCategory = 'mastering' | 'mix' | 'monitoring' | 'vocal'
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
}
export const CATEGORY_LABEL: Record<PluginCategory, string> = {
  mastering: tk('Mastering'), mix: tk('Mix'), monitoring: tk('Monitoring'), vocal: tk('Vocals'),
}
export const PLUGIN_IDS = Object.keys(PLUGIN_INFO) as PluginId[]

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
