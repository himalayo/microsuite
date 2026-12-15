# Sourced by the build scripts: build_jobs prints how many compilers to run at once. HOTEL_BUILD_JOBS when it is set; otherwise as
# many as there are CPUs, but no more than memory allows at about 1 GiB each (a sanitized C++ compile can take that): within a
# container, its memory limit; otherwise what the machine has free. A container sees all of the host's CPUs, so going by CPUs alone
# runs it out of memory.
build_jobs() {
    local cpus mem_kib limit
    if [ -n "${HOTEL_BUILD_JOBS:-}" ]; then echo "$HOTEL_BUILD_JOBS"; return; fi  # what the caller chose
    cpus=$(nproc)
    mem_kib=$(awk '/^MemAvailable:/ { print $2 }' /proc/meminfo)
    for f in /sys/fs/cgroup/memory.max /sys/fs/cgroup/memory/memory.limit_in_bytes; do
        if [ -r "$f" ]; then
            limit=$(cat "$f")
            if [ "$limit" != max ] && [ $((limit / 1024)) -lt "$mem_kib" ]; then mem_kib=$((limit / 1024)); fi
            break
        fi
    done
    local by_mem=$((mem_kib / (1024 * 1024)))
    if [ "$by_mem" -lt 1 ]; then by_mem=1; fi
    if [ "$by_mem" -lt "$cpus" ]; then echo "$by_mem"; else echo "$cpus"; fi
}
