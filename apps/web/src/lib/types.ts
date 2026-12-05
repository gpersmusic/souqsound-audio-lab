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
