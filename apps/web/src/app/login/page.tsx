'use client'
import { useRouter } from 'next/navigation'
import { useState } from 'react'
import { Button } from '@/components/ui/button'
import { Input } from '@/components/ui/input'
import { createClient } from '@/lib/supabase/client'

export default function LoginPage() {
  const router = useRouter()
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
      return setMessage({ kind: 'info', text: 'Check your email to confirm your account, then sign in.' })
    }
    router.push('/dashboard')
    router.refresh()
  }

  return (
    <main className="flex min-h-screen items-center justify-center px-5">
      <div className="w-full max-w-sm">
        <div className="mb-8 text-center">
          <div className="font-display text-2xl font-bold">souqsound <span className="text-amber">AUDIO LAB</span></div>
          <div className="mt-1 text-sm text-fg-faint">Your Studio. Your Sound. Your Master.</div>
        </div>
        <form onSubmit={submit} className="card flex flex-col gap-4 p-6">
          <h1 className="font-display text-xl font-semibold">{mode === 'signin' ? 'Sign in' : 'Create account'}</h1>
          <label className="flex flex-col gap-1.5 text-sm text-fg-muted">Email
            <Input type="email" required autoComplete="email" value={email} onChange={(e) => setEmail(e.target.value)} />
          </label>
          <label className="flex flex-col gap-1.5 text-sm text-fg-muted">Password
            <Input type="password" required minLength={8} autoComplete={mode === 'signin' ? 'current-password' : 'new-password'}
              value={password} onChange={(e) => setPassword(e.target.value)} />
          </label>
          {message && (
            <p role="alert" className={message.kind === 'error' ? 'text-sm text-red-300' : 'text-sm text-amber-soft'}>{message.text}</p>
          )}
          <Button type="submit" disabled={busy}>{busy ? 'Please wait…' : mode === 'signin' ? 'Sign in' : 'Create account'}</Button>
          <button type="button" className="text-sm text-fg-muted hover:text-amber"
            onClick={() => setMode(mode === 'signin' ? 'signup' : 'signin')}>
            {mode === 'signin' ? 'No account yet? Create one' : 'Already have an account? Sign in'}
          </button>
        </form>
      </div>
    </main>
  )
}
