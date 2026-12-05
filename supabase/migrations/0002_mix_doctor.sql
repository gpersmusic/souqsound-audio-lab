-- Phase 2: Mix Doctor and the processing engine.

-- Job results (preview links, render validation, before/after comparison)
alter table audiolab.processing_jobs add column result jsonb;
alter table audiolab.processing_jobs drop constraint processing_jobs_kind_check;
alter table audiolab.processing_jobs add constraint processing_jobs_kind_check
  check (kind in ('analysis', 'preview', 'render', 'export', 'separation', 'room_analysis'));

-- Mix Doctor output stored with the report it was derived from
alter table audiolab.analysis_reports add column diagnosis jsonb;
alter table audiolab.mix_recommendations add column rec_key text;
alter table audiolab.mix_recommendations add column details jsonb;
create index mix_recommendations_report_idx on audiolab.mix_recommendations (report_id);
create unique index mix_recommendations_report_key_idx on audiolab.mix_recommendations (report_id, rec_key);

-- A render remembers the chain that produced it
alter table audiolab.audio_files add column chain_id uuid references audiolab.processing_chains (id) on delete set null;
create index audio_files_parent_idx on audiolab.audio_files (parent_file_id);
create index processing_chains_source_idx on audiolab.processing_chains (source_file_id);

-- Chains are versioned by inserting a new row (parent_chain_id); a name can be changed.
create policy chains_update on audiolab.processing_chains for update to authenticated
  using (owner_id = (select auth.uid())) with check (owner_id = (select auth.uid()));
grant update (name) on audiolab.processing_chains to authenticated;
