'use client'
import Link from 'next/link'
import { useEffect, useState } from 'react'
import { Button } from '@/components/ui/button'
import { Card, CardHeader } from '@/components/ui/card'
import { Progress } from '@/components/ui/progress'
import { api, ApiError } from '@/lib/api'
import { readPending, startCheckout, type Pending } from '@/lib/billing'

type Me = {
  plan: string; name: string; status: string | null; interval: 'month' | 'year' | null
  current_period_end: string | null; has_customer: boolean; enforced: boolean; payments_open: boolean
  limits: { processing: number | null; exports: number | null }
  usage: { processing: number; exports: number }
}

export function SubscriptionCard() {
  const [me, setMe] = useState<Me | null>(null)
  const [pending, setPending] = useState<Pending | null>(null)
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState<string | null>(null)
  const [success, setSuccess] = useState(false)

  useEffect(() => {
    api<Me>('/v1/billing/me').then(setMe).catch((e) => setError(e instanceof ApiError ? e.message : 'Could not load your plan.'))
    setPending(readPending())
    setSuccess(new URLSearchParams(window.location.search).get('billing') === 'success')
  }, [])

  async function portal() {
    setBusy(true)
    try {
      const { url } = await api<{ url: string }>('/v1/billing/portal', { method: 'POST' })
      window.location.assign(url)
    } catch (e) {
      setError(e instanceof ApiError ? e.message : 'Could not open the billing portal.')
      setBusy(false)
    }
  }

  return (
    <Card>
      <CardHeader title="Abonnement" />
      {error && <p className="text-sm text-red-300">{error}</p>}
      {success && <p className="mb-3 text-sm text-brand">Paiement reçu. Ton offre s’active dès que Stripe le confirme, en général en quelques secondes : recharge la page si besoin.</p>}
      {!me ? <p className="text-sm text-fg-muted">Chargement…</p> : (
        <div className="flex flex-col gap-4 text-sm">
          <dl className="grid grid-cols-[160px_1fr] gap-y-2">
            <dt className="text-fg-muted">Offre</dt><dd className="font-semibold">{me.name}{me.interval ? ` · ${me.interval === 'month' ? 'mensuel' : 'annuel'}` : ''}</dd>
            {me.status && <><dt className="text-fg-muted">État</dt><dd>{me.status === 'active' ? 'actif' : me.status === 'past_due' ? 'paiement en attente' : me.status}</dd></>}
            {me.current_period_end && <><dt className="text-fg-muted">Prochaine échéance</dt><dd>{new Date(me.current_period_end).toLocaleDateString('fr-FR')}</dd></>}
          </dl>
          {me.plan === 'owner' && (
            <p className="text-fg-muted">Compte propriétaire de la plateforme : tous les modules, sans limite et sans abonnement.
              Ce mois-ci : {me.usage.processing} masters ou corrections, {me.usage.exports} exports.</p>
          )}
          {me.limits.processing !== null && (
          <div className="flex flex-col gap-2">
            <div className="text-fg-muted">Masters et corrections ce mois-ci : {me.usage.processing} / {me.limits.processing}</div>
            <Progress value={me.usage.processing / me.limits.processing} label="Masters et corrections utilisés" />
            {me.limits.exports !== null && (
              <>
                <div className="text-fg-muted">Exports ce mois-ci : {me.usage.exports} / {me.limits.exports}</div>
                <Progress value={me.usage.exports / me.limits.exports} label="Exports utilisés" />
              </>
            )}
            {!me.enforced && <p className="text-xs text-fg-faint">Les limites ne sont pas encore appliquées : tout reste ouvert pendant le lancement.</p>}
          </div>
          )}
          <div className="flex flex-wrap gap-3">
            {me.has_customer && me.payments_open && <Button variant="outline" disabled={busy} onClick={() => void portal()}>Gérer mon abonnement (carte, offre, résiliation)</Button>}
            {me.plan === 'free' && pending && me.payments_open && <Button onClick={() => void startCheckout(pending).catch((e) => setError(e.message))}>Reprendre le paiement</Button>}
            {me.plan === 'free' && <Link href="/#offres" className="inline-flex min-h-[40px] items-center rounded-lg border border-brand px-4 font-semibold text-brand hover:bg-brand/10">Voir les offres</Link>}
          </div>
        </div>
      )}
    </Card>
  )
}
