'use client'
import Link from 'next/link'
import { useId } from 'react'
import { useT } from '@/lib/i18n/client'
import { cn } from '@/lib/utils'

/**
 * The Souqsound Audio Lab mark: a waveform that grows, then holds level at the top, as a master does
 * under its ceiling. The same drawing is the favicon (src/app/icon.svg).
 */
export function LogoMark({ size = 24, className }: { size?: number; className?: string }) {
  const id = useId()
  return (
    <svg width={size} height={size} viewBox="0 0 64 64" aria-hidden="true" className={cn('shrink-0', className)}>
      <defs>
        <linearGradient id={id} x1="0" y1="0" x2="1" y2="1">
          <stop offset="0" stopColor="#5BE8AC" />
          <stop offset="1" stopColor="#16A06A" />
        </linearGradient>
      </defs>
      <rect width="64" height="64" rx="16" fill={`url(#${id})`} />
      <rect x="11" y="25" width="6" height="14" rx="3" fill="#07100C" />
      <rect x="20" y="20" width="6" height="24" rx="3" fill="#07100C" />
      <rect x="29" y="14" width="6" height="36" rx="3" fill="#07100C" />
      <rect x="38" y="14" width="6" height="36" rx="3" fill="#07100C" />
      <rect x="47" y="14" width="6" height="36" rx="3" fill="#07100C" />
    </svg>
  )
}

/** The logo with its name. It always links to the homepage, wherever it appears. */
export function Logo({ className, size = 24 }: { className?: string; size?: number }) {
  const t = useT()
  return (
    <Link href="/" dir="ltr" aria-label={t('Souqsound Audio Lab, home')}
      className={cn('inline-flex items-center gap-2 whitespace-nowrap rounded-md font-display font-bold hover:opacity-90 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand', className)}>
      <LogoMark size={size} />
      <span>souqsound <span className="text-brand">audio lab</span></span>
    </Link>
  )
}
