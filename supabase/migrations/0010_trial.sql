-- Free trial (Professional, 7 days): granted once per account. Anyone who has already held a
-- subscription has used their chance.
alter table audiolab.users add column trial_used boolean not null default false;
update audiolab.users set trial_used = true where plan_status is not null or stripe_subscription_id is not null;
