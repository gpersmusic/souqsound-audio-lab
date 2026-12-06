'use client'
import { useRouter } from 'next/navigation'
import { createContext, useCallback, useContext, useEffect, useMemo, useState } from 'react'
import { dirOf, INTL, LOCALE_COOKIE, type Locale } from './config'
import { makeT, type T } from './translate'

type Ctx = {
  locale: Locale
  t: T
  setLocale: (l: Locale) => void
  /** Date and time in the reader's language. */
  dateTime: (iso: string) => string
  date: (iso: string) => string
}

const I18n = createContext<Ctx | null>(null)

export function I18nProvider({ locale: initial, children }: { locale: Locale; children: React.ReactNode }) {
  const router = useRouter()
  const [locale, setState] = useState(initial)
  useEffect(() => setState(initial), [initial])

  const setLocale = useCallback((l: Locale) => {
    document.cookie = `${LOCALE_COOKIE}=${l}; path=/; max-age=31536000; samesite=lax`
    document.documentElement.lang = l
    document.documentElement.dir = dirOf(l)
    setState(l)
    router.refresh() // server components render again in the new language
  }, [router])

  const value = useMemo<Ctx>(() => ({
    locale,
    t: makeT(locale),
    setLocale,
    dateTime: (iso) => new Date(iso).toLocaleString(INTL[locale], { dateStyle: 'medium', timeStyle: 'short' }),
    date: (iso) => new Date(iso).toLocaleDateString(INTL[locale], { dateStyle: 'long' }),
  }), [locale, setLocale])
  return <I18n.Provider value={value}>{children}</I18n.Provider>
}

export function useI18n(): Ctx {
  const c = useContext(I18n)
  if (!c) throw new Error('useI18n outside I18nProvider')
  return c
}

export const useT = () => useI18n().t
