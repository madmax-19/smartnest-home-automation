-- Allows STOP to be stored separately from CLOSED.
alter table public.gate_state drop constraint if exists gate_state_state_check;
alter table public.gate_state add constraint gate_state_state_check
  check (state in ('closed','open','moving_open','moving_close','stopped'));
