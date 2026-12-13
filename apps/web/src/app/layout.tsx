import type { Metadata } from 'next'
import localFont from 'next/font/local'
import { I18nProvider } from '@/lib/i18n/client'
import { dirOf } from '@/lib/i18n/config'
import { getLocale, getT } from '@/lib/i18n/server'
import './globals.css'

// The fonts are stored in the repository (src/fonts, from Fontsource, SIL Open Font License) so the
// build never needs to reach Google Fonts: a server that cannot would fail to build.
const inter = localFont({ src: '../fonts/inter-latin-wght-normal.woff2', weight: '100 900', variable: '--font-inter' })
const grotesk = localFont({ src: '../fonts/space-grotesk-latin-wght-normal.woff2', weight: '300 700', variable: '--font-grotesk' })
const mono = localFont({ src: '../fonts/jetbrains-mono-latin-wght-normal.woff2', weight: '100 800', variable: '--font-mono' })
const serif = localFont({
  src: [
    { path: '../fonts/instrument-serif-latin-400-normal.woff2', weight: '400', style: 'normal' },
    { path: '../fonts/instrument-serif-latin-400-italic.woff2', weight: '400', style: 'italic' },
  ],
  variable: '--font-serif',
})
// Arabic glyphs: the Latin faces above have none, so the browser falls back to this one letter by letter
const arabic = localFont({
  src: [
    { path: '../fonts/ibm-plex-sans-arabic-arabic-400-normal.woff2', weight: '400', style: 'normal' },
    { path: '../fonts/ibm-plex-sans-arabic-arabic-500-normal.woff2', weight: '500', style: 'normal' },
    { path: '../fonts/ibm-plex-sans-arabic-arabic-600-normal.woff2', weight: '600', style: 'normal' },
    { path: '../fonts/ibm-plex-sans-arabic-arabic-700-normal.woff2', weight: '700', style: 'normal' },
  ],
  variable: '--font-arabic',
})

export async function generateMetadata(): Promise<Metadata> {
  const t = await getT()
  return {
    title: 'Souqsound Audio Lab',
    description: t('Analysis, corrections and mastering for your tracks, in the browser.'),
  }
}

export default async function RootLayout({ children }: { children: React.ReactNode }) {
  const locale = await getLocale()
  return (
    <html lang={locale} dir={dirOf(locale)}
      className={`dark ${inter.variable} ${grotesk.variable} ${mono.variable} ${serif.variable} ${arabic.variable}`}>
      <body className="min-h-screen font-sans">
        <I18nProvider locale={locale}>{children}</I18nProvider>
      </body>
    </html>
  )
}
