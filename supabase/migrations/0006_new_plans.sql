-- New offers (Artist, Professional, Partner), on the same tiers as Masterchannel.
-- 'member', 'standard' and 'studio' are no longer sold but stay valid for existing subscribers.
alter table audiolab.users drop constraint users_plan_check;
alter table audiolab.users add constraint users_plan_check
  check (plan in ('free', 'artist', 'professional', 'partner', 'member', 'standard', 'studio', 'owner'));
