# Scheduler as DALHAL devices (spec)

Status (2026-12-11): **implemented** (`src/DALHAL/Devices/Scheduler`, the time service
`src/DALHAL/Support/DALHAL_Time`, the `NTP` item of `/sys/cfg.json`), tested in pc_sim. It replaced `src/Scheduler`
(TimeAlarms with callbacks, `/schedule/list.json`, the `schedule` command), which is removed; nothing was migrated.
Commands (e.g. `system/restart`) can not be scheduled any more: a `target` is a device function.

## Why

The old scheduler is a separate system next to DALHAL: TimeAlarms (a modified copy) calls C callbacks by name
(`halcmd`, `ntp_sync`), an action is a command string parsed when it fires, and it has its own file and command. It
does not fit the device model: scripts can not react to it, Home Assistant can not change it, the GUI can not edit it
with a form.

As devices, schedules are configured in `/hal/cfg.json` like everything else, validated with the rest, and reach
other devices directly (`CachedDeviceWrite` / `CachedDeviceExec`), with reactive events instead of callbacks.

## Configuration

A root device `SCHEDULER` holds the schedule items. There can be any number of `SCHEDULER` roots, so items can be
grouped by purpose or importance (e.g. one per building, one for critical jobs) and switched on or off as a group.

```json
{"uid":"hh", "type":"SCHEDULER", "note":"henhouse", "items":[
  {"uid":"open",  "h":6,  "m":30,             "target":"door#open"},
  {"uid":"close", "h":21,                     "target":"door#close"},
  {"uid":"fan",   "dow":["sat","sun"], "h":12, "target":"fan", "value":1},
  {"uid":"bill",  "D":1, "h":8,  "once":true},
  {"uid":"check", "everymin":10,              "target":"temps#refresh"},
  {"uid":"party", "Y":2027, "M":6, "D":19, "h":18, "target":"lights", "value":1}
]}
```

Items have **no `type` field**: the kind of an item follows from the fields it has (schema modes, see below).

### Kinds (selected by the fields that exist)

| Kind | Defining fields | Optional | Repeats | Needs valid time |
|---|---|---|---|---|
| timer | one of `everysec`, `everymin`, `everyhour` | `once` | at that interval | no (uptime) |
| daily | `h` (no date fields) | `m`, `s`, `once` | every day | yes |
| weekly | `dow` + `h` | `m`, `s`, `once` | on the chosen days of every week | yes |
| monthly | `D` + `h` (no `M`, `Y`) | `m`, `s`, `once` | every month that has day `D` | yes |
| yearly | `M`, `D` + `h` (no `Y`) | `m`, `s`, `once` | every year (Feb 29: leap years only) | yes |
| explicit | `Y`, `M`, `D` + `h` | `m`, `s` | never (once by nature) | yes |

- Fields that are not given do not take part: `m` and `s` are 0 when missing, missing date fields match any date.
- `dow` and `D` exclude each other (an error).
- Ranges: `h` 0-23, `m`/`s` 0-59, `D` 1-31, `M` 1-12, `Y` 2024-2105.
- `dow` is one day or a list of days: `"mon"` or `["mon","wed","fri"]` (`sun`..`sat`, any case, no day twice, at
  least one). It is stored as a bit mask (bit 0 = sunday) and checked by the schema type
  `StringListAnyOfArrayConstrained` (one string or an array of strings from a fixed list); the Config tab shows a
  check box per day.
- The timer interval is written in one unit of choice: `everysec`, `everymin` or `everyhour` (exactly one of them, a
  `OneOfFieldsGroup`). There is no upper limit per unit, so `120` minutes and `2` hours are the same, and three days is
  `"everyhour":72`. The value is stored as seconds (saturated at 2^32-1, about 136 years).
- `once: true`: the item fires one time, then turns itself off (see state below). Not allowed on explicit.

The modes are `JsonSchema::ModeSelector` entries (as `ACTUATOR` uses): each mode lists the fields that must exist
and the ones that must not. `ModeSelector::evaluate` gives the mode, and the create function creates the class of that
mode. The mode is not stored: the class is the kind.

### Common item fields

| Field | |
|---|---|
| `uid`, `note`, `disabled` | as every device |
| `once` | see above |
| `target` | optional, a device path for the action, e.g. `door#open`, `fan`, `neo#color` |
| `value` | optional: with `value` the target is **written** (`hal/write` semantics), without it the target is **executed** (an exec function, `door#open`) |
| `maxLate` | optional, seconds: a due time found later than this after it passed (see "Missed due times") is skipped instead of fired. Missing = no limit |

`target` is checked at load (the path, and that the function allows write or exec) like a script reference.

### Root fields

| Field | |
|---|---|
| `uid`, `note`, `disabled` | as every device |
| `items` | the schedule items |

## Behaviour

### Firing

When an item is due:

1. its `Trigger` event is incremented (scripts: `on hh:open@Trigger then ... endon`, also Home Assistant, ThingSpeak)
2. the action runs, when `target` is set
3. a repeating item computes its next time (`Next()`), a once item goes to `DisabledOnce`

An item fires once per check, also when several of its due times lie in the window (one `Trigger`, not one per
missed time). Items need no script: `target` covers the simple cases, `@Trigger` the rest.

### Time bases

- **timer**: uptime seconds (a monotonic counter from the 64 bit µs timer, valid from boot, not moved by NTP).
- **all others**: the system clock (epoch seconds UTC; the fields `h`, `D` ... are local time, converted with the TZ
  when the next time is computed, so DST is followed), valid only after the time is set (NTP, later an RTC
  device). Until then these items wait (`nextTrigger` = Never) and compute their next time when the time becomes
  valid. Timers run from boot.

### Missed due times (the window)

The scheduler does not ask "is it now?" but "did a due time pass since the last check?". It keeps `lastRun` (system
clock) and fires an item when its due time lies in `(lastRun, now]`; afterwards `lastRun = now`. So:

- **While running** the window is the time since the previous loop: nothing is missed, also when the clock is moved
  forward (NTP correction, DST). A clock moved backwards fires nothing twice (the window is empty until `now`
  passes `lastRun` again).
- **Boot before the time is valid**: the time service (below) knows the uptime. When the time becomes valid, the boot
  time is `bootEpoch = now - uptime`, and `lastRun` starts there. Due times between boot and the NTP sync fire then;
  due times before the boot (while the device was off) do not.
- **Across a restart** (crash, watchdog, OTA, software restart): `lastRun` is kept in RTC memory
  (`RTC_NOINIT_ATTR`, with a check value), which survives these resets but not a power loss. Then the window starts
  at the `lastRun` of the previous run, and what was due while the device restarted fires once the time is valid.
  After a power loss `lastRun` is not valid and the boot time is used. An RTC device (below) closes this gap.
- `maxLate` limits it per item: a due time that is more than `maxLate` seconds old when found is skipped (and the item
  goes on with its next time), for jobs where late is wrong ("sound the horn at 12:00").

`lastRun` is not written to flash (NVS wear).

### State

One byte per item, the run state and the once property together, so once survives off/on:

```cpp
enum class SchedState : uint8_t {
    Disabled,       // repeating, turned off
    DisabledOnce,   // once: already fired, or turned off
    Enabled,        // repeating: Next() after each trigger
    EnabledOnce     // fires one time, then -> DisabledOnce
};
```

| Action | Disabled | DisabledOnce | Enabled | EnabledOnce |
|---|---|---|---|---|
| due | - | - | fire, `Next()` | fire, -> DisabledOnce |
| `#enable = 1` | -> Enabled, `Next()` | -> EnabledOnce, `Next()` | - | - |
| `#enable = 0` | - | - | -> Disabled | -> DisabledOnce |

`once:true` in the cfg starts as `EnabledOnce`, else `Enabled`; `disabled:true` items are not created (as every
device). An explicit item is created as `EnabledOnce` (and as `DisabledOnce` when its time has passed at load).

## Time service (shared, not only for the scheduler)

A small module (`src/System/Time` or similar), used by the scheduler and anything else that needs time:

- `Uptime()`: seconds since boot, always valid.
- `IsValid()`: the system clock has been set (NTP or RTC).
- `Now()`: epoch seconds UTC; meaningful only when valid. `ToLocal`/`FromLocal` convert with the TZ.
- `BootEpoch()`: `Now() - Uptime()` once valid, so relative times from before the sync can be turned into real ones.
- a "time became valid" / "time moved" notification (a reactive counter, as the device events), so the scheduler
  computes its next times and the window again.

### Time configuration in `/sys/cfg.json`

```json
{"type":"NTP", "uid":"ntp", "tz":"CET-1CEST,M3.5.0,M10.5.0/3", "servers":["pool.ntp.org","time.nist.gov"],
 "refreshtimesec":86400}
```

- `tz`: a POSIX TZ string, which holds the offset and the summer time rules (`setenv("TZ")` + `tzset()`, ESP-IDF
  applies DST in `localtime_r`). The GUI offers a list of zones (name -> TZ string). Without it the build flag
  `NTP_DEFAULT_TZ` is used (`src/Support/NTP.h`, default `CET-1CEST,M3.5.0,M10.5.0/3`); it replaced the old
  `NTP_TIME_ZONE` (a fixed offset without DST).
- `servers`: optional, the default is the two above.
- `refreshtimesec`: optional, how often the clock is synced again while running, default 86400 (one day). Keeps the
  clock from drifting away after months of running (`esp_sntp_set_sync_interval`). Minimum 15 s (the SNTP limit).
- Later: an `RTC` system item (I2C/SPI, e.g. DS3231) that sets the clock at boot before the network, and is set from
  NTP. With it the time is valid from boot and a power loss is covered too. The internal RTC of the ESP32 is not
  usable for this (it drifts and does not keep time without power).

## Device functions and events

### Item

| Function | Kind | |
|---|---|---|
| (primary) | read value | next due time: epoch seconds, or uptime seconds for a timer; 0 = not scheduled |
| `remaining` | read value | seconds until the next due time, 0 when not scheduled |
| `enable` | read/write value | 1/0, see state table |
| `once` | read value | 1 when once |
| `hour`, `minute`, `second`, `days` (bit mask 1-127, bit 0 = sunday), `day`, `month`, `year`, `every` (seconds) | write value | change the time of this item while running (the fields of its kind only), then `Next()` from now; not saved to the cfg. Full names: function names are matched without case, so `m`/`M` would clash |
| `trigger` | exec | fire now (event + action) without changing the schedule or the state, for tests |
| (primary) | read string | JSON: the fields, `type` (the kind), `state`, `next`, `nextTime` (local time as text), `remaining`, `triggers`; `info` while waiting for a valid time; `targetError: true` when the target was not found at start (the log says why) |

Events: `Trigger`, `StateChange` (enable changed, or a once item finished).

### Root

| Function | Kind | |
|---|---|---|
| `enable` | write value | 1/0 for all its items |
| (primary) | read value | the earliest next due time of its items (per time base: the system clock one) |
| (primary) | read string | JSON list of the items as above |

Events: `Trigger` (one or more of its items fired in a loop; not for the `trigger` exec of an item).

Paths: `sch:open` is the item `open` of the root `sch` (`hal/read/string/sch:open`, `on sch:open@Trigger`).
Items are listed by `hal/config/list` with `"type"` set to their kind (`timer`, `daily` ...).

## Implementation

### Classes

```text
Device
 ├─ SchedulerRoot                root "SCHEDULER", holds SchedulerItem* items[]
 └─ SchedulerItem                base of all kinds (abstract)
     ├─ SchedTimer               every
     └─ SchedCalendar            h m s dow D M Y (0xFF = not used by the kind)
         ├─ SchedDaily
         ├─ SchedWeekly
         ├─ SchedMonthly
         ├─ SchedYearly
         └─ SchedExplicit        the epoch is computed from Y M D h m s in Next() (the TZ in effect)
```

`Device` is not changed. The only new virtual function is in `SchedulerItem`:

```cpp
/** the next due time after now, in the item's time base; Never when there is none */
virtual uint32_t Next(uint32_t now) = 0;
```

It is called only when an item fired, was enabled or got a new time, never in the loop. No kind is checked at run
time: the vtable picks `Next()`.

### Base fields and layout

`Device` is vptr + `Type` + `uid` (8 byte `HAL_UID`) = 16 bytes on the 32 bit targets, aligned. `SchedulerItem`
adds, largest first, so the small fields share one word:

```cpp
uint32_t nextTrigger;          // in the item's time base, Never = UINT32_MAX
uint32_t triggerCount;         // the Trigger event counter (reactive)
SchedAction* action;           // nullptr without target: CachedDeviceWrite or CachedDeviceExec + HALValue + hasValue
SchedState state;              // 1 byte
uint8_t timeBase;              // Uptime / Clock, set by the constructor of the kind
uint32_t maxLate;              // 0 = no limit (or in SchedAction / a small extra struct when rarely used)
```

Kinds store their fields as `uint8_t` (`h m s dow D M`, `dow` a bit mask of the days), `Y` as `uint8_t` offset from 2000, `every` and the
explicit epoch as `uint32_t`.

### Loop

(Not named `Scheduler`: the old `::Scheduler` namespace exists until phase 2.)

The root keeps the earliest `nextTrigger` of its items per time base. Its `loop()`:

```cpp
if (uptimeNow < nextUptime && clockNow < nextClock) return;   // the common case: two compares
for each item: if (item->state >= Enabled && now(item->timeBase) >= item->nextTrigger) item->Fire();
recompute nextUptime / nextClock
```

`nextTrigger` is the first due time after `lastRun`, so `now >= nextTrigger` is the window check `(lastRun, now]`.
`lastRun` is one value for all roots (in the time service / RTC memory).

Items have no `loop()` of their own (the root calls them), so N items cost nothing while none is due.

### `Next()` for the calendar kinds

- daily: today at h:m:s, or tomorrow if passed.
- weekly: the first day of the `dow` mask at h:m:s that is not passed (today included).
- monthly / yearly: step month by month (yearly: year by year) from now to the first one that has day `D` and is not
  passed; bounded (monthly <= 2 steps for `D` 31, yearly <= 8 years for Feb 29).
- explicit: its epoch if in the future, else Never.

Uses `localtime_r` and `mktime` (with `tm_isdst = -1`), so the TZ and DST apply; a time that does not exist on the
DST day (02:30 in spring) becomes the normalized one (03:30). TimeLib is not used.

### What went away (phase 2, done)

- `src/Scheduler`, the TimeAlarms dependency in `platformio.ini`/CMake, `/schedule/list.json`
- the `schedule` command, `Scheduler::setup`/`HandleAlarms` and the `nameToFunctionList` in `src/App/App.cpp`
- `halcmd` (replaced by `target`), `ntp_sync` (SNTP syncs by itself, every `refreshtimesec`)
- the build flag `NTP_TIME_ZONE` (replaced by `tz` of the `NTP` item, default `NTP_DEFAULT_TZ`)
- TimeLib (`Time_ext`, the +1 hour hack in `Timer_SyncTime`); `Info::startTime` and `StartTimes.log` use the time
  service

## GUI

The extension `APIFrontendFiles/ext/scheduler` (docs/EXTENSIONS.md) is a simple editor: a list of the schedules with an on/off
switch and the next time, and an edit sheet (time picker, the days as round buttons, monthly, yearly, once, timer,
the device and value). It works on the phone too. Changes are applied as a whole cfg, the same way as the Config tab
(checked and loaded by the firmware, saved only when that works). A cfg without a `SCHEDULER` gets one (uid
`schedule`) with the first schedule. With more than one root a list chooses the group.

## Decided

1. Items on the system clock wait for a valid time; timers run from boot.
2. Missed due times: the window `(lastRun, now]`, `lastRun` in RAM and RTC memory, from the boot time after a power
   loss; `maxLate` per item.
3. Time zone and DST: an `NTP` item in `/sys/cfg.json` with a POSIX TZ string.
4. The timer interval in one unit of choice (`everysec`, `everymin`, `everyhour`), stored as seconds.
5. No migration: `src/Scheduler`, `/schedule/list.json` and the `schedule` command are removed.
6. `dow` is a list of days (one item for mon-fri), not one item per day.
7. The GUI is an extension (no firmware build to change it) that applies the whole cfg.

## Open points

- The `RTC` system item (which chips, I2C or SPI, how it is set from NTP).
- The list of time zones in the GUI (a short list of common zones, or the full tz database names).
