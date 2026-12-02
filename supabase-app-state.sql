-- Run once in the Supabase SQL editor if the topic snapshot table already exists.
alter table public.mywindowsapp_topic_snapshots
    add column if not exists app_state jsonb;
