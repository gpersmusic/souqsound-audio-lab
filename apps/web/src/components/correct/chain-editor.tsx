'use client'
import { ArrowDown, ArrowUp, Trash2 } from 'lucide-react'
import { useId } from 'react'
import type { ChainModule, ModuleSpec } from '@/lib/types'
import { useT } from '@/lib/i18n/client'
import { cn } from '@/lib/utils'

function ParamControl({ name, spec, value, onChange }: {
  name: string
  spec: ModuleSpec['params'][string]
  value: number
  onChange: (v: number) => void
}) {
  const isFreq = spec.unit === 'Hz'
  // frequencies are easier to set on a log slider
  const toSlider = (v: number) => (isFreq ? Math.log10(v) : v)
  const fromSlider = (s: number) => (isFreq ? Math.round(10 ** s) : s)
  const step = spec.integer ? 1 : isFreq ? 0.001 : (spec.max - spec.min) / 200
  const id = useId()
  const t = useT()
  return (
    <div className="grid grid-cols-[110px_minmax(0,1fr)_96px] items-center gap-3 text-sm">
      <label htmlFor={id} className="text-fg-muted">{spec.label ? t(spec.label) : name}</label>
      <input type="range" dir="ltr" aria-label={spec.label ? t(spec.label) : name} className="accent-brand"
        min={toSlider(spec.min)} max={toSlider(spec.max)} step={step} value={toSlider(value)}
        onChange={(e) => onChange(clamp(fromSlider(Number(e.target.value)), spec))} />
      <div className="flex items-center gap-1">
        <input id={id} type="number" dir="ltr" className="w-full rounded border border-ink-500 bg-ink px-2 py-1 text-right font-mono text-xs"
          min={spec.min} max={spec.max} step={spec.integer ? 1 : 'any'} value={round(value)}
          onChange={(e) => { const v = Number(e.target.value); if (Number.isFinite(v)) onChange(clamp(v, spec)) }} />
        <span className="w-8 text-[11px] text-fg-faint">{spec.unit}</span>
      </div>
    </div>
  )
}

const round = (v: number) => Math.round(v * 100) / 100
const clamp = (v: number, s: { min: number; max: number; integer: boolean }) => {
  const c = Math.min(s.max, Math.max(s.min, v))
  return s.integer ? Math.round(c) : c
}

export function ChainEditor({ chain, specs, onChange }: {
  chain: ChainModule[]
  specs: ModuleSpec[]
  onChange: (c: ChainModule[]) => void
}) {
  const t = useT()
  const byType = Object.fromEntries(specs.map((s) => [s.type, s]))
  const set = (i: number, m: ChainModule) => onChange(chain.map((x, j) => (j === i ? m : x)))
  const move = (i: number, d: number) => {
    const j = i + d
    if (j < 0 || j >= chain.length) return
    const c = [...chain]
    ;[c[i], c[j]] = [c[j], c[i]]
    onChange(c)
  }
  function add(type: string) {
    const s = byType[type]
    if (!s) return
    const params = Object.fromEntries(Object.entries(s.params).map(([k, p]) => [k, p.default]))
    onChange([...chain, { type, params, bypass: false }])
  }
  return (
    <div className="flex flex-col gap-3">
      {chain.length === 0 && <p className="text-sm text-fg-muted">{t('The chain is empty. Add a module or pick Mix Doctor suggestions.')}</p>}
      {chain.map((m, i) => {
        const s = byType[m.type]
        return (
          <div key={i} className={cn('rounded-lg border border-ink-500 p-3', m.bypass && 'opacity-60')}>
            <div className="mb-2 flex items-center justify-between gap-2">
              <div className="flex items-center gap-2 text-sm font-semibold">
                <span className="font-mono text-xs text-fg-faint">{i + 1}</span>{s?.label ? t(s.label) : m.type}
                {m.source && <span className="rounded bg-ink-600 px-1.5 py-0.5 text-[10px] font-normal text-fg-muted">{t('Mix Doctor')}</span>}
              </div>
              <div className="flex items-center gap-1">
                <label className="me-2 flex items-center gap-1.5 text-xs text-fg-muted">
                  <input type="checkbox" className="accent-brand" checked={m.bypass} onChange={(e) => set(i, { ...m, bypass: e.target.checked })} />
                  {t('Bypass')}
                </label>
                <button aria-label={t('Move up')} className="rounded p-1 hover:bg-ink-700" onClick={() => move(i, -1)}><ArrowUp size={14} /></button>
                <button aria-label={t('Move down')} className="rounded p-1 hover:bg-ink-700" onClick={() => move(i, 1)}><ArrowDown size={14} /></button>
                <button aria-label={t('Remove')} className="rounded p-1 hover:bg-ink-700" onClick={() => onChange(chain.filter((_, j) => j !== i))}><Trash2 size={14} /></button>
              </div>
            </div>
            {s && Object.keys(s.params).length > 0 && (
              <div className="flex flex-col gap-2">
                {Object.entries(s.params).map(([k, p]) => (
                  <ParamControl key={k} name={k} spec={p} value={m.params[k] ?? p.default}
                    onChange={(v) => set(i, { ...m, params: { ...m.params, [k]: v } })} />
                ))}
              </div>
            )}
          </div>
        )
      })}
      <select aria-label={t('Add a module')} className="min-h-[40px] w-fit rounded-lg border border-ink-500 bg-ink px-3 text-sm"
        value="" onChange={(e) => { add(e.target.value); e.target.value = '' }}>
        <option value="">+ {t('Add a module…')}</option>
        {specs.map((s) => <option key={s.type} value={s.type}>{t(s.label)}</option>)}
      </select>
    </div>
  )
}
