import { notFound } from 'next/navigation'
import { Card } from '@/components/ui/card'

const SECTIONS: Record<string, { title: string; phase: number; text: string }> = {
  'mix-doctor': { title: 'Mix Doctor', phase: 2, text: 'Diagnosis of masking, mud, harshness, sibilance and over-compression, each with the frequency involved and a correction you can apply or adjust.' },
  'ai-correction': { title: 'AI Correction', phase: 2, text: 'Parametric and dynamic EQ, multiband compression, de-esser, transient shaper, stereo imaging, saturation and clipper, all non-destructive with bypass.' },
  mastering: { title: 'Mastering Studio', phase: 3, text: 'Genre profiles, configurable chain, custom LUFS target and true-peak ceiling, loudness-matched A/B.' },
  reference: { title: 'Reference Studio', phase: 4, text: 'Compare your mix with a commercial reference: spectral balance, low end, dynamics, loudness and width.' },
  room: { title: 'Room Calibration', phase: 5, text: 'Import measurement files, find room resonances, build a monitoring correction that never touches your exports.' },
  export: { title: 'Export Center', phase: 3, text: 'WAV and MP3 exports, re-opened and measured before they are offered for download.' },
}

export default function Section({ params }: { params: { section: string } }) {
  const s = SECTIONS[params.section]
  if (!s) notFound()
  return (
    <div className="max-w-2xl">
      <div className="label">{s.title}</div>
      <h1 className="mb-6 mt-1 font-display text-3xl font-semibold">Arrives in Phase {s.phase}</h1>
      <Card className="text-sm leading-relaxed text-fg-muted">
        {s.text} This screen stays empty until the processing behind it is built and validated, so nothing here is simulated.
      </Card>
    </div>
  )
}
