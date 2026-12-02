# Cloud sync

1. In the Supabase SQL editor, run `supabase-topic-snapshots.sql` and
   `supabase-topic-details.sql` if those tables do not already exist. Then run
   `supabase-full-sync.sql`. It adds the app-state column if necessary and
   installs transactional save/load functions without deleting existing data.
2. Enable email/password sign-in in Supabase Auth and create a user for yourself.
   Confirm the user's email if your project requires confirmation.
3. On each computer, create a file named `.env` next to `myWindowsApp.exe`:

   ```ini
   SUPABASE_URL=https://YOUR_PROJECT.supabase.co
   SUPABASE_ANON_KEY=YOUR_PUBLISHABLE_OR_ANON_KEY
   ```

   Do not use a secret or service-role key. Environment variables take
   precedence over the file. The app does not save the sign-in password.
4. Install the updated app on both computers. In **Options > Edit Topics**,
   changes to topic names and priorities apply immediately to the production
   view. They remain in memory until saved.
5. In **Options > Edit Options**, use **Save everything to cloud** on the
   computer whose data you want to keep, then **Load everything from cloud**
   on the other computer. Both buttons cover topic details, notes, incomplete
   status, study history and ordering, active topic, task timer and status,
   last opened topic, selected notes, casual mode, and button-color duration.

Saving replaces the account's previous cloud data; loading replaces the current
data. Changes are not uploaded automatically. If saved topic details have not
been loaded in this session, the app asks for confirmation before replacing
them. Older snapshots that lack app state load their available data and keep the
current local state. Topic notes absent from a snapshot remain unchanged.

Topic identifiers stay unchanged when renamed, preserving their notes and
history. Cloud sync is disabled in dev mode. The Supabase URL and publishable
key are configured separately on each computer and are not synced.
