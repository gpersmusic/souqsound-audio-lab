import type { Metadata } from 'next'
import { getT } from '@/lib/i18n/server'

export async function generateMetadata(): Promise<Metadata> {
  const t = await getT()
  return {
    title: t('Plugins · Souqsound Audio Lab'),
    description: t('Four plugins built on the same measurements as the Lab: master, diagnose your mix, correct your room and shape your vocals without leaving your session.'),
  }
}

export default function PluginsLayout({ children }: { children: React.ReactNode }) {
  return children
}
