'use client'
import { useEffect, useState } from 'react'
import { Button } from '@/components/ui/button'
import { euros } from '@/lib/billing'
import { useI18n } from '@/lib/i18n/client'
import { PLUGIN_IDS, PLUGIN_INFO, publicPlugins, savePendingPlugin, type Catalog, type Product } from '@/lib/plugins'
import Link from 'next/link'
import { PluginArt } from '@/components/plugins/plugin-art'
import { cn } from '@/lib/utils'

/** Home page: the plugins for any DAW, included in Professional and Partner or bought for life. */
export function PluginsSection({ souqsound, signedIn, page = false }: { souqsound: boolean; signedIn: boolean | null; page?: boolean }) {
  const { t, locale } = useI18n()
  const [cat, setCat] = useState<Catalog | null>(null)
  const [note, setNote] = useState<string | null>(null)
  useEffect(() => { publicPlugins().then(setCat).catch(() => setCat(null)) }, [])

  function buy(p: Product) {
    if (signedIn) { window.location.assign(`/downloads?buy=${p}`); return }
    savePendingPlugin(p)
    setNote(t('Create your free account first: the purchase continues on the Plugins page of your studio.'))
    const form = document.getElementById('inscription')
    if (form) form.scrollIntoView({ behavior: 'smooth' })
    else window.location.assign('/#inscription')
  }
  const price = (cents: number, sq: number) => euros(souqsound ? sq : cents, locale)

  return (
    <section id={page ? 'tarifs' : 'plugins'} className={cn('scroll-mt-20', !page && 'border-t border-ink-700')}>
      <div className={cn('mx-auto max-w-[1180px] px-5', page ? 'py-16' : 'py-20')}>
        {page ? (
          <div className="text-center">
            <h2 className="font-serif text-4xl leading-tight md:text-5xl">{t('Buy once, keep for life')}</h2>
            <p className="mx-auto mt-2 max-w-2xl text-fg-muted">{t('Included in Professional and Partner while your subscription is active, or yours for life with a one-time purchase.')}</p>
          </div>
        ) : (
        <div className="text-center">
          <span className="inline-flex rounded-full bg-brand-deep px-3 py-1 text-xs font-semibold text-brand">{t('VST3 · AU · Windows and macOS')}</span>
          <h2 className="mt-4 font-serif text-4xl leading-tight md:text-5xl">{t('The Lab, inside your DAW')}</h2>
          <p className="mx-auto mt-2 max-w-2xl text-fg-muted">{t('Four plugins for Ableton, FL Studio, Logic, Cubase, Studio One, Reaper and more. Included in Professional and Partner while your subscription is active, or yours for life with a one-time purchase.')}</p>
          <Link href="/plugins" className="mt-5 inline-flex rounded-full border border-white/15 px-5 py-2 text-sm font-semibold hover:bg-white/5">{t('Discover the plugins')}</Link>
        </div>
        )}

        <div className="mt-10 grid gap-4 md:grid-cols-2 xl:grid-cols-4">
          {PLUGIN_IDS.map((id) => {
            const info = PLUGIN_INFO[id]
            const p = cat?.plugins.find((x) => x.id === id)
            return (
              <div key={id} className="flex flex-col overflow-hidden rounded-2xl border border-ink-600 bg-ink-800">
                <Link href={`/plugins#${id}`} className="relative block aspect-[4/3] overflow-hidden" tabIndex={-1} aria-hidden="true">
                  <PluginArt id={id} className="transition-transform duration-700 hover:scale-105" />
                </Link>
                <div className="flex flex-1 flex-col p-6">
                <div className="flex items-center justify-between gap-2">
                  <h3 dir="ltr" className="font-display text-lg font-semibold">{info.name.replace('SouqSound ', '')}</h3>
                  <span className={cn('rounded-full px-2 py-0.5 text-xs font-semibold', info.ready ? 'bg-brand-deep text-brand' : 'bg-ink-700 text-fg-muted')}>
                    {info.ready ? t('Beta') : t('Coming soon')}
                  </span>
                </div>
                <p className="mt-2 flex-1 text-sm text-fg-muted">{t(info.blurb)}</p>
                <div className="mt-5 flex items-baseline gap-2">
                  {p && souqsound && <span className="text-sm text-fg-faint line-through">{euros(p.price_cents, locale)}</span>}
                  <span className="font-display text-2xl font-semibold">{p ? price(p.price_cents, p.souqsound_price_cents) : '…'}</span>
                  <span className="text-xs text-fg-muted">{t('for life')}</span>
                </div>
                <Button variant="outline" className="mt-4 rounded-full" disabled={!p?.released} onClick={() => buy(id)}>
                  {!p || p.released ? t('Buy for life') : t('In the bundle at launch')}
                </Button>
                </div>
              </div>
            )
          })}
        </div>

        <div className="mt-6 grid gap-6 rounded-2xl border border-brand/70 bg-[linear-gradient(180deg,#0F3A2A,#0C2A1F)] p-6 md:grid-cols-[1fr_auto] md:items-center md:p-8">
          <div>
            <h3 className="font-display text-2xl font-semibold">{t('The complete bundle, for life')}</h3>
            <p className="mt-1 text-sm text-fg-muted">{t('The four plugins and their updates, on up to {n} computers. One payment, no subscription.', { n: cat?.max_activations ?? 3 })}</p>
            <ul className="mt-3 flex flex-wrap gap-x-5 gap-y-1 text-sm">
              <li className="text-brand">{t('Included in Professional and Partner')}</li>
              <li className="text-fg-muted">{t('Master SE included in Artist')}</li>
            </ul>
          </div>
          <div className="flex flex-col items-start gap-2 md:items-end">
            <div className="flex items-baseline gap-2">
              {cat && <span className="text-lg text-fg-faint line-through">{euros(cat.bundle.separately_cents, locale)}</span>}
              <span className="font-display text-4xl font-semibold">{cat ? price(cat.bundle.price_cents, cat.bundle.souqsound_price_cents) : '…'}</span>
            </div>
            <Button className="rounded-full" disabled={!cat} onClick={() => buy('bundle')}>{t('Buy the bundle for life')}</Button>
          </div>
        </div>
        {note && <p role="status" className="mt-4 text-center text-sm text-brand">{note}</p>}
        <p className="mt-4 text-center text-xs text-fg-faint">{t('Subscribers keep the plugins while their Professional or Partner subscription is active. A lifetime purchase is yours to keep.')}</p>
      </div>
    </section>
  )
}
