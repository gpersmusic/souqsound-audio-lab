'use client'
import { useEffect, useRef, useState, type ReactNode } from 'react'
import { cn } from '@/lib/utils'

/**
 * One line of the hero title whose wording rolls upward, one item at a time.
 * Decorative: the heading carries the full sentence for screen readers, so this is aria-hidden.
 * With reduced motion it stays on the first item; it also waits while off screen or in a hidden tab.
 */
export function RollingLine({ items, every = 2600, className }: { items: ReactNode[]; every?: number; className?: string }) {
  const [i, setI] = useState(0)
  const [snap, setSnap] = useState(false)
  const box = useRef<HTMLSpanElement>(null)
  const count = items.length

  useEffect(() => {
    const mq = window.matchMedia('(prefers-reduced-motion: reduce)')
    let visible = true
    let id: number | undefined
    const stop = () => { if (id !== undefined) window.clearInterval(id); id = undefined }
    const start = () => {
      stop()
      if (mq.matches) { setI(0); return }
      id = window.setInterval(() => {
        if (visible && !document.hidden) { setSnap(false); setI((n) => Math.min(n + 1, count)) }
      }, every)
    }
    const io = new IntersectionObserver(([e]) => { visible = e.isIntersecting })
    if (box.current) io.observe(box.current)
    mq.addEventListener('change', start)
    start()
    return () => { stop(); io.disconnect(); mq.removeEventListener('change', start) }
  }, [count, every])

  // the list ends with a copy of the first item: once it is reached, jump back to the real first one without moving
  const list = [...items, items[0]]
  return (
    <span ref={box} aria-hidden="true" className={cn('rolling-line inline-block h-[var(--roll-h)] overflow-hidden align-bottom', className)}>
      <span
        className={cn('flex flex-col', !snap && 'transition-transform duration-700 ease-[cubic-bezier(0.2,0.8,0.2,1)] motion-reduce:transition-none')}
        style={{ transform: `translateY(calc(var(--roll-h) * ${-i}))` }}
        onTransitionEnd={() => { if (i === count) { setSnap(true); setI(0) } }}>
        {list.map((item, k) => <span key={k} className="block h-[var(--roll-h)] whitespace-nowrap">{item}</span>)}
      </span>
    </span>
  )
}
