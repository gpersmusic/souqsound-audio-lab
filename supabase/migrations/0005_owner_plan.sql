-- The platform owner: a plan with every right and no billing. It is never sold;
-- it is given by hand with:
--   update audiolab.users set plan = 'owner', plan_status = null, plan_interval = null,
--     current_period_end = null where id = (select id from auth.users where email = '<owner e-mail>');
alter table audiolab.users drop constraint users_plan_check;
alter table audiolab.users add constraint users_plan_check
  check (plan in ('free', 'member', 'standard', 'studio', 'owner'));
