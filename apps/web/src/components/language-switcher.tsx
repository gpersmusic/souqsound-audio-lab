'use client'
import { Check, Globe } from 'lucide-react'
import { useEffect, useId, useRef, useState } from 'react'
import { useI18n } from '@/lib/i18n/client'
import { LOCALES, LOCALE_NAMES, LOCALE_SHORT } from '@/lib/i18n/config'
import { cn } from '@/lib/utils'

/** Language menu: a globe and the current code, opening the three languages named in themselves. */
/** compact: on small screens only the globe shows (the menu still names every language). */
export function LanguageSwitcher({ className, align = 'end', compact = false }: { className?: string; align?: 'start' | 'end'; compact?: boolean }) {
  const { locale, setLocale, t } = useI18n()
  const [open, setOpen] = useState(false)
  const box = useRef<HTMLDivElement>(null)
  const menuId = useId()

  useEffect(() => {
    if (!open) return
    const close = (e: MouseEvent | KeyboardEvent) => {
      if (e instanceof KeyboardEvent ? e.key === 'Escape' : !box.current?.contains(e.target as Node)) setOpen(false)
    }
    document.addEventListener('mousedown', close)
    document.addEventListener('keydown', close)
    return () => { document.removeEventListener('mousedown', close); document.removeEventListener('keydown', close) }
  }, [open])

  return (
    <div ref={box} className={cn('relative', className)}>
      <button type="button" aria-haspopup="true" aria-expanded={open} aria-controls={menuId}
        aria-label={`${t('Language')}: ${LOCALE_NAMES[locale]}`} onClick={() => setOpen((o) => !o)}
        className="inline-flex min-h-[34px] items-center gap-1.5 rounded-full border border-white/15 px-2.5 text-sm text-fg-muted hover:bg-white/5 hover:text-fg focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand">
        <Globe size={15} aria-hidden="true" />
        <span className={cn('font-semibold', compact && 'hidden sm:inline')}>{LOCALE_SHORT[locale]}</span>
      </button>
      {open && (
        <ul id={menuId} className={cn('absolute top-full z-30 mt-2 min-w-[150px] overflow-hidden rounded-xl border border-ink-500 bg-ink-800 py-1 shadow-[0_20px_50px_-20px_rgba(0,0,0,0.8)]',
          align === 'end' ? 'end-0' : 'start-0')}>
          {LOCALES.map((l) => (
            <li key={l}>
              <button type="button" lang={l} dir={l === 'ar' ? 'rtl' : 'ltr'} aria-current={l === locale}
                onClick={() => { setOpen(false); if (l !== locale) setLocale(l) }}
                className={cn('flex w-full items-center justify-between gap-3 px-4 py-2 text-start text-sm hover:bg-ink-700',
                  l === locale ? 'text-brand' : 'text-fg')}>
                {LOCALE_NAMES[l]}
                {l === locale && <Check size={14} aria-hidden="true" />}
              </button>
            </li>
          ))}
        </ul>
      )}
    </div>
  )
}
