-- Plugin sign-in and licences.
-- A plugin asks for a code (plugin_auth_codes), the user approves it on the site while
-- signed in, and the computer is recorded in plugin_activations (3 per account). The
-- plugin then holds a licence signed with the key in plugin_license_key, which it checks
-- offline and refreshes online. Only the backend writes these tables.
create table audiolab.plugin_auth_codes (
  id uuid primary key default gen_random_uuid(),
  device_hash text not null unique check (char_length(device_hash) = 64),
  user_code text not null unique check (char_length(user_code) = 9),
  machine_id text not null check (char_length(machine_id) between 16 and 128),
  machine_name text not null check (char_length(machine_name) between 1 and 120),
  plugin text not null check (plugin in ('master', 'mix_doctor', 'room', 'vocal_styles')),
  status text not null default 'pending' check (status in ('pending', 'approved', 'consumed')),
  user_id uuid references audiolab.users (id) on delete cascade,
  created_at timestamptz not null default now(),
  expires_at timestamptz not null
);
alter table audiolab.plugin_auth_codes enable row level security;
revoke all on audiolab.plugin_auth_codes from anon, authenticated;
grant all on audiolab.plugin_auth_codes to service_role;

create table audiolab.plugin_activations (
  id uuid primary key default gen_random_uuid(),
  user_id uuid not null references audiolab.users (id) on delete cascade,
  machine_id text not null check (char_length(machine_id) between 16 and 128),
  machine_name text not null check (char_length(machine_name) between 1 and 120),
  created_at timestamptz not null default now(),
  last_seen_at timestamptz not null default now(),
  revoked_at timestamptz,
  unique (user_id, machine_id)
);
create index plugin_activations_user_idx on audiolab.plugin_activations (user_id);
alter table audiolab.plugin_activations enable row level security;
create policy plugin_activations_select_own on audiolab.plugin_activations
  for select to authenticated using (user_id = (select auth.uid()));
revoke all on audiolab.plugin_activations from anon, authenticated;
grant select on audiolab.plugin_activations to authenticated;
grant all on audiolab.plugin_activations to service_role;

-- The licence signing key (RSA, PKCS#1 v1.5 with SHA-256). One row; no policy, so only
-- the backend's service connection can read it. The public modulus is built into the plugins.
create table audiolab.plugin_license_key (
  id smallint primary key default 1 check (id = 1),
  n text not null,
  e integer not null default 65537,
  d text not null,
  created_at timestamptz not null default now()
);
alter table audiolab.plugin_license_key enable row level security;
revoke all on audiolab.plugin_license_key from anon, authenticated;
grant all on audiolab.plugin_license_key to service_role;
