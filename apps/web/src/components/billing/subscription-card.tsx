'use client'
import Link from 'next/link'
import { useEffect, useState } from 'react'
import { Button } from '@/components/ui/button'
import { Card, CardHeader } from '@/components/ui/card'
import { Progress } from '@/components/ui/progress'
import { api, ApiError } from '@/lib/api'
import { checkoutError, PLAN_NAME, readPending, startCheckout, type Pending } from '@/lib/billing'
import { useI18n } from '@/lib/i18n/client'

type Me = {
  plan: string; name: string; status: string | null; interval: 'month' | 'year' | null
  current_period_end: string | null; has_customer: boolean; enforced: boolean; payments_open: boolean
  limits: { processing: number | null; exports: number | null; scope: 'month' | 'total' }
  usage: { processing: number; exports: number }
}

export function SubscriptionCard() {
  const { t, date } = useI18n()
  const [me, setMe] = useState<Me | null>(null)
  const [pending, setPending] = useState<Pending | null>(null)
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState<string | null>(null)
  const [success, setSuccess] = useState(false)

  useEffect(() => {
    api<Me>('/v1/billing/me').then(setMe).catch((e) => setError(e instanceof ApiError ? e.message : t('Could not load your plan.')))
    setPending(readPending())
    setSuccess(new URLSearchParams(window.location.search).get('billing') === 'success')
  // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])

  async function portal() {
    setBusy(true)
    try {
      const { url } = await api<{ url: string }>('/v1/billing/portal', { method: 'POST' })
      window.location.assign(url)
    } catch (e) {
      setError(e instanceof ApiError ? e.message : t('Could not open the billing portal.'))
      setBusy(false)
    }
  }

  return (
    <Card>
      <CardHeader title={t('Subscription')} />
      {error && <p className="text-sm text-red-300">{error}</p>}
      {success && <p className="mb-3 text-sm text-brand">{t('Payment received. Your plan becomes active as soon as Stripe confirms it, usually within seconds: reload the page if needed.')}</p>}
      {!me ? <p className="text-sm text-fg-muted">{t('Loading…')}</p> : (
        <div className="flex flex-col gap-4 text-sm">
          <dl className="grid grid-cols-[160px_1fr] gap-y-2">
            <dt className="text-fg-muted">{t('Plan')}</dt><dd className="font-semibold">{t(PLAN_NAME[me.plan] ?? me.name)}{me.interval ? ` · ${me.interval === 'month' ? t('monthly') : t('yearly')}` : ''}</dd>
            {me.status && <><dt className="text-fg-muted">{t('Status')}</dt><dd>{me.status === 'active' ? t('active') : me.status === 'past_due' ? t('payment pending') : me.status}</dd></>}
            {me.current_period_end && <><dt className="text-fg-muted">{t('Next renewal')}</dt><dd>{date(me.current_period_end)}</dd></>}
          </dl>
          {me.plan === 'owner' && (
            <p className="text-fg-muted">{t('Platform owner account: every module, with no limits and no subscription.')}{' '}
              {t('This month: {processing} masters or corrections, {exports} exports.', { processing: me.usage.processing, exports: me.usage.exports })}</p>
          )}
          {me.limits.processing !== null && (
          <div className="flex flex-col gap-2">
            <div className="text-fg-muted">{me.limits.scope === 'total'
              ? t('Mixes included in the Discovery plan: {used} / {limit}', { used: me.usage.processing, limit: me.limits.processing })
              : t('Masters and corrections this month: {used} / {limit}', { used: me.usage.processing, limit: me.limits.processing })}</div>
            <Progress value={me.usage.processing / me.limits.processing} label={t('Masters and corrections used')} />
            {me.limits.scope === 'total' && <p className="text-xs text-fg-faint">{t('On the Discovery plan, masters and corrections are downloaded as MP3 320 only.')}</p>}
            {me.limits.exports !== null && (
              <>
                <div className="text-fg-muted">{t('Exports this month: {used} / {limit}', { used: me.usage.exports, limit: me.limits.exports })}</div>
                <Progress value={me.usage.exports / me.limits.exports} label={t('Exports used')} />
              </>
            )}
            {!me.enforced && <p className="text-xs text-fg-faint">{t('Limits are not applied yet: everything stays open during the launch.')}</p>}
          </div>
          )}
          <div className="flex flex-wrap gap-3">
            {me.has_customer && me.payments_open && <Button variant="outline" disabled={busy} onClick={() => void portal()}>{t('Manage my subscription (card, plan, cancellation)')}</Button>}
            {me.plan === 'free' && pending && me.payments_open && <Button onClick={() => void startCheckout(pending).catch((e) => setError(checkoutError(e, t)))}>{t('Resume payment')}</Button>}
            {me.plan === 'free' && <Link href="/#offres" className="inline-flex min-h-[40px] items-center rounded-lg border border-brand px-4 font-semibold text-brand hover:bg-brand/10">{t('See the plans')}</Link>}
          </div>
        </div>
      )}
    </Card>
  )
}
