# Scripts

Scripts hold the logic of a device: what happens when a value changes, a button is pressed or a sensor has a new
reading. They use the devices of `/hal/cfg.json` by their paths. Write and check them in the *Scripts* tab of the
GUI; it checks a script on the device before it is saved.

## Files

- `/scripts/list.txt`: the active scripts, one file name per line, in load order.
- `/scripts/<name>.txt`: one script each.

At boot, after a config reload, or on `hal/scripts/reload`, every listed script is validated. Only if all of them
are valid are they loaded and started. An error gives the file, line and column. When a reload fails, the scripts that
were loaded before keep running, so a typing error in a changed script does not stop the device. A config reload
that replaces the devices is the exception: the old scripts point to the old devices, so they are removed, and no
script runs until the scripts are valid for the new config.

Validation covers the syntax and the devices: every path must exist, every function must allow the use (read,
write, exec), and every event must exist on that device. So a typing error in a device name is found when the script
is loaded, not when the line runs at three in the morning.

## Example

```text
// open the henhouse door in the morning, close it when it is dark
on light@ValueChange then
    if light > 400 && door_state == 0 then
        door#open()
        door_state = 1
    elseif light < 50 && door_state == 1 then
        door#close()
        door_state = 0
    endif
endon

on button@Press then
    lamp ^= 1
endon
```

`light` (`ADC`), `door` (`ACTUATOR`, which has `open` and `close`), `door_state` (`VAR`), `button` (`BUTTON`, event
`Press`) and `lamp` (`DOUT`) are devices of `/hal/cfg.json`. Event and function names depend on the device type,
see below.

## Structure

### Trigger blocks

```text
on <device path>@<Event> then
    statements
endon
```

The block runs once each time the event fired since the last check (see "Reactive events" in
[ARCHITECTURE.md](ARCHITECTURE.md)). `on eachloop then … endon` runs in every main loop iteration.

An `if` block at the top level of a file (outside `on`) also runs in every iteration.

### Events

Common events (a device type supports a subset):

| Event | Fires when |
|---|---|
| `Begin` | the device has started |
| `CycleComplete` | a measuring cycle is done (e.g. all sensors of a 1-Wire group read) |
| `ValueChange` | its value changed |
| `StateChange` | its state changed (e.g. a relay or actuator) |
| `Read`, `Write`, `Exec` | a read, write or exec function ran successfully |
| `BracketRead`, `BracketWrite` | an indexed access `dev[i]` ran |
| `Timeout` | an operation timed out (e.g. an actuator did not reach its end stop) |
| `ReadError`, `WriteError`, `ExecError` | an operation failed |

Some types have their own events (e.g. `Press` of a `BUTTON`, `Interrupt` of a port expander). `hal/meta/reg/events` lists the
events of every type in the running firmware.

### Conditions

```text
if <expression> then
    ...
elseif <expression> then
    ...
else
    ...
endif
```

Blocks can be nested.

### Statements

| Statement | Meaning |
|---|---|
| `var1 = expression` | write the value of a device (a `VAR`, an output, a display field, ...) |
| `neo#color = 0xFF0000` | write a named function of a device |
| `birel#set()` | execute a function of a device (no parameters) |
| `arr[i] = expression` | indexed write |
| `x += 1` | compound assignment: `+= -= *= /= %= &= \|= ^= <<= >>=` |

One statement per line, or several separated by `;`.

## Expressions

| | |
|---|---|
| Values | `42`, `-3`, `2.5`, `0xFF` (hex) |
| Device values | `temps:a:b`, `hum#humidity` (a function), `arr[i]` |
| Arithmetic | `+ - * / %` |
| Bitwise | `& \| ^ << >>` |
| Compare | `== != < > <= >=` |
| Logic | `&&` or `and`, `\|\|` or `or` |
| Grouping | `( )` |

Values are numbers (`HALValue`: unsigned, signed, float, bool); the type follows the operands, as in C.

## Lexical rules

- Comments: `// to end of line` and `/* block */`.
- A line ending with ` \` continues on the next line.
- Keywords are not case sensitive: `on`, `then`, `endon`, `if`, `elseif`, `else`, `endif`, `and`, `or`, `eachloop`.
- Device paths use `:` between UIDs, `#` before a function name, `@` before an event name.

## Execution

Validated scripts are compiled when they load: expressions become RPN sequences, device references become direct
pointers. The runtime never searches for a name. Each main loop iteration checks the events of all `on` blocks; a
block runs to its end before the next one, without waiting or sleeping. Long running behaviour (a delay, a sequence)
belongs to devices (e.g. `DPOUT` pulse length, `ACTUATOR` timeouts) or to the scheduler.

Control from the command API:

| Command | |
|---|---|
| `hal/scripts/reload` | validate and load all scripts in `list.txt` |
| `hal/scripts/validate/<file>` | validate one file, load nothing |
| `hal/scripts/check/<name>/<text>` | validate a text sent with the command (the GUI uses it before saving) |
| `hal/scripts/stop`, `hal/scripts/start` | pause and resume |
| `hal/scripts/unload` | remove all loaded scripts |

More examples are in `pc_simulation/scripts`.
