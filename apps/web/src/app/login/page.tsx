'use client'
import { useRouter } from 'next/navigation'
import { LanguageSwitcher } from '@/components/language-switcher'
import { Logo } from '@/components/logo'
import { useT } from '@/lib/i18n/client'
import { useState } from 'react'
import { Button } from '@/components/ui/button'
import { Input } from '@/components/ui/input'
import { createClient } from '@/lib/supabase/client'

export default function LoginPage() {
  const router = useRouter()
  const t = useT()
  const [mode, setMode] = useState<'signin' | 'signup'>('signin')
  const [email, setEmail] = useState('')
  const [password, setPassword] = useState('')
  const [busy, setBusy] = useState(false)
  const [message, setMessage] = useState<{ kind: 'error' | 'info'; text: string } | null>(null)

  async function submit(e: React.FormEvent) {
    e.preventDefault()
    setBusy(true)
    setMessage(null)
    const supabase = createClient()
    const res = mode === 'signin'
      ? await supabase.auth.signInWithPassword({ email, password })
      : await supabase.auth.signUp({ email, password })
    setBusy(false)
    if (res.error) return setMessage({ kind: 'error', text: res.error.message })
    if (mode === 'signup' && !res.data.session) {
      return setMessage({ kind: 'info', text: t('Check your email to confirm your account, then sign in.') })
    }
    // only our own activation page is accepted as a return address
    const next = new URLSearchParams(window.location.search).get('next') ?? ''
    router.push(/^\/activate(\?code=[A-Za-z0-9-]{0,16})?$/.test(next) ? next : '/dashboard')
    router.refresh()
  }

  return (
    <main className="relative flex min-h-screen items-center justify-center px-5">
      <LanguageSwitcher className="absolute end-5 top-5" />
      <div className="w-full max-w-sm">
        <div className="mb-8 text-center">
          <Logo className="text-2xl" size={32} />
          <div className="mt-1 text-sm text-fg-faint">{t('Your Studio. Your Sound. Your Master.')}</div>
        </div>
        <form onSubmit={submit} className="card flex flex-col gap-4 p-6">
          <h1 className="font-display text-xl font-semibold">{mode === 'signin' ? t('Sign in') : t('Create account')}</h1>
          <label className="flex flex-col gap-1.5 text-sm text-fg-muted">{t('Email')}
            <Input type="email" required autoComplete="email" value={email} onChange={(e) => setEmail(e.target.value)} />
          </label>
          <label className="flex flex-col gap-1.5 text-sm text-fg-muted">{t('Password')}
            <Input type="password" required minLength={8} autoComplete={mode === 'signin' ? 'current-password' : 'new-password'}
              value={password} onChange={(e) => setPassword(e.target.value)} />
          </label>
          {message && (
            <p role="alert" className={message.kind === 'error' ? 'text-sm text-red-300' : 'text-sm text-brand-soft'}>{message.text}</p>
          )}
          <Button type="submit" disabled={busy}>{busy ? t('Please wait…') : mode === 'signin' ? t('Sign in') : t('Create account')}</Button>
          <button type="button" className="text-sm text-fg-muted hover:text-brand"
            onClick={() => setMode(mode === 'signin' ? 'signup' : 'signin')}>
            {mode === 'signin' ? t('No account yet? Create one') : t('Already have an account? Sign in')}
          </button>
        </form>
      </div>
    </main>
  )
}
