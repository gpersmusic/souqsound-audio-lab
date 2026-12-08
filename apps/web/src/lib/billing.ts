'use client'
import { api } from './api'
import { INTL, type Locale } from './i18n/config'
import { tk } from './i18n/translate'

const API = process.env.NEXT_PUBLIC_API_URL ?? 'http://localhost:8000'
const PENDING = 'souqlab:pending-plan'

export type PlanId = 'free' | 'artist' | 'professional' | 'partner'
export type Interval = 'month' | 'year'
export type Plan = {
  id: PlanId; name: string; month_cents: number; year_cents: number
  /** the same prices with the Souqsound client discount */
  souqsound_month_cents: number; souqsound_year_cents: number
  /** null means unlimited; counted per month, or since the account was created when scope is 'total' */
  processing: number | null; exports: number | null; scope: 'month' | 'total'
  export_formats: string[] | null; download_processed: boolean; corrections: boolean
  storage_gb: number; featured: boolean; priority: boolean
}
export type Pending = { plan: Exclude<PlanId, 'free'>; interval: Interval; member_code?: string }

export async function publicPlans(): Promise<{ plans: Plan[]; payments_open: boolean; souqsound_discount_pct: number }> {
  const r = await fetch(`${API}/v1/billing/plans`)
  if (!r.ok) throw new Error('plans')
  return r.json()
}

export const euros = (cents: number, locale: Locale = 'fr') =>
  (cents / 100).toLocaleString(INTL[locale], { style: 'currency', currency: 'EUR', minimumFractionDigits: cents % 100 ? 2 : 0 })

/** English names, used as translation keys (the API sends the French ones). */
export const PLAN_NAME: Record<string, string> = {
  free: tk('Discovery'), artist: tk('Artist'), professional: tk('Professional'), partner: tk('Partner'),
  // earlier offers, still held by some subscribers
  member: tk('Souqsound Member'), standard: tk('Standard'), studio: tk('Studio'), owner: tk('Owner'),
}

/** Price in cents for one billing period, with or without the Souqsound client discount. */
export const planPrice = (p: Plan, interval: Interval, souqsound: boolean) =>
  souqsound ? (interval === 'month' ? p.souqsound_month_cents : p.souqsound_year_cents) : (interval === 'month' ? p.month_cents : p.year_cents)

/** Remembered across the e-mail confirmation, so the choice survives sign-up. */
export function savePending(p: Pending) { localStorage.setItem(PENDING, JSON.stringify(p)) }
export function readPending(): Pending | null {
  try { return JSON.parse(localStorage.getItem(PENDING) ?? 'null') } catch { return null }
}
export function clearPending() { localStorage.removeItem(PENDING) }

/** Sends the browser to Stripe Checkout. */
export async function startCheckout(p: Pending) {
  const { url } = await api<{ url: string }>('/v1/billing/checkout', { method: 'POST', body: JSON.stringify(p) })
  clearPending()
  window.location.assign(url)
}
