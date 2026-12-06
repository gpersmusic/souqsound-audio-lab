'use client'
import { useEffect, useState } from 'react'
import { onMonitoringChange, readMonitoring, saveMonitoring, type Monitoring } from '@/lib/monitoring'
import { useT } from '@/lib/i18n/client'
import { cn } from '@/lib/utils'

/** On/off for the room correction applied to the Lab's players. Shown only once a room profile was chosen. */
export function MonitoringToggle({ className }: { className?: string }) {
  const t = useT()
  const [m, setM] = useState<Monitoring | null>(null)
  useEffect(() => {
    setM(readMonitoring())
    return onMonitoringChange(() => setM(readMonitoring()))
  }, [])
  if (!m) return null
  return (
    <button type="button" role="switch" aria-checked={m.enabled}
      onClick={() => saveMonitoring({ ...m, enabled: !m.enabled })}
      title={t('Room correction: {name}. Listening only, never applied to files.', { name: m.name })}
      className={cn('flex items-center gap-2 rounded-lg border px-3 py-2 text-start text-xs',
        m.enabled ? 'border-brand text-brand' : 'border-ink-500 text-fg-muted hover:text-fg', className)}>
      <span className={cn('h-2 w-2 shrink-0 rounded-full', m.enabled ? 'bg-brand' : 'bg-ink-500')} />
      <span className="min-w-0">
        <span className="block font-semibold">{m.enabled ? t('Room correction on') : t('Room correction off')}</span>
        <span className="block truncate text-fg-faint">{m.name}</span>
      </span>
    </button>
  )
}
