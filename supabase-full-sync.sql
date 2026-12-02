-- Run after creating the topic snapshot and topic details tables.
alter table public.mywindowsapp_topic_snapshots
    add column if not exists app_state jsonb;

create or replace function public.mywindowsapp_load_snapshot()
returns jsonb
language sql
stable
security invoker
set search_path = ''
as $$
    select pg_catalog.jsonb_build_object(
        'topics', (select topics from public.mywindowsapp_topic_snapshots
                   where user_id = (select auth.uid())),
        'app_state', (select app_state from public.mywindowsapp_topic_snapshots
                      where user_id = (select auth.uid())),
        'details', (select topics from public.mywindowsapp_topic_details
                    where user_id = (select auth.uid()))
    );
$$;

create or replace function public.mywindowsapp_save_snapshot(
    p_topics jsonb, p_app_state jsonb, p_details jsonb
)
returns void
language plpgsql
security invoker
set search_path = ''
as $$
declare
    current_user_id uuid := auth.uid();
begin
    if current_user_id is null
       or pg_catalog.jsonb_typeof(p_topics) is distinct from 'object'
       or pg_catalog.jsonb_typeof(p_app_state) is distinct from 'object'
       or pg_catalog.jsonb_typeof(p_details) is distinct from 'object' then
        raise exception 'Invalid snapshot or unauthenticated user';
    end if;

    perform pg_catalog.pg_advisory_xact_lock(pg_catalog.hashtextextended(current_user_id::text, 0));
    insert into public.mywindowsapp_topic_snapshots (user_id, topics, app_state)
    values (current_user_id, p_topics, p_app_state)
    on conflict (user_id) do update
        set topics = excluded.topics, app_state = excluded.app_state;

    insert into public.mywindowsapp_topic_details (user_id, topics)
    values (current_user_id, p_details)
    on conflict (user_id) do update set topics = excluded.topics;
end;
$$;

revoke all on function public.mywindowsapp_load_snapshot() from public, anon;
revoke all on function public.mywindowsapp_save_snapshot(jsonb, jsonb, jsonb) from public, anon;
grant execute on function public.mywindowsapp_load_snapshot() to authenticated;
grant execute on function public.mywindowsapp_save_snapshot(jsonb, jsonb, jsonb) to authenticated;

notify pgrst, 'reload schema';
