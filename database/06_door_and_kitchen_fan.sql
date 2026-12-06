-- SmartNest: main door servo + move the fan from the bathroom to the kitchen.
-- Run once in Supabase > SQL Editor, BEFORE uploading the new ESP32 sketch.

-- the bathroom fan becomes the kitchen fan
update public.device_states set device_id = 'kitchen_fan'
  where device_id = 'bathroom_fan'
  and not exists (select 1 from public.device_states where device_id = 'kitchen_fan');

-- make sure the kitchen fan and the door exist
insert into public.device_states (device_id, is_on)
  select 'kitchen_fan', false
  where not exists (select 1 from public.device_states where device_id = 'kitchen_fan');
insert into public.device_states (device_id, is_on)
  select 'main_door', false
  where not exists (select 1 from public.device_states where device_id = 'main_door');
