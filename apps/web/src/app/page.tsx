'use client'
import Link from 'next/link'
import { useEffect, useId, useState } from 'react'
import { Button } from '@/components/ui/button'
import { MasterSplit } from '@/components/home/master-split'
import { Input } from '@/components/ui/input'
import { ApiError } from '@/lib/api'
import { euros, publicPlans, readPending, savePending, startCheckout, type Interval, type Pending, type Plan } from '@/lib/billing'
import { createClient } from '@/lib/supabase/client'
import { cn } from '@/lib/utils'

const STEPS = [
  ['Importe ton mix', 'WAV, AIFF, FLAC ou MP3, jusqu’à 30 minutes. Ton fichier d’origine est gardé tel quel.'],
  ['Lis le diagnostic', 'Volume (LUFS), true peak, dynamique, spectre, stéréo. Le Mix Doctor repère les basses envahissantes, les médiums boueux, les sifflantes et les résonances.'],
  ['Corrige', 'Chaque problème devient un réglage (EQ, compresseur, de-esser, basses en mono) que tu ajustes et compares en A/B avant de créer un nouveau fichier.'],
  ['Masterise', 'Choisis un des 12 profils par style et ta cible de volume. Le Lab l’atteint à 0,1 LU près sans dépasser ton plafond de true peak.'],
  ['Exporte', 'WAV 24 ou 16 bits, FLAC, MP3 320. Chaque export est rouvert et re-mesuré avant le téléchargement.'],
]

const FAQ = [
  ['Est-ce que mon fichier original est modifié ?', 'Jamais. Chaque correction, master ou export est un nouveau fichier. L’original reste disponible tel que tu l’as importé.'],
  ['Comment obtenir le tarif Membre Souqsound ?', 'Il est réservé aux artistes abonnés à la distribution Souqsound. Ton code membre se trouve dans ton espace de distribution : saisis-le à l’inscription.'],
  ['Puis-je résilier quand je veux ?', 'Oui. En mensuel, tu arrêtes quand tu veux depuis tes réglages et tu gardes l’accès jusqu’à la fin du mois payé. L’annuel couvre douze mois pour le prix de dix.'],
  ['Les chiffres sont-ils fiables ?', 'Le volume et le true peak suivent les normes ITU-R BS.1770 et EBU R128. Chaque master est mesuré à nouveau après traitement, et un export qui ne correspond pas à sa source n’est pas proposé.'],
  ['Qu’est-ce que je peux faire gratuitement ?', 'Analyser tes mixes, utiliser le Mix Doctor et le Reference Studio sans limite, écouter 5 masters ou corrections par mois et exporter 2 MP3.'],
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
    publicPlans().then((r) => {
      setPlans(r.plans)
      setOpen(r.payments_open)
      if (!r.payments_open) setChoice('free')  // paid plans cannot be chosen until payments open
    }).catch(() => setPlans([]))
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

  const price = (p: Plan) => (interval === 'month' ? p.month_cents : p.year_cents)

  return (
    <div lang="fr" className="min-h-screen">
      <header className="sticky top-0 z-20 border-b border-ink-700/80 bg-ink/85 backdrop-blur">
        <div className="mx-auto flex max-w-[1180px] items-center justify-between gap-4 px-5 py-3.5">
          <Link href="/" className="whitespace-nowrap font-display text-base font-bold sm:text-lg">souqsound <span className="text-amber">AUDIO LAB</span></Link>
          <nav aria-label="Accueil" className="flex items-center gap-1 text-sm sm:gap-5">
            <a href="#etapes" className="hidden text-fg-muted hover:text-fg sm:inline">Comment ça marche</a>
            <a href="#offres" className="hidden text-fg-muted hover:text-fg sm:inline">Offres</a>
            <a href="#questions" className="hidden text-fg-muted hover:text-fg md:inline">Questions</a>
            {signedIn
              ? <Link href="/dashboard" className="rounded-lg bg-amber px-4 py-2 font-semibold text-ink hover:bg-[#FFC35C]">Ouvrir le studio</Link>
              : (
                <>
                  <Link href="/login" className="whitespace-nowrap rounded-lg px-2 py-2 text-fg-muted hover:text-fg sm:px-3">Connexion</Link>
                  <a href="#inscription" onClick={() => setChoice('free')} className="whitespace-nowrap rounded-lg bg-amber px-3 py-2 font-semibold text-ink hover:bg-[#FFC35C] sm:px-4"><span className="sm:hidden">Essayer</span><span className="hidden sm:inline">Essayer gratuitement</span></a>
                </>
              )}
          </nav>
        </div>
      </header>

      <section className="mx-auto max-w-[1180px] px-5 pb-20 pt-14 md:pt-20">
        <div className="grid items-end gap-8 md:grid-cols-[1.25fr_1fr]">
          <h1 className="font-display text-[2.6rem] font-semibold leading-[1.02] tracking-[-0.02em] md:text-[4.4rem]">
            Ton mix entre.<br />Un master prêt pour les plateformes sort.
          </h1>
          <div className="md:pb-2">
            <p className="text-lg leading-relaxed text-fg-muted">
              Analyse, corrections et mastering dans ton navigateur. Chaque mesure est réelle, chaque traitement est
              vérifié, et ton fichier d’origine n’est jamais touché.
            </p>
            <div className="mt-6 flex flex-wrap gap-3">
              <a href="#inscription" onClick={() => setChoice('free')}
                className="rounded-lg bg-amber px-5 py-3 font-semibold text-ink hover:bg-[#FFC35C]">Essayer gratuitement</a>
              <a href="#offres" className="rounded-lg border border-ink-500 px-5 py-3 hover:bg-ink-700">Voir les offres</a>
            </div>
          </div>
        </div>
        <div className="mt-12 rounded-2xl border border-ink-600 bg-ink-800 p-4 md:p-6">
          <MasterSplit />
        </div>
        <ul className="mt-6 grid gap-x-8 gap-y-2 text-sm text-fg-muted sm:grid-cols-3">
          <li><span className="font-semibold text-fg">Ta cible de volume.</span> Atteinte à 0,1 LU près.</li>
          <li><span className="font-semibold text-fg">True peak respecté.</span> Mesuré à nouveau sur le fichier final.</li>
          <li><span className="font-semibold text-fg">Original intact.</span> Chaque traitement crée un nouveau fichier.</li>
        </ul>
      </section>

      <section id="etapes" className="scroll-mt-20 border-y border-ink-700 bg-ink-800/60">
        <div className="mx-auto max-w-[1180px] px-5 py-20">
          <h2 className="max-w-2xl font-display text-3xl font-semibold tracking-[-0.01em] md:text-4xl">Du mix au master, en cinq étapes</h2>
          <ol className="mt-10 grid gap-8 md:grid-cols-5 md:gap-5">
            {STEPS.map(([t, d], i) => (
              <li key={t} className="relative md:pt-10">
                <div className="flex items-center gap-3 md:absolute md:inset-x-0 md:top-0">
                  <span className="flex h-8 w-8 shrink-0 items-center justify-center rounded-full border border-amber font-display text-sm font-semibold text-amber">{i + 1}</span>
                  {i < STEPS.length - 1 && <span aria-hidden="true" className="hidden h-px flex-1 bg-ink-500 md:block" />}
                </div>
                <h3 className="mt-3 font-display text-lg font-semibold md:mt-0">{t}</h3>
                <p className="mt-2 text-sm leading-relaxed text-fg-muted">{d}</p>
              </li>
            ))}
          </ol>
          <div className="mt-14 grid gap-6 md:grid-cols-2">
            <div className="rounded-xl border border-ink-600 p-6">
              <h3 className="font-display text-xl font-semibold">Reference Studio</h3>
              <p className="mt-2 text-sm leading-relaxed text-fg-muted">
                Compare ton mix à un titre que tu aimes, à volume égal et zone par zone (sub, basses, médiums, aigus, air,
                largeur stéréo), puis masterise vers ce son.
              </p>
            </div>
            <div className="rounded-xl border border-ink-600 p-6">
              <h3 className="font-display text-xl font-semibold">Calibration de la pièce</h3>
              <p className="mt-2 text-sm leading-relaxed text-fg-muted">
                Mesure ta pièce avec un micro, repère ses résonances et écoute avec une correction qui ne touche jamais
                tes fichiers.
              </p>
            </div>
          </div>
        </div>
      </section>

      <section id="offres" className="mx-auto max-w-[1180px] scroll-mt-20 px-5 py-20">
        <div className="flex flex-wrap items-end justify-between gap-5">
          <div>
            <h2 className="font-display text-3xl font-semibold tracking-[-0.01em] md:text-4xl">Choisis ton offre</h2>
            <p className="mt-2 text-fg-muted">Prix TTC, sans engagement en mensuel.</p>
          </div>
          <div role="radiogroup" aria-label="Facturation" className="flex rounded-full border border-ink-500 p-1 text-sm">
            {(['month', 'year'] as const).map((i) => (
              <button key={i} role="radio" aria-checked={interval === i} onClick={() => setInterval_(i)}
                className={cn('rounded-full px-4 py-2 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-amber',
                  interval === i ? 'bg-fg font-semibold text-ink' : 'text-fg-muted hover:text-fg')}>
                {i === 'month' ? 'Mensuel' : 'Annuel, 2 mois offerts'}
              </button>
            ))}
          </div>
        </div>
        {!plans ? <p className="mt-8 text-fg-muted">Chargement des offres…</p> : plans.length === 0 ? (
          <p className="mt-8 text-fg-muted">Les offres ne se chargent pas pour le moment. Recharge la page dans un instant.</p>
        ) : (
          <div className="mt-10 grid gap-4 md:grid-cols-2 xl:grid-cols-4">
            {plans.map((p) => {
              const cents = price(p)
              const featured = p.id === 'member'
              return (
                <div key={p.id} className={cn('relative flex flex-col rounded-2xl border p-6',
                  featured ? 'border-amber bg-amber-deep' : 'border-ink-600 bg-ink-800')}>
                  {featured && (
                    <span className="absolute -top-3 left-6 rounded-full bg-amber px-3 py-0.5 text-xs font-semibold text-ink">Abonnés Souqsound</span>
                  )}
                  <h3 className="font-display text-xl font-semibold">{p.name}</h3>
                  <p className="mt-1 min-h-[2.5rem] text-sm text-fg-muted">{BLURB[p.id]}</p>
                  <div className="mt-5 flex items-baseline gap-1.5">
                    <span className="font-display text-4xl font-semibold tracking-[-0.02em]">{cents === 0 ? '0 €' : euros(cents)}</span>
                    <span className="text-sm text-fg-muted">{cents === 0 ? 'pour toujours' : interval === 'month' ? 'par mois' : 'par an'}</span>
                  </div>
                  <p className="mt-1 h-5 text-xs text-fg-faint">
                    {interval === 'year' && cents > 0 ? `soit ${euros(Math.round(cents / 12))} par mois` : ''}
                  </p>
                  <ul className="mt-5 flex flex-1 flex-col gap-2.5 text-sm">
                    {perks(p).map((x) => (
                      <li key={x} className="flex gap-2.5">
                        <svg className="mt-0.5 shrink-0 text-amber" width="16" height="16" viewBox="0 0 16 16" aria-hidden="true"><path d="m3.5 8.5 3 3 6-7" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round" /></svg>
                        {x}
                      </li>
                    ))}
                  </ul>
                  <Button className="mt-6" variant={featured ? 'primary' : 'outline'} onClick={() => pick(p.id)}>
                    {p.id === 'free' ? 'Commencer gratuitement' : open ? `Choisir ${p.name}` : 'Bientôt disponible'}
                  </Button>
                </div>
              )
            })}
          </div>
        )}
        {!open && plans && plans.length > 0 && (
          <p className="mt-5 text-sm text-fg-muted">Le paiement en ligne ouvre bientôt. Crée ton compte gratuit dès maintenant : tu passeras à une offre payante depuis ton espace.</p>
        )}
      </section>

      <section id="inscription" className="scroll-mt-20 border-t border-ink-700 bg-ink-800/60">
        <div className="mx-auto grid max-w-[1180px] gap-10 px-5 py-20 md:grid-cols-2">
          <div>
            <h2 className="font-display text-3xl font-semibold tracking-[-0.01em] md:text-4xl">
              {signedIn ? 'Ton abonnement' : 'Crée ton compte'}
            </h2>
            <p className="mt-3 max-w-md text-fg-muted">
              {paid && open
                ? 'Ton compte est créé tout de suite. Le paiement se fait ensuite sur la page sécurisée de Stripe : tes données de carte ne passent jamais par nos serveurs.'
                : 'Gratuit, sans carte bancaire. Tu pourras passer à une offre payante à tout moment depuis tes réglages.'}
            </p>
            {plans && plans.length > 0 && (
              <fieldset className="mt-8">
                <legend className="text-sm text-fg-muted">Offre choisie</legend>
                <div className="mt-2 flex flex-wrap gap-2">
                  {plans.filter((p) => p.id === 'free' || open).map((p) => (
                    <button key={p.id} type="button" onClick={() => { setChoice(p.id); setMsg(null) }} aria-pressed={choice === p.id}
                      className={cn('rounded-full border px-4 py-2 text-sm focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-amber',
                        choice === p.id ? 'border-amber bg-amber-deep text-amber' : 'border-ink-500 text-fg-muted hover:text-fg')}>
                      {p.name}{price(p) > 0 && <span className="ml-1.5 text-fg-faint">{euros(price(p))}</span>}
                    </button>
                  ))}
                </div>
              </fieldset>
            )}
          </div>
          <form onSubmit={submit} className="flex flex-col gap-4 rounded-2xl border border-ink-600 bg-ink p-6">
            {!signedIn && (
              <>
                <label htmlFor={ids.email} className="flex flex-col gap-1.5 text-sm text-fg-muted">Adresse e-mail
                  <Input id={ids.email} type="email" required autoComplete="email" value={email} onChange={(e) => setEmail(e.target.value)} />
                </label>
                <label htmlFor={ids.password} className="flex flex-col gap-1.5 text-sm text-fg-muted">Mot de passe
                  <Input id={ids.password} type="password" required minLength={8} autoComplete="new-password" value={password} onChange={(e) => setPassword(e.target.value)} />
                  <span className="text-xs text-fg-faint">8 caractères minimum.</span>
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
            <Button type="submit" disabled={busy || signedIn === null} className="min-h-[46px]">
              {busy ? 'Un instant…' : paid && open ? (signedIn ? 'Continuer vers le paiement' : 'Créer mon compte et payer') : signedIn ? 'Ouvrir le studio' : 'Créer mon compte gratuit'}
            </Button>
            {!signedIn && <p className="text-sm text-fg-muted">Déjà inscrit ? <Link href="/login" className="text-amber underline underline-offset-2">Se connecter</Link></p>}
          </form>
        </div>
      </section>

      <section id="questions" className="mx-auto max-w-[820px] scroll-mt-20 px-5 py-20">
        <h2 className="font-display text-3xl font-semibold tracking-[-0.01em] md:text-4xl">Questions fréquentes</h2>
        <div className="mt-8 divide-y divide-ink-600 border-y border-ink-600">
          {FAQ.map(([q, a]) => (
            <details key={q} className="group py-1">
              <summary className="flex cursor-pointer list-none items-center justify-between gap-4 rounded py-4 font-medium focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-amber [&::-webkit-details-marker]:hidden">
                {q}
                <span aria-hidden="true" className="text-xl leading-none text-amber transition-transform group-open:rotate-45">+</span>
              </summary>
              <p className="pb-5 pr-8 leading-relaxed text-fg-muted">{a}</p>
            </details>
          ))}
        </div>
      </section>

      <footer className="border-t border-ink-700">
        <div className="mx-auto flex max-w-[1180px] flex-wrap items-center justify-between gap-3 px-5 py-8 text-sm text-fg-faint">
          <span className="font-display font-semibold text-fg-muted">souqsound <span className="text-amber">AUDIO LAB</span></span>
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
