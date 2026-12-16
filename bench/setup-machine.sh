#!/usr/bin/env bash
set -euo pipefail
[ "$(id -u)" -eq 0 ] || { echo "run as root: sudo $0" >&2; exit 1; }

echo "== CPU frequency governor =="
for g in /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
  [ -w "$g" ] && echo performance > "$g" || true
done
grep -h . /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor 2>/dev/null | sort | uniq -c || echo "(no cpufreq: likely a VM)"

echo "== turbo / boost =="
[ -w /sys/devices/system/cpu/intel_pstate/no_turbo ] && echo 1 > /sys/devices/system/cpu/intel_pstate/no_turbo
[ -w /sys/devices/system/cpu/cpufreq/boost ] && echo 0 > /sys/devices/system/cpu/cpufreq/boost
echo "done"

echo "== address space randomisation =="
echo 0 > /proc/sys/kernel/randomize_va_space

echo "== transparent hugepages =="
[ -w /sys/kernel/mm/transparent_hugepage/enabled ] && echo never > /sys/kernel/mm/transparent_hugepage/enabled || true

echo "== perf access (for profiling runs) =="
echo -1 > /proc/sys/kernel/perf_event_paranoid 2>/dev/null || true

echo
echo "Machine is prepared. Re-run after every reboot."
