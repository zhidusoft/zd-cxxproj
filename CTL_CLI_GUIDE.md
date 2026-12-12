# CTL CLI Framework Guide — Two-Layer CLI Design

> **Language / 语言**: This document is bilingual. English section first, Chinese section follows.
> See CLAUDE.md index for the entry point.

---

## English

### Overview

All `*ctl` command-line tools in this project follow a **two-layer CLI design**:

| Layer | Tool | Scope |
|-------|------|-------|
| **Layer 1** | `keelhostctl` | Host-level: enumerate and manage all VM instances running on a remote host |
| **Layer 2** | `mpcctrl`, `frontsensorctrl`, `pbcctrl`, … | Service-level: operate one specific VM instance of that service type |

Both layers communicate via the **ZCE ZVM RPC** framework (`zce::zvm::VirtualMachineStub`). The host is addressed through the `KEELHOST` environment variable or the `--host` flag.

> HostVM was renamed to **KeelHost** (ymwang78/KeelHost#48), and legacy compatibility removal is
> tracked in `keelcontrol/KeelHost#75`. Under the unified CLI convention, the Layer 1 tool is
> `keelhostctl` (`hostctrl` removed in `keelcontrol/KeelHost#98`), the host address variable is
> `KEELHOST`, and all tools MUST NOT silently fall back to legacy `HOSTVM`—when only `HOSTVM` is
> set (without `KEELHOST` or `--host`), they MUST exit with a migration error.
>
> **Rollout status**: Complete on `main` across all 9 CLI tools (`keelhostctl`, `mpcctrl`, `rtoctl`,
> `fgwctrl`, `frontsensorctrl`, `keeltaskctl`, `keeltracectl`, `identcli`, `keelsimctl`).

---

### 1. Global Conventions

#### 1.1 Host Address

```
KEELHOST=<ip>:<port>        # Environment variable (keelcontrol/KeelHost#75: all tools MUST reject HOSTVM-only with a migration error; landed on main for all 9 CLIs)
--host <ip>:<port>           # CLI flag (overrides env)
```

- Default port when omitted: **22500**
- IPv6: `KEELHOST=[::1]:22500`
- Local pipe (same machine, no network): `KEELHOST=pipe://zvm-main`

#### 1.2 Exit Codes

| Code | Meaning |
|------|---------|
| 0 | Success |
| 1 | General / usage error |
| 2 | Connection failed |
| 3 | RPC call returned a non-zero error code |
| 4 | Timeout |

#### 1.3 Output Modes

| Flag | Meaning |
|------|---------|
| *(default)* | Human-readable table / text |
| `--json` | JSON to stdout, errors to stderr |
| `--quiet` / `-q` | Suppress all output except errors |
| `-v` / `--verbose` | Show raw RPC method name and arguments |

#### 1.4 Shared Flags (every tool, every command)

```
--host <ip:port>      Host address (overrides KEELHOST env)
--timeout <ms>        RPC timeout in milliseconds (default: 5000)
--json                Machine-readable JSON output
-q, --quiet           Suppress normal output
-v, --verbose         Show RPC-level detail
--help                Show help
--version             Print tool version
```

---

### 2. Layer 1 — `keelhostctl`

`keelhostctl` connects to the ZVM host service and manages VM instances at the process level.

#### 2.1 Synopsis

```
keelhostctl [--host ip:port] <command> [args...]
```

#### 2.2 Commands

| Command | Arguments | Description |
|---------|-----------|-------------|
| `list` | `[--type <vmtype>]` | List all running VM instances |
| `status <name>` | | Show status of a specific VM |
| `boot <vmtype> <name>` | `[--path <dir>] [-- arg1 arg2...]` | Boot a new VM instance |
| `stop <name>` | `[--force]` | Gracefully stop (or force-kill) a VM |
| `restart <name>` | | Stop then boot with the same parameters |
| `logs <name>` | `[-n <lines>] [--follow]` | Tail the VM's log output |
| `module list` | | The modules the host has: built in or plugin, version, the directory it comes from |
| `module info <name>` | | One module, with the vmtypes it provides and the modules it requires or extends |
| `module check [<name>]` | `[--json]` | Load each plugin in a throwaway process and check it against its `module.xml` and the host's libzce, without calling its `init`; exit code 3 when something is wrong |

#### 2.3 Examples

```bash
# List all VMs on default host
KEELHOST=192.168.1.100:22500 keelhostctl list

# List only MPC-type VMs
KEELHOST=192.168.1.100:22500 keelhostctl list --type TaijiMPC

# Boot an MPC instance named "project1"
KEELHOST=192.168.1.100:22500 keelhostctl boot TaijiMPC project1 --path /data/mpc/project1

# Stop instance "project1" gracefully
KEELHOST=192.168.1.100:22500 keelhostctl stop project1

# Follow logs in real time
KEELHOST=192.168.1.100:22500 keelhostctl logs project1 --follow
```

#### 2.4 `list` Output Format

```
NAME          TYPE        STATUS      ADDR              UPTIME
project1      TaijiMPC    running     192.168.1.100:22501   3h 42m
project2      TaijiMPC    stopped     -                 -
ident_svc     ZIdent      running     192.168.1.100:22502   10m 5s
```

---

### 3. Layer 2 — Service-Specific CTL Tools

#### 3.1 General Synopsis

```
[KEELHOST=ip:port] <toolname> <instance> <noun> <verb> [positional-args...] [flags...]
```

- **`<instance>`**: VM instance name or ID (as shown in `keelhostctl list`)
- **`<noun>`**: The resource category (variable group, model, project, …)
- **`<verb>`**: The action (get, set, add, del, list, start, stop, …)

#### 3.2 Standard Noun-Verb Matrix

All service-specific CTL tools MUST support these verbs for applicable nouns:

| Verb | Meaning | HTTP analogy |
|------|---------|--------------|
| `list` | Enumerate items | GET (collection) |
| `get <id>` | Fetch one item | GET (single) |
| `add <id> [args]` | Create / append item | POST |
| `set <id> <field> <value>` | Update field(s) | PATCH |
| `del <id>` | Remove item | DELETE |
| `swap <id1> <id2>` | Swap two items | PATCH |
| `clear` | Remove all items of this noun | DELETE (all) |
| `start` | Begin an operation (testing, controlling, …) | POST /start |
| `stop` | End an operation | POST /stop |
| `status` | Query current state | GET /status |
| `exec <name>` | Execute a named script or task | POST /exec |

---

### 4. `mpcctrl` — MPC Instance Control

`mpcctrl` is the Layer 2 CTL tool for the `libmpc` / `TaijiMPC` service.

#### 4.1 Synopsis

```
[KEELHOST=ip:port] mpcctrl <instance> <noun> <verb> [args...] [flags...]
```

#### 4.2 Noun Catalog

| Noun | Full Name | Tag Type byte |
|------|-----------|---------------|
| `mv` | Manipulated Variable (操纵变量) | 0 |
| `cv` | Controlled Variable (被控变量) | 1 |
| `dv` | Disturbance Variable (扰动变量) | 2 |
| `tv` | Tracking Variable (跟踪变量) | 3 |
| `sv` | Status Variable (状态变量) | 4 |
| `model` | Control model matrix | — |
| `project` | Project-level configuration | — |
| `test` | Testing session | — |
| `control` | Control loop | — |
| `script` | Embedded scripts | — |
| `ident` | System identification | — |
| `pl` | KR260 PL devices of the worker process (process-wide, 4.10) | — |
| `timing` | Beat timing of the control and simulation loops (4.11) | — |

#### 4.3 Variable Commands (`mv`, `cv`, `dv`, `tv`, `sv`)

```bash
# List all MVs
mpcctrl <instance> mv list

# Add a new MV at position 0
mpcctrl <instance> mv add MV1 0
# Add at end (append): use "." as position
mpcctrl <instance> mv add MV1 .

# Remove MV at index 2
mpcctrl <instance> mv del 2

# Set numeric value of MV index 1 (during testing)
mpcctrl <instance> mv set 1 value 3.14

# Set tag name of MV index 1
mpcctrl <instance> mv set 1 name "PV101.SP"

# Swap MV index 0 and index 2
mpcctrl <instance> mv swap 0 2

# Clear all MVs
mpcctrl <instance> mv clear
```

**`add` positional-args:**
```
mpcctrl <instance> <noun> add <tag-name> <position>
    <tag-name>   string   tag identifier
    <position>   int      0-based insertion index; "." means append
```

**`set` positional-args:**
```
mpcctrl <instance> <noun> set <index> <field> <value>
    <index>   int     0-based tag index
    <field>   string  "value" | "name" | "sp" | "hi" | "lo" | …
    <value>   varies  numeric or string
```

#### 4.4 Model Commands

```bash
# Show all models (as matrix summary)
mpcctrl <instance> model list

# Get single model at row 0, col 1
mpcctrl <instance> model get 0 1

# Set model value at (row=0, col=1, step=5) to 0.42
mpcctrl <instance> model set 0 1 5 0.42

# Push new model matrix (from JSON file)
mpcctrl <instance> model upload --file model.json

# Start auto-tuning
mpcctrl <instance> model autotune start

# Apply auto-tuned values
mpcctrl <instance> model autotune apply

# Enable / disable one control-model cell (isEnabledControl). apply-ident keeps the
# cell's previous flag, and a new project starts with every cell disabled, so a
# command-line "identify -> apply -> control" run needs this step.
mpcctrl <instance> model enable <wp> <cv> <mvdv> 1
```

#### 4.5 Project Commands

```bash
# Show project configuration summary
mpcctrl <instance> project status

# Download full project config (to file or stdout)
mpcctrl <instance> project download [--file config.json]

# Upload (replace) full project config
mpcctrl <instance> project upload --file config.json

# Reload project from disk (hot reload)
mpcctrl <instance> project reload

# Set a numeric project parameter (by enum index or name)
mpcctrl <instance> project set SampleTime 2.0

# Set a string project parameter
mpcctrl <instance> project set Description "Reactor loop"
```

#### 4.6 Test Session Commands

```bash
# Start testing
mpcctrl <instance> test start [--duration <seconds>]

# Stop testing
mpcctrl <instance> test stop

# Query testing status
mpcctrl <instance> test status
```

#### 4.7 Control Loop Commands

```bash
# Start MPC control
mpcctrl <instance> control start

# Start simulation mode
mpcctrl <instance> control start --simulate

# Stop control
mpcctrl <instance> control stop

# Query control status (with a "PL devices" line: each device's state, since when one is
# disabled and when it is retried; "pl" in --json)
mpcctrl <instance> control status
```

#### 4.8 Script Commands

```bash
# List scripts
mpcctrl <instance> script list

# Show script content
mpcctrl <instance> script get <script-name>

# Upload / update script from file
mpcctrl <instance> script set <script-name> --file my_script.lua

# Execute a script
mpcctrl <instance> script exec <script-name>

# Validate without executing
mpcctrl <instance> script exec <script-name> --dry-run
```

#### 4.9 Identification Commands

```bash
# Run online identification (timeout 60 s)
mpcctrl <instance> ident online --timeout 60000

# Ask the Python identification algorithm to export files (ignored by older KeelHost / HostVM)
mpcctrl <instance> ident online --export-file --timeout 60000

# Estimate delays
mpcctrl <instance> ident delay --timeout 30000

# Design test
mpcctrl <instance> ident design --timeout 120000

# Cancel the running identification task (optionally only the given requestId)
mpcctrl <instance> ident cancel
mpcctrl <instance> ident cancel 42

# Import identification data from CSV (header: DateTime,TAG1,TAG2,...).
# Replaces the current testing-data round; rejected while a test is running.
# --period is required when the CSV has no DateTime column.
mpcctrl <instance> ident import --file data.csv --period 60

# Append a further chunk to the round started by the import above
mpcctrl <instance> ident import --file more.csv --append

# Map CSV column names onto project tag names
mpcctrl <instance> ident import --file data.csv --map "FI-101=FIC101" --map "TI-102=TI102"

# Tune the per-request chunk size (default 20000 points); the first chunk overwrites,
# the rest are appended
mpcctrl <instance> ident import --file big.csv --chunk 50000

# Export testing/identification data as CSV (optionally only the last N points)
mpcctrl <instance> ident export --file dump.csv --max-points 10000

# Permanently delete samples from the testing history to free capacity.
# Without ranges: drop every slice that is currently deselected.
mpcctrl <instance> ident compact --yes

# With explicit zero-based half-open ranges (<start>:<length>), repeatable
mpcctrl <instance> ident compact 0:500 12000:3000 --yes
```

Compaction is irreversible, so `--yes` is mandatory; it is rejected while a test is
running. Deleting a range in the middle leaves the data on either side no longer
time-adjacent, so the server records a **segment boundary** there — it does not insert
NaN or placeholder samples to represent the gap. The gap length is whatever the real
timestamps on both sides say it is. Identification then treats the two sides as separate
batches: the first sample of each later segment is excluded from the fit so that no
regression row spans the seam. That sample is still stored and still displayed; it is a
real sample, just not fed to the fit.

The response carries `historyRevision`, which increments whenever existing sample indices
shift (compaction, or replacing the round). Clients must discard any index-based cache and
re-pull the whole round when it changes — incremental top-ups no longer line up.

#### 4.10 PL Device Commands (`pl`)

On the KR260 deployment, three PL devices serve the MPC of a worker process: the dynamic
QP's kernel (`mpcqp_kernel`), the free prediction's IP (`mpcpred_kernel`) and the K⁻¹ /
action-block IP (`mpckinv_kernel`), on the shared buffer `mpcqp_buf`. libmpcengine opens each
at its first use and keeps it mapped; the deployment's unload guard unloads or swaps a PL
application only while no process maps any of them. `pl` is how an operator makes a running
worker let go of them, and take them back, without stopping KeelHost.

**Scope: the whole worker process**, not only `<instance>`: every TaijiMPC instance of that
KeelHost worker shares the three devices. The instance only names the worker to reach. Other
processes are not affected. The commands can be called at any time: controlling, simulating
or idle.

```bash
# Release the three devices and keep them released: waits for a PL job in progress,
# closes (unmaps) every device; no device is probed again until `pl start`. Every cycle
# meanwhile runs on the software fallbacks (dynamic QP: the software fixed-point kernel
# with DynamicQpKernel=1, else SCS; prediction and action block: software; K^-1: Cholesky).
mpcctrl <instance> pl stop

# Back to unprobed: released, unavailable and disabled devices are probed at their next use,
# the consecutive-timeout count is cleared (this also ends the "disabled after three timeouts"
# state without restarting KeelHost). A device that is ready stays open.
mpcctrl <instance> pl start

# Read only
mpcctrl <instance> pl status
mpcctrl <instance> pl status --json
```

Each device reports `state` — `unprobed`, `ready`, `unavailable`, `disabled` or `released` —
the library's `reason` (the device's description when ready, else why not), `coreVersion`
(of the open device, 0 when none is open) and `consecutiveTimeouts`; since the process started,
`requests`, `answered`, `timeouts`, `lateDone`, `disabledEvents` and `retries`; while disabled,
`disabledSinceUnixMs` (ms since 1970-01-01 UTC) and `nextRetrySeconds` (-1 when there is no
retry). The human output adds a line with the counts and, for a disabled device, "disabled since
<UTC time>, retry in N s" or "disabled since <UTC time>, no retry (pl start resumes it)". `--json`
writes
`{"errcode":0,"errdesc":"","data":{"scope":"process","operation":"stop|start|status",
"devices":[{"device","uioName","state","reason","coreVersion","consecutiveTimeouts","requests",
"answered","timeouts","lateDone","disabledEvents","retries","disabledSinceUnixMs",
"nextRetrySeconds"}, ...]}}`,
with `coreVersion` as a hex string (`"0x4d51030320600c05"`: a 64-bit value does not fit a
JSON number). `-q` prints nothing on success, `-v` names the RPC method. Each call also leaves
one WARN line in the service log: instance, operation, result.

Exit codes as in 1.2: an unknown verb or an extra argument is a usage error (1) found before
connecting; 2 the instance cannot be reached; 3 the RPC failed (also a service without these
methods: `ZVM_ERROR_INVALIDMETHOD`); 4 the RPC timed out.

| CTL command | RPC method | Arguments | Reply |
|-------------|-----------|-----------|-------|
| `pl stop` | `stopPlDevices` | *(none)* | `PlDevicesReply` |
| `pl start` | `startPlDevices` | *(none)* | `PlDevicesReply` |
| `pl status` | `getPlDeviceStatus` | *(none)* | `PlDevicesReply` |

`PlDevicesReply` (ZDL, `backend/include/zmpc/zmpc.ptl`): `astring scope` (always `"process"`),
`astring operation`, `PlDeviceStatus devices[~]` in the order dynamic_qp, prediction, kinv;
`PlDeviceStatus`: `astring device`, `astring uioName`, `astring state`, `astring reason`,
`uint64 coreVersion`, `int32 consecutiveTimeouts`, then (appended 2026-12; an older service
sends zeros) `uint64 requests`, `uint64 answered`, `uint64 timeouts`, `uint64 lateDone`,
`uint64 disabledEvents`, `uint64 retries`, `int64 disabledSinceUnixMs`, `double nextRetrySeconds`.

**Retry after disabled** (KR260 deployment manual item 14): with `XOPTCON_MPC_PL_RETRY_SECONDS`
set in `keelhost.xml` (whole seconds 0..86400; the deployment uses 60; unset or 0: no retry;
any other value is logged as an ERROR and leaves the retry as it was, off unless set), a device
disabled after three timeouts in a row is probed again at its first use that many seconds later,
on trial: one more timeout disables it again, so a failed retry costs one timeout bound and the
cycle is still answered by the fallback. `pl start` still ends the disabled state at once. Every
change of a device's state also goes into the instance log, once per worker process: disabled,
and still disabled after a retry, as ERROR; unavailable and back on the PL as WARN; ready,
released and unprobed as INFO.

Swapping the PL application of a running worker:

```bash
mpcctrl <instance> pl stop                                             # all three released
sudo /usr/local/sbin/mpcqp_unload_if_loaded.sh --wait 10               # unload through the guard
sudo /usr/local/sbin/mpcqp_unload_if_loaded.sh --ensure <app> --wait 10   # load the new application
mpcctrl <instance> pl start                                            # each device probed at its next use
mpcctrl <instance> pl status   # after a control cycle: QP and prediction ready if the application has them
```

`pl start` only allows the probe: a device shows `unprobed` until a cycle uses it. The QP kernel and
the prediction IP are used every cycle, so look at `pl status` after at least one cycle. The K^-1 /
action-block IP is used only by a cycle that changes the K^-1 matrix set or the action block's tables:
it stays `unprobed` until such a cycle (with a project that changes neither, for good), and then
turns `ready` (or `unavailable` on an application without it). `pl stop` does not wait for a block that timed out
and may still run on an IP; the guard looks again for about 3 s and refuses while an IP is busy, so
an unload refused for a busy IP can simply be tried again a little later.

Control does not stop: between `pl stop` and `pl start` every cycle has its answer from the
software fallbacks. A forgotten `pl start` leaves the worker on the software (the target
scale's QP takes about 300 ms on the A53); `pl status` and the log show it.

#### 4.11 Beat Timing (`timing`)

The beat times of an instance's control loop, or of its simulation loop, without a measurement
build (KR260 deployment manual item 9). Each loop keeps the last 1024 beats: the control thread
writes one fixed-size record per beat (no allocation, no lock, no system call) and
`timing status` computes the distribution on request.

```bash
mpcctrl <instance> timing status                    # control loop, every beat kept (at most 1024)
mpcctrl <instance> timing status --simulate         # simulation loop
mpcctrl <instance> timing status --last 100 --json  # the last 100 beats
```

`--last N` takes the last N beats, N a whole decimal number 0..4294967295; 0, or more beats than
the loop keeps, is the same as leaving `--last` out (every beat kept).

Per beat: `beat` (the loop's whole beat: read, scripts, calculation, write, history), `step`
(the controller step inside it), `calculation` (libmpcengine's `calculate()`), `dynamicSolve`
(the dynamic QP, whoever answered) and `plKernel` (the ADMM kernel: PL sync and run, or the
software kernel; only beats that went through ADMM). For each: `count`, `p50Ms`, `p99Ms`,
`maxMs`, `meanMs`, percentiles by nearest rank (the ceil(p·n)-th smallest). Also who answered
the dynamic QP (`admm_pl`, `admm_sw`, `scs`, `clarabel`, `other`, `none`), PL late completions
and failed calculations. `--json` writes `{"errcode":0,"errdesc":"","data":{"loop",
"capacity","totalBeats","beats","firstUnixMs","lastUnixMs","beat":{...},"step":{...},
"calculation":{...},"dynamicSolve":{...},"plKernel":{...},"solvers":{...},"plLateDone",
"calculationFailed"}}`. Once a minute the service also logs one summary line per loop that had
beats (`[MPC] beat timing, control loop, ...`).

Exit codes as for `pl`: an unknown verb, an extra argument, or a `--last` without a value or with
anything but a whole decimal number 0..4294967295 (an empty string, `abc`, `10s`, `10.5`, `+5`,
`-1`, or the next option taken as its value, as in `--last --simulate`) is a usage error (1)
found before connecting; 2 the instance cannot be reached; 3 the RPC failed (a service without
the method: `ZVM_ERROR_INVALIDMETHOD`); 4 the RPC timed out.

| CTL command | RPC method | Arguments | Reply |
|-------------|-----------|-----------|-------|
| `timing status [--simulate] [--last N]` | `getLoopTiming` | `LoopTimingRequest {byte simulate, uint32 lastBeats}` | `LoopTimingReply` |

---

### 5. `frontsensorctrl` — FrontSensor Instance Control

`frontsensorctrl` is the Layer 2 CTL tool for the `FrontSensor` service (vmtype `FrontSensor`, the online
engine in `modules/FrontSensor/backend`; `softsensorctrl` / vmtype `SoftSensor` before 2026-11). It drives the online end of a FrontSensor soft sensor:
configuration, tag binding, the estimation loop, closed-loop lab calibration, prediction
history export, and the three Python script hooks.

> **Naming.** The §7 rule would spell it `frontsensorctl`. This tool follows the migration
> plan and the existing `mpcctrl` instead — `frontsensorctrl`. It is the one documented
> exception; new tools should follow §7.

#### 5.1 Synopsis

```
[KEELHOST=ip:port] frontsensorctrl <instance> <noun> <verb> [args...] [flags...]
```

`<instance>` is the `vmname` from `keelhost.xml`. Instance ports live in **22610–22699**
(clear of the MPC range 22520–22599) and are discovered automatically via `listVM`.

#### 5.2 Noun Catalog

| Noun | Scope |
|------|-------|
| `project` | Project-level configuration: download/upload/reload/status, single-field edits |
| `sensor` | Soft sensors: list / add / del |
| `model` | `.ssmdl` model package import |
| `tag` | DCS tag bindings: set / verify / list |
| `run` | The periodic estimation loop: start / stop / status |
| `lab` | Closed-loop lab calibration: submit / history |
| `his` | Prediction history export |
| `script` | The three Python hooks: get / set / exec |
| `opc` | OPC server enumeration |

#### 5.3 Project Commands

```bash
# Summary, or the full config file with --file
frontsensorctrl ss1 project download [--file p.zssm]
frontsensorctrl ss1 project upload --file p.zssm     # whole-config replace
frontsensorctrl ss1 project reload                   # re-read from disk
frontsensorctrl ss1 project status                   # instance / runtime state

# Single-field edits. The trailing index is the sensor index for sensor-scoped fields.
frontsensorctrl ss1 project set sample-period 60
frontsensorctrl ss1 project set correction-coef 0.5 0
frontsensorctrl ss1 project str datasource-uri "opc.da://10.0.0.5/OPC.Server.1"
```

Field names are listed by `frontsensorctrl --help`.

#### 5.4 Sensor, Model and Tag Commands

```bash
frontsensorctrl ss1 sensor list
frontsensorctrl ss1 sensor add "TC-101" .        # "." = append
frontsensorctrl ss1 sensor del 2
frontsensorctrl ss1 model import 0 --file TC101.ssmdl

# tag set <scope> <sensor-idx> <var-idx> <tag> [rw] [type]
#   scope: input | output | lab-value | lab-time | lab-ack | custom
#   rw:    local | read | write | rdwrt     (default read)
#   type:  long | double | bool             (default double)
frontsensorctrl ss1 tag set input  0 0 TI101 read
frontsensorctrl ss1 tag set output 0 0 AI_TC101 write
frontsensorctrl ss1 tag set lab-ack 0 0 LAB_ACK rdwrt    # must be writable

frontsensorctrl ss1 tag verify                   # read every bound tag once
frontsensorctrl ss1 tag list
```

`lab-time` takes `<var-idx>` 0..5 for the year/month/day/hour/minute/second tags.

#### 5.5 Run and Lab Commands

```bash
frontsensorctrl ss1 run start
frontsensorctrl ss1 run status
frontsensorctrl ss1 run stop                     # runtime state is flushed to disk

# <time>: omitted or '.' = now, digits = UTC unix seconds,
#         "YYYY-MM-DD HH:MM:SS" = LOCAL wall clock (same as the DCS lab-time tags)
frontsensorctrl ss1 lab submit 0 128.5 "2026-08-27 13:45:30"
frontsensorctrl ss1 lab history 0
```

#### 5.6 History Export

```bash
# By global index: start='.' means oldest, count=0 means all
frontsensorctrl ss1 his export 0 [<start>] [<count>]

# By TIME RANGE (either form, not both); '.' on one side leaves it open
frontsensorctrl ss1 his export 0 --from "2026-08-27 08:00:00" --to .                                 --local-time --file new.csv
```

CSV columns: `index,timestamp_utc[,timestamp_local],predicted,y_model,bias,calc_status`.
Timestamps are **UTC unix seconds**; `--local-time` only *adds* a wall-clock column, so
a mis-converted timezone is visible on the spot.

#### 5.7 Script and OPC Commands

```bash
frontsensorctrl ss1 script get [<kind>] [--file p.py]   # kind: init|input|output
frontsensorctrl ss1 script set <kind> --file p.py       # rejected while estimating
frontsensorctrl ss1 script exec <kind>                  # dry-run on a snapshot
frontsensorctrl ss1 opc servers 10.0.0.5
```

`script exec` runs on a snapshot: no DCS write, no runtime change. It prints stdout and,
on failure, the traceback, exiting `3`.

#### 5.8 RPC Method Mapping

| Command | RPC |
|---------|-----|
| `project download` | `downloadProject(Config\|Script)` |
| `project upload` | `uploadProjectConfig` |
| `project reload` | `reloadProjectConfig` |
| `project status` / `run status` / `lab history` | `runtimeStatus` |
| `project set` / `project str` | `setProjectReal` / `setProjectString` |
| `sensor list` / `tag list` | `downloadProject(Config)` |
| `sensor add` / `sensor del` | `addDelSensor` |
| `model import` | `importModelPackage` |
| `tag set` | `setTagLink` |
| `tag verify` | `verifyTags` |
| `run start` / `run stop` | `startEstimating` / `stopEstimating` |
| `his export` | `downloadHisDataRange` (chunked; `--from/--to` filters client-side) |
| `lab submit` | `submitLabSample` |
| `script get` | `downloadProject(Script)` |
| `script set` / `script exec` | `setScript` / `executeScript` |
| `opc servers` | `enumOpcServers` |

#### 5.9 Companion Tool: `frontsensor_paracmp`

Shipped alongside `frontsensorctrl`, but **not** a CTL tool — it never connects to a
KeelHost. It compares two prediction series (VB6 legacy vs. the new system) offline:

```bash
frontsensor_paracmp vb.csv new.csv --ref-time "时间" --ref-value "预估值" \
                                  --tol 0.05 --align-tol 30 --warmup 25
```

Besides the per-point tolerance it also enforces the whole-run criteria it can evaluate:
`--max-bias` (systematic offset, defaults to **half the average per-point tolerance of the
compared samples**)
and `--min-coverage` (alignment coverage, defaults to **0.95**) are on by default;
`--min-points` is opt-in. All four are printed as passed / failed / **unchecked** — a
silently disabled criterion must not look like a passing one. A constant bias can keep
every single point inside tolerance while still meaning a constant term is wrong.

Its exit codes are therefore **different** from the CTL set (§8): `0` all criteria passed,
`1` usage/file error, `2` a criterion failed, `3` nothing comparable lined up.
Full usage in `modules/FrontSensor/backend/manual/PARALLEL_RUN.md`.

#### 5.10 Config Edits Are Rejected While Estimating

`project upload/set/str`, `sensor add/del`, `model import`, `tag set/verify` and
`script set` all return `BUSY` while the estimation loop is running — stop it first.
The only exceptions are `project set plot-upper|plot-lower`, which the loop never reads.
`script get` / `script exec` stay available (one is read-only, the other runs on a snapshot).

---

### 6. Implementing a New CTL Tool

When adding a CTL tool for a new library (`libxxx` → `xxxctrl`):

#### 6.1 File Layout

```
xxxctrl/
├── CMakeLists.txt
├── src/
│   ├── main.cpp              # main(): arg parsing, reactor startup, dispatch
│   ├── xxxctrl_client.h      # XxxCtlClient: wraps VirtualMachineStub
│   ├── xxxctrl_client.cpp
│   ├── cmd_<noun1>.h/cpp     # One file pair per noun
│   ├── cmd_<noun2>.h/cpp
│   └── ctl_output.h          # Shared output helpers (table, JSON)
```

#### 6.2 Implementation Skeleton

```cpp
// main.cpp
int main(int argc, char** argv) {
    // 1. Parse global flags (--host, --timeout, --json, -v)
    //    Then dispatch: argv[1] = instance, argv[2] = noun, argv[3] = verb
    std::string host = resolveHost(argc, argv);   // KEELHOST env or --host
    std::string instance = argv[1];
    std::string noun     = argv[2];
    std::string verb     = argv[3];

    // 2. Set up ZCE reactor (single-threaded, one-shot)
    auto reactor = zce::makeReactor();
    auto stub    = zce::SmartPtr<zce::zvm::VirtualMachineStub>(new zce::zvm::VirtualMachineStub());
    stub->initStub(scheduler, reactor, "");

    // 3. Boot a proxy VM targeting the remote instance
    auto vm_proxy = stub->boot(instance, host_ip, host_port, false, timeout_ms, {}, {});

    // 4. Dispatch to command handler
    int exit_code = dispatchCommand(stub, vm_proxy, noun, verb, remaining_args);

    // 5. Run reactor until the RPC response arrives
    reactor->run();
    return exit_code;
}
```

```cpp
// xxxctrl_client.h  — thin wrapper for type-safe RPC calls
class XxxCtlClient {
    zce::zvm::VirtualMachineStubPtr stub_;
    zce::SmartPtr<zce::Object>      proxy_;
    int                             timeout_ms_;
public:
    // Generic call — returns synchronously (blocks reactor until response)
    template <typename Req, typename Resp>
    int call(const std::string& method, const Req& req, Resp& out);

    // Zero-arg call
    template <typename Resp>
    int call0(const std::string& method, Resp& out);
};
```

#### 6.3 Command Handler Pattern

```cpp
// cmd_mv.cpp
int cmdMv(XxxCtlClient& client, const std::string& verb,
          const std::vector<std::string>& args) {
    if (verb == "list") {
        return cmdMvList(client);
    } else if (verb == "add") {
        return cmdMvAdd(client, args);   // args: [name, position]
    } else if (verb == "set") {
        return cmdMvSet(client, args);   // args: [index, field, value]
    } else if (verb == "del") {
        return cmdMvDel(client, args);   // args: [index]
    } else if (verb == "swap") {
        return cmdMvSwap(client, args);  // args: [index1, index2]
    } else if (verb == "clear") {
        return cmdMvClear(client);
    } else {
        return usageError("mv", verb);
    }
}
```

#### 6.4 Output Helper Conventions

```cpp
// ctl_output.h
namespace ctl_output {
    // Print one row to a growing table; call flush() at the end
    void tableRow(const std::vector<std::string>& cells);
    void tableFlush();

    // Print success message (suppressed with --quiet)
    void ok(const std::string& msg);

    // Print error to stderr; returns exit code 3
    int rpcError(const std::string& method, int error_code);

    // JSON output (when --json flag set)
    void jsonValue(const nlohmann::json& j);
}
```

---

### 7. Naming Conventions for CTL Tools

| Concern | Convention | Example |
|---------|-----------|---------|
| Tool binary name | `<libname>ctl` (drop "lib" prefix) | `mpcctrl`, `pbcctrl` |
| Noun names | lowercase, no hyphens | `mv`, `cv`, `model`, `project` |
| Verb names | lowercase, no hyphens | `list`, `add`, `set`, `del`, `start`, `stop` |
| Flag names | `--kebab-case` | `--dry-run`, `--follow` |
| Env variable | `KEELHOST` (unified convention under `keelcontrol/KeelHost#75`: all tools MUST NOT fall back to `HOSTVM` and MUST exit with an error when only `HOSTVM` is set; landed on `main` for all 9 CLIs) | `KEELHOST=10.0.0.1:22500` |

---

### 8. Error Handling Rules

1. **Connection errors** → exit code 2, print `"error: cannot connect to <host>"` to stderr.
2. **RPC non-zero** → exit code 3, print `"error: <method> returned <code>: <description>"`.
3. **Timeout** → exit code 4, print `"error: timeout waiting for <method>"`.
4. **Bad arguments** → exit code 1, print usage and `"error: <description>"`.
5. Never print stack traces to stdout; use stderr for all error output.
6. `--json` flag: errors go to stderr as plain text; stdout always contains valid JSON or is empty.

---

---

## 中文

### 概述

本项目中所有 `*ctl` 命令行工具遵循**两层 CLI 设计**：

| 层级 | 工具 | 职责 |
|------|------|------|
| **第一层** | `keelhostctl` | 主机层：枚举和管理远程主机上运行的所有 VM 实例 |
| **第二层** | `mpcctrl`、`frontsensorctrl`、`pbcctrl` 等 | 服务层：对该服务类型的某个具体 VM 实例进行操作 |

两层均通过 **ZCE ZVM RPC** 框架（`zce::zvm::VirtualMachineStub`）通信。主机地址通过环境变量 `KEELHOST` 或 `--host` 参数指定。

> HostVM 已改名 **KeelHost**（ymwang78/KeelHost#48），旧名兼容移除由 `keelcontrol/KeelHost#75` 统筹推进。
> 按统一 CLI 规范：第一层工具仅提供 `keelhostctl`（`hostctrl` 别名随 `keelcontrol/KeelHost#98` 移除），
> 主机地址环境变量为 `KEELHOST`；所有工具**禁止静默回退**读取 `HOSTVM`，仅设置旧环境变量 `HOSTVM`
> （未设置 `KEELHOST` 且未传 `--host`）时必须明确报错退出并提示迁移至 `KEELHOST`。
>
> **落地现状**：全部 9 个 CLI 工具（`keelhostctl`、`mpcctrl`、`rtoctl`、`fgwctrl`、`frontsensorctrl`、
> `keeltaskctl`、`keeltracectl`、`identcli`、`keelsimctl`）均已合入各自 `main` 主干并实施该报错。

---

### 1. 全局约定

#### 1.1 主机地址

```
KEELHOST=<ip>:<port>        # 环境变量（keelcontrol/KeelHost#75：所有工具仅设 HOSTVM 时必须报错退出并提示迁移；全部 9 个 CLI 已合入主干）
--host <ip>:<port>           # CLI 参数（覆盖环境变量）
```

- 省略端口时默认使用 **22500**
- IPv6：`KEELHOST=[::1]:22500`
- 本机命名管道（无网络）：`KEELHOST=pipe://zvm-main`

#### 1.2 退出码

| 码 | 含义 |
|----|------|
| 0 | 成功 |
| 1 | 通用/用法错误 |
| 2 | 连接失败 |
| 3 | RPC 调用返回非零错误码 |
| 4 | 超时 |

#### 1.3 输出模式

| 参数 | 含义 |
|------|------|
| *(默认)* | 人类可读的表格/文本 |
| `--json` | JSON 输出到 stdout，错误输出到 stderr |
| `--quiet` / `-q` | 抑制所有输出（仅报错） |
| `-v` / `--verbose` | 显示 RPC 方法名及原始参数 |

#### 1.4 所有工具通用参数

```
--host <ip:port>      主机地址（覆盖 KEELHOST 环境变量）
--timeout <ms>        RPC 超时时间，单位毫秒（默认 5000）
--json                机器可读的 JSON 输出
-q, --quiet           抑制正常输出
-v, --verbose         显示 RPC 层级详情
--help                显示帮助
--version             打印工具版本
```

---

### 2. 第一层 — `keelhostctl`

`keelhostctl` 连接 ZVM 宿主服务，在进程级别管理 VM 实例。

#### 2.1 语法

```
keelhostctl [--host ip:port] <command> [args...]
```

#### 2.2 命令列表

| 命令 | 参数 | 说明 |
|------|------|------|
| `list` | `[--type <vmtype>]` | 列出所有运行中的 VM 实例 |
| `status <name>` | | 查看指定 VM 的状态 |
| `boot <vmtype> <name>` | `[--path <dir>] [-- arg1 arg2...]` | 启动一个新 VM 实例 |
| `stop <name>` | `[--force]` | 优雅停止（或强制终止）VM |
| `restart <name>` | | 停止后以相同参数重新启动 |
| `logs <name>` | `[-n <lines>] [--follow]` | 追踪 VM 日志输出 |
| `module list` | | 主机上的模块：内置还是插件、版本、来自哪个目录 |
| `module info <name>` | | 单个模块，含它提供的 vmtype、requires 与 extends |
| `module check [<name>]` | `[--json]` | 起一个临时进程逐个加载插件，与 `module.xml` 和主机的 libzce 核对，不调 `init`；有问题时退出码为 3 |

#### 2.3 示例

```bash
# 列出默认主机上的所有 VM
KEELHOST=192.168.1.100:22500 keelhostctl list

# 只列出 MPC 类型的 VM
KEELHOST=192.168.1.100:22500 keelhostctl list --type TaijiMPC

# 启动名为 "project1" 的 MPC 实例
KEELHOST=192.168.1.100:22500 keelhostctl boot TaijiMPC project1 --path /data/mpc/project1

# 优雅停止 "project1"
KEELHOST=192.168.1.100:22500 keelhostctl stop project1

# 实时跟踪日志
KEELHOST=192.168.1.100:22500 keelhostctl logs project1 --follow
```

---

### 3. 第二层 — 服务专属 CTL 工具

#### 3.1 通用语法

```
[KEELHOST=ip:port] <工具名> <实例> <名词> <动词> [位置参数...] [选项...]
```

- **`<实例>`**：VM 实例名称或 ID（见 `keelhostctl list` 输出）
- **`<名词>`**：资源分类（变量组、模型、项目等）
- **`<动词>`**：操作类型（get、set、add、del、list、start、stop 等）

#### 3.2 标准名词-动词矩阵

所有服务专属 CTL 工具对适用的名词**必须**支持以下动词：

| 动词 | 含义 | HTTP 类比 |
|------|------|-----------|
| `list` | 枚举列表 | GET（集合） |
| `get <id>` | 获取单项 | GET（单项） |
| `add <id> [args]` | 创建/追加 | POST |
| `set <id> <field> <value>` | 更新字段 | PATCH |
| `del <id>` | 删除 | DELETE |
| `swap <id1> <id2>` | 交换两项 | PATCH |
| `clear` | 清除该名词下所有项 | DELETE（全部） |
| `start` | 开始操作（测试、控制等） | POST /start |
| `stop` | 结束操作 | POST /stop |
| `status` | 查询当前状态 | GET /status |
| `exec <name>` | 执行脚本或任务 | POST /exec |

---

### 4. `mpcctrl` — MPC 实例控制

`mpcctrl` 是 `libmpc` / `TaijiMPC` 服务的第二层 CTL 工具。

#### 4.1 语法

```
[KEELHOST=ip:port] mpcctrl <实例> <名词> <动词> [参数...] [选项...]
```

#### 4.2 名词目录

| 名词 | 全称 | Tag Type 字节值 |
|------|------|----------------|
| `mv` | 操纵变量（Manipulated Variable） | 0 |
| `cv` | 被控变量（Controlled Variable） | 1 |
| `dv` | 扰动变量（Disturbance Variable） | 2 |
| `tv` | 跟踪变量（Tracking Variable） | 3 |
| `sv` | 状态变量（Status Variable） | 4 |
| `model` | 控制模型矩阵 | — |
| `project` | 项目级配置 | — |
| `test` | 测试会话 | — |
| `control` | 控制回路 | — |
| `script` | 内嵌脚本 | — |
| `ident` | 系统辨识 | — |
| `pl` | KR260 的 PL 设备（整个 worker 进程，见 4.10） | — |
| `timing` | 控制循环、仿真循环的逐拍时间（见 4.11） | — |

#### 4.3 变量命令（`mv`、`cv`、`dv`、`tv`、`sv`）

```bash
# 列出所有操纵变量
mpcctrl <实例> mv list

# 在位置 0 新增一个 MV
mpcctrl <实例> mv add MV1 0
# 追加到末尾：位置用 "." 表示
mpcctrl <实例> mv add MV1 .

# 删除索引为 2 的 MV
mpcctrl <实例> mv del 2

# 设置 MV 索引 1 的数值（测试期间）
mpcctrl <实例> mv set 1 value 3.14

# 设置 MV 索引 1 的标签名
mpcctrl <实例> mv set 1 name "PV101.SP"

# 交换 MV 索引 0 和索引 2
mpcctrl <实例> mv swap 0 2

# 清除所有 MV
mpcctrl <实例> mv clear
```

**`add` 位置参数说明：**
```
mpcctrl <实例> <名词> add <标签名> <位置>
    <标签名>  string  标签标识符
    <位置>    int     从 0 开始的插入索引；"." 表示追加
```

**`set` 位置参数说明：**
```
mpcctrl <实例> <名词> set <索引> <字段> <值>
    <索引>  int     从 0 开始的标签索引
    <字段>  string  "value" | "name" | "sp" | "hi" | "lo" | …
    <值>    变量    数值或字符串
```

#### 4.4 模型命令

```bash
# 显示所有模型（矩阵摘要）
mpcctrl <实例> model list

# 获取第 0 行第 1 列的单个模型
mpcctrl <实例> model get 0 1

# 设置 (行=0, 列=1, 步=5) 处的模型值为 0.42
mpcctrl <实例> model set 0 1 5 0.42

# 从 JSON 文件上传新模型矩阵
mpcctrl <实例> model upload --file model.json

# 启动自动整定
mpcctrl <实例> model autotune start

# 应用自动整定结果
mpcctrl <实例> model autotune apply
```

#### 4.5 项目命令

```bash
# 显示项目配置摘要
mpcctrl <实例> project status

# 下载完整项目配置
mpcctrl <实例> project download [--file config.json]

# 上传（替换）完整项目配置
mpcctrl <实例> project upload --file config.json

# 从磁盘热重载项目
mpcctrl <实例> project reload

# 设置数值型项目参数
mpcctrl <实例> project set SampleTime 2.0

# 设置字符串型项目参数
mpcctrl <实例> project set Description "Reactor loop"
```

#### 4.6 测试会话命令

```bash
# 开始测试
mpcctrl <实例> test start [--duration <秒>]

# 停止测试
mpcctrl <实例> test stop

# 查询测试状态
mpcctrl <实例> test status
```

#### 4.7 控制回路命令

```bash
# 启动 MPC 控制
mpcctrl <实例> control start

# 启动仿真模式
mpcctrl <实例> control start --simulate

# 停止控制
mpcctrl <实例> control stop

# 查询控制状态（多一行「PL devices」：每个设备的状态、停用的时刻和下次重试；--json 里是 "pl"）
mpcctrl <实例> control status
```

#### 4.8 脚本命令

```bash
# 列出脚本
mpcctrl <实例> script list

# 显示脚本内容
mpcctrl <实例> script get <脚本名>

# 从文件上传/更新脚本
mpcctrl <实例> script set <脚本名> --file my_script.lua

# 执行脚本
mpcctrl <实例> script exec <脚本名>

# 仅验证不执行
mpcctrl <实例> script exec <脚本名> --dry-run
```

#### 4.9 辨识命令

```bash
# 在线辨识（超时 60 秒）
mpcctrl <实例> ident online --timeout 60000

# 让 Python 辨识算法导出文件（旧 KeelHost / HostVM 会忽略该尾参）
mpcctrl <实例> ident online --export-file --timeout 60000

# 估算延迟
mpcctrl <实例> ident delay --timeout 30000

# 设计测试
mpcctrl <实例> ident design --timeout 120000

# 取消在途的辨识任务（可只取消指定的 requestId）
mpcctrl <实例> ident cancel
mpcctrl <实例> ident cancel 42

# 从 CSV 导入辨识数据（表头 DateTime,位号1,位号2,...）。
# 覆盖当前的试验数据轮次；辨识测试运行中会被拒绝。
# CSV 没有 DateTime 列时必须给 --period。
mpcctrl <实例> ident import --file data.csv --period 60

# 向上面开始的那一轮追加后续数据块
mpcctrl <实例> ident import --file more.csv --append

# CSV 列名与工程位号不一致时手工映射
mpcctrl <实例> ident import --file data.csv --map "FI-101=FIC101" --map "TI-102=TI102"

# 调整单块上传的点数(默认 20000); 首块 overwrite, 其余转 append
mpcctrl <实例> ident import --file big.csv --chunk 50000

# 导出试验/辨识数据为 CSV（可只导出最后 N 个点）
mpcctrl <实例> ident export --file dump.csv --max-points 10000

# 物理删除测试历史里的采样点，释放点数配额。
# 不带区间：删掉当前生效的全部"取消选择"切片。
mpcctrl <实例> ident compact --yes

# 显式给区间（零基半开 <起点>:<长度>），可重复
mpcctrl <实例> ident compact 0:500 12000:3000 --yes
```

压缩不可逆，所以 `--yes` 是必填；辨识测试运行中会被拒绝。删掉中段之后，两侧数据不再时间
相邻，服务端在接缝处记一条**段边界**（见 `TestingHisData.segmentStarts`），而**不是**插
NaN 或占位点来表示间隔——隔了多久由两侧真实时间戳说了算。辨识随后把两侧当作互不相干的两批
数据：每个后续段的首点被排除出拟合，保证没有任何一行回归跨过接缝。这个点照常存储、照常显示，
它是真实采样点，只是不进拟合。

应答里的 `historyRevision` 在既有采样点下标发生平移时（压缩、整轮换数据）递增。客户端一旦
发现它变了，必须丢弃所有按下标缓存的历史并重拉整轮——增量补拉的下标已经对不上账。

#### 4.10 PL 设备命令（`pl`）

KR260 部署上，一个 worker 进程的 MPC 用三个 PL 设备：动态 QP 核（`mpcqp_kernel`）、自由预测
（`mpcpred_kernel`）、K⁻¹ / 动作块（`mpckinv_kernel`），共用缓冲 `mpcqp_buf`。libmpcengine
在第一次使用时打开它们并一直映射着；部署的卸载守卫只在没有进程映射任何一个设备时才卸载或换
PL 应用。`pl` 让运维在不停 KeelHost 的情况下，让运行中的 worker 放开这些设备、再收回来。

**作用范围是整个 worker 进程**，不只是 `<实例>`：同一 KeelHost worker 的所有 TaijiMPC 实例
共用这三个设备，实例只用来找到那个 worker。别的进程不受影响。任何时候都可以调：控制中、
仿真中、空闲都行。

```bash
# 放开三个设备并保持放开：等正在跑的 PL 作业做完，关掉（解除映射）每个设备；`pl start` 之前
# 不再探测。这期间每个周期走软件回退（动态 QP：DynamicQpKernel=1 时软件定点内核，否则 SCS；
# 预测和动作块：软件；K⁻¹：Cholesky）。
mpcctrl <实例> pl stop

# 回到「未探测」：released、unavailable、disabled 的设备在下一次用到时探测，连续超时计数清零
# （也就解除了「连续三次超时后停用」，不用重启 KeelHost）。ready 的设备保持打开。
mpcctrl <实例> pl start

# 只读
mpcctrl <实例> pl status
mpcctrl <实例> pl status --json
```

每个设备给出 `state`（`unprobed`、`ready`、`unavailable`、`disabled`、`released`）、库的
`reason`（ready 时是设备的描述，否则为什么不是）、`coreVersion`（打开着的设备的，没打开为 0）
和 `consecutiveTimeouts`；进程起来以来的 `requests`、`answered`、`timeouts`、`lateDone`、
`disabledEvents`、`retries`；停用着时的 `disabledSinceUnixMs`（1970-01-01 UTC 起的毫秒）和
`nextRetrySeconds`（不重试为 -1）。人读的输出多一行计数；停用的设备写「disabled since <UTC 时刻>,
retry in N s」或「disabled since <UTC 时刻>, no retry (pl start resumes it)」。`--json` 输出
`{"errcode":0,"errdesc":"","data":{"scope":"process","operation":"stop|start|status",
"devices":[{"device","uioName","state","reason","coreVersion","consecutiveTimeouts","requests",
"answered","timeouts","lateDone","disabledEvents","retries","disabledSinceUnixMs",
"nextRetrySeconds"}, ...]}}`，
`coreVersion` 写成十六进制串（`"0x4d51030320600c05"`：64 位的值放不进 JSON 数字）。`-q`
成功时不输出，`-v` 写出调用的 RPC 方法。每次调用还在服务日志里留一行 WARN：实例、操作、结果。

退出码照 1.2：未知动词或多余参数是用法错（1），在连接之前查出；2 连不上实例；3 RPC 出错
（不带这几个方法的旧服务也是：`ZVM_ERROR_INVALIDMETHOD`）；4 RPC 超时。

| CTL 命令 | RPC 方法 | 参数 | 应答 |
|---------|---------|------|------|
| `pl stop` | `stopPlDevices` | *(无参数)* | `PlDevicesReply` |
| `pl start` | `startPlDevices` | *(无参数)* | `PlDevicesReply` |
| `pl status` | `getPlDeviceStatus` | *(无参数)* | `PlDevicesReply` |

`PlDevicesReply`（ZDL，`backend/include/zmpc/zmpc.ptl`）：`astring scope`（恒为 `"process"`）、
`astring operation`、`PlDeviceStatus devices[~]`（依次为 dynamic_qp、prediction、kinv）；
`PlDeviceStatus`：`astring device`、`astring uioName`、`astring state`、`astring reason`、
`uint64 coreVersion`、`int32 consecutiveTimeouts`，以及（2026-12 追加；旧服务发来的是 0）
`uint64 requests`、`uint64 answered`、`uint64 timeouts`、`uint64 lateDone`、
`uint64 disabledEvents`、`uint64 retries`、`int64 disabledSinceUnixMs`、`double nextRetrySeconds`。

**停用后定时重试**（KR260 部署手册第 14 项）：`keelhost.xml` 里设了 `XOPTCON_MPC_PL_RETRY_SECONDS`
（0..86400 的整数秒；部署用 60；不设或 0 不重试；别的值记一行 ERROR，重试的设置保持原样，没设过就是
关着）时，连续三次超时被停用的设备，过这么多秒以后第一次用到它时重试，只给一次机会：再超时一次
就又停用，所以一次失败的重试只多一个超时界，那一拍照样由回退给出答案。`pl start` 照旧随时解除
停用。设备的每次状态变化也写进实例日志，整个 worker 进程只记一遍：停用、重试后仍停用记 ERROR；
不可用、回到 PL 记 WARN；ready、released、unprobed 记 INFO。

运行中给 worker 换 PL 应用：

```bash
mpcctrl <实例> pl stop                                                 # 三个都是 released
sudo /usr/local/sbin/mpcqp_unload_if_loaded.sh --wait 10               # 经守卫卸载
sudo /usr/local/sbin/mpcqp_unload_if_loaded.sh --ensure <应用> --wait 10   # 加载新应用
mpcctrl <实例> pl start                                                # 每个设备在下一次用到时探测
mpcctrl <实例> pl status   # 过一个控制周期之后：应用有 QP 核、预测 IP 的，这两个是 ready
```

`pl start` 只是允许探测：设备要到有周期用到它时才探测，在那之前 `pl status` 显示 `unprobed`。
QP 核和预测 IP 每个周期都用，所以至少过一个周期再看。K^-1 / 动作块 IP 只有换 K^-1 矩阵集或
动作块表的周期才用：在那样的周期之前它一直是 `unprobed`（工程两样都不换时一直如此），之后变成
`ready`（应用里没有它时是 `unavailable`）。`pl stop` 不等超时之后还可能在 IP 上跑的块；守卫自己会
再看约 3 s，IP 还忙就拒绝，因为 IP 忙被拒绝的卸载过一会再试即可。

整个过程控制不断：`pl stop` 和 `pl start` 之间每个周期都由软件回退给出答案。忘了 `pl start`
就一直跑在软件上（目标规模的 QP 在 A53 上约 300 ms），`pl status` 和日志能看出来。

#### 4.11 逐拍时间（`timing`）

不用测量构建就能看实例的控制循环（或仿真循环）的逐拍时间（KR260 部署手册第 9 项）。每个循环留
最近 1024 拍：控制线程每拍写一条定长记录（不分配内存、不加锁、不进内核），`timing status` 按需
算分布。

```bash
mpcctrl <实例> timing status                    # 在线控制的循环，留存的全部（至多 1024 拍）
mpcctrl <实例> timing status --simulate         # 仿真的循环
mpcctrl <实例> timing status --last 100 --json  # 最近 100 拍
```

`--last N` 取最近 N 拍，N 是 0..4294967295 的十进制整数；0，或者多于循环留存的拍数，与不写
`--last` 一样（留存的全部）。

每拍的量：`beat`（循环的一拍：读数、脚本、计算、写出、记历史）、`step`（其中控制器这一步）、
`calculation`（libmpcengine 的 `calculate()`）、`dynamicSolve`（动态层 QP，不论谁回答）、
`plKernel`（ADMM 内核：PL 的同步和运行，或软件内核；只算走 ADMM 的拍）。每个量给 `count`、
`p50Ms`、`p99Ms`、`maxMs`、`meanMs`，百分位按最近秩（第 ceil(p·n) 小的值）。另有动态层 QP 由谁
回答的拍数（`admm_pl`、`admm_sw`、`scs`、`clarabel`、`other`、`none`）、PL 晚到完成和计算出错的
拍数。`--json` 输出 `{"errcode":0,"errdesc":"","data":{"loop","capacity","totalBeats","beats",
"firstUnixMs","lastUnixMs","beat":{...},"step":{...},"calculation":{...},"dynamicSolve":{...},
"plKernel":{...},"solvers":{...},"plLateDone","calculationFailed"}}`。服务每分钟还为每个有新拍的
循环记一行摘要（`[MPC] beat timing, control loop, ...`）。

退出码同 `pl`：未知动词、多余参数，以及 `--last` 缺值或不是 0..4294967295 的十进制整数（空串、`abc`、
`10s`、`10.5`、`+5`、`-1`，或者把下一个选项当成了它的值，如 `--last --simulate`），都是用法错（1），
在连接之前查出；2 连不上实例；3 RPC 出错（没有这个方法的旧服务：`ZVM_ERROR_INVALIDMETHOD`）；
4 RPC 超时。

| CTL 命令 | RPC 方法 | 参数 | 应答 |
|---------|---------|------|------|
| `timing status [--simulate] [--last N]` | `getLoopTiming` | `LoopTimingRequest {byte simulate, uint32 lastBeats}` | `LoopTimingReply` |

---

### 5. `frontsensorctrl` — FrontSensor 实例控制

`frontsensorctrl` 是 `FrontSensor` 服务（vmtype `FrontSensor`，在线引擎在 `modules/FrontSensor/backend`；
2026-11 前叫 `softsensorctrl` / vmtype `SoftSensor`）的
第二层 CTL 工具。它管的是 FrontSensor 软测量的**在线端**：组态、位号绑定、周期估计、
化验闭环校正、预测历史导出，以及三个 Python 脚本挂点。

> **命名。** 按 §7 的通则应该叫 `frontsensorctl`。这个工具跟随迁移计划与既有的
> `mpcctrl`，用 **`frontsensorctrl`**。这是唯一一个成文的例外，新工具请按 §7 命名。

#### 5.1 语法

```
[KEELHOST=ip:port] frontsensorctrl <实例名> <名词> <动词> [参数...] [选项...]
```

`<实例名>` 就是 `keelhost.xml` 里的 `vmname`。实例端口在 **22610–22699**（避开 MPC 的
22520–22599），由 `listVM` 自动发现，不用手填。

#### 5.2 名词目录

| 名词 | 职责 |
|------|------|
| `project` | 工程级组态：下载/上传/重载/状态、单字段编辑 |
| `sensor` | 软测量：列表 / 新增 / 删除 |
| `model` | `.ssmdl` 模型包导入 |
| `tag` | DCS 位号绑定：设置 / 校验 / 列表 |
| `run` | 周期估计：启动 / 停止 / 状态 |
| `lab` | 化验闭环校正：人工录入 / 校正历史 |
| `his` | 预测历史导出 |
| `script` | 三个 Python 挂点：读 / 写 / 试运行 |
| `opc` | OPC 服务器枚举 |

#### 5.3 工程命令

```bash
# 不带 --file 打摘要，带 --file 写出与服务端落盘同格式的完整组态
frontsensorctrl ss1 project download [--file p.zssm]
frontsensorctrl ss1 project upload --file p.zssm     # 整份替换
frontsensorctrl ss1 project reload                   # 从磁盘重新载入
frontsensorctrl ss1 project status                   # 实例 / 运行态状态

# 单字段编辑。末尾那个下标是软测量下标（仅软测量级字段需要）
frontsensorctrl ss1 project set sample-period 60
frontsensorctrl ss1 project set correction-coef 0.5 0
frontsensorctrl ss1 project str datasource-uri "opc.da://10.0.0.5/OPC.Server.1"
```

字段名清单见 `frontsensorctrl --help`。

#### 5.4 软测量、模型与位号命令

```bash
frontsensorctrl ss1 sensor list
frontsensorctrl ss1 sensor add "TC-101" .        # "." = 追加到末尾
frontsensorctrl ss1 sensor del 2
frontsensorctrl ss1 model import 0 --file TC101.ssmdl

# tag set <作用域> <软测量下标> <变量下标> <位号> [读写] [类型]
#   作用域: input | output | lab-value | lab-time | lab-ack | custom
#   读写:   local | read | write | rdwrt     (默认 read)
#   类型:   long | double | bool             (默认 double)
frontsensorctrl ss1 tag set input  0 0 TI101 read
frontsensorctrl ss1 tag set output 0 0 AI_TC101 write
frontsensorctrl ss1 tag set lab-ack 0 0 LAB_ACK rdwrt    # 必须可写: 结算完要写回 0

frontsensorctrl ss1 tag verify                   # 每个绑定的位号读一次，报坏的
frontsensorctrl ss1 tag list
```

`lab-time` 的 `<变量下标>` 是 0..5，对应 年/月/日/时/分/秒 六个位号。

#### 5.5 运行与化验命令

```bash
frontsensorctrl ss1 run start
frontsensorctrl ss1 run status
frontsensorctrl ss1 run stop                     # 运行态落盘

# <时刻>: 省略或 '.' = 现在；纯数字 = UTC unix 秒；
#         "YYYY-MM-DD HH:MM:SS" = **本地墙钟**（与 DCS 那 6 个化验时刻位号同一口径）
frontsensorctrl ss1 lab submit 0 128.5 "2026-08-27 13:45:30"
frontsensorctrl ss1 lab history 0
```

#### 5.6 历史导出

```bash
# 按全局序号: start 写 '.' 表示从最早那一点开始，count 写 0 表示到最新
frontsensorctrl ss1 his export 0 [<start>] [<count>]

# 按**时间段**（与上面二选一，不能同时给）；一侧写 '.' 表示这一头不限
frontsensorctrl ss1 his export 0 --from "2026-08-27 08:00:00" --to .                                 --local-time --file new.csv
```

CSV 列：`index,timestamp_utc[,timestamp_local],predicted,y_model,bias,calc_status`。
时间戳一律是 **UTC unix 秒**；`--local-time` 只是**追加**一列本地墙钟，于是时区换算
错了当场看得出来。

#### 5.7 脚本与 OPC 命令

```bash
frontsensorctrl ss1 script get [<段>] [--file p.py]   # 段: init|input|output
frontsensorctrl ss1 script set <段> --file p.py       # 估计运行中会被拒
frontsensorctrl ss1 script exec <段>                  # 在快照上试运行
frontsensorctrl ss1 opc servers 10.0.0.5
```

`script exec` 跑在**快照**上：不写 DCS、不改运行态。它把 stdout 打出来，失败时打完整
traceback 并以退出码 `3` 结束。

#### 5.8 RPC 方法映射

| 命令 | RPC |
|------|-----|
| `project download` | `downloadProject(Config\|Script)` |
| `project upload` | `uploadProjectConfig` |
| `project reload` | `reloadProjectConfig` |
| `project status` / `run status` / `lab history` | `runtimeStatus` |
| `project set` / `project str` | `setProjectReal` / `setProjectString` |
| `sensor list` / `tag list` | `downloadProject(Config)` |
| `sensor add` / `sensor del` | `addDelSensor` |
| `model import` | `importModelPackage` |
| `tag set` | `setTagLink` |
| `tag verify` | `verifyTags` |
| `run start` / `run stop` | `startEstimating` / `stopEstimating` |
| `his export` | `downloadHisDataRange`（分块；`--from/--to` 在**客户端**筛） |
| `lab submit` | `submitLabSample` |
| `script get` | `downloadProject(Script)` |
| `script set` / `script exec` | `setScript` / `executeScript` |
| `opc servers` | `enumOpcServers` |

#### 5.9 配套工具：`frontsensor_paracmp`

与 `frontsensorctrl` 一起随包，但**不是** CTL 工具——它一次都不连 KeelHost。它离线比对
两条预测序列（VB6 存量系统 vs 新系统）：

```bash
frontsensor_paracmp vb.csv new.csv --ref-time "时间" --ref-value "预估值" \
                                  --tol 0.05 --align-tol 30 --warmup 25
```

除了逐点容差，它还会判**整体判据**里它能判的那几条：`--max-bias`（系统性偏置，默认取
**参与判据那些点的平均每点容差的一半**）与 `--min-coverage`（对齐覆盖率，默认 **0.95**）**默认就开着**，
`--min-points` 要显式给。四条逐条印通过 / 未过 / **未判**——一条被静默关掉的判据不能
看起来和通过一样。一个恒定的偏置可以让每一点都在容差内、却说明有一个常数项错了。

所以它的退出码与 CTL 那一套（§8）**刻意不同**：`0` 全部判据通过，`1` 用法/文件错误，
`2` 有判据没过，`3` 对齐不上（没有可比的点）。完整用法见
`modules/FrontSensor/backend/manual/PARALLEL_RUN.md`。

#### 5.10 估计运行中，组态类命令一律被拒

`project upload/set/str`、`sensor add/del`、`model import`、`tag set/verify` 与
`script set` 在周期估计运行时全部回 `BUSY`——先 `run stop`。唯一的例外是
`project set plot-upper|plot-lower`（周期核从不读它们）。`script get` / `script exec`
运行中照常可用（一个只读，一个在快照上跑）。

---

### 6. 新增 CTL 工具的实现规范

为新库（`libxxx` → `xxxctrl`）新增 CTL 工具时遵循以下规范：

#### 6.1 目录结构

```
xxxctrl/
├── CMakeLists.txt
├── src/
│   ├── main.cpp              # main()：参数解析、Reactor 启动、命令分发
│   ├── xxxctrl_client.h      # XxxCtlClient：封装 VirtualMachineStub
│   ├── xxxctrl_client.cpp
│   ├── cmd_<名词1>.h/cpp     # 每个名词一对文件
│   ├── cmd_<名词2>.h/cpp
│   └── ctl_output.h          # 共享输出工具（表格、JSON）
```

#### 6.2 命令分发框架

```cpp
// main.cpp 结构
// 1. 解析全局参数（--host、--timeout、--json、-v）
//    argv[1]=实例名, argv[2]=名词, argv[3]=动词
// 2. 初始化 ZCE Reactor（单线程，一次性执行）
// 3. 用 stub->boot() 创建指向远程实例的代理 VM
// 4. 分发至对应命令处理器
// 5. 运行 Reactor 直到 RPC 响应返回
```

#### 6.3 命令处理器模式

```cpp
// cmd_mv.cpp — 按名词分文件，内部按动词 if-else 分发
int cmdMv(XxxCtlClient& client, const std::string& verb,
          const std::vector<std::string>& args) {
    if      (verb == "list")  return cmdMvList(client);
    else if (verb == "add")   return cmdMvAdd(client, args);
    else if (verb == "set")   return cmdMvSet(client, args);
    else if (verb == "del")   return cmdMvDel(client, args);
    else if (verb == "swap")  return cmdMvSwap(client, args);
    else if (verb == "clear") return cmdMvClear(client);
    else                      return usageError("mv", verb);
}
```

---

### 7. 命名规范

| 关注点 | 规范 | 示例 |
|--------|------|------|
| 工具二进制名 | `<库名>ctl`（去掉 "lib" 前缀） | `mpcctrl`、`pbcctrl` |
| 名词 | 全小写，无连字符 | `mv`、`cv`、`model`、`project` |
| 动词 | 全小写，无连字符 | `list`、`add`、`set`、`del`、`start`、`stop` |
| 选项 | `--kebab-case` | `--dry-run`、`--follow` |
| 环境变量 | `KEELHOST`（`keelcontrol/KeelHost#75` 统一规范：所有工具禁止静默回退 `HOSTVM`，仅设 `HOSTVM` 必须报错退出；全部 9 个 CLI 已合入 `main` 主干） | `KEELHOST=10.0.0.1:22500` |

---

### 8. 错误处理规则

1. **连接错误** → 退出码 2，stderr 输出 `"error: cannot connect to <host>"`
2. **RPC 非零返回** → 退出码 3，stderr 输出 `"error: <method> returned <code>: <description>"`
3. **超时** → 退出码 4，stderr 输出 `"error: timeout waiting for <method>"`
4. **参数错误** → 退出码 1，打印用法说明及 `"error: <description>"`
5. 不在 stdout 打印堆栈信息；所有错误输出均使用 stderr
6. `--json` 模式：错误信息以纯文本输出到 stderr；stdout 始终输出合法 JSON 或保持为空

---

### 9. RPC 方法映射参考（mpcctrl）

CTL 命令到 ZVM RPC 方法的完整映射：

| CTL 命令 | RPC 方法 | 参数类型 |
|---------|---------|---------|
| `mv add` | `addDelTag` | `(byte=0, int pos, bool=true, string name)` |
| `mv del` | `addDelTag` | `(byte=0, int pos, bool=false, string="")` |
| `mv set value` | `setValue` | `(bool=false, byte=0, int idx, int field, double val)` |
| `mv set name` | `setString` | `(bool=false, byte=0, int idx, int field, string val)` |
| `mv swap` | `swapTag` | `(byte=0, int idx1, int idx2)` |
| `mv clear` | `clearTag` | `(byte=0)` |
| `model set` | `setModelValue` | `(int row, int col, int step, int type, double val)` |
| `model upload` | `updateModels` | `(int flags, IDModelMatrix matrix)` |
| `model autotune start` | `startAutoTuning` | `(bool=true)` |
| `model autotune apply` | `useAutoTuningValue` | `(bool=true)` |
| `project download` | `downloadProject` | `(unsigned mask)` — CLI passes Config\|Model\|SimulationModel\|Script\|Runtime |
| `project upload` | `uploadProjectConfig` | `(ProjectFull cfg)` |
| `project reload` | `reloadProjectConfig` | *(无参数)* |
| `project set <real>` | `setProjectReal` | `(int enum_idx, double val)` |
| `project set <str>` | `setProjectString` | `(int enum_idx, string val)` |
| `test start` | `startTesting` | `(StartTestingRequest req)` |
| `test stop` | `stopTesting` | `(StopTestingRequest req)` |
| `control start` | `startControlling` | `(bool=false, StartControllingRequest req)` |
| `control start --simulate` | `startControlling` | `(bool=true, StartControllingRequest req)` |
| `control stop` | `stopControlling` | `(bool=false, StopControllingRequest req)` |
| `script set` | `setScript` | `(string name, string content)` |
| `script exec` | `executeScript` | `(bool=false, string name)` |
| `script exec --dry-run` | `executeScript` | `(bool=true, string name)` |
| `ident online` | `onlineIdent` | `(bool estimate_delay=false, bool use_expectation=true, int timeout_ms, bool export_file=false)` — the two leading bools exist only for wire compatibility with older HostVM; current KeelHost reads `delayCalculationMethod` / `idTestingFlag` from the project. `--estimate-delay` / `--no-expectation` therefore only affect legacy servers |
| `ident delay` | `estDelayon` | `(int timeout_ms)` |
| `ident design` | `testDesign` | `(int timeout_ms)` |
| `ident cancel` | `identCancel` | `(int64 request_id=0)` — omit the argument to cancel whatever task is in flight (`request_id <= 0`) |
| `ident import` | `importTestingHisData` | `(ImportTestingHisDataRequest req)` — CSV parsed client-side, uploaded in chunks |
| `ident export` | `downloadProject` | `(unsigned mask)` — mask = Config\|TestingHisData; CSV written client-side |
| `pl stop` | `stopPlDevices` | *(无参数)* — 应答 `PlDevicesReply`；作用于整个 worker 进程 |
| `pl start` | `startPlDevices` | *(无参数)* — 应答 `PlDevicesReply` |
| `pl status` | `getPlDeviceStatus` | *(无参数)* — 应答 `PlDevicesReply` |
| `timing status [--simulate] [--last N]` | `getLoopTiming` | `(LoopTimingRequest req)` — 应答 `LoopTimingReply` |
