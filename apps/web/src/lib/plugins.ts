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
export const PLUGIN_INFO: Record<PluginId, { name: string; blurb: string; ready: boolean }> = {
  master: { name: 'SouqSound Master', ready: true,
    blurb: tk('The Lab’s mastering in your DAW: 12 genre profiles, glue compression, mono bass, true-peak limiter and a Learn button that reaches your loudness target.') },
  mix_doctor: { name: 'SouqSound Mix Doctor', ready: false,
    blurb: tk('Listens to your mix in the session, sends it to the Lab and brings back the diagnosis and a correction chain ready to apply.') },
  room: { name: 'SouqSound Room', ready: false,
    blurb: tk('Loads your room calibration from your account and corrects your monitoring, on the master bus only while you listen.') },
  vocal_styles: { name: 'SouqSound Vocal Styles', ready: false,
    blurb: tk('A complete vocal chain with ready-made mix styles: pitch correction, doubles, delays and reverbs, with a few big knobs.') },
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
