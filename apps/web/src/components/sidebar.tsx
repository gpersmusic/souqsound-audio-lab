'use client'
import Link from 'next/link'
import { usePathname, useRouter } from 'next/navigation'
import { createClient } from '@/lib/supabase/client'
import { cn } from '@/lib/utils'

export const NAV = [
  { href: '/dashboard', label: 'Dashboard' },
  { href: '/projects/new', label: 'New Project' },
  { href: '/mix-doctor', label: 'Mix Doctor', phase: 2 },
  { href: '/ai-correction', label: 'AI Correction', phase: 2 },
  { href: '/mastering', label: 'Mastering Studio', phase: 3 },
  { href: '/reference', label: 'Reference Studio', phase: 4 },
  { href: '/room', label: 'Room Calibration', phase: 5 },
  { href: '/export', label: 'Export Center', phase: 3 },
  { href: '/settings', label: 'Settings' },
]

export function Sidebar({ email }: { email: string | null }) {
  const path = usePathname()
  const router = useRouter()
  return (
    <nav aria-label="Main" className="flex w-full flex-col gap-1 border-b border-ink-700 p-4 md:min-h-screen md:w-60 md:border-b-0 md:border-r">
      <div className="px-3 pb-6 pt-1">
        <div className="font-display text-lg font-bold tracking-wide">
          souqsound <span className="text-amber">AUDIO LAB</span>
        </div>
        <div className="mt-1 text-xs text-fg-faint">Your Studio. Your Sound. Your Master.</div>
      </div>
      <div className="flex flex-wrap gap-1 md:flex-col">
        {NAV.map((n) => {
          const active = path === n.href || (n.href !== '/dashboard' && path.startsWith(n.href))
          return (
            <Link key={n.href} href={n.href}
              className={cn('flex items-center gap-2.5 rounded-lg px-3 py-2.5 text-sm',
                active ? 'bg-amber-deep text-amber' : 'text-fg-muted hover:bg-ink-700 hover:text-fg')}>
              <span className={cn('h-1.5 w-1.5 rounded-full', active ? 'bg-amber' : 'bg-ink-500')} />
              {n.label}
              {n.phase && <span className="ml-auto text-[10px] text-fg-faint">P{n.phase}</span>}
            </Link>
          )
        })}
      </div>
      <div className="mt-auto hidden px-3 pt-6 text-xs text-fg-faint md:block">
        <div className="truncate">{email}</div>
        <button className="mt-2 text-fg-muted hover:text-amber"
          onClick={async () => { await createClient().auth.signOut(); router.push('/login'); router.refresh() }}>
          Sign out
        </button>
      </div>
    </nav>
  )
}
