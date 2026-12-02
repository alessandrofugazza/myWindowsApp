-- Run in the Supabase SQL editor. This is separate from the notes snapshot.
create table if not exists public.mywindowsapp_topic_details (
    user_id uuid primary key references auth.users(id) on delete cascade,
    topics jsonb not null
);

alter table public.mywindowsapp_topic_details enable row level security;

revoke all on public.mywindowsapp_topic_details from anon;
grant select, insert, update on public.mywindowsapp_topic_details to authenticated;

drop policy if exists "Users read their own topic details" on public.mywindowsapp_topic_details;
create policy "Users read their own topic details"
    on public.mywindowsapp_topic_details for select to authenticated
    using ((select auth.uid()) = user_id);

drop policy if exists "Users insert their own topic details" on public.mywindowsapp_topic_details;
create policy "Users insert their own topic details"
    on public.mywindowsapp_topic_details for insert to authenticated
    with check ((select auth.uid()) = user_id);

drop policy if exists "Users update their own topic details" on public.mywindowsapp_topic_details;
create policy "Users update their own topic details"
    on public.mywindowsapp_topic_details for update to authenticated
    using ((select auth.uid()) = user_id)
    with check ((select auth.uid()) = user_id);
