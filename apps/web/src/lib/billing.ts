'use client'
import { api } from './api'

const API = process.env.NEXT_PUBLIC_API_URL ?? 'http://localhost:8000'
const PENDING = 'souqlab:pending-plan'

export type PlanId = 'free' | 'member' | 'standard' | 'studio'
export type Interval = 'month' | 'year'
export type Plan = {
  id: PlanId; name: string; month_cents: number; year_cents: number
  processing_per_month: number; exports_per_month: number | null; export_formats: string[] | null
  download_processed: boolean; storage_gb: number; requires_member_code: boolean
}
export type Pending = { plan: Exclude<PlanId, 'free'>; interval: Interval; member_code?: string }

export async function publicPlans(): Promise<{ plans: Plan[]; payments_open: boolean }> {
  const r = await fetch(`${API}/v1/billing/plans`)
  if (!r.ok) throw new Error('plans')
  return r.json()
}

export const euros = (cents: number) =>
  (cents / 100).toLocaleString('fr-FR', { style: 'currency', currency: 'EUR', minimumFractionDigits: cents % 100 ? 2 : 0 })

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
