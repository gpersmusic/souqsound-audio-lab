'use client'
import Link from 'next/link'
import { useEffect, useId, useState } from 'react'
import { Button } from '@/components/ui/button'
import { Input } from '@/components/ui/input'
import { ApiError } from '@/lib/api'
import { euros, publicPlans, readPending, savePending, startCheckout, type Interval, type Pending, type Plan } from '@/lib/billing'
import { createClient } from '@/lib/supabase/client'
import { cn } from '@/lib/utils'

const FEATURES = [
  ['Analyse mesurée', 'Volume intégré (LUFS), true peak, dynamique, spectre, stéréo, défauts : chaque chiffre est mesuré selon les normes BS.1770 et EBU R128.'],
  ['Mix Doctor', 'Détecte les basses envahissantes, les médiums boueux, les aigus agressifs, les sifflantes, les résonances, et propose une correction.'],
  ['Correction', 'Les corrections deviennent une chaîne (EQ, compresseur, de-esser, basses en mono) que tu ajustes, écoutes en A/B, puis rends en nouveau fichier.'],
  ['Mastering', '12 profils par style, une cible de volume atteinte à 0,1 LU près et un plafond de true peak respecté, vérifiés après coup.'],
  ['Reference Studio', 'Compare ton mix à un titre que tu aimes, région par région et à volume égal, puis masterise vers lui.'],
  ['Export vérifié', 'WAV 24/16 bits, FLAC, MP3 320 : chaque fichier est rouvert et comparé à la source avant d’être proposé.'],
]

const BLURB: Record<string, string> = {
  free: 'Pour découvrir l’outil',
  member: 'Pour les abonnés à la distribution Souqsound',
  standard: 'Pour sortir tes titres',
  studio: 'Pour les producteurs et les studios',
}

function perks(p: Plan): string[] {
  const out = ['Analyse, Mix Doctor et Reference Studio illimités']
  if (p.id === 'free') {
    out.push(`${p.processing_per_month} masters ou corrections par mois, à écouter`, `${p.exports_per_month} exports MP3 par mois`)
  } else {
    out.push(`${p.processing_per_month} masters ou corrections par mois`, 'Tous les formats : WAV 24/16 bits, FLAC, MP3 320', 'Profils de mastering personnels')
  }
  out.push(`${p.storage_gb} Go de stockage`)
  if (p.id === 'studio') out.push('File de traitement prioritaire')
  return out
}

export default function Home() {
  const [plans, setPlans] = useState<Plan[] | null>(null)
  const [open, setOpen] = useState(false)
  const [interval, setInterval_] = useState<Interval>('month')
  const [choice, setChoice] = useState<Plan['id']>('member')
  const [signedIn, setSignedIn] = useState<boolean | null>(null)
  const [email, setEmail] = useState('')
  const [password, setPassword] = useState('')
  const [code, setCode] = useState('')
  const [busy, setBusy] = useState(false)
  const [msg, setMsg] = useState<{ kind: 'error' | 'info'; text: string } | null>(null)
  const ids = { email: useId(), password: useId(), code: useId() }

  useEffect(() => {
    publicPlans().then((r) => { setPlans(r.plans); setOpen(r.payments_open) }).catch(() => setPlans([]))
    createClient().auth.getSession().then(({ data }) => setSignedIn(!!data.session))
    if (new URLSearchParams(window.location.search).get('billing') === 'cancelled') {
      setMsg({ kind: 'info', text: 'Paiement annulé : rien n’a été débité. Tu peux réessayer quand tu veux.' })
    }
  }, [])

  const plan = plans?.find((p) => p.id === choice)
  const paid = choice !== 'free'

  function pick(id: Plan['id']) {
    setChoice(id)
    setMsg(null)
    document.getElementById('inscription')?.scrollIntoView({ behavior: 'smooth' })
  }

  async function submit(e: React.FormEvent) {
    e.preventDefault()
    setBusy(true)
    setMsg(null)
    const pending: Pending | null = paid ? { plan: choice as Pending['plan'], interval, member_code: choice === 'member' ? code : undefined } : null
    try {
      const supabase = createClient()
      if (!signedIn) {
        const res = await supabase.auth.signUp({ email, password })
        if (res.error) throw new Error(res.error.message)
        if (!res.data.session) {
          if (pending && open) savePending(pending)
          setMsg({ kind: 'info', text: 'Compte créé. Confirme ton adresse e-mail grâce au lien reçu, puis connecte-toi : '
            + (pending && open ? 'le paiement reprendra là où tu l’as laissé.' : 'ton espace t’attend.') })
          return
        }
        // The account now exists: a retry (e.g. after a wrong member code) must not sign up again.
        setSignedIn(true)
      }
      if (pending && open) await startCheckout(pending)
      else window.location.assign('/dashboard')
    } catch (err) {
      setMsg({ kind: 'error', text: err instanceof ApiError || err instanceof Error ? err.message : 'Une erreur est survenue.' })
    } finally {
      setBusy(false)
    }
  }

  return (
    <div className="min-h-screen">
      <header className="mx-auto flex max-w-[1180px] items-center justify-between px-5 py-5">
        <div className="font-display text-xl font-bold">souqsound <span className="text-amber">AUDIO LAB</span></div>
        <nav className="flex items-center gap-5 text-sm">
          <a href="#offres" className="text-fg-muted hover:text-amber">Offres</a>
          {signedIn
            ? <Link href="/dashboard" className="rounded-lg bg-amber px-4 py-2 font-semibold text-ink">Ouvrir le studio</Link>
            : <Link href="/login" className="rounded-lg border border-ink-500 px-4 py-2 hover:bg-ink-700">Se connecter</Link>}
        </nav>
      </header>

      <section className="mx-auto max-w-[1180px] px-5 pb-16 pt-10">
        <div className="label">Your Studio. Your Sound. Your Master.</div>
        <h1 className="mt-3 max-w-3xl font-display text-4xl font-semibold leading-tight md:text-5xl">
          Analyse, corrige et masterise tes titres dans le navigateur.
        </h1>
        <p className="mt-4 max-w-2xl text-lg text-fg-muted">
          Un vrai laboratoire audio : chaque mesure est réelle, chaque traitement est vérifié, et ton fichier
          d’origine n’est jamais modifié.
        </p>
        <div className="mt-7 flex flex-wrap gap-3">
          <a href="#offres" className="rounded-lg bg-amber px-5 py-3 font-semibold text-ink hover:bg-[#FFC35C]">Voir les offres</a>
          <a href="#inscription" className="rounded-lg border border-ink-500 px-5 py-3 hover:bg-ink-700">Créer un compte gratuit</a>
        </div>
      </section>

      <section className="mx-auto grid max-w-[1180px] gap-4 px-5 pb-16 sm:grid-cols-2 lg:grid-cols-3">
        {FEATURES.map(([t, d]) => (
          <div key={t} className="card p-5">
            <h2 className="font-display text-lg font-semibold">{t}</h2>
            <p className="mt-2 text-sm text-fg-muted">{d}</p>
          </div>
        ))}
      </section>

      <section id="offres" className="mx-auto max-w-[1180px] scroll-mt-6 px-5 pb-16">
        <div className="flex flex-wrap items-end justify-between gap-4">
          <div>
            <div className="label">Offres</div>
            <h2 className="mt-1 font-display text-3xl font-semibold">Choisis ton abonnement</h2>
            <p className="mt-1 text-sm text-fg-muted">Prix TTC. Sans engagement en mensuel. Résiliable à tout moment.</p>
          </div>
          <div role="radiogroup" aria-label="Facturation" className="flex rounded-lg border border-ink-500 p-1 text-sm">
            {(['month', 'year'] as const).map((i) => (
              <button key={i} role="radio" aria-checked={interval === i} onClick={() => setInterval_(i)}
                className={cn('rounded-md px-4 py-2', interval === i ? 'bg-amber font-semibold text-ink' : 'text-fg-muted hover:text-fg')}>
                {i === 'month' ? 'Mensuel' : 'Annuel · 2 mois offerts'}
              </button>
            ))}
          </div>
        </div>
        {!plans ? <p className="mt-6 text-fg-muted">Chargement…</p> : (
          <div className="mt-6 grid gap-4 md:grid-cols-2 xl:grid-cols-4">
            {plans.map((p) => {
              const cents = interval === 'month' ? p.month_cents : p.year_cents
              return (
                <div key={p.id} className={cn('card flex flex-col p-5', p.id === 'member' && 'border-amber')}>
                  {p.id === 'member' && <div className="label mb-2 text-amber">Abonnés Souqsound</div>}
                  <h3 className="font-display text-xl font-semibold">{p.name}</h3>
                  <p className="text-sm text-fg-muted">{BLURB[p.id]}</p>
                  <div className="mt-4 font-display text-3xl font-semibold">
                    {cents === 0 ? 'Gratuit' : euros(cents)}
                    {cents > 0 && <span className="text-sm font-normal text-fg-muted"> / {interval === 'month' ? 'mois' : 'an'}</span>}
                  </div>
                  {interval === 'year' && cents > 0 && <div className="text-xs text-fg-faint">soit {euros(Math.round(cents / 12))} par mois</div>}
                  <ul className="mt-4 flex flex-1 flex-col gap-2 text-sm">
                    {perks(p).map((x) => <li key={x} className="flex gap-2"><span className="text-amber">✓</span>{x}</li>)}
                  </ul>
                  <Button className="mt-5" variant={p.id === 'member' ? 'primary' : 'outline'} onClick={() => pick(p.id)}>
                    {p.id === 'free' ? 'Commencer gratuitement' : open ? 'Choisir cette offre' : 'Bientôt disponible'}
                  </Button>
                </div>
              )
            })}
          </div>
        )}
        {!open && plans && plans.length > 0 && (
          <p className="mt-4 text-sm text-fg-muted">Le paiement en ligne ouvre bientôt. Crée ton compte gratuit dès maintenant : tu pourras passer à une offre payante depuis ton espace.</p>
        )}
      </section>

      <section id="inscription" className="mx-auto max-w-[1180px] scroll-mt-6 px-5 pb-20">
        <div className="card mx-auto max-w-lg p-6">
          <h2 className="font-display text-2xl font-semibold">{signedIn ? 'Ton abonnement' : 'Inscription'}</h2>
          <p className="mt-1 text-sm text-fg-muted">
            Offre choisie : <span className="font-semibold text-fg">{plan?.name ?? '…'}</span>
            {paid && plan && <> · {euros(interval === 'month' ? plan.month_cents : plan.year_cents)} / {interval === 'month' ? 'mois' : 'an'}</>}
          </p>
          <form onSubmit={submit} className="mt-5 flex flex-col gap-4">
            {!signedIn && (
              <>
                <label htmlFor={ids.email} className="flex flex-col gap-1.5 text-sm text-fg-muted">E-mail
                  <Input id={ids.email} type="email" required autoComplete="email" value={email} onChange={(e) => setEmail(e.target.value)} />
                </label>
                <label htmlFor={ids.password} className="flex flex-col gap-1.5 text-sm text-fg-muted">Mot de passe (8 caractères minimum)
                  <Input id={ids.password} type="password" required minLength={8} autoComplete="new-password" value={password} onChange={(e) => setPassword(e.target.value)} />
                </label>
              </>
            )}
            {choice === 'member' && open && (
              <label htmlFor={ids.code} className="flex flex-col gap-1.5 text-sm text-fg-muted">Code membre Souqsound
                <Input id={ids.code} required value={code} maxLength={64} autoComplete="off" onChange={(e) => setCode(e.target.value)} />
                <span className="text-xs text-fg-faint">Tu le trouves dans ton espace de distribution Souqsound.</span>
              </label>
            )}
            {msg && <p role="alert" className={msg.kind === 'error' ? 'text-sm text-red-300' : 'text-sm text-amber'}>{msg.text}</p>}
            <Button type="submit" disabled={busy || signedIn === null}>
              {busy ? 'Un instant…' : paid && open ? (signedIn ? 'Continuer vers le paiement' : 'Créer mon compte et payer') : signedIn ? 'Ouvrir le studio' : 'Créer mon compte'}
            </Button>
            {paid && open && <p className="text-xs text-fg-faint">Le paiement est géré par Stripe : tes données de carte ne passent jamais par nos serveurs.</p>}
            {!signedIn && <p className="text-sm text-fg-muted">Déjà inscrit ? <Link href="/login" className="text-amber underline">Se connecter</Link></p>}
          </form>
        </div>
      </section>

      <footer className="border-t border-ink-600 px-5 py-6 text-center text-xs text-fg-faint">
        Souqsound Audio Lab · souqsoundlab.com
      </footer>
      <PendingResume signedIn={signedIn} />
    </div>
  )
}

/** After confirming their e-mail and signing in, a visitor who had chosen a paid plan can finish paying. */
function PendingResume({ signedIn }: { signedIn: boolean | null }) {
  const [p, setP] = useState<Pending | null>(null)
  const [error, setError] = useState<string | null>(null)
  useEffect(() => { if (signedIn) setP(readPending()) }, [signedIn])
  if (!p) return null
  return (
    <div className="fixed inset-x-0 bottom-0 border-t border-amber bg-ink-800 px-5 py-3">
      <div className="mx-auto flex max-w-[1180px] flex-wrap items-center justify-between gap-3 text-sm">
        <span>{error ?? 'Tu avais choisi une offre payante. Reprendre le paiement ?'}</span>
        <Button onClick={() => void startCheckout(p).catch((e) => setError(e.message))}>Continuer vers le paiement</Button>
      </div>
    </div>
  )
}
