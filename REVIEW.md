# Review: the low data warning is decided off the UI thread

Branch `fix/low-data-warning-off-ui-1206`, on top of `fix/auth-reads-off-ui-1206`
(the rest of the stored sign-in's UI-thread reads, landed on main on its own).
Held for the owner's review because it changes the balance
store (`SubscriptionBalanceStore::Apply` in `app/src/App/SubscriptionBalance.cpp`),
which the subscription and purchase screens share. It does not change any
purchase, payment, plan, Pro or subscription logic.

## The wait it removes

The freeze behind factury crash/ios ROOT-CAUSES I2, on Windows: the sdk keeps the
low data warning's state beside the stored sign-in and decides it under the
LocalState's auth lock (`sdk/low_data_warning.go`, `writeSignedIn`). Every write
of the stored sign-in holds that lock through its sync to disk (a sign-in, a jwt
refresh, the api's renewal of the network jwt, a sign-out's wipe). The balance
store asked both decisions (`LowDataWarningForBalance`,
`LowDataWarningEndedForBalance`) in `Apply`, on the UI thread, after every balance
fetch, so the window waited out any such write there. The rest of the stored
sign-in's UI-thread reads were fixed on `fix/auth-reads-off-ui-1206`; this was the
part that needs the balance store to take its answer later.

## The change

- `SdkHost::DecideLowDataWarning(result, done)` returns at once and makes the two
  decisions on a worker of its own (`lowDataDecider_`, the ordered worker of
  `OrderedWorker.h`), one balance at a time in the order asked, so the sdk's
  "once per threshold per balance period" holds as before. The two synchronous
  decisions are private to SdkHost now.
- `Apply` asks it and takes the answer on the UI thread through the dispatcher,
  dropping an answer a sign-out or a new session overtook (the same generation
  check a fetch uses). The answer reaches the same handlers as before
  (`onLowDataWarning_`, `onLowDataWarningEnded_`: the tray notification and the
  window's notice).
- The worker is stopped beside the other readers in `~SdkHost` and `QuitInOrder`;
  decisions already asked still run.

## What a user could notice

Nothing, as far as the code shows: the warning and its end arrive a moment later
than before, still after the balance's own update (before, they were raised right
after `Publish()` in the same UI turn; now in a later one). The words, the
thresholds, the once-per-period rule and the notification are unchanged. A
decision that lands after a sign-out is dropped, as before a sign-out cleared it.

## Tests

- `tests/low_data_warning_decision_test.go` `TestLowDataWarningIsDecidedOffTheUiThread`
  compiles the real `DecideLowDataWarning` and the two decisions with the real
  ordered worker over a fake sdk whose decisions run under an auth lock. The
  balance store's ask is made on a UI thread while a write holds the lock (a
  barrier): it must answer; then a refilled balance is asked and both decisions
  must arrive in order (warning, then its end). A control that decides on the
  caller's thread is caught waiting. On origin/main (3fb2d625) it fails:
  "the low data warning ask: waits on the sdk's auth lock while a write holds it".
- `TestLowDataWarningDecisionWiring`: `Apply` asks through `DecideLowDataWarning`,
  marshals and checks the generation; no other app source calls the synchronous
  decisions; the worker is stopped before `mutex_` in the destructor and the quit.
- `tests/low_data_warning_test.go` follows the new shape.

The WinRT code is not built here (no Windows VM run).

## To land it

Merge `fix/low-data-warning-off-ui-1206` into main with `--no-ff` once approved;
it merges cleanly over `fix/auth-reads-off-ui-1206`. Remove this file in the
merge or right after.
