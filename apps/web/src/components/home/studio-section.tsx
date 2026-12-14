'use client'
import { useEffect, useState } from 'react'
import { useI18n } from '@/lib/i18n/client'
import { detectDesktopOS, STUDIO_DOWNLOAD, type DesktopOS } from '@/lib/studio-app'
import { cn } from '@/lib/utils'
import shot from './studio-daw.webp'

const OS_NAME: Record<DesktopOS, string> = { windows: 'Windows', macos: 'macOS' }

/** Home page: SouqSound Studio, the free DAW with the plugins built in, and its download. */
export function StudioSection() {
  const { t } = useI18n()
  const [os, setOs] = useState<DesktopOS | null>(null)
  useEffect(() => setOs(detectDesktopOS()), [])
  // the visitor's system first
  const order: DesktopOS[] = os === 'macos' ? ['macos', 'windows'] : ['windows', 'macos']

  return (
    <section id="daw" className="scroll-mt-20 border-t border-ink-700 bg-ink-800/60">
      <div className="mx-auto max-w-[1180px] px-5 py-20">
        <div className="text-center">
          <span className="inline-flex rounded-full bg-brand-deep px-3 py-1 text-xs font-semibold text-brand">{t('Free · Windows and macOS')}</span>
          <h2 className="mt-4 font-serif text-4xl leading-tight md:text-5xl">{t('{name}, our free DAW', { name: 'SouqSound Studio' })}</h2>
          <p className="mx-auto mt-2 max-w-2xl text-fg-muted">{t('Record your voice and your instruments, mix with the SouqSound plugins already built in, and export your song. Everything works together, nothing else to install.')}</p>
        </div>

        <figure className="mx-auto mt-10 max-w-5xl overflow-hidden rounded-2xl border border-ink-600 shadow-[0_30px_80px_-30px_rgba(61,220,151,0.35)]">
          {/* eslint-disable-next-line @next/next/no-img-element -- a static screenshot, served as is */}
          <img src={shot.src} width={shot.width} height={shot.height} loading="lazy" dir="ltr"
            alt={t('SouqSound Studio: a song with a voice track and the Keys, Beats, Strings and Synth instruments')} className="block h-auto w-full" />
        </figure>

        <ul className="mx-auto mt-8 grid max-w-4xl gap-4 text-sm sm:grid-cols-3">
          <li className="rounded-xl border border-ink-600 p-4"><span className="font-semibold">{t('Record')}</span><p className="mt-1 text-fg-muted">{t('Your voice from the microphone, your melodies from a MIDI keyboard or the on-screen keyboard.')}</p></li>
          <li className="rounded-xl border border-ink-600 p-4"><span className="font-semibold">{t('Produce')}</span><p className="mt-1 text-fg-muted">{t('Keys, Beats, Strings, Chop, Synth and Pads, with Vocal Styles, Mix Doctor, Room and Master as effects.')}</p></li>
          <li className="rounded-xl border border-ink-600 p-4"><span className="font-semibold">{t('Export it')}</span><p className="mt-1 text-fg-muted">{t('A WAV of your song, ready for mastering in the Lab. Publishing to the stores is coming for subscribers.')}</p></li>
        </ul>

        <div className="mt-8 flex flex-wrap justify-center gap-3">
          {order.map((o, i) => (
            <a key={o} href={STUDIO_DOWNLOAD[o]}
              className={cn('inline-flex min-h-[44px] items-center rounded-full px-6 font-semibold',
                i === 0 ? 'bg-brand text-ink hover:bg-[#6BE8B1]' : 'border border-white/15 hover:bg-white/5')}>
              {t('Download for {os}', { os: OS_NAME[o] })}
            </a>
          ))}
        </div>
        <p className="mt-3 text-center text-xs text-fg-faint">{t('Free, version in beta. The plugins in your plan work after signing in with your account. The installers are not signed yet: see the install steps on the Downloads page.')}</p>
      </div>
    </section>
  )
}
