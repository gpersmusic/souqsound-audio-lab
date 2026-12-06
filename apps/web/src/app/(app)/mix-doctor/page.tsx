import { DiagnosedFiles } from '@/components/doctor/diagnosed-files'
import { getT } from '@/lib/i18n/server'

// per-user content behind sign-in: never prerender at build time
export const dynamic = 'force-dynamic'

export default function MixDoctorPage() {
  const t = getT()
  return (
    <div className="flex flex-col gap-5">
      <div>
        <div className="label">{t('Mix Doctor')}</div>
        <h1 className="mt-1 font-display text-3xl font-semibold">{t('Diagnosed mixes')}</h1>
        <p className="mt-1 max-w-3xl text-sm text-fg-muted">
          {t('Every analysed file is checked for boom, mud, boxiness, harshness, a dull top end, sub rumble, narrow resonances, sharp sibilance, a wide low end, phase problems and over-limiting. Each issue shows what was measured and the threshold it crossed. To check masking between two parts (a beat and a vocal, a kick and a bass), upload both to a project and compare them there.')}
        </p>
      </div>
      <DiagnosedFiles target="file" />
    </div>
  )
}
