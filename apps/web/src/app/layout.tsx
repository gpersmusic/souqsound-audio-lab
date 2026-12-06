import type { Metadata } from 'next'
import { IBM_Plex_Sans_Arabic, Instrument_Serif, Inter, JetBrains_Mono, Space_Grotesk } from 'next/font/google'
import { I18nProvider } from '@/lib/i18n/client'
import { dirOf } from '@/lib/i18n/config'
import { getLocale, getT } from '@/lib/i18n/server'
import './globals.css'

const inter = Inter({ subsets: ['latin'], variable: '--font-inter' })
const grotesk = Space_Grotesk({ subsets: ['latin'], variable: '--font-grotesk' })
const mono = JetBrains_Mono({ subsets: ['latin'], variable: '--font-mono' })
const serif = Instrument_Serif({ subsets: ['latin'], weight: '400', style: ['normal', 'italic'], variable: '--font-serif' })
// Arabic glyphs: the Latin faces above have none, so the browser falls back to this one letter by letter
const arabic = IBM_Plex_Sans_Arabic({ subsets: ['arabic'], weight: ['400', '500', '600', '700'], variable: '--font-arabic' })

export function generateMetadata(): Metadata {
  const t = getT()
  return {
    title: 'Souqsound Audio Lab',
    description: t('Analysis, corrections and mastering for your tracks, in the browser.'),
  }
}

export default function RootLayout({ children }: { children: React.ReactNode }) {
  const locale = getLocale()
  return (
    <html lang={locale} dir={dirOf(locale)}
      className={`dark ${inter.variable} ${grotesk.variable} ${mono.variable} ${serif.variable} ${arabic.variable}`}>
      <body className="min-h-screen font-sans">
        <I18nProvider locale={locale}>{children}</I18nProvider>
      </body>
    </html>
  )
}
