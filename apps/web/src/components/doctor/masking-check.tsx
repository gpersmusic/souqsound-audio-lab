'use client'
import { useState } from 'react'
import { Button } from '@/components/ui/button'
import { api, ApiError } from '@/lib/api'
import type { AudioFile } from '@/lib/types'
import { fmt } from '@/lib/utils'

type Result = {
  regions: { freq_low_hz: number; freq_high_hz: number; centre_hz: number; level_a_dbfs: number; level_b_dbfs: number }[]
  rule: string
}
const hz = (f: number) => (f >= 1000 ? `${fmt(f / 1000, 1)} kHz` : `${fmt(f, 0)} Hz`)

/** Frequency overlap between two separately uploaded parts of a song. */
export function MaskingCheck({ files }: { files: AudioFile[] }) {
  const [a, setA] = useState('')
  const [b, setB] = useState('')
  const [res, setRes] = useState<Result | null>(null)
  const [error, setError] = useState<string | null>(null)
  if (files.length < 2) {
    return <p className="text-sm text-fg-muted">Upload two parts of a song (for example the beat and the vocal) to check where they fight for the same frequencies.</p>
  }
  async function run() {
    setError(null)
    setRes(null)
    try {
      setRes(await api<Result>('/v1/masking', { method: 'POST', body: JSON.stringify({ file_a: a, file_b: b }) }))
    } catch (e) {
      setError(e instanceof ApiError ? e.message : 'Comparison failed.')
    }
  }
  const sel = 'min-h-[40px] min-w-0 flex-1 rounded-lg border border-ink-500 bg-ink px-3 text-sm'
  const nameOf = (id: string) => files.find((f) => f.id === id)?.original_filename ?? ''
  return (
    <div className="flex flex-col gap-3">
      <div className="flex flex-wrap gap-2">
        <select aria-label="First part" className={sel} value={a} onChange={(e) => setA(e.target.value)}>
          <option value="">First part…</option>
          {files.map((f) => <option key={f.id} value={f.id}>{f.original_filename}</option>)}
        </select>
        <select aria-label="Second part" className={sel} value={b} onChange={(e) => setB(e.target.value)}>
          <option value="">Second part…</option>
          {files.filter((f) => f.id !== a).map((f) => <option key={f.id} value={f.id}>{f.original_filename}</option>)}
        </select>
        <Button onClick={() => void run()} disabled={!a || !b || a === b}>Compare</Button>
      </div>
      {error && <p className="text-sm text-red-300">{error}</p>}
      {res && (res.regions.length === 0
        ? <p className="text-sm text-fg-muted">No contested bands: the two parts do not compete strongly at the same frequencies.</p>
        : (
          <ul className="flex flex-col gap-1.5 text-sm">
            {res.regions.map((r, i) => (
              <li key={i}>
                <span className="font-semibold">{hz(r.freq_low_hz)} – {hz(r.freq_high_hz)}</span>
                <span className="text-fg-muted"> · strongest around {hz(r.centre_hz)} ({nameOf(a)} {fmt(r.level_a_dbfs)} dBFS, {nameOf(b)} {fmt(r.level_b_dbfs)} dBFS)</span>
              </li>
            ))}
            <li className="mt-1 text-xs text-fg-faint">
              Contested means {res.rule}. A small cut on the less important part in that range usually lets the other one through.
            </li>
          </ul>
        ))}
    </div>
  )
}
