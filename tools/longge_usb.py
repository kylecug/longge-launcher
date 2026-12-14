#!/usr/bin/env python3
"""Talks to Longge DS in USB mode (DSpico) over its serial port.

On the DS: Longge DS > USB. Then on the PC:

    pip install pyserial
    python longge_usb.py                 # interactive: type monitor commands
    python longge_usb.py probe           # the GBA slot SDRAM read test
    python longge_usb.py run "r16 08000000 8" "sc 5"
    python longge_usb.py dump 08000000 100000 flash.bin

The monitor's own commands are listed by "help". Addresses and lengths are hex.
"""
import sys
import time

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit("pyserial is missing: pip install pyserial")

VID, PID = 0xCAFE, 0x4C03


def find_port():
    for port in list_ports.comports():
        if port.vid == VID and port.pid == PID:
            return port.device
    sys.exit("Longge DS not found: is the DS on the USB screen and the cable plugged in?")


class Monitor:
    def __init__(self, device):
        self.port = serial.Serial(device, 115200, timeout=5)
        self.port.dtr = True  # the DS opens the monitor when the PC raises DTR
        time.sleep(0.2)
        self.port.reset_input_buffer()

    def command(self, line):
        """Sends one command; returns its text lines, without the final OK."""
        self.port.write((line + "\n").encode())
        lines = []
        while True:
            raw = self.port.readline()
            if not raw:
                raise TimeoutError("no answer to " + line)
            text = raw.decode(errors="replace").rstrip("\r\n")
            if text == "OK":
                return lines
            if text.startswith("ERR"):
                raise RuntimeError(line + ": " + text)
            if text.startswith("BIN "):
                length = int(text[4:], 16)
                data = self.port.read(length)
                if len(data) != length:
                    raise TimeoutError("dump cut short")
                lines.append(data)
                continue
            lines.append(text)

    def r16(self, address, count=1):
        words = []
        for line in self.command("r16 %08x %x" % (address, count)):
            words += [int(w, 16) for w in line.split()]
        return words


def probe(mon):
    """Writes a test word to the Supercard SDRAM and reads it back at each PHI speed."""
    print("\n".join(mon.command("info")))
    test = 0x09DFFF00
    mon.command("sc 5")  # SDRAM read/write
    mon.command("w16 %08x 474c" % test)
    mon.command("w16 %08x b3a5" % (test + 2))
    for exmem in (0x0F, 0x2F, 0x4F, 0x6F, 0x0B, 0x17):
        mon.command("ex %x" % exmem)
        words = mon.r16(test, 2)
        print("ex %02x: %s" % (exmem, " ".join("%04x" % w for w in words)))
    mon.command("ex f")
    mon.command("sc 0")  # flash read-only again
    print("flash header: " + " ".join("%04x" % w for w in mon.r16(0x08000000, 8)))


def interactive(mon):
    print("Longge DS monitor; 'help' lists the commands, Ctrl+C quits")
    while True:
        try:
            line = input("> ").strip()
        except (EOFError, KeyboardInterrupt):
            print()
            return
        if not line:
            continue
        try:
            for item in mon.command(line):
                print(item if isinstance(item, str) else "<%d bytes>" % len(item))
        except Exception as error:  # keep the session going
            print(error)


def main(args):
    mon = Monitor(find_port())
    if not args:
        interactive(mon)
    elif args[0] == "probe":
        probe(mon)
    elif args[0] == "run":
        for line in args[1:]:
            print("> " + line)
            for item in mon.command(line):
                print(item if isinstance(item, str) else "<%d bytes>" % len(item))
    elif args[0] == "dump" and len(args) == 4:
        address, length = int(args[1], 16), int(args[2], 16)
        with open(args[3], "wb") as out:
            done = 0
            while done < length:
                part = min(0x10000, length - done)
                out.write(mon.command("dump %08x %x" % (address + done, part))[0])
                done += part
                print("\r%d / %d KB" % (done // 1024, length // 1024), end="", flush=True)
        print()
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
