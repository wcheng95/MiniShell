# T105 — Mini-IV V1 bias GPIO bring-up

Status: TESTING (2026-12-15 local). Follow AGENTS.md. Architect accepted AnaLab Mini-IV V1 topology and requests extending the existing application for G13/G15. T105 no-DUT baseline passed on pc-1 using the unchanged `mini_iv.py`: PWM 0..2048 in steps of 256; VOUT=1.67922 V, VCD=1.68004 V at 2048, maximum observed channel difference 0.82 mV; apparent signed current down to -8.2 µA with Rsense=99.92 Ω. This is console evidence, not independent accuracy calibration. No new CSV is required for this task. Intermittent launch corruption occurred before READY but manual protocol and later unchanged host sweep passed; do not redesign serial or claim a root cause/fix.

## Scope

Extend `apps/miniiv/miniiv.c` using public `api->digital_io` only. See `include/minishell/api.h`, `docs/api/digital-io-api.md`, existing T103/T104 app/tests and [AnaLab hardware agreement](https://github.com/wcheng95/AnaLab/blob/23bf5217b38d7393eb8c98e609a1ae2b10b5f757/projects/Mini-IV/README.md). G13/G15 are already allowed by ADV Digital I/O. No resident/backend/API changes, no MiniFT8 or host sweep script changes, no hardware changes.

- Preserve G4 PWM 10 kHz/12-bit, GPIO6 VOUT ADC, GPIO5 VCD ADC, USB Serial/JTAG, sequence framing MIV1, existing READY, HELLO, SET, READ, STOP, QUIT and T104 EXTEND behavior for legacy diode/passive sessions.
- New command after HELLO: `<id> BIAS OFF|N|P`; replies `MIV1 <id> OK 0|1|2` respectively. OFF: G15 VEE=0, G13 VBIAS=0. N: G15=0, G13=1. P: G15=1, G13=0. No arbitrary GPIO commands. Start existing sessions in legacy OFF; no new pin ownership required for legacy diode operation. On first BIAS command validate API size/capability/functions; acquire both output handles using initial_level=0 and ensure each result checked; hold them only for this session. Missing/denied Digital I/O must fail explicitly, not silently bypass polarity.
- T105 is first a **no-DUT** test of GPIO state; disconnect DUT before mode changes. Accept bias selection only at PWM duty zero, following successful STOP/HELLO as appropriate, and outside EXTEND. The P state at zero PWM is ONLY a disconnected-DUT diagnostic; do not connect a P-type DUT. Reject nonzero SET in P and reject EXTEND whenever not in OFF. Permit ordinary guarded 0..3584 N-mode sweep for later supervised BS170 test once outputs validated. Do not enable full-rail P-mode sweeping or change ADC guards in this task (upper-range ADC and polarity-aware high-rail PWM start/stop still need bench validation).
- For OFF/N/P state changes, deassert existing relative bias first by driving G13 to the current G15 level, then change G15 as needed, then establish requested G13. This is a supervised no-DUT transition; independent GPIO writes are not atomic. Report any failed write/open; never report a successful mode unless both writes succeeded. No claim of physical protection. On STOP, QUIT, watchdog, local Esc, transport/ADC/command failure or partial initialization attempt to remove bias and return both outputs LOW, and zero PWM before releasing resources; check each operation and report cleanup errors, including partial acquisition. Attempt all cleanup even after an earlier failure. GPIO close may release pins to high impedance: do not claim low is guaranteed after close; verify electrical state before connecting/rewiring DUT. Preserve legacy STOP/QUIT OK 0 and terminal T104 reply invariants; on failure report appropriate ERR, never acknowledge a failed transition. Ensure STOP restores OFF and can be issued from any active mode without readback. For safety the P diagnostic must never be used with DUT connected.
- Maintain existing per-command watchdog and resource ownership. No new UI, no new CSV, no sweep automation redesign. Host test can use miniterm with sequence IDs. Firmware-only application artifact retains installed `iv` alias (/flash/apps/iv.elf).

## Tests and handoff

Update `tests/miniiv_test.c`, `tests/miniiv_sessions_test.c` as appropriate; include mocks for Digital I/O, exact ordered open/write/close calls, all mode replies and invalid syntax/state, P-nonzero SET and non-OFF EXTEND rejection, N allowed standard sweep, partial open/write failure, STOP/QUIT/watchdog/Esc/transport failure cleanup, no leak across sessions, legacy no-GPIO mode and T104 terminal behavior unchanged. Do not weaken existing tests. Run Linux builds/CTest and ADV external ELF build/inspection following existing workflow. Report actual commands/results, and any known unrelated serial PTY failure separately. Update apps/miniiv/README.md with command semantics, safety limits and deployment instructions. Commit on codex/T105-mini-iv-bias-gpio, push review SHA, no auto-merge.

Hardware acceptance with DUT disconnected: launch iv from miniterm, send 1 HELLO, 2 BIAS OFF, 3 BIAS N, 4 BIAS P, 5 BIAS OFF, 6 QUIT (use consecutive IDs; complete within existing watchdog or send periodic valid READ at duty zero while measuring). Verify G13 and G15 against ground using BM869s, then verify divider output relative to PES for example AB=77 and AB=43. If watchdog expires, relaunch rather than sending commands into shell. Verify PWM remains zero, cleanup and subsequent launch. Only after this acceptance connect BS170 for supervised N-type tests. P-type actual sweep is deferred. No additional data file needed for GPIO bring-up; record measured states in conversation and project documentation.

## Codex handoff

- `apps/miniiv/miniiv.c` adds session-local BIAS selection through public Digital I/O. G15 and G13 open LOW only on demand. The app tracks successful VEE changes independently so cleanup can unwind a failed final G13 write. STOP retains handles. With GPIO claimed, QUIT waits for output shutdown and GPIO closes before acknowledging. State conflicts return `ERR state`, selection errors return `ERR bias`, and shutdown failures on STOP/QUIT return `ERR stop` when possible.
- `apps/miniiv/README.md` documents deployment, protocol and disconnected checks. `tests/miniiv_test.c` checks call order, failures, guards and cleanup. `tests/miniiv_sessions_test.c` adds two GPIO sessions after two legacy sessions and checks release before resident teardown. This packet records the handoff.
- Legacy sessions retain existing PWM, ADC, MIV1, watchdog and terminal DATA/ERR handling without claiming GPIO. No API, backend, MiniFT8, host or format changes. No task deviations.

### Local verification

- `cmake -S . -B build-linux && cmake --build build-linux -j4` passed. Rebuilt with `cmake --build build-linux -j4` after adding resident session coverage.
- `ctest --test-dir build-linux -R '^miniiv' --output-on-failure` passed 3/3.
- `source /home/wei/projects/esp-idf/export.sh && idf.py -C platform/adv/elf_apps/miniiv elf` passed.
- `python3 tests/minicw_elf_inspect.py platform/adv/elf_apps/miniiv/build/miniiv.app.elf` passed. Sole resident import `mini_api_get`, 162 mapped relocations, 12,372 bytes. `sha256sum platform/adv/elf_apps/miniiv/build/miniiv.app.elf` returned `07eaee54705922a35cbe086c67883be855de0595504b6dd4f95e0e579817e6d2`.
- `ctest --test-dir build-linux --output-on-failure` passed 140/140 in 61.05 s. No serial PTY failure observed.

### Remaining validation and commit

Hardware acceptance above remains pending. Deploy only the external ELF as
`/flash/apps/iv.elf`. Keep the DUT disconnected for mode changes and all P
diagnostics. Writes are sequential and closed pins can float. Verify both
rails, divider, zero PWM, exit and relaunch before supervised BS170 testing.
The intermittent launch issue remains undiagnosed.

Review commit is the single commit containing this handoff on
`codex/T105-mini-iv-bias-gpio` (parent `2b45daa`).


## Supervisor review

Reviewed commit `6129b0a3dde256771dc30220610f4ea580eb97cb` against T105 and current main: one commit, five in-scope files, no divergent main history. Verified public Digital I/O use, lazy GPIO ownership, ordered transitions, guards, cleanup paths and new regression assertions in the diff. Accepted reported local build/test results (not independently rerun by supervisor). Fast-forwarded main to implementation commit. Proceed to disconnected-DUT hardware acceptance; task is not COMPLETE. Legacy launch issue remains open; P-mode nonzero duty remains prohibited. QUIT acknowledges GPIO cleanup and PWM zero request, not subsequent legacy ADC/PWM/serial handle-close diagnostics; inspect diagnostics and real output state.
