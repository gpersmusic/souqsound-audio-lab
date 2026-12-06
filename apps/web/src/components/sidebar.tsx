'use client'
import Link from 'next/link'
import { usePathname, useRouter } from 'next/navigation'
import { MonitoringToggle } from '@/components/room/monitoring-toggle'
import { createClient } from '@/lib/supabase/client'
import { cn } from '@/lib/utils'

export const NAV = [
  { href: '/dashboard', label: 'Dashboard' },
  { href: '/projects/new', label: 'New Project' },
  { href: '/mix-doctor', label: 'Mix Doctor' },
  { href: '/ai-correction', label: 'AI Correction' },
  { href: '/mastering', label: 'Mastering Studio' },
  { href: '/reference', label: 'Reference Studio' },
  { href: '/room', label: 'Room Calibration' },
  { href: '/export', label: 'Export Center' },
  { href: '/settings', label: 'Settings' },
]

export function Sidebar({ email }: { email: string | null }) {
  const path = usePathname()
  const router = useRouter()
  return (
    <nav aria-label="Main" className="flex w-full flex-col gap-1 border-b border-ink-700 p-4 md:min-h-screen md:w-60 md:border-b-0 md:border-r">
      <div className="px-3 pb-6 pt-1">
        <div className="flex items-center gap-2 font-display text-lg font-bold">
          <span aria-hidden="true" className="flex h-6 w-6 shrink-0 items-center justify-center rounded-md bg-brand">
            <svg width="14" height="14" viewBox="0 0 14 14"><path d="M2 8V6M5 11V3M8 9.5v-5M11 8V6" stroke="#07100C" strokeWidth="1.8" strokeLinecap="round" /></svg>
          </span>
          <span>souqsound <span className="text-brand">audio lab</span></span>
        </div>
        <div className="mt-1 text-xs text-fg-faint">Your Studio. Your Sound. Your Master.</div>
      </div>
      <div className="flex flex-wrap gap-1 md:flex-col">
        {NAV.map((n) => {
          const active = path === n.href || (n.href !== '/dashboard' && path.startsWith(n.href))
          return (
            <Link key={n.href} href={n.href}
              className={cn('flex items-center gap-2.5 rounded-lg px-3 py-2.5 text-sm',
                active ? 'bg-brand-deep text-brand' : 'text-fg-muted hover:bg-ink-700 hover:text-fg')}>
              <span className={cn('h-1.5 w-1.5 rounded-full', active ? 'bg-brand' : 'bg-ink-500')} />
              {n.label}
            </Link>
          )
        })}
      </div>
      <MonitoringToggle className="mt-4 md:mx-1" />
      <div className="mt-auto hidden px-3 pt-6 text-xs text-fg-faint md:block">
        <div className="truncate">{email}</div>
        <button className="mt-2 text-fg-muted hover:text-brand"
          onClick={async () => { await createClient().auth.signOut(); router.push('/login'); router.refresh() }}>
          Sign out
        </button>
      </div>
    </nav>
  )
}
