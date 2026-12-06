-- SmartNest: add the "operator" role and stop admins from changing other admins.
-- Run once in Supabase > SQL Editor (after supabase_roles.sql). Safe to run again.

alter table public.user_roles drop constraint if exists user_roles_role_check;
alter table public.user_roles add constraint user_roles_role_check
  check (role in ('admin','operator','guest','device'));

-- admins can edit operators/guests/devices only; admin rows can never be changed from the website
drop policy if exists "admin changes other users roles" on public.user_roles;
create policy "admin changes other users roles" on public.user_roles for update to authenticated
  using (public.app_role() = 'admin' and role <> 'admin' and user_id <> auth.uid())
  with check (public.app_role() = 'admin' and role in ('operator','guest','device'));

-- operators may control devices and the gate, same as admins
do $$
declare t text;
begin
  foreach t in array array['device_states','gate_state','sensor_readings','device_heartbeat'] loop
    execute format('drop policy if exists "admin or device can insert" on public.%I', t);
    execute format('drop policy if exists "admin or device can update" on public.%I', t);
    execute format('create policy "controllers can insert" on public.%I for insert to authenticated with check (public.app_role() in (''admin'',''operator'',''device''))', t);
    execute format('create policy "controllers can update" on public.%I for update to authenticated using (public.app_role() in (''admin'',''operator'',''device'')) with check (public.app_role() in (''admin'',''operator'',''device''))', t);
  end loop;
end $$;

-- To make someone an admin or take admin away (only you can, from here):
-- update public.user_roles set role = 'operator' where email = 'person@example.com';
-- update public.user_roles set role = 'admin'    where email = 'you@example.com';
