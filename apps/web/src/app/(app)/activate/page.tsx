'use client'
import Link from 'next/link'
import { useEffect, useId, useState } from 'react'
import { MachineList } from '@/components/plugins/machine-list'
import { ToolHero } from '@/components/studio/tool-hero'
import { Button } from '@/components/ui/button'
import { Card, CardHeader } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { ApiError } from '@/lib/api'
import { useI18n } from '@/lib/i18n/client'
import { approveCode, describeCode, PLUGIN_INFO, type Machines, type PendingCode } from '@/lib/plugins'

/** Opened by a plugin: confirms its code so this computer is signed in with the account. */
export default function ActivatePage() {
  const { t } = useI18n()
  const inputId = useId()
  const [code, setCode] = useState('')
  const [pending, setPending] = useState<PendingCode | null>(null)
  const [machines, setMachines] = useState<Machines | null>(null)
  const [error, setError] = useState<{ code: string; message: string } | null>(null)
  const [busy, setBusy] = useState(false)
  const [done, setDone] = useState<string | null>(null)

  async function look(c: string) {
    setError(null)
    setPending(null)
    setBusy(true)
    try {
      const p = await describeCode(c)
      setPending(p)
      setMachines({ machines: p.machines, max_activations: p.max_activations })
      if (p.status !== 'pending') setDone(p.machine_name)
    } catch (e) {
      setError(e instanceof ApiError ? { code: e.code, message: e.message } : { code: 'error', message: String(e) })
    } finally {
      setBusy(false)
    }
  }

  useEffect(() => {
    const c = new URLSearchParams(window.location.search).get('code') ?? ''
    if (c) {
      setCode(c)
      void look(c)
    }
  }, [])

  async function approve() {
    if (!pending) return
    setBusy(true)
    setError(null)
    try {
      const r = await approveCode(pending.user_code)
      setDone(r.machine_name)
    } catch (e) {
      setError(e instanceof ApiError ? { code: e.code, message: e.message } : { code: 'error', message: String(e) })
    } finally {
      setBusy(false)
    }
  }

  return (
    <div className="space-y-6">
      <ToolHero art="all" tag={t('Plugins')} title={t('Sign in a plugin')}>
        {t('Confirm the code shown in the plugin to sign this computer in with your account. One sign-in covers all the SouqSound plugins on the computer.')}
      </ToolHero>

      <Card>
        {done ? (
          <div className="space-y-2">
            <CardHeader title={t('Done: {name} is signed in', { name: done })} />
            <p className="text-sm text-fg-muted">{t('Go back to your DAW: the plugin unlocks within a few seconds.')}</p>
          </div>
        ) : (
          <div className="space-y-4">
            <CardHeader title={t('Code shown in the plugin')} />
            <form className="flex max-w-md flex-wrap items-end gap-3" onSubmit={(e) => { e.preventDefault(); void look(code) }}>
              <div className="flex flex-1 flex-col gap-1">
                <label htmlFor={inputId} className="text-xs text-fg-muted">{t('Code')}</label>
                <Input id={inputId} value={code} maxLength={16} autoComplete="off" autoCapitalize="characters" spellCheck={false}
                  className="font-mono text-lg tracking-[0.2em]" onChange={(e) => setCode(e.target.value.toUpperCase())} />
              </div>
              <Button type="submit" variant="outline" disabled={busy || code.replace(/[^A-Za-z0-9]/g, '').length !== 8}>{t('Check')}</Button>
            </form>
            {pending && (
              <div className="rounded-2xl border border-white/10 bg-white/[0.03] p-4">
                <p className="text-sm">{t('Sign in {plugin} on the computer “{name}” with your account?', { plugin: PLUGIN_INFO[pending.plugin].name, name: pending.machine_name })}</p>
                <p className="mt-1 text-xs text-fg-faint">{t('Check that the plugin shows the code {code}. If you did not start this, do not confirm.', { code: pending.user_code })}</p>
                <Button className="mt-3" disabled={busy} onClick={() => void approve()}>{busy ? t('Signing in…') : t('Sign in this computer')}</Button>
              </div>
            )}
            {error && (
              <p className="text-sm text-red-400">
                {error.message}{' '}
                {error.code === 'no_plugin' && <Link href="/downloads" className="text-brand hover:underline">{t('See the plugins')}</Link>}
              </p>
            )}
          </div>
        )}
      </Card>

      {machines && (
        <Card>
          <CardHeader title={t('Your computers')} />
          <MachineList data={machines} onChange={setMachines} />
        </Card>
      )}
    </div>
  )
}
