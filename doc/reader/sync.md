# Progress sync

System > Hidden features > KOSync hides the Sync page and manual button and stops all KOSync requests.

- Applying it cancels an active request and discards a pending remote-position choice. Account credentials remain saved. Uncheck it to make KOSync available again. On Kobo and Tolino, the device’s own sync stays active.

## Direct Readwise sync

- Open Settings → Sync → Sync service → Readwise Books / Reader. Enter your personal access token from [Readwise](https://readwise.io/access_token) and connect. The token is reused across books. Connecting replaces the active KOSync account; CrossPoint is not involved.
- On the first sync of an unlinked book, Kobalt looks for one EPUB with the same title and author in Reader. Matching ignores case, punctuation and spacing. Missing authors, different metadata and duplicate matches require a choice; Kobalt never guesses between editions. Use the same edition on both devices.
- For a Kobo Store or Kobo Cloud book, sign in to Readwise on a sideloaded book first. Open the Kobo copy, go to Settings → Sync → Choose Readwise book and select the matching EPUB. Tap Sync now and close Settings to choose where to resume. Kobo still syncs the book. When positions conflict, the reader asks before jumping, even if automatic forward jumps are enabled.
- Choose Readwise book opens a searchable list to link or correct the current book. Search accepts a title or author. The optional Reader link field also accepts a document ID.
- Readwise library lists the account's EPUBs for download. Selecting one opens its original file in Kobo's browser, using the existing download and library import flow. Readwise's temporary file URL does not contain the account token. Some books, including previews, do not offer a downloadable original. The native browser's download and import behavior needs a physical Kobo check.
- Progress goes directly to the [Reader API](https://readwise.io/reader_api), with the full decimal fraction. The existing automatic schedule, manual button and conflict choice apply in both directions. A phone update can move the Kobo forward or backward after confirmation.
- Resume positions are approximate. Readwise exposes a fraction rather than an exact EPUB passage; the readers can calculate percentages differently. Kobalt remembers the resulting exact local passage so an unchanged remote percentage does not prompt again.
- Uploads recheck remote progress before writing and stop if it changed during the attempt. The API has no conditional update, so simultaneous edits between that check and the write can still race. Opening the phone app and its refresh behavior need device testing.
- After a successful progress sync, the reader sends completed sessions with at least one second of active reading through the [Books API](https://readwise.io/books_api). With automatic sync on close enabled and Wi-Fi connected, it tries to send the latest completed session within the existing two-second close deadline. Sleep pauses the current session. Opening a book, waking, periodic sync and Sync now can catch up on up to three sessions at a time.
- Sessions include start and end percentages, elapsed time minus pauses, and device vendor Kobo, type E-Reader and model such as `Libra (modded Kobalt)`. They are published to the Readwise feed. Readwise computes their stats and XP using its own eligibility rules.
- Session matching needs a unique title and author in Books. If the only difference is an omitted middle initial, Kobalt accepts a unique ebook product match. Different explicit initials and ambiguous editions stay unmatched. Unmatched sessions stay local.
- Older sessions without recorded percentages stay local. Sessions already uploaded privately by the earlier fork stay private; Readwise's public API cannot publish an existing session in place.
- Session deliveries are recorded before sending. If a response is lost, Kobalt checks the remote session list before acknowledging it. An ambiguous delivery stays pending instead of automatically creating a second session. Session reporting errors do not undo a successful progress sync.
- The Android deferred background worker does not support direct Readwise accounts; foreground sync uses the shared client. Kobo sync follows the normal Wi-Fi and sleep schedule.

## KOSync accounts

- Open Settings → Sync to sign in with an existing KOSync account.
  - Sign in, Sync now and Sign out use left-aligned, vertically centered labels, with the same inset as the account rows. Enter your server URL. Until a server is set, the field starts with `https://`.
  - Saving only that prefix leaves the server unset. The server can use HTTP or HTTPS. HTTPS is the default. HTTP sends authentication and progress without encryption; use it only on a trusted network.
  - Include a path prefix if the server is hosted under one. Do not include credentials, a query or a fragment in the URL. Kobalt does not register new accounts. Device name defaults to the detected model followed by “(Kobalt)”.
  - During sign-in, Kobalt checks the server and shows the detected sync system in a small info label below the address in the Server URL row. It recognizes the official KOReader endpoint, Calibre-Web Automated, Calibre-Web NextGen, Grimmory and BookOrbit. After successful sign-in, an unidentified server is shown as KOSync compatible. For a saved account, opening Sync settings while connected checks for a missing product label. It keeps the saved URL and credentials.
  - A recognized server can use its website URL or its full sync endpoint. If a reverse proxy hides the product page, use the full sync endpoint for a standard KOSync server. Calibre-Web sign-in requires a recognized setup page and HTTPS. Use a Calibre-Web app password if the server offers one.
  - Edit it to choose a custom name, or clear the field to restore the default. Mac uses its hardware model identifier; unrecognized Kobo models use “Kobo (Kobalt)”. The device ID stays the same when the name changes.
  - The Sync page shows the last successful progress sync for this account on this device in local time. This timestamp survives restarts. Failed or cancelled attempts do not change it.

- Sign in checks the server URL, username and password before connecting. It identifies the first field that needs attention. After a failed attempt, correct the fields and tap Sign in again. Kobalt keeps the password in memory for this retry. Successful sign-in, sign-out, sleep and leaving Sync clear the password field.

- Without a successfully authenticated account, KOSync does not start periodic checks, prepare a network connection, delay opening or show a sync prompt.
  - Confirm Sign out to disconnect the account on this device. Local reading progress stays available. Signing out or disabling automatic sync stops periodic syncs. With automatic sync disabled, eligible books show a manual sync button beside Search in the top toolbar. The button is hidden when signed out or when automatic sync is enabled.
  - The first tap explains manual sync and offers Sync now or Cancel. Confirming remembers the explanation; later taps sync immediately. Cancel keeps the explanation for the next tap. Manual mode does not sync on open, close, sleep, wake or Android pause.
  - Signing in prepares a connection only after the user requests it.

- Account editors keep focus on the text field when tapping the keyboard. Key presses do not move focus to the modal backdrop or refresh the whole screen.

- The password editor starts with masked text. Tap Show to reveal the password and Hide to mask it again. Both actions keep the cursor, selection and keyboard in place. Closing the editor or moving the app to the background masks the password. Reopening the editor always starts masked. The visibility choice is not saved.

- Downloaded Kobo titles, including Kobo Cloud EPUBs, use Kobo's own progress sync.
  - With a signed-in Readwise account, you can also link an EPUB as described above. Otherwise, the Sync tab names the service that syncs the open book, says that KOSync is disabled for it, and explains that Kobalt keeps annotations, bookmarks and saved words on this device.
  - KOSync account fields, controls and status are hidden for these books. Sideloaded EPUB and KEPUB files remain eligible for KOSync, including when opened from Kobo's library. Their local Nickel progress continues to be saved. Standalone desktop and Android books use KOSync.

## Automatic and manual sync

- Automatic sync is enabled after a successful sign-in.
  - The Automatic sync row on the Sync page names the current schedule and opens the Automatic sync sheet. The sheet has an Off and On choice and lists when Kobalt syncs.
  - With automatic sync off, the rest of the sheet stays visible in gray and the toolbar has a manual sync button.
- While you read comes first.
  - It syncs a changed position at the chosen interval: every page (at most every 30 seconds), every minute, every 5, 15 or 30 minutes, every hour, or never. The default is every 15 minutes.
  - There is no timer: when the reader shows a new position, it syncs if the interval has passed since the last sync. A book left open does not sync until the next page or, if those syncs are on, sleep or close.
- When you open a book, When your device sleeps or wakes, and When you close the book each have a checkbox, on by default. Tapping anywhere on the row toggles it. The sheet shows only the moments the platform has.
- Kobo, Kindle and PocketBook offer sleep and wake and the Wi-Fi choice. Desktop and Android leave both out: desktop has no device sleep, and Android syncs when the app pauses instead.
- With automatic sync on, Android first saves progress locally, then schedules a short KOSync attempt through WorkManager.
  - Failed connections retry when a network is available, including after process death or a device restart. A boot receiver initializes WorkManager without opening the reader. Android may delay the attempt because of battery restrictions.
  - Returning to the app cancels these pending attempts; the reader handles sync again. A queued attempt fetches server progress before uploading and stops if that progress differs from its saved comparison. It cannot ask which position to keep in the background.
- The desktop e-reader previews show the Kobo moments, and the phone previews show the Android ones.
- The interval list opens over the sheet and pages on short screens. A periodic sync only contacts the server when the position differs from the last successfully synchronized position.
- The Wi-Fi choice controls what periodic sync does when Wi-Fi is off.
  - Wait keeps the position local until a later sync finds a connection.
  - Turn on Wi-Fi connects silently for the periodic sync and turns Wi-Fi off again when that sync ends. Kobalt turns Wi-Fi off only when it turned it on for this sync.
    - A connection that was already up, or that the user started, stays on. On Kobo, turning Wi-Fi off waits briefly on the main thread; see [the main-thread guard](../validation.md#main-thread-guard).
- After three background connections in a row find no network or get no answer within the ten-second sync deadline, periodic syncs stop trying until the device wakes, the user taps Sync now or a sync finds Wi-Fi connected.
  - This count lives in memory only. Opening and waking connect silently as before, whatever the Wi-Fi choice. With Never, the Wi-Fi choice is gray.
- The time of a successful sync is saved in the background; a failed save is logged and shows no message. Failed attempts remain eligible for retry.
- Opening keeps the loading screen for up to 0.5 seconds while sync runs. If sync is still pending, Kobalt presents the reader with a cancellable Syncing popover while the same request continues. Cancel sync cancels that attempt.
- Sync now shows the same popover after connection preparation finishes.
- After a successful sync, any visible Syncing popover changes to Sync complete and confirms that reading progress is up to date.
  - It has no button and closes automatically after 1.5 seconds. On Kobo, this visible confirmation briefly prevents CPU standby so its dismissal timer can finish. Sleeping or closing the reader dismisses it immediately.
  - Background checks and fast opening checks that show no popover stay quiet.
- A required position choice replaces the progress popover without showing success first. If the reader is still busy when a server response arrives, sync waits for the reader within the same deadline and then continues without fetching the response again. An unsuccessful opening check returns to the saved local position after at most ten seconds.
- Opening, wake and manual reads retry transient connection failures after 0.5, 1.5 and 3 seconds, within that same ten-second budget, so a connection can recover after wake.
  - Cancellation stops scheduled retries. Periodic reading checks and final close/sleep reads keep one attempt. Uploads, HTTP failures and TLS failures are not retried automatically. Sign-in reads use the same bounded retry behavior.
- KOSync fetches the server position before sending a changed local position. A failed request leaves the local position saved and retries on a later check.
- Closing or sleeping saves the local position first and allows up to two seconds for a final sync.
  - An in-flight upload finishes before the final attempt starts, within the same deadline. Unresolved remote conflicts are never overwritten during a final attempt. On Kobo, the sleep view can appear immediately while this bounded attempt briefly prevents CPU suspension.
  - If no connection is available, the saved position is retried when the book reopens or wakes. Closed books do not upload in the background.
- Sync now also works with automatic sync disabled.

## Choosing a synced position

- A different position from another device asks before moving by default. Turn on Jump ahead automatically in the Automatic sync sheet to apply a later position during automatic sync, including when it connects to Wi-Fi as you open a book. Earlier positions and positions Kobalt cannot compare still ask. Sync now continues to ask before moving.
- Kobalt resolves the remote chapter, its page in this device's layout and the source order on its engine worker, without moving the reader. The title says what happened: "You read further on another device" or "The synced position is behind you". The reported percentage does not decide direction.

- A graph under the title shows where you are, where the sync would take you and which way.
  - A jump of 12 pages or fewer shows a row of pages: the current page has a thick outline, the synced page is filled and the pages between are gray.
  - A squared arrow goes up from the current page, across and down onto the synced page. A dashed line marks each chapter start among the pages.

- A longer jump shows a track with a hollow circle for here and a solid arrow to the synced position. Below a quarter of the book, the track covers only the jump and some pages around it, with dotted ends where the book continues. From a quarter of the book, it covers the whole book.

- Ticks on the track mark chapter starts.
  - Ticks closer than about 1 mm leave out the crowded ones. When the chapters are too dense for the track, nested contents show their top-level entries, such as the Books of War and Peace, and flat contents show no ticks.
  - The label above the arrow gives the pages and the number of chapter starts crossed, in this device's pages.

- From and To rows name both chapters with their percentages, to one decimal; the destination is bold, and From reads Same chapter when both are in one chapter.
  - With nested contents, each row names the parent entry under the chapter. Device and Synced rows follow a dotted rule. A long device name wraps to two lines and is then cut.
  - The sync time reads Today at, Yesterday at, or the date and time.

- Forward, Jump ahead is the bold action. Backward, Stay here is bold and focused, and Go back is the other action. Unresolvable positions show no graph, an unavailable chapter and the title Resume synced reading?, with Stay here and Use synced position. Missing device names or timestamps are stated as unavailable.

- Stay here sends the local position on the next sync. Jump ahead, Go back and Use synced position open the received CREngine position and save it locally. The choice waits while Settings or another reading tool is open.

- An invalid position leaves the book readable and blocks automatic uploads for that position. Kobalt also turns off automatic sync. If it cannot save the setting, it shows an account storage error and keeps the previous setting. Use Sync now to revisit the choice. Exact position compatibility with KOReader depends on both readers producing compatible document structures.

## Document matching and metadata

- Document matching defaults to Binary, using KOReader's partial-file MD5 algorithm. Use the same EPUB file on each device; renaming it does not change its sync identity.
- Choose Filename to match the MD5 of the exact UTF-8 filename, including case and extension. Different files with the same filename then share progress. Choose the same method on every reader.
- Changing the method clears the displayed last-sync timestamp and checks the selected identity on the next sync. It does not copy or merge progress between identities.
- On Android, Kobalt retains the original source filename rather than using its internal cache name. Reimport older standalone imports to make their original filename available.
- Sync transfers reading positions, percentages, the device name and a device identifier. It does not transfer books, bookmarks or annotations.
- Kobalt uploads an EPUB position with `/body/DocFragment[N]/body/` at its start, as KOReader writes it, and not with the `/body[1]/DocFragment[N]/body[1]/` that Blaze writes. Both name the same place. CrossPoint finds the chapter only in the first form. With the second form it places the position by paragraph count or percentage, which can be several pages off. Kobalt reads both forms and treats a position with or without `[1]` on a step as the same place, so the same position in another form does not ask before moving. Its own saved positions keep the Blaze form.
- Send document metadata, below Document matching, is a checkbox that is off by default.
  - When it is on, each upload also sends the book's file name, title and authors, the same as KOReader's Send document metadata setting. A book without a title sends its file name without the extension as the title, as KOReader does.
  - Other missing values are left out. The official KOReader server ignores these fields; other servers can use them to name the book behind a document hash. The KOSync protocol cannot tell whether a server uses them, so the checkbox is always available.
  - The choice is saved with the account and applies from the next upload. Kobo-managed books hide it with the other KOSync controls. Local reading data remains available after signing out.

## Network connections and errors

- On Kobo Qt5 and Qt6, Sign in and Sync now use Nickel's interactive Wi-Fi connection workflow when needed.
  - Opening and waking use silent reconnect, which respects disabled Wi-Fi and Nickel's battery restrictions. Automatic connection preparation shares the attempt's ten-second deadline with the progress exchange.
  - Manual connection preparation pauses its connection timeout while Nickel is asking for permission, network selection or a password. The ten-second progress-exchange deadline starts after that preparation finishes. Cancel sync stops the connection wait and cancels a native workflow started by that attempt.
  - It does not cancel a connection started by another native caller. A usable local IPv4 connection permits a custom server even if Nickel's public internet check fails. Periodic reading checks and final close/sleep attempts use an available connection without reconnecting.
  - Kobalt does not force Wi-Fi to stay on or turn it off after syncing. Nickel retains radio power management. KOSync does not start or subscribe to Kobo's full sync.

- On Kobo Qt5, sync resolves the server separately before sending each request.
  - This avoids waiting behind an older cancelled lookup in Qt's shared DNS queue. If the first lookup fails or takes more than one second, sync tries one fresh lookup within the same ten-second deadline.
  - This also applies to Sync now and uploads because no HTTP request has been sent yet. Closing, sleeping or cancelling prevents the lookup from starting a later request. HTTPS certificate checks remain enabled.

- Failed sign-in, position reads and uploads show the specific failure instead of a generic saved-locally message.
  - Messages distinguish name resolution, refused or closed connections, TLS trust or handshake failures, deadlines, HTTP rejection and incompatible responses. HTTP 401 asks the user to check credentials and account existence. HTTP 403 asks the user to check permissions.
  - A route error or redirect asks the user to check the URL and path prefix.
  - Kobalt does not forward credentials through redirects or disable certificate verification. Failed syncs keep the local reading position.

- When no connection is available, sync says so and asks the user to connect to Wi-Fi. This also applies when periodic sync waits for Wi-Fi or a final sync has no connection. No KOSync request is sent in these cases. A connection preparation deadline reports that no connection became available before the timeout.

- Kobalt accepts Grimmory's authentication and upload acknowledgements as well as the reference KOSync server's responses. For Grimmory, use the server URL ending in `/api/koreader` and the credentials configured in its KOReader settings. Enable sync there and use Binary document matching with the same book file in Grimmory's library.

- For a book without server progress, Kobalt accepts the reference server’s empty HTTP 200 response, the exact HTTP 404 JSON object `{"status":"not found"}` used by compatible servers and Grimmory's specific no-progress error.
  - It can then upload the first position. Other 404 responses, including a book missing from Grimmory's library, remain errors, so an invalid server route cannot start an upload. A recognized absent-progress response does not bypass an unresolved position choice.
  - See the [progress API contract](../validation/kosync.md#progress-api-contract) for response rules and regression checks.
