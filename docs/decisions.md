# Decisions log

Append-only record of engineering decisions. One entry per decision.
Each entry: `D-NNN  YYYY-MM-DD  title` + context + decision + alternatives considered.

## D-001  2026-12-03  S0: QEMU accelerator, machine type, disk driver

**Context.** CLAUDE.md §17 S0: boot the QNX aarch64 image in macOS QEMU and
answer Q1 (HVF or TCG?) and Q2 (does the guest reach the host at 10.0.2.2?).

**Decision — accelerator: TCG (not HVF).**
HVF on Apple Silicon crashes with an assertion in QEMU 11.1.4 (`hvf.c:2447
hvf_handle_exception` — `isv` not set) when QNX's kernel issues a non-ISS-valid
data abort. This is a known HVF limitation. TCG boots cleanly.

- HVF also rejects `-cpu cortex-a76` (only `host`/`max` accepted) and refuses
  `-machine virt,virtualization=on` (no nested virt on Apple HVF). Documented
  for the record; moot once we committed to TCG.
- TCG throughput on an M-series Mac is adequate for a 5-process simulation at
  200 Hz plant rate. QEMU timing is not a real-time guarantee either way
  (CLAUDE.md §9.6).

**Decision — machine: `virt-5.2,gic-version=2`.**
SDP 8.0's own `mkqnximage/qemu/runimage` targets `virt-4.2 + cortex-a57` for
`OPT_AARCH64_VERSION=8`. Homebrew QEMU 11.1.4 dropped `virt-4.2` (deprecated),
so we use the oldest kept version `virt-5.2`. The QNX image's GIC driver is
GICv2 memory-mapped; `gic-version=3` (system-register mode) made the kernel
assert `use_memory_mapped_callouts==0 || gicc_paddr_base != ~0`. Pinned
`gic-version=2` explicitly to survive future QEMU default changes.

**Decision — add `devb-virtio` package.**
SDP 8.0 base install's `aarch64le/sbin/` ships `devb-ahci/nvme/ram/...` but no
`devb-virtio`. mkqnximage's generated `startup.sh` references it, so the base
build silently produces an unbootable image (kernel loads; startup fails at
`on devb-virtio` → no `/dev/hd0` → no filesystems). The fix is installing the
separately-shipped `com.qnx.qnx800.target.driver.virtio{,.devb,.devc,.startup}`
packages from QNX Software Center. Captured in
`scripts/setup/install_virtio_drivers.sh`.

**Parameters frozen.**
- QEMU 11.1.4 (Homebrew).
- `-accel tcg,thread=multi -cpu cortex-a57 -machine virt-5.2,gic-version=2`
- `-smp 1 -m 1024` (SMP=1 mandatory per CLAUDE.md §9.6)
- `-netdev user,hostfwd=tcp::2222-:22` → ssh at `localhost:2222`.
- Disk: `virtio-blk-device` on `-drive if=none,format=raw,…`
- Serial: `mon:stdio`.

**Evidence (2026-12-03 20:34 IST, host: aditya4@MacBook).**
```
$ ssh_target.sh "uname -a"
QNX qnxguardian 8.0.0 2026/10/30-09:09:47EDT QEMU_virt aarch64le
$ ssh_target.sh "ping -c 1 -t 3 10.0.2.2"
64 bytes from 10.0.2.2: icmp_seq=0 ttl=255 time=1.634 ms
$ deploy_run.sh build/hello
uname: QNX qnxguardian 8.0.0 2026/10/30-09:09:47EDT QEMU_virt
pid=843797  sched=RR  priority=10
```

**Q2 answered:** YES, guest reaches host at `10.0.2.2` over QEMU user-mode
networking. Planner→gproxy (:7000) and gobs→relay (:7100) channels are viable.

**Q1 answered:** TCG, not HVF. Costs ~10× boot time vs. native but deterministic.

**Alternatives considered.**
- Boot the prebuilt x86_64 quickstart under TCG: possible but far slower than
  aarch64/TCG and makes the build loop awkward (SDP cross-compiler is Linux
  x86_64 producing QNX aarch64le; adding a third ABI in the middle is noise).
- Downgrade QEMU to one that still has `virt-4.2`: churn for no gain.
- Use NVMe or AHCI backend instead of virtio: works but diverges from the
  stock `mkqnximage` output, which future spikes (S2 policy, S4 trace) assume.

**Related open questions still unresolved by this spike.**
- Q16 (qcc variant name): confirmed `gcc_ntoaarch64le` on SDP 8.0 — `qcc`
  accepts it and produces `ARM aarch64, dynamically linked, interpreter
  /usr/lib/ldqnx-64.so.2`.
- Q17 (`P_UNPRIV_MAX`): still needs T-PRIO (S3) measurement. SCHED_RR @ 10 for
  a root-launched binary tells us nothing about the unprivileged ceiling.
