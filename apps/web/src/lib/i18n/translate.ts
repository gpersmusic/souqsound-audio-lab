import { ar } from './ar'
import type { Locale } from './config'
import { fr } from './fr'

export type Vars = Record<string, string | number>
export type T = (key: string, vars?: Vars) => string

/**
 * Keys are the English text itself, so English needs no dictionary and a missing
 * translation still shows readable English. `{name}` placeholders are filled from vars.
 */
const DICTS: Record<Locale, Record<string, string> | null> = { en: null, fr, ar }

export function translate(locale: Locale, key: string, vars?: Vars): string {
  const s = DICTS[locale]?.[key] ?? key
  return vars ? s.replace(/\{(\w+)\}/g, (m, k) => (k in vars ? String(vars[k]) : m)) : s
}

export const makeT = (locale: Locale): T => (key, vars) => translate(locale, key, vars)

/** Marks a constant as a translation key, for the coverage check (scripts/i18n-check.mjs). Returns it unchanged. */
export const tk = (key: string) => key
