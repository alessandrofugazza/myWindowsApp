# Topic cloud sync

1. Run `supabase-topic-details.sql` in your existing project's Supabase SQL editor
   for topic names and priorities. For the existing notes and incomplete-status
   sync, also run `supabase-topic-snapshots.sql` if you have not already done so.
   These create separate tables with row-level security.
2. Enable email/password sign-in in Supabase Auth and create a user for yourself.
   Confirm the user's email if your project requires confirmation.
3. Create a file named `.env` next to `myWindowsApp.exe`, with:

   ```ini
   SUPABASE_URL=https://YOUR_PROJECT.supabase.co
   SUPABASE_ANON_KEY=YOUR_PUBLISHABLE_OR_ANON_KEY
   ```

   Do not use a secret or service-role key. The app reads this file when you press
   a cloud button. Environment variables with the same names take precedence;
   remove any old Qt Creator run-environment settings if you want to use the file.
4. Open **Options > Edit Options**, select **Load topic details** and sign in.
   If no details exist, the built-in defaults are shown. Edit names and priorities
   (1–99), then select **Save topic details** and sign in again. Saving applies
   the edits to the study view. The name and priority filters also narrow the
   priority summary; they do not exclude hidden topics from saving. Load again
   after restarting or on another device;
   edited names and priorities are held only in memory until saved and are never
   stored in local settings. Load before saving to avoid accidentally replacing
   an existing cloud copy. The last successful save replaces that account's copy.
   The app does not save the password.

The original topic identifiers remain unchanged when a topic is renamed, so its
existing notes and study history remain associated with it. The renamed title is
also used to find the corresponding Chrome window.

The existing **Save to cloud** and **Load from cloud** buttons synchronize all
current topic notes and their marked-incomplete
status as one snapshot per user. Save replaces that user's previous snapshot;
load replaces matching local topic data, leaving topics absent from the snapshot
unchanged. Other study statistics and ordering are not synchronized. Local
settings remain the working copy; edits are not uploaded automatically. Cloud
sync is disabled in dev mode. Save notes from your existing installation first to
upload its local notes before loading on another device.
