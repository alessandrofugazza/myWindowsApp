# Cloud sync

1. In the Supabase SQL editor, run `supabase-topic-snapshots.sql` and
   `supabase-topic-details.sql` if those tables do not already exist. Then run
   `supabase-full-sync.sql`, followed by `supabase-auto-sync.sql`. These add
   the app-state column if necessary and install transactional, conflict-aware
   sync functions without deleting existing data.
2. Enable email/password sign-in in Supabase Auth and create a user for yourself.
   Confirm the user's email if your project requires confirmation.
3. On each computer, create a file named `.env` next to `myWindowsApp.exe`:

   ```ini
   SUPABASE_URL=https://YOUR_PROJECT.supabase.co
   SUPABASE_ANON_KEY=YOUR_PUBLISHABLE_OR_ANON_KEY
   ```

   Do not use a secret or service-role key. Environment variables take
   precedence over the file. Install the updated app on both computers.
4. The app loads cloud data on startup and saves it when the window closes.
   Sign in once on each computer; the refresh token is stored in Windows
   Credential Manager, not the password. Sign-in is requested again if the
   stored session expires.
5. In **Options > Edit Topics**,
   changes to topic names and priorities apply immediately to the production
   view. They remain in memory until saved. **Options > Edit Options** also
   has manual **Save everything to cloud** and **Load everything from cloud**
   buttons. Automatic and manual sync cover topic details, notes, incomplete
   status, study history and ordering, active topic, task timer and status,
   last opened topic, selected notes, casual mode, and button-color duration.

Saving replaces the account's previous cloud data; loading replaces the current
data. If cloud data changed on another computer, the app asks before replacing
it. On the first load on a computer, or if local data may contain unsaved changes,
the app asks before replacing local data. If loading fails or is declined, the
app will not automatically overwrite the cloud on exit. If saving fails, the
window stays open so you can retry; closing without a successful load requires
confirmation. Forced termination cannot save pending changes.

Older snapshots that lack app state load their available data and keep the
current local state. Topic notes absent from a snapshot remain unchanged.

Topic identifiers stay unchanged when renamed, preserving their notes and
history. Cloud sync is disabled in dev mode. The Supabase URL and publishable
key are configured separately on each computer and are not synced.
