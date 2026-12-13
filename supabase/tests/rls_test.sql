-- RLS tests: user A must never see or attach user B's rows.
\set ON_ERROR_STOP on
insert into auth.users (id, email) values
  ('00000000-0000-0000-0000-00000000000a', 'a@example.test'),
  ('00000000-0000-0000-0000-00000000000b', 'b@example.test');

-- the auth trigger created profile rows
do $$ begin
  assert (select count(*) from audiolab.users) = 2, 'profiles not created by trigger';
end $$;

-- backend (service role) creates B's project, file, report
set role service_role;
insert into audiolab.projects (id, owner_id, name) values ('10000000-0000-0000-0000-00000000000b', '00000000-0000-0000-0000-00000000000b', 'B project');
insert into audiolab.audio_files (id, owner_id, project_id, role, storage_key, original_filename, declared_size_bytes)
  values ('20000000-0000-0000-0000-00000000000b', '00000000-0000-0000-0000-00000000000b', '10000000-0000-0000-0000-00000000000b', 'original', 'k/b', 'b.wav', 100);
insert into audiolab.analysis_reports (owner_id, audio_file_id, schema_version, dsp_version, settings_hash, report)
  values ('00000000-0000-0000-0000-00000000000b', '20000000-0000-0000-0000-00000000000b', 1, '0.1.0', 'x', '{}');
-- and A's project and mastering profile (since 0009 the browser only reads)
insert into audiolab.projects (id, owner_id, name) values ('10000000-0000-0000-0000-00000000000a', '00000000-0000-0000-0000-00000000000a', 'A project');
insert into audiolab.mastering_profiles (owner_id, name, target_lufs, ceiling_dbtp)
  values ('00000000-0000-0000-0000-00000000000a', 'A profile', -12, -1);
reset role;

-- user A
set role authenticated;
set request.jwt.claim.sub = '00000000-0000-0000-0000-00000000000a';

do $$ begin
  assert (select count(*) from audiolab.projects) = 1, 'A sees projects that are not hers';
  assert (select count(*) from audiolab.audio_files) = 0, 'A sees B audio files';
  assert (select count(*) from audiolab.analysis_reports) = 0, 'A sees B reports';
  assert (select count(*) from audiolab.users) = 1, 'A sees other users';
  -- built-in profiles live in code since 0003; A sees only the profiles A saved
  assert (select count(*) from audiolab.mastering_profiles) = 1, 'A does not see exactly her own profile';
end $$;

-- since 0009 the browser cannot write these tables at all (the API does it)
do $$ begin
  begin
    insert into audiolab.projects (name) values ('direct');
    raise exception 'FAIL: browser could insert a project';
  exception when insufficient_privilege then null;
  end;
  begin
    delete from audiolab.projects where id = '10000000-0000-0000-0000-00000000000a';
    raise exception 'FAIL: browser could delete its project (and reset its usage by cascade)';
  exception when insufficient_privilege then null;
  end;
  begin
    insert into audiolab.mastering_profiles (owner_id, name, target_lufs, ceiling_dbtp)
      values ('00000000-0000-0000-0000-00000000000a', 'direct', -12, -1);
    raise exception 'FAIL: browser could insert a mastering profile';
  exception when insufficient_privilege then null;
  end;
  begin
    insert into audiolab.room_profiles (owner_id, name) values ('00000000-0000-0000-0000-00000000000a', 'direct');
    raise exception 'FAIL: browser could insert a room profile';
  exception when insufficient_privilege then null;
  end;
end $$;

-- A cannot create a project owned by B
do $$ begin
  begin
    insert into audiolab.projects (owner_id, name) values ('00000000-0000-0000-0000-00000000000b', 'forged');
    raise exception 'FAIL: forged owner insert succeeded';
  exception when insufficient_privilege then null;
  end;
end $$;

-- A cannot write reports or audio files (backend only)
do $$ begin
  begin
    insert into audiolab.analysis_reports (owner_id, audio_file_id, schema_version, dsp_version, settings_hash, report)
      values ('00000000-0000-0000-0000-00000000000a', '20000000-0000-0000-0000-00000000000b', 1, 'x', 'x', '{}');
    raise exception 'FAIL: browser could insert a report';
  exception when insufficient_privilege then null;
  end;
  begin
    insert into audiolab.audio_files (owner_id, project_id, role, storage_key, original_filename, declared_size_bytes)
      values ('00000000-0000-0000-0000-00000000000a', '10000000-0000-0000-0000-00000000000a', 'original', 'k/a', 'a.wav', 1);
    raise exception 'FAIL: browser could insert an audio file';
  exception when insufficient_privilege then null;
  end;
end $$;

-- A cannot attach B's audio file to a chain in A's project (composite FK)
do $$ begin
  begin
    insert into audiolab.processing_chains (project_id, source_file_id) values
      ('10000000-0000-0000-0000-00000000000a', '20000000-0000-0000-0000-00000000000b');
    raise exception 'FAIL: attached another user''s file';
  exception when insufficient_privilege or foreign_key_violation then null;
  end;
end $$;

-- A cannot update or delete B's project (silently affects 0 rows)
update audiolab.projects set name = 'hacked' where id = '10000000-0000-0000-0000-00000000000b';
reset role;
do $$ begin
  assert (select name from audiolab.projects where id = '10000000-0000-0000-0000-00000000000b') = 'B project',
    'B project was modified by A';
end $$;

-- anon sees nothing at all
set role anon;
do $$ begin
  begin
    perform 1 from audiolab.projects;
    raise exception 'FAIL: anon can read projects';
  exception when insufficient_privilege then null;
  end;
end $$;
reset role;
select 'RLS tests passed' as result;
