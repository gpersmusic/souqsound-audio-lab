'use client'
import Link from 'next/link'
import { useEffect, useId, useState } from 'react'
import { Button } from '@/components/ui/button'
import { Card, CardHeader } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { ApiError } from '@/lib/api'
import { checkoutError, euros, PLAN_NAME } from '@/lib/billing'
import { useI18n } from '@/lib/i18n/client'
import {
  clearPendingPlugin, myMachines, myPlugins, PLUGIN_IDS, PLUGIN_INFO, publicPlugins, readPendingPlugin, startPluginCheckout,
  type Access, type Catalog, type Machines, type MyPlugins, type Product,
} from '@/lib/plugins'
import { cn } from '@/lib/utils'
import { MachineList } from '@/components/plugins/machine-list'
import { ToolHero } from '@/components/studio/tool-hero'

const OS_LABEL = { windows: 'Windows 10 / 11', macos: 'macOS 11+ (Intel, Apple Silicon)' } as const
// SouqSound Studio is free: each build of main replaces these files (Studio workflow)
const STUDIO_RELEASE = 'https://github.com/gpersmusic/souqsound-audio-lab/releases/download/studio'
const STUDIO_FILE = { windows: 'SouqSound-Studio-Windows.exe', macos: 'SouqSound-Studio-macOS.dmg' } as const

export default function PluginsPage() {
  const { t, locale, date } = useI18n()
  const [cat, setCat] = useState<Catalog | null>(null)
  const [me, setMe] = useState<MyPlugins | null>(null)
  const [error, setError] = useState<string | null>(null)
  const [busy, setBusy] = useState<Product | null>(null)
  const [souqsound, setSouqsound] = useState(false)
  const [code, setCode] = useState('')
  const [chosen, setChosen] = useState<Product | null>(null)
  const [flash, setFlash] = useState<string | null>(null)
  const [machines, setMachines] = useState<Machines | null>(null)
  const codeId = useId()

  useEffect(() => {
    publicPlugins().then(setCat).catch(() => setError(t('The plugins are not loading right now. Reload the page in a moment.')))
    myPlugins().then(setMe).catch((e) => setError(e instanceof ApiError ? e.message : t('Something went wrong.')))
    myMachines().then(setMachines).catch(() => setMachines(null))
    const q = new URLSearchParams(window.location.search)
    if (q.get('purchase') === 'success') setFlash(t('Payment received. Your licence appears here as soon as Stripe confirms it, usually within seconds: reload the page if needed.'))
    if (q.get('purchase') === 'cancelled') setFlash(t('Payment cancelled: nothing was charged. You can try again whenever you like.'))
    const wanted = q.get('buy') ?? readPendingPlugin()
    if (wanted === 'bundle' || (wanted && wanted in PLUGIN_INFO)) setChosen(wanted as Product)
    clearPendingPlugin()
  // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])

  async function buy(p: Product) {
    setBusy(p)
    setError(null)
    try {
      await startPluginCheckout(p, souqsound ? code : undefined)
    } catch (e) {
      setError(e instanceof ApiError && e.code === 'already_owned' ? t('You already own this for life.') : checkoutError(e, t))
      setBusy(null)
    }
  }

  const accessLabel = (a: Access) => a === 'lifetime' ? t('Yours for life') : a === 'subscription' ? t('Included in your plan')
    : a === 'se' ? t('Master SE, included in Artist') : t('Not included')
  // the owner account has everything for good: nothing to sell it
  const ownsAll = me ? me.plan === 'owner' || PLUGIN_IDS.every((id) => me.access[id] === 'lifetime') : false
  const price = (cents: number, sq: number) => euros(souqsound ? sq : cents, locale)
  const installers = me?.downloads.installers

  return (
    <div className="flex max-w-4xl flex-col gap-5">
      <ToolHero art="all" tag={t('Plugins')} title={t('The Lab, inside your DAW')}>
        {t('VST3 for Windows and macOS, AU for Logic and GarageBand. Sign in once in the plugin with your Audio Lab account.')}
      </ToolHero>
      {flash && <p role="status" className="text-sm text-brand">{flash}</p>}
      {error && <p role="alert" className="text-sm text-red-300">{error}</p>}

      <Card>
        <CardHeader title="SouqSound Studio" hint={t('Free')} />
        <p className="text-sm text-fg-muted">{t('Our free DAW: record your voice and your instruments, with the SouqSound plugins built in. Sign in once in a plugin to use the ones in your plan.')}</p>
        <div className="mt-3 grid gap-3 sm:grid-cols-2">
          {(['windows', 'macos'] as const).map((os) => (
            <div key={os} className="rounded-xl border border-ink-600 p-4">
              <div className="font-semibold">{os === 'windows' ? 'Windows' : 'macOS'}</div>
              <div dir="ltr" className="text-xs text-fg-faint">{OS_LABEL[os]}</div>
              <a href={`${STUDIO_RELEASE}/${STUDIO_FILE[os]}`} className="mt-3 inline-flex min-h-[40px] items-center rounded-lg bg-brand px-4 text-sm font-semibold text-ink hover:bg-[#6BE8B1]">
                {t('Download SouqSound Studio')}
              </a>
            </div>
          ))}
        </div>
        <details className="mt-4 text-sm">
          <summary className="cursor-pointer text-fg-muted hover:text-fg">{t('How to install')}</summary>
          <ol className="mt-2 list-decimal space-y-1 ps-5 text-fg-muted">
            <li>{t('Windows: run the installer. It is not signed yet: click More info, then Run anyway.')}</li>
            <li>{t('macOS: open the .dmg and drag SouqSound Studio into Applications. It is not signed yet: the first time, open System Settings, Privacy & Security, then click Open Anyway.')}</li>
          </ol>
        </details>
      </Card>

      <Card>
        <CardHeader title={t('Your plugins')} hint={me ? t(PLAN_NAME[me.plan] ?? me.plan) : undefined} />
        {!me ? <p className="text-sm text-fg-muted">{t('Loading…')}</p> : (
          <ul className="divide-y divide-ink-700">
            {PLUGIN_IDS.map((id) => {
              const a = me.access[id]
              const p = cat?.plugins.find((x) => x.id === id)
              return (
                <li key={id} className="flex flex-wrap items-center justify-between gap-3 py-3">
                  <div className="min-w-0 flex-1">
                    <div className="flex items-center gap-2">
                      <span dir="ltr" className="font-semibold">{PLUGIN_INFO[id].name}</span>
                      {!PLUGIN_INFO[id].ready && <span className="rounded-full bg-ink-700 px-2 py-0.5 text-xs text-fg-muted">{t('Coming soon')}</span>}
                    </div>
                    <p className="mt-0.5 text-sm text-fg-muted">{t(PLUGIN_INFO[id].blurb)}</p>
                  </div>
                  <div className="flex items-center gap-3">
                    <span className={cn('text-sm', a ? 'text-brand' : 'text-fg-faint')}>{accessLabel(a)}</span>
                    {a !== 'lifetime' && me.plan !== 'owner' && p?.released && cat?.payments_open && (
                      <Button variant={chosen === id ? 'primary' : 'outline'} disabled={busy !== null} onClick={() => void buy(id)}>
                        {t('Buy for life · {price}', { price: price(p.price_cents, p.souqsound_price_cents) })}
                      </Button>
                    )}
                  </div>
                </li>
              )
            })}
          </ul>
        )}
        {me?.subscription_until && <p className="mt-3 text-xs text-fg-faint">{t('Plugins included in your plan work while your subscription is active (next renewal {date}).', { date: date(me.subscription_until) })}</p>}
      </Card>

      {cat && !ownsAll && (
        <Card className={cn(chosen === 'bundle' && 'border-brand')}>
          <CardHeader title={t('The complete bundle, for life')} />
          <div className="flex flex-wrap items-center justify-between gap-4">
            <p className="max-w-md text-sm text-fg-muted">{t('The four plugins and their updates, on up to {n} computers. One payment, no subscription.', { n: cat.max_activations })}{' '}
              {t('Mix Doctor, Room and Vocal Styles are added to your bundle as each one is released.')}</p>
            <div className="flex items-center gap-3">
              <span className="text-fg-faint line-through">{euros(cat.bundle.separately_cents, locale)}</span>
              <span className="font-display text-2xl font-semibold">{price(cat.bundle.price_cents, cat.bundle.souqsound_price_cents)}</span>
              {cat.payments_open && <Button disabled={busy !== null} onClick={() => void buy('bundle')}>{busy === 'bundle' ? t('Opening the payment…') : t('Buy the bundle for life')}</Button>}
            </div>
          </div>
          <label className="mt-4 flex cursor-pointer items-center gap-2.5 text-sm">
            <input type="checkbox" checked={souqsound} onChange={(e) => setSouqsound(e.target.checked)} className="h-4 w-4 accent-[#3DDC97]" />
            {t('I am a Souqsound client')} <span dir="ltr" className="rounded-full bg-brand-deep px-2 py-0.5 text-xs font-semibold text-brand">-{cat.souqsound_discount_pct}%</span>
          </label>
          {souqsound && (
            <div className="mt-2 flex max-w-sm flex-col gap-1">
              <label htmlFor={codeId} className="text-xs text-fg-muted">{t('Souqsound client code')}</label>
              <Input id={codeId} value={code} maxLength={64} autoComplete="off" autoCapitalize="characters" spellCheck={false} onChange={(e) => setCode(e.target.value)} />
            </div>
          )}
          {!cat.payments_open && <p className="mt-3 text-sm text-fg-muted">{t('Online payment opens soon.')}</p>}
          <p className="mt-3 text-xs text-fg-faint">{t('Professional and Partner include the bundle while the subscription is active.')} <Link href="/#offres" className="text-brand hover:underline">{t('See the plans')}</Link></p>
        </Card>
      )}

      <Card>
        <CardHeader title={t('Download')} />
        {!installers ? <p className="text-sm text-fg-muted">{t('Loading…')}</p> : (
          <div className="grid gap-3 sm:grid-cols-2">
            {(['windows', 'macos'] as const).map((os) => {
              const it = installers[os]
              return (
                <div key={os} className="rounded-xl border border-ink-600 p-4">
                  <div className="font-semibold">{os === 'windows' ? 'Windows' : 'macOS'}</div>
                  <div dir="ltr" className="text-xs text-fg-faint">{OS_LABEL[os]}</div>
                  {it.url ? (
                    <a href={it.url} className="mt-3 inline-flex min-h-[40px] items-center rounded-lg bg-brand px-4 text-sm font-semibold text-ink hover:bg-[#6BE8B1]">
                      {t('Download version {v}', { v: it.version ?? '' })}
                    </a>
                  ) : (
                    <p className="mt-3 text-sm text-fg-muted">{!it.available ? t('Coming soon: the first public version is being tested.')
                      : t('Available with a licence or a Professional or Partner plan.')}</p>
                  )}
                </div>
              )
            })}
          </div>
        )}
        <details className="mt-4 text-sm">
          <summary className="cursor-pointer text-fg-muted hover:text-fg">{t('How to install')}</summary>
          <ol className="mt-2 list-decimal space-y-1 ps-5 text-fg-muted">
            <li>{t('Run the installer. On Windows, choose the plugins and the VST3 folder your DAW scans. On macOS, click Customise to choose VST3 and/or AU.')}</li>
            <li>{t('Open your DAW and rescan plugins if they do not appear.')}</li>
            <li>{t('The installers are not signed yet. Windows: click More info, then Run anyway. macOS: right-click the .pkg, then Open.')}</li>
            <li>{t('Open a plugin and click “Se connecter”: a page of this site opens to confirm. One sign-in covers all the plugins on the computer.')}</li>
          </ol>
        </details>
      </Card>

      {machines && (
        <Card>
          <CardHeader title={t('Your computers')} hint={t('{n} max', { n: machines.max_activations })} />
          <MachineList data={machines} onChange={setMachines} />
        </Card>
      )}
    </div>
  )
}
