-- Subscriptions (Stripe). The plan is written only by the backend (from Stripe webhooks);
-- users can still update nothing but their display name.

alter table audiolab.users drop constraint users_plan_check;
update audiolab.users set plan = 'standard' where plan = 'pro';
alter table audiolab.users add constraint users_plan_check
  check (plan in ('free', 'member', 'standard', 'studio'));
alter table audiolab.users add column plan_interval text check (plan_interval in ('month', 'year'));
alter table audiolab.users add column plan_status text check (char_length(plan_status) <= 40);
alter table audiolab.users add column current_period_end timestamptz;
alter table audiolab.users add column stripe_customer_id text unique check (char_length(stripe_customer_id) <= 255);
alter table audiolab.users add column stripe_subscription_id text check (char_length(stripe_subscription_id) <= 255);

-- Each Stripe event is applied once (webhooks can be delivered more than once).
create table audiolab.billing_events (
  id text primary key check (char_length(id) <= 255),
  type text not null,
  user_id uuid references audiolab.users (id) on delete set null,
  received_at timestamptz not null default now()
);
alter table audiolab.billing_events enable row level security;  -- backend only: no policies, no grants
grant all on audiolab.billing_events to service_role;
