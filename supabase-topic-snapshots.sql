-- Run in the Supabase SQL editor for your existing project.
create table public.mywindowsapp_topic_snapshots (
    user_id uuid primary key references auth.users(id) on delete cascade,
    topics jsonb not null,
    app_state jsonb
);

alter table public.mywindowsapp_topic_snapshots enable row level security;

revoke all on public.mywindowsapp_topic_snapshots from anon;
grant select, insert, update on public.mywindowsapp_topic_snapshots to authenticated;

create policy "Users read their own topic snapshot"
    on public.mywindowsapp_topic_snapshots for select to authenticated
    using ((select auth.uid()) = user_id);

create policy "Users insert their own topic snapshot"
    on public.mywindowsapp_topic_snapshots for insert to authenticated
    with check ((select auth.uid()) = user_id);

create policy "Users update their own topic snapshot"
    on public.mywindowsapp_topic_snapshots for update to authenticated
    using ((select auth.uid()) = user_id)
    with check ((select auth.uid()) = user_id);
