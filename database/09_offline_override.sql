-- SmartNest: Offline test mode for ONE chosen admin.
-- Normally the dashboard blocks every command while no board is online.
-- The admin you choose below gets an "Offline test mode" checkbox in the profile menu.
-- Run once in Supabase > SQL Editor (after 07 and 08). Safe to run again.

alter table public.user_roles add column if not exists offline_override boolean not null default false;

-- Only the SQL Editor (or the service role) can change this flag. Nobody can change it from the website,
-- not even an admin, so it cannot be handed out by accident.
create or replace function public.protect_offline_override() returns trigger
language plpgsql as $$
begin
  if new.offline_override is distinct from old.offline_override and auth.uid() is not null then
    raise exception 'offline_override can only be changed from the Supabase SQL Editor';
  end if;
  return new;
end; $$;
drop trigger if exists protect_offline_override on public.user_roles;
create trigger protect_offline_override before update on public.user_roles
  for each row execute function public.protect_offline_override();

-- Everyone starts without it
update public.user_roles set offline_override = false;

-- Give it to ONE admin: change the email, then run this line
update public.user_roles set offline_override = true
  where email = 'you@example.com' and role = 'admin';

-- To take it away again:
-- update public.user_roles set offline_override = false where email = 'you@example.com';

-- Check who has it
select email, role, offline_override from public.user_roles order by role, email;
