import { DiagnosedFiles } from '@/components/doctor/diagnosed-files'
import { getT } from '@/lib/i18n/server'

// per-user content behind sign-in: never prerender at build time
export const dynamic = 'force-dynamic'

export default function CorrectionPage() {
  const t = getT()
  return (
    <div className="flex flex-col gap-5">
      <div>
        <div className="label">{t('AI Correction')}</div>
        <h1 className="mt-1 font-display text-3xl font-semibold">{t('Correct a mix')}</h1>
        <p className="mt-1 max-w-3xl text-sm text-fg-muted">
          {t('Pick a file. Mix Doctor’s suggestions become a processing chain (EQ, filters, de-esser, mono bass, compressor, limiter) that you can adjust, preview against the original with matched loudness, and render to a new file that is measured again. Corrections come from fixed rules applied to the measurements, not from a trained model.')}
        </p>
      </div>
      <DiagnosedFiles target="correct" />
    </div>
  )
}
