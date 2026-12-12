-- Lifetime plugin licences bought from the Plugins page (Stripe Checkout, payment mode).
-- Written only by the backend from the signed Stripe webhook; users can read their own.
create table audiolab.plugin_purchases (
  id uuid primary key default gen_random_uuid(),
  user_id uuid not null references audiolab.users (id) on delete cascade,
  product text not null check (product in ('bundle', 'master', 'mix_doctor', 'room', 'vocal_styles')),
  stripe_session_id text not null unique check (char_length(stripe_session_id) <= 255),
  amount_cents integer,
  souqsound_client boolean not null default false,
  created_at timestamptz not null default now()
);
create index plugin_purchases_user_idx on audiolab.plugin_purchases (user_id);
alter table audiolab.plugin_purchases enable row level security;
create policy plugin_purchases_select_own on audiolab.plugin_purchases
  for select to authenticated using (user_id = (select auth.uid()));
grant select on audiolab.plugin_purchases to authenticated;
grant all on audiolab.plugin_purchases to service_role;
