import os
import re
import selectors
import shlex
import subprocess
import sys
import time

command = ["qemu-system-x86_64", "-accel", "tcg", "-cpu", "max", "-smp", "1",
           "-m", "512", "-display", "none", "-monitor", "none", "-nic", "none",
           "-kernel", sys.argv[1], "-serial", "stdio", *sys.argv[2:]]
print("+ " + shlex.join(command), flush=True)
with subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                      stderr=subprocess.STDOUT) as vm, selectors.DefaultSelector() as selector:
    selector.register(vm.stdout, selectors.EVENT_READ)
    end = time.monotonic() + 100
    buf = b""
    status = 124
    try:
        while time.monotonic() < end and selector.select(end - time.monotonic()):
            data = os.read(vm.stdout.fileno(), 65536)
            if not data:
                status = vm.wait() or 125
                break
            sys.stdout.buffer.write(data)
            sys.stdout.buffer.flush()
            buf = (buf + data)[-65536:]
            match = re.search(rb"^HV_END:([0-9]+)\r?$", buf, re.MULTILINE)
            if match:
                status = int(match[1])
                break
    finally:
        if vm.poll() is None:
            vm.terminate()
        try:
            rest, _ = vm.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            vm.kill()
            rest, _ = vm.communicate()
        sys.stdout.buffer.write(rest)
        sys.stdout.buffer.flush()
    print(f"QEMU shutdown status: {vm.returncode}; guest verification exit: {status}")
sys.exit(status)
