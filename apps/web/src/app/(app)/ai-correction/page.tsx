import { DiagnosedFiles } from '@/components/doctor/diagnosed-files'
import { getT } from '@/lib/i18n/server'
import { ToolHero } from '@/components/studio/tool-hero'

// per-user content behind sign-in: never prerender at build time
export const dynamic = 'force-dynamic'

export default async function CorrectionPage() {
  const t = await getT()
  return (
    <div className="flex flex-col gap-5">
      <ToolHero art="mix_doctor" tag={t('AI Correction')} title={t('Correct a mix')}>
        {t('Pick a file. Mix Doctor’s suggestions become a processing chain (EQ, filters, de-esser, mono bass, compressor, limiter) that you can adjust, preview against the original with matched loudness, and render to a new file that is measured again. Corrections come from fixed rules applied to the measurements, not from a trained model.')}
      </ToolHero>
      <DiagnosedFiles target="correct" />
    </div>
  )
}
