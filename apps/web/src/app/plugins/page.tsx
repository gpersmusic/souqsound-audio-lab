'use client'
import Link from 'next/link'
import { Check } from 'lucide-react'
import { useEffect, useState } from 'react'
import { PluginsSection } from '@/components/home/plugins-section'
import { LanguageSwitcher } from '@/components/language-switcher'
import { Logo, LogoMark } from '@/components/logo'
import { PluginArt, PLUGIN_THEME } from '@/components/plugins/plugin-art'
import { PluginCarousel } from '@/components/plugins/plugin-carousel'
import { euros } from '@/lib/billing'
import { useI18n } from '@/lib/i18n/client'
import { tk } from '@/lib/i18n/translate'
import { CATEGORY_LABEL, PLUGIN_IDS, PLUGIN_INFO, publicPlugins, type Catalog, type PluginCategory, type PluginId } from '@/lib/plugins'
import { createClient } from '@/lib/supabase/client'
import { cn } from '@/lib/utils'

const DAWS = ['Ableton Live', 'FL Studio', 'Logic Pro', 'Cubase', 'Studio One', 'Reaper', 'Bitwig', 'Reason', 'GarageBand']

const FAQ = [
  [tk('Which DAWs do the plugins work in?'), tk('Every DAW that opens VST3 plugins on Windows or macOS, and those that open Audio Unit plugins on macOS (Logic Pro, GarageBand). Each plugin also opens on its own, without a DAW.')],
  [tk('What happens to the plugins if I stop my subscription?'), tk('With Professional or Partner, the plugins work while your subscription is active. A lifetime purchase from this page is yours to keep, with its updates.')],
  [tk('On how many computers can I install them?'), tk('Up to {n} computers per licence, Windows and Mac mixed.')],
  [tk('Do the plugins need an internet connection?'), tk('No. Everything is computed in the plugin, on your computer.')],
  [tk('Are the Vocal Styles copies of real artists?'), tk('No. Each style is our own take on a sound heard in a genre, with a descriptive name. No artist name or voice is used.')],
] as const

export default function PluginsPage() {
  const { t, locale } = useI18n()
  const [signedIn, setSignedIn] = useState<boolean | null>(null)
  const [souqsound, setSouqsound] = useState(false)
  const [cat, setCat] = useState<Catalog | null>(null)
  const [filter, setFilter] = useState<PluginCategory | 'all'>('all')
  const [bar, setBar] = useState(false)

  useEffect(() => {
    createClient().auth.getSession().then(({ data }) => setSignedIn(!!data.session))
    publicPlugins().then(setCat).catch(() => setCat(null))
    const onScroll = () => setBar(window.scrollY > 640)
    onScroll()
    window.addEventListener('scroll', onScroll, { passive: true })
    return () => window.removeEventListener('scroll', onScroll)
  }, [])

  const open = (id: PluginId) => { setFilter('all'); requestAnimationFrame(() => document.getElementById(id)?.scrollIntoView({ behavior: 'smooth' })) }
  const shown = PLUGIN_IDS.filter((id) => filter === 'all' || PLUGIN_INFO[id].category === filter)
  const priceOf = (id: PluginId) => {
    const p = cat?.plugins.find((x) => x.id === id)
    return p ? euros(souqsound ? p.souqsound_price_cents : p.price_cents, locale) : '…'
  }

  return (
    <div className="min-h-screen pb-24">
      <div className="relative overflow-hidden">
        <div aria-hidden="true" className="pointer-events-none absolute inset-x-0 top-0 h-[900px]
          bg-[radial-gradient(ellipse_55%_50%_at_50%_38%,rgba(15,122,82,0.5),rgba(7,16,12,0)_70%),repeating-radial-gradient(circle_at_50%_38%,rgba(189,242,216,0.05)_0,rgba(189,242,216,0.05)_1px,transparent_1px,transparent_84px)]
          [mask-image:radial-gradient(ellipse_70%_60%_at_50%_38%,#000_40%,transparent_80%)]" />

        <header className="sticky top-0 z-40">
          <div className="mx-3 mt-3 flex max-w-[1180px] items-center justify-between gap-4 rounded-full border border-white/10 bg-ink/60 py-2 pe-2 ps-3 backdrop-blur-md sm:mx-5 sm:py-2.5 sm:pe-3 sm:ps-5 lg:mx-auto">
            <Link href="/" aria-label={t('Souqsound Audio Lab, home')} className="flex items-center gap-2 whitespace-nowrap font-display text-base font-bold sm:text-lg">
              <LogoMark size={26} />
              <span dir="ltr" className="flex gap-1.5"><span className="hidden min-[420px]:inline">souqsound</span><span className="text-brand">audio lab</span></span>
            </Link>
            <nav aria-label={t('Plugins')} className="flex items-center gap-1 text-sm sm:gap-5">
              <Link href="/" className="hidden text-fg-muted hover:text-fg md:inline">{t('Home')}</Link>
              <a href="#catalogue" className="hidden text-fg-muted hover:text-fg sm:inline">{t('Plugins')}</a>
              <a href="#tarifs" className="hidden text-fg-muted hover:text-fg sm:inline">{t('Prices')}</a>
              <a href="#questions" className="hidden text-fg-muted hover:text-fg lg:inline">{t('Questions')}</a>
              <LanguageSwitcher compact />
              <Link href={signedIn ? '/downloads' : '/login'} className="whitespace-nowrap rounded-full bg-fg px-4 py-2 font-semibold text-ink hover:bg-white">
                {signedIn ? t('My downloads') : t('Sign in')}
              </Link>
            </nav>
          </div>
        </header>

        <section className="relative mx-auto max-w-[1180px] px-5 pb-16 pt-16 text-center md:pt-20">
          <span className="inline-flex rounded-full bg-brand-deep px-3 py-1 text-xs font-semibold text-brand">{t('VST3 · AU · Windows and macOS')}</span>
          <h1 className="mx-auto mt-5 max-w-3xl font-serif text-5xl leading-[1.05] md:text-7xl">{t('The Lab, inside your DAW')}</h1>
          <p className="mx-auto mt-4 max-w-2xl text-lg text-fg-muted">{t('Four plugins built on the same measurements as the Lab: master, diagnose your mix, correct your room and shape your vocals without leaving your session.')}</p>
          <div className="mt-12">
            <PluginCarousel onOpen={open} />
          </div>
        </section>
      </div>

      <section id="catalogue" className="mx-auto max-w-[1180px] scroll-mt-24 px-5 py-10">
        <div className="flex flex-wrap items-end justify-between gap-4">
          <h2 className="font-display text-2xl font-semibold">{t('Choose by use')}</h2>
          <div className="flex flex-wrap gap-2" role="group" aria-label={t('Choose by use')}>
            {(['all', 'mastering', 'mix', 'monitoring', 'vocal', 'instrument'] as const).map((c) => (
              <button key={c} type="button" onClick={() => setFilter(c)} aria-pressed={filter === c}
                className={cn('rounded-full border px-4 py-1.5 text-sm transition-colors',
                  filter === c ? 'border-brand bg-brand text-ink font-semibold' : 'border-white/15 text-fg-muted hover:bg-white/5 hover:text-fg')}>
                {c === 'all' ? t('All') : t(CATEGORY_LABEL[c])}
              </button>
            ))}
          </div>
        </div>

        <div className="mt-6 grid grid-cols-2 gap-4 md:grid-cols-5">
          {PLUGIN_IDS.map((id) => {
            const info = PLUGIN_INFO[id]
            const dim = filter !== 'all' && info.category !== filter
            return (
              <a key={id} href={`#${id}`} className={cn('group overflow-hidden rounded-2xl border border-white/10 bg-ink-800 transition-opacity', dim && 'opacity-30')}>
                <div className="relative aspect-square overflow-hidden"><PluginArt id={id} className="transition-transform duration-700 group-hover:scale-105" /></div>
                <div className="p-4 text-center">
                  <div className="font-semibold" dir="ltr">{info.short}</div>
                  <div className="text-xs text-fg-muted">{t(info.tagline)}</div>
                </div>
              </a>
            )
          })}
        </div>
      </section>

      <div className="mx-auto flex max-w-[1180px] flex-col gap-6 px-5 py-10">
        {shown.map((id, i) => {
          const info = PLUGIN_INFO[id]
          const th = PLUGIN_THEME[id]
          return (
            <article key={id} id={id} className="scroll-mt-24 overflow-hidden rounded-[28px] border border-white/10 bg-ink-800"
              style={{ backgroundImage: `radial-gradient(ellipse 60% 80% at ${i % 2 ? '85%' : '15%'} 50%, ${th.glow}22, transparent 70%)` }}>
              <div className={cn('grid items-center gap-8 p-6 md:grid-cols-[minmax(0,5fr)_minmax(0,7fr)] md:p-10', i % 2 && 'md:[&>*:first-child]:order-2')}>
                <div className="relative mx-auto aspect-[3/4] w-full max-w-[340px] overflow-hidden rounded-3xl border border-white/15 shadow-2xl shadow-black/50">
                  <PluginArt id={id} title={info.name} />
                </div>
                <div>
                  <div className="text-xs font-semibold uppercase tracking-[0.18em]" style={{ color: th.accent }}>{t(info.tagline)}</div>
                  <h2 className="mt-2 font-display text-3xl font-semibold md:text-4xl" dir="ltr">{info.name}</h2>
                  <p className="mt-3 text-fg-muted">{t(info.blurb)}</p>
                  <ul className="mt-5 grid gap-2 sm:grid-cols-2">
                    {info.features.map((f) => (
                      <li key={f} className="flex gap-2 text-sm"><Check size={18} className="mt-0.5 shrink-0" style={{ color: th.accent }} aria-hidden="true" />{t(f)}</li>
                    ))}
                  </ul>
                  <div className="mt-6 flex flex-wrap items-center gap-3">
                    <a href="#tarifs" className="rounded-full bg-fg px-5 py-2.5 text-sm font-semibold text-ink hover:bg-white">{t('{price} for life', { price: priceOf(id) })}</a>
                    <span className="text-sm text-fg-muted">{t('or included in Professional and Partner')}</span>
                  </div>
                </div>
              </div>
            </article>
          )
        })}
      </div>

      <section className="border-y border-ink-700 bg-ink-800/50">
        <div className="mx-auto max-w-[1180px] px-5 py-10 text-center">
          <p className="text-sm text-fg-muted">{t('Works in every DAW that opens VST3 or AU plugins')}</p>
          <ul className="mt-4 flex flex-wrap justify-center gap-x-8 gap-y-3 font-display text-lg text-fg/80" dir="ltr">
            {DAWS.map((d) => <li key={d}>{d}</li>)}
          </ul>
        </div>
      </section>

      <div className="mx-auto mt-12 flex max-w-[1180px] justify-center px-5">
        <label className="flex cursor-pointer items-center gap-3 rounded-full border border-white/15 px-4 py-2 text-sm">
          <input type="checkbox" checked={souqsound} onChange={(e) => setSouqsound(e.target.checked)} className="h-4 w-4 accent-[#3DDC97]" />
          {t('I am a Souqsound client (−{pct}%)', { pct: cat?.souqsound_discount_pct ?? 20 })}
        </label>
      </div>
      <PluginsSection souqsound={souqsound} signedIn={signedIn} page />

      <section id="questions" className="mx-auto max-w-[860px] scroll-mt-24 px-5 py-16">
        <h2 className="text-center font-serif text-4xl">{t('Questions')}</h2>
        <div className="mt-8 divide-y divide-ink-600 border-y border-ink-600">
          {FAQ.map(([q, a]) => (
            <details key={q} className="group py-1">
              <summary className="flex cursor-pointer list-none items-center justify-between gap-4 rounded py-4 font-medium focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand [&::-webkit-details-marker]:hidden">
                {t(q)}
                <span aria-hidden="true" className="text-xl leading-none text-brand transition-transform group-open:rotate-45">+</span>
              </summary>
              <p className="pb-5 pe-8 leading-relaxed text-fg-muted">{t(a, { n: cat?.max_activations ?? 3 })}</p>
            </details>
          ))}
        </div>
      </section>

      <footer className="border-t border-ink-700">
        <div className="mx-auto flex max-w-[1180px] flex-wrap items-center justify-between gap-3 px-5 py-8 text-sm text-fg-faint">
          <Logo className="text-fg-muted" size={20} />
          <span>souqsoundlab.com</span>
        </div>
      </footer>

      {/* the bundle, always one click away once the hero is scrolled past */}
      <div className={cn('fixed inset-x-0 bottom-0 z-30 border-t border-white/10 bg-ink-800/90 backdrop-blur-md transition-transform duration-300', bar ? 'translate-y-0' : 'translate-y-full')}>
        <div className="mx-auto flex max-w-[1180px] items-center gap-4 px-5 py-3">
          <div className="flex -space-x-3 rtl:space-x-reverse" aria-hidden="true">
            {PLUGIN_IDS.map((id) => (
              <div key={id} className="h-10 w-10 overflow-hidden rounded-xl border-2 border-ink-800"><PluginArt id={id} /></div>
            ))}
          </div>
          <div className="min-w-0 flex-1">
            <div className="truncate font-semibold">{t('The complete bundle, for life')}</div>
            <div className="truncate text-xs text-fg-muted">{t('4 plugins · VST3 and AU · Windows and macOS')}</div>
          </div>
          {cat && <span className="hidden font-display text-xl font-semibold sm:inline">{euros(souqsound ? cat.bundle.souqsound_price_cents : cat.bundle.price_cents, locale)}</span>}
          <a href="#tarifs" className="whitespace-nowrap rounded-full bg-brand px-4 py-2 text-sm font-semibold text-ink hover:bg-brand-soft">{t('See prices')}</a>
        </div>
      </div>
    </div>
  )
}
