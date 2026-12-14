'use client'
import Link from 'next/link'
import { useEffect, useId, useState } from 'react'
import { Button } from '@/components/ui/button'
import { MasterSplit } from '@/components/home/master-split'
import { RollingLine } from '@/components/home/rolling-line'
import { AnalysisReport } from '@/components/home/analysis-report'
import { BeforeAfter } from '@/components/home/before-after'
import { PluginsSection } from '@/components/home/plugins-section'
import { StudioSection } from '@/components/home/studio-section'
import { Logo, LogoMark } from '@/components/logo'
import { Input } from '@/components/ui/input'
import { ApiError } from '@/lib/api'
import { checkoutError, type CreditPack, euros, PLAN_NAME, planPrice, publicPlans, readPending, savePending, startCheckout, type Interval, type Pending, type Plan } from '@/lib/billing'
import { createClient } from '@/lib/supabase/client'
import { LanguageSwitcher } from '@/components/language-switcher'
import { useI18n } from '@/lib/i18n/client'
import { tk, type T } from '@/lib/i18n/translate'
import { cn } from '@/lib/utils'

const STEPS = [
  [tk('Upload your mix'), tk('WAV, AIFF, FLAC or MP3, up to 30 minutes. Your original file is kept exactly as it is.')],
  [tk('Read the diagnosis'), tk('Loudness (LUFS), true peak, dynamics, spectrum, stereo. Mix Doctor spots boomy bass, muddy mids, harsh sibilance and resonances.')],
  [tk('Correct it'), tk('Each problem becomes a setting (EQ, compressor, de-esser, mono bass) that you adjust and compare A/B before a new file is created.')],
  [tk('Master it'), tk('Pick one of 12 genre profiles and your loudness target. The Lab reaches it within 0.1 LU without going over your true-peak ceiling.')],
  [tk('Export it'), tk('WAV 24 or 16-bit, FLAC, MP3 320. Every export is reopened and measured again before you download it.')],
]

const FAQ = [
  [tk('Is my original file changed?'), tk('Never. Every correction, master or export is a new file. The original stays available exactly as you uploaded it.')],
  [tk('How do Souqsound clients get 20% off?'), tk('Souqsound distribution clients pay 20% less on Artist, Professional and Partner, monthly or yearly. Your client code (SQS-XXXX-XXXX) is in your souqsound.com account, under AI Mastering, with a Copy button. Tick “I am a Souqsound client” and paste it when you choose your plan. The code works while your Souqsound subscription is active or in its trial.')],
  [tk('Which plan should I choose?'), tk('Artist masters as many tracks, EPs and albums as you like. Professional adds corrections after mastering and every lossless format. Partner adds the priority queue and is meant for studios and labels.')],
  [tk('Can I cancel whenever I want?'), tk('Yes. On the monthly plan you stop whenever you like from your settings and keep access until the end of the paid month. The yearly plan costs up to 40% less than twelve months.')],
  [tk('Are the numbers reliable?'), tk('Loudness and true peak follow the ITU-R BS.1770 and EBU R128 standards. Every master is measured again after processing, and an export that does not match its source is not offered.')],
  [tk('What can I do for free?'), tk('Analyse your mixes and use Mix Doctor and the Reference Studio without limits. The Discovery plan includes one mix, master or correction, which you download as MP3.')],
]

/** Names shown as they are in every language. */
const PLATFORMS = ['Spotify', 'Apple Music', 'YouTube', 'Anghami', 'Deezer']

/** The mastering profiles, as named in the Mastering Studio. */
const PROFILES = [
  tk('Pop'), tk('Arabic pop / Raï / Chaabi'), tk('Trap'), tk('Modern rap'), tk('Drill'), tk('Hip-hop / Boom bap'),
  tk('R&B'), tk('Electronic / Club'), tk('Rock'), tk('Acoustic / Jazz / Classical'), tk('Streaming, balanced'), tk('Loud master'),
]

const BLURB: Record<string, string> = {
  free: tk('One mix, to try the Lab'),
  artist: tk('To master all your releases'),
  professional: tk('To shape your sound down to the detail'),
  partner: tk('For studios and labels'),
}

/** What each card lists: paid plans name the plan below them first, like a ladder. */
function perks(p: Plan, t: T): { lead?: string; items: string[] } {
  if (p.id === 'free') return { items: [
    t('1 mix: one master or one correction'), t('Download as MP3 320 only'),
    t('Unlimited analysis, Mix Doctor and Reference Studio'),
  ] }
  if (p.id === 'artist') return { items: [
    t('Unlimited masters'), t('Unlimited projects: singles, EPs and albums'),
    t('Unlimited downloads in WAV 16-bit and MP3 320'), t('Master SE plugin for your DAW'), t('{n} GB of storage', { n: p.storage_gb }),
  ] }
  if (p.id === 'professional') return { lead: t('Everything in {plan}, plus:', { plan: t('Artist') }), items: [
    t('Corrections after mastering (Mix Doctor applied)'), t('Every format: WAV 24-bit and 32-bit float, FLAC'),
    t('Your own mastering profiles'), t('The 4 plugins for your DAW (VST3, AU)'), t('{n} GB of storage', { n: p.storage_gb }),
  ] }
  return { lead: t('Everything in {plan}, plus:', { plan: t('Professional') }), items: [
    t('Priority processing queue'), t('Several users and white label, on request'),
    t('{n} GB of storage', { n: p.storage_gb }),
  ] }
}

/** The comparison table under the cards. */
function compareRows(t: T): [string, (p: Plan) => string | boolean][] {
  return [
    [t('Analysis, Mix Doctor, Reference Studio'), () => t('Unlimited')],
    [t('Masters and corrections'), (p) => p.processing === null ? t('Unlimited') : p.scope === 'total' ? t('{n} in total', { n: p.processing }) : t('{n} a month', { n: p.processing })],
    [t('Corrections after mastering'), (p) => p.corrections && p.id !== 'free'],
    [t('Download masters (WAV)'), (p) => p.download_processed],
    [t('Export formats'), (p) => p.export_formats === null ? t('All (WAV, FLAC, MP3)') : p.export_formats.includes('wav16') ? t('WAV 16-bit, MP3') : t('MP3 only')],
    [t('Storage'), (p) => t('{n} GB', { n: p.storage_gb })],
    [t('Priority processing queue'), (p) => p.priority],
    [t('Several users and white label'), (p) => (p.id === 'partner' ? t('On request') : false)],
    [t('Plugins for your DAW (VST3, AU)'), (p) => (p.id === 'artist' ? t('Master SE') : p.id === 'professional' || p.id === 'partner' ? t('Complete bundle') : false)],
  ]
}

export default function Home() {
  const { t, locale } = useI18n()
  const [plans, setPlans] = useState<Plan[] | null>(null)
  const [open, setOpen] = useState(false)
  const [interval, setInterval_] = useState<Interval>('year')
  const [choice, setChoice] = useState<Plan['id']>('professional')
  const [souqsound, setSouqsound] = useState(false)
  const [discount, setDiscount] = useState(20)
  const [packs, setPacks] = useState<CreditPack[]>([])
  const [signedIn, setSignedIn] = useState<boolean | null>(null)
  const [email, setEmail] = useState('')
  const [password, setPassword] = useState('')
  const [code, setCode] = useState('')
  const [busy, setBusy] = useState(false)
  const [msg, setMsg] = useState<{ kind: 'error' | 'info'; text: string } | null>(null)
  const ids = { email: useId(), password: useId(), code: useId() }

  useEffect(() => {
    publicPlans().then((r) => {
      setPlans(r.plans)
      setPacks(r.credit_packs ?? [])
      setOpen(r.payments_open)
      setDiscount(r.souqsound_discount_pct ?? 20)
      if (!r.payments_open) setChoice('free')  // paid plans cannot be chosen until payments open
    }).catch(() => setPlans([]))
    createClient().auth.getSession().then(({ data }) => setSignedIn(!!data.session))
    if (new URLSearchParams(window.location.search).get('billing') === 'cancelled') {
      setMsg({ kind: 'info', text: t('Payment cancelled: nothing was charged. You can try again whenever you like.') })
    }
  // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])

  // the title's second line, split around the platform name that rolls
  const [titleBefore, titleAfter = ''] = t('A master ready for {platform} comes out.').split('{platform}')
  const plan = plans?.find((p) => p.id === choice)
  const paid = choice !== 'free'

  function pick(id: Plan['id']) {
    // until online payment opens, a paid plan starts as a free account (the form explains it)
    setChoice(open ? id : 'free')
    setMsg(!open && id !== 'free' ? { kind: 'info', text: t('Online payment opens soon. Create your free account now: you will move to a paid plan from your account.') } : null)
    document.getElementById('inscription')?.scrollIntoView({ behavior: 'smooth' })
  }

  async function submit(e: React.FormEvent) {
    e.preventDefault()
    setBusy(true)
    setMsg(null)
    const pending: Pending | null = paid ? { plan: choice as Pending['plan'], interval, member_code: souqsound ? code : undefined } : null
    try {
      const supabase = createClient()
      if (!signedIn) {
        const res = await supabase.auth.signUp({ email, password })
        if (res.error) throw new Error(res.error.message)
        if (!res.data.session) {
          if (pending && open) savePending(pending)
          setMsg({ kind: 'info', text: pending && open
            ? t('Account created. Confirm your e-mail address with the link we sent, then sign in: payment will pick up where you left it.')
            : t('Account created. Confirm your e-mail address with the link we sent, then sign in: your studio is waiting.') })
          return
        }
        // The account now exists: a retry (e.g. after a wrong member code) must not sign up again.
        setSignedIn(true)
      }
      if (pending && open) await startCheckout(pending)
      else window.location.assign('/dashboard')
    } catch (err) {
      setMsg({ kind: 'error', text: err instanceof ApiError || err instanceof Error ? checkoutError(err, t) : t('Something went wrong.') })
    } finally {
      setBusy(false)
    }
  }

  const price = (p: Plan) => planPrice(p, interval, souqsound)
  const perMonth = (p: Plan, withDiscount = souqsound) => {
    const c = planPrice(p, interval, withDiscount)
    return interval === 'month' ? c : Math.round(c / 12)
  }
  const bestSaving = plans?.reduce((m, p) => (p.month_cents ? Math.max(m, Math.round(100 - (100 * p.year_cents) / (12 * p.month_cents))) : m), 0) ?? 0

  return (
    <div className="min-h-screen">
      <div className="relative overflow-hidden">
        {/* the glow: a green light behind the headline, with faint concentric rings like a speaker cone */}
        <div aria-hidden="true" className="pointer-events-none absolute inset-x-0 top-0 h-[980px]
          bg-[radial-gradient(ellipse_60%_55%_at_50%_30%,rgba(15,122,82,0.55),rgba(7,16,12,0)_70%),repeating-radial-gradient(circle_at_50%_30%,rgba(189,242,216,0.06)_0,rgba(189,242,216,0.06)_1px,transparent_1px,transparent_84px)]
          [mask-image:radial-gradient(ellipse_70%_60%_at_50%_30%,#000_40%,transparent_80%)]" />

        <header className="sticky top-0 z-20">
          <div className="mx-auto mt-3 flex max-w-[1180px] items-center justify-between gap-4 mx-3 rounded-full border border-white/10 bg-ink/60 py-2 ps-3 pe-2 backdrop-blur-md sm:mx-5 sm:py-2.5 sm:ps-5 sm:pe-3 lg:mx-auto">
            <Link href="/" aria-label={t('Souqsound Audio Lab, home')} className="flex items-center gap-2 whitespace-nowrap font-display text-base font-bold sm:text-lg">
              <LogoMark size={26} />
              <span dir="ltr" className="flex gap-1.5"><span className="hidden min-[420px]:inline">souqsound</span><span className="text-brand">audio lab</span></span>
            </Link>
            <nav aria-label={t('Home')} className="flex items-center gap-1 text-sm sm:gap-5">
              <a href="#etapes" className="hidden text-fg-muted hover:text-fg md:inline">{t('How it works')}</a>
              <a href="#offres" className="hidden text-fg-muted hover:text-fg sm:inline">{t('Plans')}</a>
              <a href="#daw" className="hidden text-fg-muted hover:text-fg md:inline">DAW</a>
              <Link href="/plugins" className="hidden text-fg-muted hover:text-fg md:inline">{t('Plugins')}</Link>
              <a href="#questions" className="hidden text-fg-muted hover:text-fg lg:inline">{t('Questions')}</a>
              <LanguageSwitcher compact />
              {signedIn
                ? <Link href="/dashboard" className="whitespace-nowrap rounded-full bg-fg px-4 py-2 font-semibold text-ink hover:bg-white">{t('Open the studio')}</Link>
                : (
                  <>
                    <Link href="/login" className="hidden whitespace-nowrap rounded-full border min-[380px]:inline-block border-white/15 px-3 py-1.5 text-fg hover:bg-white/5 sm:px-4">{t('Sign in')}</Link>
                    <a href="#inscription" onClick={() => setChoice('free')} className="whitespace-nowrap rounded-full bg-fg px-3 py-1.5 font-semibold text-ink hover:bg-white sm:px-4">
                      <span className="sm:hidden">{t('Try it')}</span><span className="hidden sm:inline">{t('Try it free')}</span>
                    </a>
                  </>
                )}
            </nav>
          </div>
        </header>

        <section className="relative mx-auto max-w-[1180px] px-5 pb-24 pt-20 text-center md:pt-28">
          <a href="#etapes" className="inline-flex items-center gap-2 rounded-full border border-white/10 bg-white/5 px-3 py-1 text-xs text-fg-muted hover:text-fg">
            <span className="rounded-full bg-brand px-2 py-0.5 font-semibold text-ink">{t('New')}</span>
            {t('Room calibration')}
          </a>
          <h1 className="mx-auto mt-7 max-w-5xl font-serif text-[2.6rem] leading-[0.98] tracking-[-0.02em] text-fg min-[400px]:text-[3.1rem] md:text-[5.6rem]">
            <span className="sr-only">{t('Your mix goes in.')} {t('A master ready for streaming comes out.')}</span>
            <span aria-hidden="true">{t('Your mix goes in.')}<br />{titleBefore}</span><br />
            <RollingLine items={[t('streaming'), ...PLATFORMS].map((p) => (
              <><bdi className="rolling-word text-brand">{p}</bdi>{titleAfter}</>
            ))} className="max-[400px]:text-[0.86em]" />
          </h1>
          <p className="mx-auto mt-6 max-w-xl text-lg leading-relaxed text-fg-muted">
            {t('Analysis, corrections and mastering in your browser. Every measurement is real, every process is checked, and your original file is never touched.')}
          </p>
          <div className="mt-8 flex flex-wrap justify-center gap-3">
            <a href="#inscription" onClick={() => setChoice('free')}
              className="rounded-full bg-fg px-6 py-3 font-semibold text-ink hover:bg-white">{t('Try it free')}</a>
            <a href="#offres" className="rounded-full border border-white/15 bg-white/5 px-6 py-3 hover:bg-white/10">{t('See the plans')}</a>
          </div>

          <div className="relative mx-auto mt-16 max-w-[1080px] rounded-[22px] bg-[linear-gradient(135deg,#1FA971_0%,#0C3B2A_45%,#16825A_100%)] p-[1px] text-start shadow-[0_40px_120px_-30px_rgba(31,169,113,0.55)]">
            <div className="overflow-hidden rounded-[21px] bg-ink-800">
              <div className="flex items-center gap-3 border-b border-ink-600 px-4 py-3">
                <span aria-hidden="true" className="flex gap-1.5"><i className="h-3 w-3 rounded-full bg-[#FF5F57]" /><i className="h-3 w-3 rounded-full bg-[#FEBC2E]" /><i className="h-3 w-3 rounded-full bg-[#28C840]" /></span>
                <span className="text-sm font-medium">Mastering Studio</span>
                <span className="ms-auto hidden rounded-full border border-brand/40 bg-brand-deep px-2.5 py-0.5 text-xs text-brand sm:inline">{t('Pop profile, target {lufs} LUFS', { lufs: '\u2066-11\u2069' })}</span>
              </div>
              <div className="p-4 md:p-6"><MasterSplit auto /></div>
            </div>
          </div>
          <ul className="mx-auto mt-10 grid max-w-[1080px] gap-x-8 gap-y-2 text-start text-sm text-fg-muted sm:grid-cols-3">
            <li><span className="font-semibold text-fg">{t('Your loudness target.')}</span> {t('Reached within 0.1 LU.')}</li>
            <li><span className="font-semibold text-fg">{t('True peak held.')}</span> {t('Measured again on the final file.')}</li>
            <li><span className="font-semibold text-fg">{t('Original untouched.')}</span> {t('Every process creates a new file.')}</li>
          </ul>
        </section>

        <div className="marquee-band relative flex flex-col gap-3 border-y border-ink-700 py-4 sm:flex-row sm:items-center sm:gap-6">
          <span className="label shrink-0 px-5 md:ps-10">{t('12 genre profiles')}</span>
          <ul className="sr-only">{PROFILES.map((p) => <li key={p}>{t(p)}</li>)}</ul>
          <div aria-hidden="true" className="w-full min-w-0 flex-1 overflow-hidden [mask-image:linear-gradient(90deg,transparent,#000_8%,#000_92%,transparent)]">
            <div className="marquee flex w-max font-display text-[15px] text-fg-muted">
              {[0, 1].map((copy) => (
                <span key={copy} data-copy={copy} className="flex shrink-0">
                  {PROFILES.map((p) => (
                    <span key={p} className="flex items-center gap-8 whitespace-nowrap pe-8">{t(p)}<i className="h-1 w-1 rounded-full bg-brand" /></span>
                  ))}
                </span>
              ))}
            </div>
          </div>
        </div>
      </div>

      <section id="analyse" className="mx-auto max-w-[1180px] scroll-mt-20 px-5 pb-4 pt-20">
        <div className="grid items-end gap-4 md:grid-cols-2">
          <h2 className="font-serif text-4xl leading-tight md:text-5xl">{t('A full report for every mix')}</h2>
          <p className="text-fg-muted md:text-end">{t('Loudness (LUFS), true peak, dynamics, spectrum, stereo. Mix Doctor spots boomy bass, muddy mids, harsh sibilance and resonances.')}</p>
        </div>
        <div className="mt-8"><AnalysisReport /></div>
      </section>

      <section id="offres" className="mx-auto max-w-[1180px] scroll-mt-20 px-5 py-20">
        <div className="text-center">
          <h2 className="font-serif text-4xl leading-tight md:text-5xl">{t('A plan for every release')}</h2>
          <p className="mt-2 text-fg-muted">{t('Start with one free mix, then pick the plan that fits your releases. Prices include VAT.')}</p>
        </div>
        <div className="mt-8 flex flex-wrap items-center justify-center gap-4">
          <div role="radiogroup" aria-label={t('Billing')} className="flex rounded-full border border-ink-500 p-1 text-sm">
            {(['month', 'year'] as const).map((i) => (
              <button key={i} role="radio" aria-checked={interval === i} onClick={() => setInterval_(i)}
                className={cn('rounded-full px-4 py-2 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand',
                  interval === i ? 'bg-fg font-semibold text-ink' : 'text-fg-muted hover:text-fg')}>
                {i === 'month' ? t('Monthly') : t('Yearly')}
                {i === 'year' && bestSaving > 0 && <span className={cn('ms-2 rounded-full px-2 py-0.5 text-xs font-semibold', interval === i ? 'bg-brand text-ink' : 'bg-brand-deep text-brand')}>{t('up to -{pct}%', { pct: bestSaving })}</span>}
              </button>
            ))}
          </div>
          <label className="flex cursor-pointer items-center gap-2.5 rounded-full border border-ink-500 px-4 py-2 text-sm">
            <input type="checkbox" checked={souqsound} onChange={(e) => setSouqsound(e.target.checked)} className="h-4 w-4 accent-[#3DDC97]" />
            {t('I am a Souqsound client')}
            <span dir="ltr" className="rounded-full bg-brand-deep px-2 py-0.5 text-xs font-semibold text-brand">-{discount}%</span>
          </label>
        </div>
        {!plans ? <p className="mt-8 text-center text-fg-muted">{t('Loading plans…')}</p> : plans.length === 0 ? (
          <p className="mt-8 text-center text-fg-muted">{t('The plans are not loading right now. Reload the page in a moment.')}</p>
        ) : (
          <>
          <div className="mt-10 grid gap-4 md:grid-cols-2 xl:grid-cols-4">
            {plans.map((p) => {
              const free = p.month_cents === 0
              const featured = p.featured
              const { lead, items } = perks(p, t)
              return (
                <div key={p.id} className={cn('relative flex flex-col rounded-2xl border p-6',
                  featured ? 'border-brand/70 bg-[linear-gradient(180deg,#0F3A2A,#0C2A1F)] shadow-[0_30px_80px_-40px_rgba(61,220,151,0.6)]' : 'border-ink-600 bg-ink-800')}>
                  {featured && (
                    <span className="absolute -top-3 start-6 rounded-full bg-brand px-3 py-0.5 text-xs font-semibold text-ink">{t('Recommended')}</span>
                  )}
                  <h3 className="font-display text-xl font-semibold">{t(PLAN_NAME[p.id] ?? p.name)}</h3>
                  <p className="mt-1 min-h-[2.5rem] text-sm text-fg-muted">{t(BLURB[p.id])}</p>
                  <div className="mt-5 flex flex-wrap items-baseline gap-x-2 gap-y-1">
                    {!free && souqsound && <span className="text-lg text-fg-faint line-through">{euros(perMonth(p, false), locale)}</span>}
                    <span className="font-display text-4xl font-semibold tracking-[-0.02em]">{euros(free ? 0 : perMonth(p), locale)}</span>
                    <span className="text-sm text-fg-muted">{free ? t('forever') : t('per month')}</span>
                  </div>
                  <p className="mt-1 min-h-5 text-xs text-fg-faint">
                    {free ? t('No card needed') : interval === 'year' ? t('billed {price} a year', { price: euros(price(p), locale) }) : t('No commitment')}
                    {!free && souqsound && <span className="text-brand"> · {t('Souqsound client price')}</span>}
                  </p>
                  {lead && <p className="mt-5 text-sm font-semibold">{lead}</p>}
                  <ul className={cn('flex flex-1 flex-col gap-2.5 text-sm', lead ? 'mt-2.5' : 'mt-5')}>
                    {items.map((x) => (
                      <li key={x} className="flex gap-2.5">
                        <svg className="mt-0.5 shrink-0 text-brand" width="16" height="16" viewBox="0 0 16 16" aria-hidden="true"><path d="m3.5 8.5 3 3 6-7" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round" /></svg>
                        {x}
                      </li>
                    ))}
                  </ul>
                  {p.trial_days > 0 && (
                    <p className="mt-6 text-center text-xs text-brand">{t('{n} days free for new accounts, then the price above. Cancel anytime during the trial.', { n: p.trial_days })}</p>
                  )}
                  <Button className={cn('rounded-full', p.trial_days > 0 ? 'mt-2' : 'mt-6')} variant={featured ? 'primary' : 'outline'} onClick={() => pick(p.id)}>
                    {free ? t('Start for free') : p.trial_days > 0 ? t('Try it free for {n} days', { n: p.trial_days }) : t('Choose this plan')}
                  </Button>
                </div>
              )
            })}
          </div>
          {packs.length === 3 && (
          <p className="mt-6 text-center text-sm text-fg-muted">
            {t('No subscription? Masters by the song: {single} for one song, {ep} for an EP ({ep_n} songs), {album} for an album ({album_n} songs).', {
              single: euros(packs[0].price_cents, locale), ep: euros(packs[1].price_cents, locale), ep_n: packs[1].credits,
              album: euros(packs[2].price_cents, locale), album_n: packs[2].credits })}{' '}
            <Link href="/settings#credits" className="font-semibold text-brand hover:underline">{t('Buy masters')}</Link>
          </p>
          )}
          <details className="group mt-8 rounded-2xl border border-ink-600">
            <summary className="flex cursor-pointer list-none items-center justify-center gap-2 rounded-2xl py-4 text-sm font-semibold focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand [&::-webkit-details-marker]:hidden">
              {t('Compare the plans')}
              <span aria-hidden="true" className="text-brand transition-transform group-open:rotate-180">▾</span>
            </summary>
            <div className="overflow-x-auto border-t border-ink-600">
              <table className="w-full min-w-[640px] text-sm">
                <thead>
                  <tr className="text-start">
                    <th scope="col" className="px-5 py-3 text-start font-medium text-fg-muted"><span className="sr-only">{t('Feature')}</span></th>
                    {plans.map((p) => <th key={p.id} scope="col" className={cn('px-4 py-3 text-start font-display font-semibold', p.featured && 'text-brand')}>{t(PLAN_NAME[p.id] ?? p.name)}</th>)}
                  </tr>
                </thead>
                <tbody className="divide-y divide-ink-700">
                  {compareRows(t).map(([label, cell]) => (
                    <tr key={label}>
                      <th scope="row" className="px-5 py-3 text-start font-normal text-fg-muted">{label}</th>
                      {plans.map((p) => {
                        const v = cell(p)
                        return (
                          <td key={p.id} className="px-4 py-3">
                            {v === true ? <span className="text-brand" aria-label={t('Included')}>✓</span>
                              : v === false ? <span className="text-fg-faint" aria-label={t('Not included')}>–</span> : v}
                          </td>
                        )
                      })}
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          </details>
          <ul className="mt-6 flex flex-wrap justify-center gap-x-6 gap-y-2 text-sm text-fg-muted">
            <li>{t('Secure payment with Stripe')}</li>
            <li>{t('Change plan or cancel from your settings')}</li>
            <li>{t('Your original files are never touched')}</li>
          </ul>
          </>
        )}
        {!open && plans && plans.length > 0 && (
          <p className="mt-5 text-center text-sm text-fg-muted">{t('Online payment opens soon. Create your free account now: you will move to a paid plan from your account.')}</p>
        )}
      </section>

      <StudioSection />

      <PluginsSection souqsound={souqsound} signedIn={signedIn} />

      <div id="avant-apres" className="scroll-mt-20 border-t border-ink-700"><BeforeAfter /></div>

      <section id="etapes" className="scroll-mt-20 border-y border-ink-700 bg-ink-800/60">
        <div className="mx-auto max-w-[1180px] px-5 py-20">
          <h2 className="max-w-2xl font-serif text-4xl leading-tight md:text-5xl">{t('From mix to master, in five steps')}</h2>
          <ol className="mt-10 grid gap-8 md:grid-cols-5 md:gap-5">
            {STEPS.map(([title, d], i) => (
              <li key={title} className="relative md:pt-10">
                <div className="flex items-center gap-3 md:absolute md:inset-x-0 md:top-0">
                  <span className="flex h-8 w-8 shrink-0 items-center justify-center rounded-full border border-brand font-display text-sm font-semibold text-brand">{i + 1}</span>
                  {i < STEPS.length - 1 && <span aria-hidden="true" className="hidden h-px flex-1 bg-ink-500 md:block" />}
                </div>
                <h3 className="mt-3 font-display text-lg font-semibold md:mt-0">{t(title)}</h3>
                <p className="mt-2 text-sm leading-relaxed text-fg-muted">{t(d)}</p>
              </li>
            ))}
          </ol>
          <div className="mt-14 grid gap-6 md:grid-cols-2">
            <div className="rounded-xl border border-ink-600 p-6">
              <h3 className="font-display text-xl font-semibold">{t('Reference Studio')}</h3>
              <p className="mt-2 text-sm leading-relaxed text-fg-muted">
                {t('Compare your mix with a track you love, level-matched and region by region (sub, bass, mids, highs, air, stereo width), then master toward that sound.')}
              </p>
            </div>
            <div className="rounded-xl border border-ink-600 p-6">
              <h3 className="font-display text-xl font-semibold">{t('Room calibration')}</h3>
              <p className="mt-2 text-sm leading-relaxed text-fg-muted">
                {t('Measure your room with a microphone, find its resonances and listen through a correction that never touches your files.')}
              </p>
            </div>
          </div>
        </div>
      </section>

      <section id="inscription" className="scroll-mt-20 border-t border-ink-700 bg-ink-800/60">
        <div className="mx-auto grid max-w-[1180px] gap-10 px-5 py-20 md:grid-cols-2">
          <div>
            <h2 className="font-serif text-4xl leading-tight md:text-5xl">
              {signedIn ? t('Your subscription') : t('Create your account')}
            </h2>
            <p className="mt-3 max-w-md text-fg-muted">
              {paid && open
                ? t('Your account is created right away. Payment then happens on Stripe’s secure page: your card details never pass through our servers.')
                : t('Free, no card needed. You can move to a paid plan at any time from your settings.')}
            </p>
            {plans && plans.length > 0 && (
              <fieldset className="mt-8">
                <legend className="text-sm text-fg-muted">{t('Chosen plan')}</legend>
                <div className="mt-2 flex flex-wrap gap-2">
                  {plans.filter((p) => p.id === 'free' || open).map((p) => (
                    <button key={p.id} type="button" onClick={() => { setChoice(p.id); setMsg(null) }} aria-pressed={choice === p.id}
                      className={cn('rounded-full border px-4 py-2 text-sm focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand',
                        choice === p.id ? 'border-brand bg-brand-deep text-brand' : 'border-ink-500 text-fg-muted hover:text-fg')}>
                      {t(PLAN_NAME[p.id] ?? p.name)}{price(p) > 0 && <span className="ms-1.5 text-fg-faint">{euros(price(p), locale)}</span>}
                    </button>
                  ))}
                </div>
              </fieldset>
            )}
          </div>
          <form onSubmit={submit} className="flex flex-col gap-4 rounded-2xl border border-ink-600 bg-ink p-6">
            {!signedIn && (
              <>
                <label htmlFor={ids.email} className="flex flex-col gap-1.5 text-sm text-fg-muted">{t('E-mail address')}
                  <Input id={ids.email} type="email" required autoComplete="email" value={email} onChange={(e) => setEmail(e.target.value)} />
                </label>
                <label htmlFor={ids.password} className="flex flex-col gap-1.5 text-sm text-fg-muted">{t('Password')}
                  <Input id={ids.password} type="password" required minLength={8} autoComplete="new-password" value={password} onChange={(e) => setPassword(e.target.value)} />
                  <span className="text-xs text-fg-faint">{t('At least 8 characters.')}</span>
                </label>
              </>
            )}
            {paid && open && (
              <label className="flex items-center gap-2.5 text-sm text-fg-muted">
                <input type="checkbox" checked={souqsound} onChange={(e) => setSouqsound(e.target.checked)} className="h-4 w-4 accent-[#3DDC97]" />
                {t('I am a Souqsound client (-{pct}%)', { pct: discount })}
              </label>
            )}
            {paid && open && souqsound && (
              <label htmlFor={ids.code} className="flex flex-col gap-1.5 text-sm text-fg-muted">{t('Souqsound client code')}
                <Input id={ids.code} required value={code} maxLength={64} autoComplete="off" autoCapitalize="characters" spellCheck={false}
                  dir="ltr" placeholder="SQS-XXXX-XXXX" aria-describedby={`${ids.code}-help`} className="font-mono tracking-wider"
                  onChange={(e) => setCode(e.target.value.toUpperCase())} />
                <span id={`${ids.code}-help`} className="text-xs text-fg-faint">{t('In your souqsound.com account, under AI Mastering.')}</span>
              </label>
            )}
            {msg && <p role="alert" className={msg.kind === 'error' ? 'text-sm text-red-300' : 'text-sm text-brand'}>{msg.text}</p>}
            <Button type="submit" disabled={busy || signedIn === null} className="min-h-[46px] rounded-full">
              {busy ? t('One moment…') : paid && open ? (signedIn ? t('Continue to payment') : t('Create my account and pay')) : signedIn ? t('Open the studio') : t('Create my free account')}
            </Button>
            {!signedIn && <p className="text-sm text-fg-muted">{t('Already have an account?')} <Link href="/login" className="text-brand underline underline-offset-2">{t('Sign in')}</Link></p>}
          </form>
        </div>
      </section>

      <section id="questions" className="mx-auto max-w-[820px] scroll-mt-20 px-5 py-20">
        <h2 className="font-serif text-4xl leading-tight md:text-5xl">{t('Frequently asked questions')}</h2>
        <div className="mt-8 divide-y divide-ink-600 border-y border-ink-600">
          {FAQ.map(([q, a]) => (
            <details key={q} className="group py-1">
              <summary className="flex cursor-pointer list-none items-center justify-between gap-4 rounded py-4 font-medium focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand [&::-webkit-details-marker]:hidden">
                {t(q)}
                <span aria-hidden="true" className="text-xl leading-none text-brand transition-transform group-open:rotate-45">+</span>
              </summary>
              <p className="pb-5 pe-8 leading-relaxed text-fg-muted">{t(a)}</p>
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
      <PendingResume signedIn={signedIn} />
    </div>
  )
}

/** After confirming their e-mail and signing in, a visitor who had chosen a paid plan can finish paying. */
function PendingResume({ signedIn }: { signedIn: boolean | null }) {
  const [p, setP] = useState<Pending | null>(null)
  const [error, setError] = useState<string | null>(null)
  const t = useI18n().t
  useEffect(() => { if (signedIn) setP(readPending()) }, [signedIn])
  if (!p) return null
  return (
    <div className="fixed inset-x-0 bottom-0 border-t border-brand bg-ink-800 px-5 py-3">
      <div className="mx-auto flex max-w-[1180px] flex-wrap items-center justify-between gap-3 text-sm">
        <span>{error ?? t('You had chosen a paid plan. Resume the payment?')}</span>
        <Button onClick={() => void startCheckout(p).catch((e) => setError(checkoutError(e, t)))}>{t('Continue to payment')}</Button>
      </div>
    </div>
  )
}
