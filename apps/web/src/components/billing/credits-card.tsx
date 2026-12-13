'use client'
import { useEffect, useState } from 'react'
import { Button } from '@/components/ui/button'
import { Card, CardHeader } from '@/components/ui/card'
import { api, ApiError } from '@/lib/api'
import { euros, publicPlans, type CreditPack } from '@/lib/billing'
import { useI18n } from '@/lib/i18n/client'
import { tk } from '@/lib/i18n/translate'

const PACK_NAME: Record<CreditPack['id'], string> = { single: tk('One song'), ep: tk('EP'), album: tk('Album') }

/** Masters without a subscription: packs of master credits, paid once with Stripe Checkout. */
export function CreditsCard() {
  const { t, locale } = useI18n()
  const [packs, setPacks] = useState<CreditPack[] | null>(null)
  const [open, setOpen] = useState(false)
  const [credits, setCredits] = useState<number | null>(null)
  const [busy, setBusy] = useState<string | null>(null)
  const [error, setError] = useState<string | null>(null)
  const [notice, setNotice] = useState<string | null>(null)

  useEffect(() => {
    publicPlans().then((r) => { setPacks(r.credit_packs ?? []); setOpen(r.payments_open) }).catch(() => setPacks([]))
    api<{ credits: number }>('/v1/billing/me').then((m) => setCredits(m.credits ?? 0)).catch(() => setCredits(null))
    const q = new URLSearchParams(window.location.search).get('credits')
    if (q === 'success') setNotice(t('Payment received. Your credits appear as soon as Stripe confirms it, usually within seconds: reload the page if needed.'))
    if (q === 'cancelled') setNotice(t('Payment cancelled: nothing was charged. You can try again whenever you like.'))
  // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])

  async function buy(pack: CreditPack['id']) {
    setBusy(pack)
    setError(null)
    try {
      const { url } = await api<{ url: string }>('/v1/billing/credits/checkout', { method: 'POST', body: JSON.stringify({ pack }) })
      window.location.assign(url)
    } catch (e) {
      setError(e instanceof ApiError || e instanceof Error ? e.message : t('Something went wrong.'))
      setBusy(null)
    }
  }

  return (
    <Card id="credits">
      <CardHeader title={t('Masters without a subscription')} />
      <p className="text-sm text-fg-muted">{t('Pay per song: each credit is one master, downloadable and exportable in every format (WAV, FLAC, MP3). Credits never expire.')}</p>
      {credits !== null && <p className="mt-3 text-sm">{t('Credits available: {n}', { n: credits })}</p>}
      {notice && <p className="mt-3 text-sm text-brand">{notice}</p>}
      {error && <p className="mt-3 text-sm text-red-300">{error}</p>}
      {packs && packs.length > 0 && (
        <div className="mt-4 grid gap-3 sm:grid-cols-3">
          {packs.map((p) => (
            <div key={p.id} className="flex flex-col gap-2 rounded-xl border border-ink-600 p-4">
              <div className="font-semibold">{t(PACK_NAME[p.id])}</div>
              <div className="font-display text-2xl font-semibold">{euros(p.price_cents, locale)}</div>
              <div className="text-xs text-fg-muted">{p.credits === 1 ? t('1 master') : t('{n} masters', { n: p.credits })}</div>
              <Button variant="outline" disabled={!open || busy !== null} onClick={() => void buy(p.id)}>{busy === p.id ? t('Loading…') : t('Buy')}</Button>
            </div>
          ))}
        </div>
      )}
      {packs && !open && <p className="mt-3 text-xs text-fg-faint">{t('Online payment opens soon.')}</p>}
    </Card>
  )
}
