-- Run after supabase-full-sync.sql. Both functions use the same per-user lock.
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

create or replace function public.mywindowsapp_save_snapshot_if_unchanged(
    p_topics jsonb, p_app_state jsonb, p_details jsonb, p_expected jsonb
)
returns void
language plpgsql
security invoker
set search_path = ''
as $$
declare
    current_user_id uuid := auth.uid();
    current_snapshot jsonb;
begin
    if current_user_id is null or pg_catalog.jsonb_typeof(p_expected) is distinct from 'object' then
        raise exception 'Invalid snapshot or unauthenticated user';
    end if;

    perform pg_catalog.pg_advisory_xact_lock(pg_catalog.hashtextextended(current_user_id::text, 0));
    perform 1 from public.mywindowsapp_topic_snapshots
        where user_id = current_user_id for update;
    perform 1 from public.mywindowsapp_topic_details
        where user_id = current_user_id for update;
    select pg_catalog.jsonb_build_object(
        'topics', (select topics from public.mywindowsapp_topic_snapshots where user_id = current_user_id),
        'app_state', (select app_state from public.mywindowsapp_topic_snapshots where user_id = current_user_id),
        'details', (select topics from public.mywindowsapp_topic_details where user_id = current_user_id)
    ) into current_snapshot;
    if current_snapshot is distinct from p_expected then
        raise exception using errcode = 'P0001', message = 'MYWINDOWSAPP_SYNC_CONFLICT';
    end if;
    perform public.mywindowsapp_save_snapshot(p_topics, p_app_state, p_details);
end;
$$;

revoke all on function public.mywindowsapp_save_snapshot_if_unchanged(jsonb, jsonb, jsonb, jsonb)
    from public, anon;
grant execute on function public.mywindowsapp_save_snapshot_if_unchanged(jsonb, jsonb, jsonb, jsonb)
    to authenticated;

notify pgrst, 'reload schema';
