"""Exercise the dashboard via USB. Run with the PlatformIO Python and a port."""
import re
import sys
import time

import serial


def check_page(port, key, name):
    port.reset_input_buffer()
    port.write(key.encode())
    deadline = time.monotonic() + 6
    while time.monotonic() < deadline:
        line = port.readline().decode(errors="replace").strip()
        if f"Page={name} " not in line or "CPU=nan" in line:
            continue
        print(line, flush=True)
        assert "Touch=1 Buffer=1" in line
        cpu = re.search(r"CPU=([\d.]+)/([\d.]+) Tasks=(\d+)", line)
        assert cpu and all(0 <= float(value) <= 100 for value in cpu.groups()[:2])
        assert int(cpu[3]) > 0
        if key in ("1", "2"):
            rows = re.findall(r"(\d+) used (\d+) free (\d+) total", line)
            assert len(rows) == 3
            assert all(int(a) + int(b) == int(c) for a, b, c in rows)
        return
    raise RuntimeError(f"No valid reading for {name}")


if __name__ == "__main__":
    with serial.Serial(sys.argv[1], 115200, timeout=1.5) as board:
        for key, name in zip("2341", ["Memory", "CPU", "Network", "Overview"]):
            check_page(board, key, name)
