export type Project = { id: string; name: string; genre: string | null; created_at: string }

export type AudioFile = {
  id: string
  project_id: string
  original_filename: string
  status: 'awaiting_upload' | 'uploaded' | 'ready' | 'rejected' | 'deleted'
  format: string | null
  codec: string | null
  sample_rate: number | null
  channels: number | null
  bit_depth: number | null
  duration_seconds: number | null
  size_bytes: number | null
  rejection_message: string | null
  created_at: string
  role?: 'original' | 'reference' | 'room_measurement' | 'render' | 'master' | 'stem' | 'export'
  parent_file_id?: string | null
  chain_id?: string | null
}

export type Job = {
  id: string
  audio_file_id: string
  status: 'queued' | 'running' | 'succeeded' | 'failed' | 'cancelled'
  stage: string | null
  progress: number
  error_code: string | null
  error_message: string | null
  report_id?: string | null
  kind?: 'analysis' | 'preview' | 'render' | 'master' | 'export' | 'room_analysis'
  result?: Record<string, any> | null
}

export type Finding = {
  code: string
  severity: 'info' | 'low' | 'medium' | 'high'
  title: string
  detail: string
  measured?: number
  threshold?: number
  unit?: string
  times_seconds?: number[]
}

type N = number | null

export type Report = {
  schema_version: number
  dsp_version: string
  settings_hash: string
  file: { format: string | null; codec: string | null; bit_depth: N; sample_rate: number; channels: number; duration_seconds: number }
  loudness: {
    integrated_lufs: N
    integrated_note: string | null
    loudness_range_lu: N
    max_momentary_lufs: N
    max_short_term_lufs: N
  }
  peaks: {
    true_peak_dbtp: N
    true_peak_per_channel_dbtp: N[]
    oversampling: number
    sample_peak_dbfs: N
    loudest_events: { time_seconds: number; true_peak_dbtp: number }[]
  }
  levels: { rms_dbfs: N; crest_factor_db: N; dc_offset_dbfs: N[]; rms_per_channel_dbfs: N[] }
  dynamics: { loudness_range_lu: N; plr_db: N; crest_factor_db: N }
  spectrum: {
    method: string
    band_centers_hz: number[]
    band_levels_dbfs: N[]
    side_band_levels_dbfs: N[] | null
    tonal_balance: Record<string, { range_hz: [number, number]; level_dbfs: N; share_db: N }>
    spectral_centroid_hz: N
  }
  stereo: null | {
    correlation: N
    low_band_correlation: N
    min_window_correlation: N
    negative_correlation_share: N
    balance_db: N
    side_to_mid_db: N
    mono_fold_down_db: N
  }
  defects: {
    clipping: { event_count: number; clipped_samples: number }
    silence: { leading_seconds: N; trailing_seconds: N; internal: { start_seconds: number; end_seconds: number }[]; is_digital_silence: boolean }
  }
  timeseries: {
    hop_seconds: number
    momentary_lufs: N[]
    momentary_lufs_start_seconds: number
    short_term_lufs: N[]
    short_term_lufs_start_seconds: number
    true_peak_dbtp: N[]
  }
  findings: Finding[]
  validation: { passed: boolean; errors: string[] }
}

export type Severity = 'info' | 'low' | 'medium' | 'high'

export type ChainModule = {
  type: string
  params: Record<string, number>
  bypass: boolean
  id?: string
  source?: string
}

export type ModuleSpec = {
  type: string
  label: string
  params: Record<string, { min: number; max: number; default: number; unit: string; label: string; integer: boolean }>
}

/** A row of audiolab.mix_recommendations */
export type Recommendation = {
  id: string
  report_id: string
  rec_key: string | null
  issue_type: string
  severity: Severity
  freq_low_hz: number | null
  freq_high_hz: number | null
  parameter: string | null
  measured_value: number | null
  threshold_value: number | null
  unit: string | null
  explanation: string
  recommendation: string | null
  suggested_correction: { type: string; params: Record<string, number> } | null
  details: { title: string; times_seconds?: number[] | null } | null
  status: 'open' | 'applied' | 'dismissed'
}

export type Diagnosis = {
  version: number
  settings_hash: string
  bandwidth_limit_hz: number
  notes: string[]
  spectrum_trend: { band_centers_hz: number[]; trend_dbfs: (number | null)[]; deviation_db: (number | null)[] }
  measurements: Record<string, any>
}

export type PreviewResult = {
  chain_id: string
  start_seconds: number
  duration_seconds: number
  original_url: string
  processed_url: string
  original: { integrated_lufs: number | null; true_peak_dbtp: number | null; sample_peak_dbfs: number | null }
  processed: { integrated_lufs: number | null; true_peak_dbtp: number | null; sample_peak_dbfs: number | null }
  loudness_match_db: number | null
  modules: Record<string, any>[]
}

export type RenderResult = {
  render_file_id: string
  report_id: string
  chain_id: string
  validation: Record<string, boolean>
  warnings: string[]
  modules: Record<string, any>[]
  comparison: null | {
    metrics: Record<string, { before: number | null; after: number | null; change: number | null }>
    issues: { issue_type: string; title: string; unit: string | null; before: number | null; after: number | null; still_flagged: boolean }[]
    new_issues: { issue_type: string; title: string }[]
  }
}

/** A mastering profile: a built-in one (slug) or one the user saved (id). */
export type MasterProfile = {
  slug?: string
  id?: string
  name: string
  genre?: string | null
  based_on?: string | null
  note?: string
  target_lufs: number
  ceiling_dbtp: number
  limiter_release_ms: number
  chain: ChainModule[]
}

export type MasterReport = {
  input_lufs: number
  target_lufs: number
  achieved_lufs: number | null
  ceiling_dbtp: number
  true_peak_dbtp: number | null
  loudness_range_lu: number | null
  loudness_gain_db: number
  iterations: { gain_db: number; lufs: number | null }[]
  limiter: { max_gain_reduction_db: number; mean_gain_reduction_db: number; share_over_1db: number; passes: number }
  modules: Record<string, any>[]
  checks: Record<string, boolean>
  passed: boolean
  warnings: string[]
  settings_hash: string
  dsp_version: string
}

export type MasterResult = {
  master_file_id: string
  report_id: string
  chain_id: string
  profile: string | null
  profile_name: string
  master: MasterReport
  validation: Record<string, boolean>
  comparison: RenderResult['comparison']
}
