-- Run once in Supabase SQL Editor.
ALTER TABLE public.gate_state
  ADD COLUMN IF NOT EXISTS speed integer NOT NULL DEFAULT 60
  CHECK (speed BETWEEN 30 AND 100);
