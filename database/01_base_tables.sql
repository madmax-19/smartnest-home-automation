-- SmartNest base tables. Only needed for a FRESH Supabase project; skip it if your tables already exist.
create table if not exists public.device_states (
  device_id text primary key,
  is_on boolean not null default false,
  updated_at timestamptz not null default now()
);
create table if not exists public.gate_state (
  id integer primary key,
  state text not null default 'closed',
  updated_at timestamptz not null default now()
);
create table if not exists public.sensor_readings (
  id bigint generated always as identity primary key,
  temperature numeric,
  humidity numeric,
  recorded_at timestamptz not null default now()
);

insert into public.gate_state (id, state)
  select 1, 'closed' where not exists (select 1 from public.gate_state where id = 1);

insert into public.device_states (device_id, is_on)
  select d, false from unnest(array['bathroom_light','bedroom_light','bedroom_fan','dining_light',
       'kitchen_light_1','kitchen_light_2','kitchen_fan','living_light','main_door']) as d
  where not exists (select 1 from public.device_states s where s.device_id = d);

-- turn on Realtime for these tables in Supabase: Database > Replication (device_states, gate_state)
