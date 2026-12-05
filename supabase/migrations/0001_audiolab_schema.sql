-- Souqsound Audio Lab: core schema with Row Level Security.
--
-- Every table lives in the `audiolab` schema and carries owner_id = auth.users.id.
-- Rows that represent measurements or renders (audio_files, processing_jobs,
-- analysis_reports, export_history, ...) are written only by the backend's
-- service role, so a browser session can never forge a report or an export.
--
-- After applying: add `audiolab` to Project Settings > API > Exposed schemas.

create schema if not exists audiolab;
grant usage on schema audiolab to authenticated, service_role;
revoke all on schema audiolab from anon;

-- ---------------------------------------------------------------- helpers
create or replace function audiolab.touch_updated_at() returns trigger
language plpgsql set search_path = '' as $$
begin
  new.updated_at := now();
  return new;
end $$;

-- ------------------------------------------------------------------ users
create table audiolab.users (
  id uuid primary key references auth.users (id) on delete cascade,
  display_name text check (char_length(display_name) <= 120),
  plan text not null default 'free' check (plan in ('free', 'pro', 'studio')),
  created_at timestamptz not null default now(),
  updated_at timestamptz not null default now()
);

create or replace function audiolab.handle_new_auth_user() returns trigger
language plpgsql security definer set search_path = '' as $$
begin
  insert into audiolab.users (id, display_name)
  values (new.id, coalesce(new.raw_user_meta_data ->> 'display_name', split_part(new.email, '@', 1)))
  on conflict (id) do nothing;
  return new;
end $$;
revoke execute on function audiolab.handle_new_auth_user() from public, anon, authenticated;

create trigger audiolab_on_auth_user_created
  after insert on auth.users
  for each row execute function audiolab.handle_new_auth_user();

-- --------------------------------------------------------------- projects
create table audiolab.projects (
  id uuid primary key default gen_random_uuid(),
  owner_id uuid not null default auth.uid() references audiolab.users (id) on delete cascade,
  name text not null check (char_length(name) between 1 and 200),
  genre text check (char_length(genre) <= 80),
  notes text check (char_length(notes) <= 5000),
  status text not null default 'active' check (status in ('active', 'archived')),
  created_at timestamptz not null default now(),
  updated_at timestamptz not null default now(),
  unique (id, owner_id)
);
create index on audiolab.projects (owner_id, created_at desc);

-- ------------------------------------------------------------ audio_files
create table audiolab.audio_files (
  id uuid primary key default gen_random_uuid(),
  owner_id uuid not null references audiolab.users (id) on delete cascade,
  project_id uuid not null,
  role text not null check (role in ('original', 'reference', 'room_measurement', 'render', 'stem', 'export')),
  parent_file_id uuid references audiolab.audio_files (id) on delete set null,
  storage_key text not null unique,
  original_filename text not null check (char_length(original_filename) <= 255),
  declared_size_bytes bigint not null check (declared_size_bytes > 0),
  size_bytes bigint,
  sha256 text check (sha256 ~ '^[0-9a-f]{64}$'),
  format text check (format in ('wav', 'aiff', 'flac', 'mp3')),
  codec text,
  sample_rate integer check (sample_rate between 8000 and 384000),
  channels smallint check (channels between 1 and 2),
  bit_depth smallint,
  duration_seconds double precision check (duration_seconds > 0),
  status text not null default 'awaiting_upload'
    check (status in ('awaiting_upload', 'uploaded', 'ready', 'rejected', 'deleted')),
  rejection_code text,
  rejection_message text,
  created_at timestamptz not null default now(),
  updated_at timestamptz not null default now(),
  foreign key (project_id, owner_id) references audiolab.projects (id, owner_id) on delete cascade,
  unique (id, owner_id)
);
create index on audiolab.audio_files (owner_id, project_id, created_at desc);

-- -------------------------------------------------------- processing_jobs
create table audiolab.processing_jobs (
  id uuid primary key default gen_random_uuid(),
  owner_id uuid not null references audiolab.users (id) on delete cascade,
  audio_file_id uuid not null,
  kind text not null check (kind in ('analysis', 'render', 'export', 'separation', 'room_analysis')),
  status text not null default 'queued' check (status in ('queued', 'running', 'succeeded', 'failed', 'cancelled')),
  stage text,
  progress real not null default 0 check (progress between 0 and 1),
  error_code text,
  error_message text,
  params jsonb not null default '{}'::jsonb,
  settings_hash text,
  dsp_version text,
  created_at timestamptz not null default now(),
  started_at timestamptz,
  finished_at timestamptz,
  updated_at timestamptz not null default now(),
  foreign key (audio_file_id, owner_id) references audiolab.audio_files (id, owner_id) on delete cascade
);
create index on audiolab.processing_jobs (owner_id, created_at desc);
create index on audiolab.processing_jobs (audio_file_id);

-- ------------------------------------------------------- analysis_reports
create table audiolab.analysis_reports (
  id uuid primary key default gen_random_uuid(),
  owner_id uuid not null references audiolab.users (id) on delete cascade,
  audio_file_id uuid not null,
  job_id uuid references audiolab.processing_jobs (id) on delete set null,
  schema_version integer not null,
  dsp_version text not null,
  settings_hash text not null,
  integrated_lufs double precision,
  loudness_range_lu double precision,
  true_peak_dbtp double precision,
  sample_peak_dbfs double precision,
  rms_dbfs double precision,
  crest_factor_db double precision,
  plr_db double precision,
  correlation double precision,
  finding_count integer not null default 0,
  report jsonb not null,
  waveform_key text,
  created_at timestamptz not null default now(),
  foreign key (audio_file_id, owner_id) references audiolab.audio_files (id, owner_id) on delete cascade,
  unique (audio_file_id, dsp_version, settings_hash),
  unique (id, owner_id)
);
create index on audiolab.analysis_reports (owner_id, audio_file_id);

-- ---------------------------------------------------- mix_recommendations
create table audiolab.mix_recommendations (
  id uuid primary key default gen_random_uuid(),
  owner_id uuid not null references audiolab.users (id) on delete cascade,
  report_id uuid not null,
  issue_type text not null,
  severity text not null check (severity in ('info', 'low', 'medium', 'high')),
  freq_low_hz double precision,
  freq_high_hz double precision,
  parameter text,
  measured_value double precision,
  threshold_value double precision,
  unit text,
  explanation text not null,
  recommendation text,
  suggested_correction jsonb,
  status text not null default 'open' check (status in ('open', 'applied', 'dismissed')),
  created_at timestamptz not null default now(),
  updated_at timestamptz not null default now(),
  foreign key (report_id, owner_id) references audiolab.analysis_reports (id, owner_id) on delete cascade
);
create index on audiolab.mix_recommendations (owner_id, report_id);

-- ----------------------------------------------------- mastering_profiles
create table audiolab.mastering_profiles (
  id uuid primary key default gen_random_uuid(),
  owner_id uuid references audiolab.users (id) on delete cascade, -- null = built-in profile
  slug text,
  name text not null check (char_length(name) between 1 and 120),
  genre text,
  target_lufs double precision not null check (target_lufs between -30 and -5),
  ceiling_dbtp double precision not null check (ceiling_dbtp between -6 and 0),
  chain jsonb not null default '[]'::jsonb,
  created_at timestamptz not null default now(),
  updated_at timestamptz not null default now(),
  unique (owner_id, slug)
);
create index on audiolab.mastering_profiles (owner_id);

-- ------------------------------------------------------ processing_chains
create table audiolab.processing_chains (
  id uuid primary key default gen_random_uuid(),
  owner_id uuid not null default auth.uid() references audiolab.users (id) on delete cascade,
  project_id uuid not null,
  source_file_id uuid not null,
  parent_chain_id uuid references audiolab.processing_chains (id) on delete set null,
  name text check (char_length(name) <= 200),
  chain jsonb not null default '[]'::jsonb,
  chain_hash text,
  created_at timestamptz not null default now(),
  foreign key (project_id, owner_id) references audiolab.projects (id, owner_id) on delete cascade,
  foreign key (source_file_id, owner_id) references audiolab.audio_files (id, owner_id) on delete cascade,
  unique (id, owner_id)
);
create index on audiolab.processing_chains (owner_id, project_id, created_at desc);

-- ------------------------------------------------------------ room_profiles
create table audiolab.room_profiles (
  id uuid primary key default gen_random_uuid(),
  owner_id uuid not null default auth.uid() references audiolab.users (id) on delete cascade,
  name text not null check (char_length(name) between 1 and 200),
  measurement_file_id uuid,
  response jsonb,
  correction jsonb,
  created_at timestamptz not null default now(),
  updated_at timestamptz not null default now(),
  foreign key (measurement_file_id, owner_id) references audiolab.audio_files (id, owner_id) on delete set null (measurement_file_id)
);
create index on audiolab.room_profiles (owner_id);

-- --------------------------------------------------------- reference_tracks
create table audiolab.reference_tracks (
  id uuid primary key default gen_random_uuid(),
  owner_id uuid not null default auth.uid() references audiolab.users (id) on delete cascade,
  project_id uuid not null,
  audio_file_id uuid not null,
  title text check (char_length(title) <= 200),
  artist text check (char_length(artist) <= 200),
  analysis_report_id uuid references audiolab.analysis_reports (id) on delete set null,
  created_at timestamptz not null default now(),
  foreign key (project_id, owner_id) references audiolab.projects (id, owner_id) on delete cascade,
  foreign key (audio_file_id, owner_id) references audiolab.audio_files (id, owner_id) on delete cascade
);
create index on audiolab.reference_tracks (owner_id, project_id);

-- ---------------------------------------------------------- export_history
create table audiolab.export_history (
  id uuid primary key default gen_random_uuid(),
  owner_id uuid not null references audiolab.users (id) on delete cascade,
  project_id uuid not null,
  chain_id uuid,
  render_file_id uuid not null,
  format text not null check (format in ('wav', 'mp3', 'flac')),
  sample_rate integer not null,
  bit_depth smallint,
  integrated_lufs double precision,
  true_peak_dbtp double precision,
  validation jsonb not null,
  validated boolean not null default false,
  created_at timestamptz not null default now(),
  foreign key (project_id, owner_id) references audiolab.projects (id, owner_id) on delete cascade,
  foreign key (chain_id, owner_id) references audiolab.processing_chains (id, owner_id) on delete set null (chain_id),
  foreign key (render_file_id, owner_id) references audiolab.audio_files (id, owner_id) on delete cascade
);
create index on audiolab.export_history (owner_id, project_id, created_at desc);

-- -------------------------------------------------------- updated_at triggers
do $$
declare t text;
begin
  foreach t in array array['users', 'projects', 'audio_files', 'processing_jobs', 'mix_recommendations',
                           'mastering_profiles', 'room_profiles']
  loop
    execute format('create trigger touch_%1$s before update on audiolab.%1$I
                    for each row execute function audiolab.touch_updated_at()', t);
  end loop;
end $$;

-- ===================================================================== RLS
alter table audiolab.users enable row level security;
alter table audiolab.projects enable row level security;
alter table audiolab.audio_files enable row level security;
alter table audiolab.processing_jobs enable row level security;
alter table audiolab.analysis_reports enable row level security;
alter table audiolab.mix_recommendations enable row level security;
alter table audiolab.mastering_profiles enable row level security;
alter table audiolab.processing_chains enable row level security;
alter table audiolab.room_profiles enable row level security;
alter table audiolab.reference_tracks enable row level security;
alter table audiolab.export_history enable row level security;

-- users: read and update own row
create policy users_select on audiolab.users for select to authenticated using (id = (select auth.uid()));
create policy users_update on audiolab.users for update to authenticated
  using (id = (select auth.uid())) with check (id = (select auth.uid()));
grant select, update (display_name) on audiolab.users to authenticated;

-- projects: full CRUD on own rows
create policy projects_select on audiolab.projects for select to authenticated using (owner_id = (select auth.uid()));
create policy projects_insert on audiolab.projects for insert to authenticated with check (owner_id = (select auth.uid()));
create policy projects_update on audiolab.projects for update to authenticated
  using (owner_id = (select auth.uid())) with check (owner_id = (select auth.uid()));
create policy projects_delete on audiolab.projects for delete to authenticated using (owner_id = (select auth.uid()));
grant select, insert, delete on audiolab.projects to authenticated;
grant update (name, genre, notes, status) on audiolab.projects to authenticated;

-- read-only (written by the backend) tables
create policy audio_files_select on audiolab.audio_files for select to authenticated using (owner_id = (select auth.uid()));
grant select on audiolab.audio_files to authenticated;
create policy jobs_select on audiolab.processing_jobs for select to authenticated using (owner_id = (select auth.uid()));
grant select on audiolab.processing_jobs to authenticated;
create policy reports_select on audiolab.analysis_reports for select to authenticated using (owner_id = (select auth.uid()));
grant select on audiolab.analysis_reports to authenticated;
create policy exports_select on audiolab.export_history for select to authenticated using (owner_id = (select auth.uid()));
grant select on audiolab.export_history to authenticated;

-- recommendations: read own, change only the status
create policy recs_select on audiolab.mix_recommendations for select to authenticated using (owner_id = (select auth.uid()));
create policy recs_update on audiolab.mix_recommendations for update to authenticated
  using (owner_id = (select auth.uid())) with check (owner_id = (select auth.uid()));
grant select, update (status) on audiolab.mix_recommendations to authenticated;

-- mastering profiles: built-ins readable by all signed-in users, own ones CRUD
create policy profiles_select on audiolab.mastering_profiles for select to authenticated
  using (owner_id is null or owner_id = (select auth.uid()));
create policy profiles_insert on audiolab.mastering_profiles for insert to authenticated with check (owner_id = (select auth.uid()));
create policy profiles_update on audiolab.mastering_profiles for update to authenticated
  using (owner_id = (select auth.uid())) with check (owner_id = (select auth.uid()));
create policy profiles_delete on audiolab.mastering_profiles for delete to authenticated using (owner_id = (select auth.uid()));
grant select, insert, update, delete on audiolab.mastering_profiles to authenticated;

-- chains, room profiles, reference tracks: CRUD own. The composite foreign
-- keys (x_id, owner_id) guarantee referenced projects/files belong to the
-- same owner, so another user's ids cannot be attached.
create policy chains_select on audiolab.processing_chains for select to authenticated using (owner_id = (select auth.uid()));
create policy chains_insert on audiolab.processing_chains for insert to authenticated with check (owner_id = (select auth.uid()));
create policy chains_delete on audiolab.processing_chains for delete to authenticated using (owner_id = (select auth.uid()));
grant select, insert, delete on audiolab.processing_chains to authenticated;

create policy rooms_select on audiolab.room_profiles for select to authenticated using (owner_id = (select auth.uid()));
create policy rooms_insert on audiolab.room_profiles for insert to authenticated with check (owner_id = (select auth.uid()));
create policy rooms_update on audiolab.room_profiles for update to authenticated
  using (owner_id = (select auth.uid())) with check (owner_id = (select auth.uid()));
create policy rooms_delete on audiolab.room_profiles for delete to authenticated using (owner_id = (select auth.uid()));
grant select, insert, delete on audiolab.room_profiles to authenticated;
grant update (name) on audiolab.room_profiles to authenticated;

create policy refs_select on audiolab.reference_tracks for select to authenticated using (owner_id = (select auth.uid()));
create policy refs_insert on audiolab.reference_tracks for insert to authenticated with check (owner_id = (select auth.uid()));
create policy refs_delete on audiolab.reference_tracks for delete to authenticated using (owner_id = (select auth.uid()));
grant select, insert, delete on audiolab.reference_tracks to authenticated;

grant all on all tables in schema audiolab to service_role;
grant usage on all sequences in schema audiolab to service_role;

-- ------------------------------------------------- built-in mastering profiles
-- Targets only; processing chains are filled in with the Phase 3 engine.
insert into audiolab.mastering_profiles (owner_id, slug, name, genre, target_lufs, ceiling_dbtp) values
  (null, 'boom-bap', 'Hip-Hop / Boom Bap', 'hip-hop', -10, -1),
  (null, 'trap', 'Trap / Dirty South', 'trap', -9, -1),
  (null, 'modern-rap', 'Modern Rap', 'rap', -9, -1),
  (null, 'drill', 'Drill', 'drill', -9, -1),
  (null, 'rnb', 'R&B', 'rnb', -11, -1),
  (null, 'streaming', 'Streaming', null, -14, -1),
  (null, 'loud', 'Loud Master', null, -8, -1);
