import { tk } from './translate'

/**
 * Fixed English texts sent by the API (module and parameter names, genre profiles, reference regions,
 * job stages, severities). Listed here so the coverage check knows they need a translation; the
 * pages pass them through t(). Texts the API builds with numbers in them (Mix Doctor explanations,
 * error messages) are shown as sent.
 */
export const BACKEND_KEYS = [
  // severities and file roles
  tk('high'), tk('medium'), tk('low'), tk('info'), tk('render'), tk('master'), tk('export'),
  // compare-view labels
  tk('Original'), tk('original'), tk('corrected'), tk('Reference'), tk('reference'), tk('your mix'),
  // download buttons
  tk('Download'), tk('Download WAV'), tk('Download WAV (32-bit float)'),
  // job stages
  tk('queued'), tk('decoding'), tk('analyzing'), tk('measuring'), tk('measuring the room'), tk('processing'),
  tk('mastering'), tk('encoding'), tk('writing'), tk('verifying'), tk('done'), tk('failed'),
  // processing modules and their parameters
  tk('Gain'), tk('DC offset removal (5 Hz high-pass)'), tk('High-pass filter'), tk('Low-pass filter'), tk('Bell EQ'),
  tk('Low shelf'), tk('High shelf'), tk('Compressor'), tk('De-esser'), tk('Mono bass'), tk('Stereo width'),
  tk('True-peak limiter'), tk('Frequency'), tk('Order (6 dB/oct each)'), tk('Q'), tk('Threshold'), tk('Ratio'),
  tk('Attack'), tk('Release'), tk('Knee'), tk('Make-up gain'), tk('Dry/wet'), tk('Max reduction'), tk('Amount'),
  tk('Width'), tk('Ceiling'), tk('Look-ahead'),
  // mastering profiles
  tk('Streaming, balanced'), tk('Matches the level most streaming services play at, so nothing is turned down and the dynamics stay intact.'),
  tk('Pop'), tk('Dense and bright, with a little air on top.'),
  tk('Hip-hop / Boom bap'), tk('Punchy drums with room to breathe; the low end is centred.'),
  tk('Trap'), tk('Loud, with the 808 kept mono so it hits the same on phones, cars and clubs.'),
  tk('Modern rap'), tk('Loud and forward, with a centred low end so the kick and 808 stay solid on any system.'),
  tk('Drill'), tk('Tight and aggressive: fast compression, mono sliding 808.'),
  tk('R&B'), tk('Smooth and warm, keeping the vocal dynamics.'),
  tk('Electronic / Club'), tk('Very loud for club play. Expect the limiter to work hard: check the gain reduction below.'),
  tk('Rock'), tk('Glued and forward, keeping the snare\'s punch.'),
  tk('Arabic pop / Raï / Chaabi'), tk('Present vocals and percussion at a competitive level, without squashing the darbuka transients.'),
  tk('Acoustic / Jazz / Classical'), tk('Keeps the natural dynamics. The limiter should barely touch it.'),
  tk('Loud master'), tk('As loud as it gets with this chain. Check the gain reduction and compare level-matched before choosing it.'),
  // reference studio
  tk('Sub'), tk('Bass'), tk('Low mids'), tk('Mids'), tk('Upper mids'), tk('Highs'), tk('Air'),
  tk('more than the reference'), tk('less than the reference'), tk('close to the reference'),
  tk('above the band limit of one of the files'), tk('no content'),
  tk('Integrated loudness'), tk('True peak'), tk('Max short-term loudness'), tk('Loudness range'), tk('Peak to loudness (PLR)'),
  tk('Crest factor'), tk('Quiet parts (short-term, 10th percentile)'), tk('LU below loudness'), tk('L/R correlation'),
  tk('Low-end correlation (below 150 Hz)'), tk('Side to mid'),
  // room calibration
  tk('1/6 octave (display), 1/24 octave below 300 Hz (resonances and correction)'),
]
