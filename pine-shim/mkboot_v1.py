#!/usr/bin/env python3
"""Minimal Android boot image v1 packer matching pine's stock header
(page 2048, base 0x80000000, kernel @+0x8000, ramdisk @+0x1000000, tags @+0x100)."""
import struct, sys, hashlib

def pack(kernel, ramdisk, out, cmdline=b"", page=2048, base=0x80000000):
    ka, ra, ta = base + 0x8000, base + 0x1000000, base + 0x100
    pad = lambda b: b + b"\0" * ((-len(b)) % page)
    sha = hashlib.sha1()
    for blob in (kernel, ramdisk, b""):
        sha.update(blob); sha.update(struct.pack("<I", len(blob)))
    sha.update(struct.pack("<I", 0))  # recovery_dtbo size (v1)
    hdr = b"ANDROID!" + struct.pack("<10I", len(kernel), ka, len(ramdisk), ra, 0, 0, ta, page, 1, 0)
    hdr += b"\0" * 16 + cmdline[:512].ljust(512, b"\0") + sha.digest().ljust(32, b"\0")
    hdr += b"\0" * 1024                                   # extra_cmdline
    hdr += struct.pack("<IQI", 0, 0, 1648)                # recovery_dtbo size/offset, header_size
    open(out, "wb").write(pad(hdr) + pad(kernel) + pad(ramdisk))

if __name__ == "__main__":
    k = open(sys.argv[1], "rb").read()
    r = open(sys.argv[2], "rb").read() if len(sys.argv) > 3 else b""
    pack(k, r, sys.argv[-1], b"console=null")
