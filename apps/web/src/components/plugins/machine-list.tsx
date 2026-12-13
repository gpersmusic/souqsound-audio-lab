'use client'
import { useState } from 'react'
import { Button } from '@/components/ui/button'
import { ApiError } from '@/lib/api'
import { useI18n } from '@/lib/i18n/client'
import { removeMachine, type Machines } from '@/lib/plugins'

/** The computers where the plugins are signed in, each with a button to remove it. */
export function MachineList({ data, onChange }: { data: Machines; onChange: (m: Machines) => void }) {
  const { t, date } = useI18n()
  const [busy, setBusy] = useState<string | null>(null)
  const [error, setError] = useState<string | null>(null)

  async function remove(id: string) {
    setBusy(id)
    setError(null)
    try {
      onChange(await removeMachine(id))
    } catch (e) {
      setError(e instanceof ApiError ? e.message : String(e))
    } finally {
      setBusy(null)
    }
  }

  if (!data.machines.length) return <p className="text-sm text-fg-muted">{t('No computer yet: open a plugin in your DAW and click “Se connecter”.')}</p>
  return (
    <div>
      <ul className="divide-y divide-white/[0.06]">
        {data.machines.map((m) => (
          <li key={m.id} className="flex flex-wrap items-center justify-between gap-3 py-3">
            <div>
              <div className="font-medium">{m.name}</div>
              <div className="text-xs text-fg-faint">{t('Signed in {date} · last check {last}', { date: date(m.activated_at), last: date(m.last_seen_at) })}</div>
            </div>
            <Button variant="outline" disabled={busy !== null} onClick={() => void remove(m.id)}>
              {busy === m.id ? t('Removing…') : t('Remove')}
            </Button>
          </li>
        ))}
      </ul>
      <p className="mt-2 text-xs text-fg-faint">{t('{n} of {max} computers. A removed computer stops working at its next check (within a day when it is online).', { n: data.machines.length, max: data.max_activations })}</p>
      {error && <p className="mt-2 text-sm text-red-400">{error}</p>}
    </div>
  )
}
