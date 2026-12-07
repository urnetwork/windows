# Review: the favorites and the excluded exit locations leave the UI thread

Branch `fix/exit-location-prefs-off-ui-1206`, on top of `fix/ui-thread-waits-1206`
(the stored settings' published read and the file worker, merged to main).

**Merged on the owner's go, 2026-12-07 ("Now, in the crash-fix nightly"),
before any Windows build compiled it.** This note held it until a Windows build
compiled it; the owner lifted that hold and accepts the risk that the nightly's
Windows build fails on it. Its first compile is the next nightly's Windows
build: check that build against "What to check on the Windows build" below.

The owner asked for it on a branch (2026-12-06, Question 99) because it changes
WinRT page code (`ConnectPage.cpp`, `SettingsSheets.cpp`) that nothing here
compiles. The SdkHost half is compiled and run by the Go harness; the page half
is checked only as text. Before the merge it was read again for what the text
checks cannot catch, and nothing needed a change:

- the four LocalState calls the file worker makes through
  `std::shared_ptr<const urnet::LocalState>` (`addFavoriteLocation`,
  `removeFavoriteLocation`, `addExcludedExitLocation`,
  `removeExcludedExitLocation`) and the two reads in `ReadStoredSettingsFrom`
  are `const` members in the sdk's `urnetwork_sdk.hpp`, and
  `ConnectLocationList` is `std::vector<ConnectLocation>`;
- the setters' and the handler's declarations in `SdkHost.h` match their
  definitions; the handler is public, its member and the two lists are
  declared; `SamePlaces` compares `std::optional` fields only, and
  `SdkHost.cpp` includes `<algorithm>` for `std::equal`;
- the page's handler in `WireDrawerFeeds` captures and calls what the other
  drawer handlers there do (`queue`, `weak`, `self->connect()`,
  `locationSheet_->Update(locations_, peers_)`); `ToggleFavorite` passes
  `nullptr` for `done`;
- the sheet's `SetExcluded` uses `dialog_.DispatcherQueue()` and
  `weak_from_this()` as its `Search()` does (the sheet is an
  `enable_shared_from_this`, made by `Create` in a `shared_ptr`);
- no `co_await` is added, and the signatures in `ConnectPage.h` and
  `SettingsSheets.h` are unchanged.

## The wait it removes

The sdk keeps the favorites and the excluded exit locations beside the stored
sign-in and reads and writes them under the LocalState's auth lock
(`sdk/exit_location_preferences.go`). Every write of the stored sign-in holds
that lock through its sync to disk (a sign-in, a jwt refresh, the api's renewal
of the network jwt, a sign-out's wipe). On the UI thread:

- `FavoriteLocations`: the connect page's star on every selection change, and
  the location chooser on every locations push while it is open;
- `ExcludedExitLocations`: the excluded-locations sheet, at open and after each
  change;
- `SetFavoriteLocation` (the star) and `SetExcludedExitLocation` (the sheet's
  Exclude and Remove): the writes.

Each waited out any such write. It is the freeze behind factury crash/ios
ROOT-CAUSES I2, on Windows.

## The change

- The two lists are read with the other stored settings (`StoredSettings`,
  `ReadStoredSettingsFrom`): at Initialize and ApplyNetworkServer before any page
  asks, after a sign-out's wipe, after each write, and in the background after a
  page reads them. `FavoriteLocations` and `ExcludedExitLocations` answer from
  that read, as `StoredKillSwitch` does.
- The two setters return at once. The write runs on the file worker
  (`PostFileWork`), through the LocalState in use when it was asked, then the
  lists are read again there, then `done` runs. An excluded place's change
  still reaches the connection on the write worker under `mutex_`
  (`excludedExitLocationsChanged`), now after the write lands; the file worker
  stops before the write worker, so a change asked at quit still reaches it.
  The `bool` the setters returned is gone: no caller read it.
- The page change notification: `SetExitLocationPreferencesHandler`. A publish
  whose favorites or excluded places differ from the last (`SamePlaces`: the
  same ids, names and kinds in the same order) calls it, outside the leaf lock.
  A read that finds them unchanged calls nothing, so a render, which reads
  them again, does not set off another. `ConnectPage::WireDrawerFeeds` sets it:
  it marshals to the UI thread and redraws the star (`ApplyFavoriteStar`) and an
  open chooser (`locationSheet_->Update`).
- `ConnectPage::ToggleFavorite` writes and leaves the star to the notification.
  `ExcludedExitLocationsSheet::SetExcluded` redraws its two lists in `done`,
  marshalled through its dialog's queue.

## What a user could notice

- The star fills or empties, and the sheet's lists move, when the write lands.
  That is at once unless a sign-in write holds the sdk's lock; before, the
  window froze for that time instead.
- Two taps on the star before the first write lands both ask the same change, so
  the second does nothing; before, the second undid the first. A favorite the
  sdk refuses changes nothing, as before.
- After a sign-out, the star and an open chooser drop the wiped favorites at
  once; before, they showed them until the selection moved.

## What to check on the Windows build

1. It compiles: `SdkHost.h`/`.cpp` (new setter signatures, the handler),
   `ConnectPage.cpp` (`ToggleFavorite`, the handler in `WireDrawerFeeds`),
   `SettingsSheets.cpp` (`SetExcluded`).
2. Star a location, then remove the star: the glyph and its tooltip follow, and
   the chooser's Favorites section shows the change.
3. In Settings, Excluded exit locations: exclude a found place and remove one;
   both lists redraw. While connected, the connection still applies the change.
4. Sign out and back in: no favorite remains on the star or in the chooser.

## Tests

- `tests/ui_thread_files_test.go` `TestStoredSettingsReadsDoNotWaitOnTheDisk`
  now also compiles the two getters, the two setters, `PostFileWork`,
  `SamePlaces` and the handler with the real workers, over a fake LocalState
  whose files the test holds as a slow disk does (a barrier). The getters and
  the setters are each called on a UI thread while the disk is held, and each
  must answer. Then the writes must land before `done`, the page must be told
  once for each, an unchanged read must tell no one, and the excluded change
  must reach the connection after its write. Controls: the getters reading the
  files, a favorite written on the UI thread, and a publish that tells of every
  read are each caught. At `fix/ui-thread-waits-1206` (ace174d7) it fails:
  "FavoriteLocations: waits on the disk while a slow disk holds the settings'
  files", the same for `ExcludedExitLocations`, and "SdkHost.h does not declare
  SetExitLocationPreferencesHandler".
- `TestUiThreadFileWorkWiring` checks the setters' order (handle, post, write,
  read, done, then the connection's change), the publish calling the handler
  outside the lock, the page's handler, the star and the sheet's calls, and that
  no other app source calls the sdk's exit location preference functions.
