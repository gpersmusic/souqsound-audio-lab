import { DiagnosedFiles } from '@/components/doctor/diagnosed-files'
import { getT } from '@/lib/i18n/server'
import { ToolHero } from '@/components/studio/tool-hero'

// per-user content behind sign-in: never prerender at build time
export const dynamic = 'force-dynamic'

export default async function MixDoctorPage() {
  const t = await getT()
  return (
    <div className="flex flex-col gap-5">
      <ToolHero art="mix_doctor" tag={t('Mix Doctor')} title={t('Diagnosed mixes')}>
        {t('Every analysed file is checked for boom, mud, boxiness, harshness, a dull top end, sub rumble, narrow resonances, sharp sibilance, a wide low end, phase problems and over-limiting. Each issue shows what was measured and the threshold it crossed. To check masking between two parts (a beat and a vocal, a kick and a bass), upload both to a project and compare them there.')}
      </ToolHero>
      <DiagnosedFiles target="file" />
    </div>
  )
}
