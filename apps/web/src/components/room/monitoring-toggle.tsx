'use client'
import { useEffect, useState } from 'react'
import { onMonitoringChange, readMonitoring, saveMonitoring, type Monitoring } from '@/lib/monitoring'
import { cn } from '@/lib/utils'

/** On/off for the room correction applied to the Lab's players. Shown only once a room profile was chosen. */
export function MonitoringToggle({ className }: { className?: string }) {
  const [m, setM] = useState<Monitoring | null>(null)
  useEffect(() => {
    setM(readMonitoring())
    return onMonitoringChange(() => setM(readMonitoring()))
  }, [])
  if (!m) return null
  return (
    <button type="button" role="switch" aria-checked={m.enabled}
      onClick={() => saveMonitoring({ ...m, enabled: !m.enabled })}
      title={`Room correction: ${m.name}. Listening only, never applied to files.`}
      className={cn('flex items-center gap-2 rounded-lg border px-3 py-2 text-left text-xs',
        m.enabled ? 'border-amber text-amber' : 'border-ink-500 text-fg-muted hover:text-fg', className)}>
      <span className={cn('h-2 w-2 shrink-0 rounded-full', m.enabled ? 'bg-amber' : 'bg-ink-500')} />
      <span className="min-w-0">
        <span className="block font-semibold">Room correction {m.enabled ? 'on' : 'off'}</span>
        <span className="block truncate text-fg-faint">{m.name}</span>
      </span>
    </button>
  )
}
