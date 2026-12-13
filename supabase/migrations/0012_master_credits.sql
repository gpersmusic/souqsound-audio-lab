-- Masters without a subscription: packs of master credits (single 5 EUR = 1, EP 15 EUR = 5,
-- album 25 EUR = 12) bought with Stripe Checkout in payment mode. Written only by the backend
-- from the signed Stripe webhook; users can read their own. A credit is spent by a master job
-- marked params.credit = '1'; a failed job gives its credit back (the balance is computed).
create table audiolab.credit_purchases (
  id uuid primary key default gen_random_uuid(),
  user_id uuid not null references audiolab.users (id) on delete cascade,
  pack text not null check (pack in ('single', 'ep', 'album')),
  credits integer not null check (credits > 0),
  stripe_session_id text not null unique check (char_length(stripe_session_id) <= 255),
  amount_cents integer,
  created_at timestamptz not null default now()
);
create index credit_purchases_user_idx on audiolab.credit_purchases (user_id);
alter table audiolab.credit_purchases enable row level security;
create policy credit_purchases_select_own on audiolab.credit_purchases
  for select to authenticated using (user_id = (select auth.uid()));
grant select on audiolab.credit_purchases to authenticated;
grant all on audiolab.credit_purchases to service_role;
