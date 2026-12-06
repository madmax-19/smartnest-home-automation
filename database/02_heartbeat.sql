-- Heartbeat table: the ESP32 reports that it is online. The website shows "online" if last_seen is under 60 seconds old.
create table if not exists public.device_heartbeat (
  device_id text primary key,
  last_seen timestamptz not null default now()
);
alter table public.device_heartbeat
  add column if not exists uptime bigint,
  add column if not exists free_ram bigint;
alter table public.device_heartbeat enable row level security;
-- access rules are created by 07_roles.sql
