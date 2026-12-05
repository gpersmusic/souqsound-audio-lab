-- Phase 3: Mastering Studio and Export Center.

-- Mastering jobs and their output files
alter table audiolab.processing_jobs drop constraint processing_jobs_kind_check;
alter table audiolab.processing_jobs add constraint processing_jobs_kind_check
  check (kind in ('analysis', 'preview', 'render', 'master', 'export', 'separation', 'room_analysis'));
alter table audiolab.audio_files drop constraint audio_files_role_check;
alter table audiolab.audio_files add constraint audio_files_role_check
  check (role in ('original', 'reference', 'room_measurement', 'render', 'master', 'stem', 'export'));

-- Built-in profiles now live in the DSP package (souqlab_dsp.master.PROFILES) with their
-- full chains; the target-only placeholders seeded in 0001 are removed. Users' own saved
-- profiles stay in this table.
delete from audiolab.mastering_profiles where owner_id is null;
alter table audiolab.mastering_profiles add column limiter_release_ms double precision not null default 80
  check (limiter_release_ms between 5 and 1000);
alter table audiolab.mastering_profiles add column based_on text check (char_length(based_on) <= 64);
