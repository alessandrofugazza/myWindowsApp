# Topic cloud sync

1. Run `supabase-topic-snapshots.sql` in your existing project's Supabase SQL editor.
   It creates a separate table with row-level security; it does not change your other tables.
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
4. Use **Save to cloud** or **Load from cloud** and sign in with that user's email
   and password. The app does not save the password.

The buttons synchronize all current topic notes and their marked-incomplete
status as one snapshot per user. Save replaces that user's previous snapshot;
load replaces matching local topic data, leaving topics absent from the snapshot
unchanged. Other study statistics and ordering are not synchronized. Local
settings remain the working copy; edits are not uploaded automatically. Cloud
sync is disabled in dev mode. Save from your existing installation first to
upload its local notes before loading on another device.
