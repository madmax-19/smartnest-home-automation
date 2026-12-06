-- SmartNest: bedroom fan speed. Run once in Supabase > SQL Editor, BEFORE uploading the new ESP32 sketch.
alter table public.device_states
  add column if not exists speed integer not null default 100
  check (speed between 20 and 100);
