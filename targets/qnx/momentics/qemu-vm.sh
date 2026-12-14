#!/bin/bash
# ---------------------------------------------------------------------------
# qemu-vm.sh -- runs INSIDE WSL.  Boots, stops or reports on a QNX 8.0 x86_64
# QEMU image built by mkqnximage, with user-mode networking so that Windows
# reaches the guest on localhost:
#
#   qconn (Momentics)  guest :8000  ->  Windows 127.0.0.1:<qconn_port>
#   sshd               guest :22    ->  Windows 127.0.0.1:<ssh_port>
#
#   qemu-vm.sh start  <image_output_dir> <state_dir> <qconn_port> <ssh_port>
#   qemu-vm.sh stop   <state_dir>
#   qemu-vm.sh status <state_dir>
#
# Normally called by start-vm.ps1, not by hand.  Run it as root (wsl -u root)
# so QEMU can open /dev/kvm.  SIMULATION ONLY.
# ---------------------------------------------------------------------------
set -u
action=${1:-}

is_running() {   # $1 = state dir
    [ -f "$1/qemu.pid" ] && kill -0 "$(cat "$1/qemu.pid")" 2>/dev/null
}

case "$action" in
start)
    src=$2; state=$3; qconn_port=$4; ssh_port=$5
    if is_running "$state"; then
        echo "VM already running (pid $(cat "$state/qemu.pid")); stop it first"
        exit 0
    fi
    for f in ifs.bin disk-qemu disk-qemu.vmdk; do
        [ -f "$src/$f" ] || { echo "missing $src/$f -- build the image first"; exit 1; }
    done
    mkdir -p "$state"
    # Work on a copy: the guest writes to its disk, and the Windows folder
    # stays a clean template that mkqnximage can rebuild at any time.
    cp "$src/ifs.bin" "$src/disk-qemu" "$src/disk-qemu.vmdk" "$state/"
    rm -f "$state/console.log" "$state/qemu.out"
    accel="-enable-kvm -cpu host"
    [ -w /dev/kvm ] || { accel="-cpu max"; echo "no /dev/kvm: using slow emulation"; }
    cd "$state"
    # setsid + nohup: the VM must outlive the wsl.exe call that started it.
    setsid nohup qemu-system-x86_64 -name zg-qnx-vm -smp 2 $accel -m 1G \
        -drive file=disk-qemu.vmdk,if=ide,id=drv0 \
        -netdev "user,id=net0,hostfwd=tcp::${qconn_port}-:8000,hostfwd=tcp::${ssh_port}-:22" \
        -device virtio-net-pci,netdev=net0 \
        -kernel ifs.bin \
        -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0 \
        -display none -serial file:"$state/console.log" -pidfile "$state/qemu.pid" \
        > "$state/qemu.out" 2>&1 < /dev/null &
    # Wait for the guest to finish booting (mkqnximage images print this).
    for _ in $(seq 1 60); do
        grep -q "Startup complete" "$state/console.log" 2>/dev/null && break
        if [ -s "$state/qemu.out" ] && ! is_running "$state"; then break; fi
        sleep 1
    done
    if grep -q "Startup complete" "$state/console.log" 2>/dev/null; then
        tail -1 "$state/console.log"
        # qconn starts a few seconds after the start-up script finishes;
        # wait until it actually answers before telling Momentics to connect.
        for _ in $(seq 1 30); do
            if timeout 2 bash -c "exec 3<>/dev/tcp/127.0.0.1/${qconn_port} && head -c 5 <&3" 2>/dev/null | grep -q QCONN; then
                echo "VM up: qconn on 127.0.0.1:${qconn_port}, ssh on 127.0.0.1:${ssh_port}"
                exit 0
            fi
            sleep 1
        done
        echo "VM booted but qconn did not answer on port ${qconn_port}"
        exit 1
    fi
    echo "VM did not finish booting; QEMU said:"; cat "$state/qemu.out"
    echo "console:"; tail -20 "$state/console.log" 2>/dev/null
    exit 1
    ;;
stop)
    state=$2
    if is_running "$state"; then
        kill "$(cat "$state/qemu.pid")"; sleep 1
        echo "VM stopped"
    else
        echo "VM not running"
    fi
    ;;
status)
    state=$2
    if is_running "$state"; then
        echo "VM running (pid $(cat "$state/qemu.pid"))"
        tail -3 "$state/console.log" 2>/dev/null
    else
        echo "VM not running"
    fi
    ;;
*)
    echo "usage: qemu-vm.sh start|stop|status ..." >&2
    exit 2
    ;;
esac
