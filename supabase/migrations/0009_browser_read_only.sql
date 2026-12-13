-- The browser only reads the audiolab tables. Every write goes through the API, which
-- checks the input, the plan limits and the ownership itself.
--
-- Before this migration a signed-in browser could, with the public anon key, delete its
-- own projects directly (and with them, by cascade, its audio files and processing jobs,
-- which the plan limits count), or insert chains, room profiles, reference tracks and
-- mastering profiles that the API never checked. The site itself never does either.
revoke insert, delete on audiolab.projects from authenticated;
revoke insert, delete on audiolab.processing_chains from authenticated;
revoke insert, delete on audiolab.room_profiles from authenticated;
revoke insert, delete on audiolab.reference_tracks from authenticated;
revoke insert, update, delete on audiolab.mastering_profiles from authenticated;

-- the matching policies are no longer reachable; drop them so the intent is plain
drop policy if exists projects_insert on audiolab.projects;
drop policy if exists projects_delete on audiolab.projects;
drop policy if exists chains_insert on audiolab.processing_chains;
drop policy if exists chains_delete on audiolab.processing_chains;
drop policy if exists rooms_insert on audiolab.room_profiles;
drop policy if exists rooms_delete on audiolab.room_profiles;
drop policy if exists refs_insert on audiolab.reference_tracks;
drop policy if exists refs_delete on audiolab.reference_tracks;
drop policy if exists profiles_insert on audiolab.mastering_profiles;
drop policy if exists profiles_update on audiolab.mastering_profiles;
drop policy if exists profiles_delete on audiolab.mastering_profiles;

-- tables added later in this schema stay closed to the browser unless granted explicitly
alter default privileges in schema audiolab revoke all on tables from anon, authenticated;
alter default privileges in schema audiolab revoke all on functions from anon, authenticated, public;
