import { redirect } from 'next/navigation'
import { AudioGuard } from '@/components/audio-guard'
import { Sidebar } from '@/components/sidebar'
import { createClient } from '@/lib/supabase/server'

export default async function AppLayout({ children }: { children: React.ReactNode }) {
  const supabase = createClient()
  const { data: { user } } = await supabase.auth.getUser()
  if (!user) redirect('/login')
  return (
    <div className="flex min-h-screen flex-col md:flex-row">
      <AudioGuard />
      <Sidebar email={user.email ?? null} />
      <main className="mx-auto w-full min-w-0 max-w-[1240px] flex-1 px-5 py-7 md:px-8">{children}</main>
    </div>
  )
}
