# Souqsound Audio Lab

**Your Studio. Your Sound. Your Master.**

Browser-based audio analysis, mix correction and mastering for independent producers.
This repository holds **Phase 1**: architecture, authentication, dashboard, upload,
waveform player and a real, validated audio analyzer.

Nothing in this app is simulated. Every number on a report is measured from the
uploaded samples, and a job is only marked successful after its output passes
validation. Features from later phases show an "arrives in Phase N" page until
they are built and tested.

## What Phase 1 measures

| Measurement | Method |
| --- | --- |
| Integrated, momentary, short-term loudness | ITU-R BS.1770-4, EBU Tech 3341 |
| Loudness range (LRA) | EBU Tech 3342 |
| True peak | 4x polyphase oversampling (2x at 88.2/96 kHz), BS.1770-4 Annex 2 |
| Sample peak, RMS, crest factor, PLR, DC offset | per channel and combined |
| Spectrum and tonal balance | Welch PSD, 32768-point Hann, 1/6-octave bands |
| Stereo | correlation (overall, per 400 ms, below 150 Hz), balance, side/mid, mono fold-down |
| Defects | clipped runs, inter-sample overs, leading/trailing/internal silence, loudest peaks |

Validation (all automated, see `packages/dsp/tests`):

- EBU Tech 3341 cases 1-5 at 44.1, 48 and 96 kHz: within ±0.1 LU.
- EBU Tech 3342 LRA cases 1-4: within ±1 LU.
- Independent cross-checks: pyloudnorm (±0.05 LU) and FFmpeg `ebur128` (integrated ±0.1 LU, true peak ±0.2 dB).
- Known signals: inter-sample-peak sine (fs/4 at 45°), sines at 5 sample rates, square waves, impulses,
  white and pink noise, identical / inverted / uncorrelated stereo, DC, clipping, silence.
- Format handling: bit-exact WAV/AIFF/FLAC decoding, MP3 gapless trim, rejection of non-audio, Ogg and 6-channel files.
- Determinism: the same file always yields a byte-identical report.

## Layout

```
apps/web/            Next.js 14 + TypeScript + Tailwind + WaveSurfer.js + Recharts
services/engine/     FastAPI job API + RQ worker (one image, two commands)
packages/dsp/        souqlab_dsp: pure, deterministic measurement code + test-signal suite
supabase/            config, migrations (audiolab schema + RLS), RLS tests
scripts/             local start scripts, backend test runner
```

## Run it on your own computer (no accounts needed)

You need **Docker Desktop** (running) and **Node.js 20+**.

Windows (PowerShell, in the repository folder):

```powershell
powershell -ExecutionPolicy Bypass -File scripts\start-local.ps1
```

macOS / Linux:

```bash
./scripts/start-local.sh
```

The script starts a local Supabase (auth + Postgres, with the migration applied),
then builds and starts the web app, API, worker and Redis. Open
http://localhost:3000, create an account (local only, no email confirmation) and
upload a WAV. Uploaded audio is stored in `./data/storage`.

Stop: `docker compose down` then `npx supabase stop`.

## Use a hosted Supabase project instead

1. Create a Supabase project, open its SQL editor and run `supabase/migrations/0001_audiolab_schema.sql`.
2. Project Settings > API > Exposed schemas: add `audiolab`.
3. Copy `.env.example` to `.env` and fill in the project URL, anon key and the
   session-pooler connection string. Set `PUBLIC_SUPABASE_URL` only if the browser
   must use a different URL than the containers.
4. `docker compose up --build -d`

## Put it online (Hostinger VPS)

One command on a fresh Ubuntu VPS sets up Docker, HTTPS (Caddy), the web app,
the API, the worker and Redis: see [deploy/HOSTINGER.md](deploy/HOSTINGER.md)
and `docker-compose.prod.yml`.

## Tests

```bash
python -m venv .venv && . .venv/bin/activate
pip install -e 'packages/dsp[test]' -e 'services/engine[test]'
(cd packages/dsp && pytest -q)          # DSP accuracy suite (needs ffmpeg)
bash supabase/tests/run_rls_tests.sh    # migration + RLS isolation (needs Postgres 15+)
bash scripts/test-backend.sh            # upload -> queue -> worker -> report (Postgres + Redis)
(cd apps/web && npm ci && npm run type-check && npm run build)
```

## Storage

`STORAGE_BACKEND=local` keeps files on disk and serves them through HMAC-signed,
expiring links from the API. `STORAGE_BACKEND=s3` targets any S3-compatible store
(Backblaze B2's S3 API) with presigned URLs; it has not been tested against a live
bucket yet.
