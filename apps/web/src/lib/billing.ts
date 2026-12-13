'use client'
import { api, ApiError } from './api'
import { INTL, type Locale } from './i18n/config'
import { tk, type T } from './i18n/translate'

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
  /** free trial in days for accounts that never held a subscription; 0 = none */
  trial_days: number
}
export type CreditPack = { id: 'single' | 'ep' | 'album'; credits: number; price_cents: number }
export type Pending = { plan: Exclude<PlanId, 'free'>; interval: Interval; member_code?: string }

export async function publicPlans(): Promise<{ plans: Plan[]; credit_packs: CreditPack[]; payments_open: boolean; souqsound_discount_pct: number }> {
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

/** Checkout errors about the Souqsound client code, in the visitor's language (the API sends French). */
const CHECKOUT_ERRORS: Record<string, string> = {
  member_code: tk('This Souqsound client code is not valid, or your Souqsound subscription is not active. Check the code in your souqsound.com account, under AI Mastering.'),
  member_code_unavailable: tk('We cannot check Souqsound client codes right now. Nothing was charged: try again in a moment.'),
}
export function checkoutError(e: unknown, t: T): string {
  if (e instanceof ApiError && CHECKOUT_ERRORS[e.code]) return t(CHECKOUT_ERRORS[e.code])
  return e instanceof Error ? e.message : t('Something went wrong.')
}
