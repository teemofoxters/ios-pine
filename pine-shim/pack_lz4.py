#!/usr/bin/env python3
"""Compress a SWEETXNU payload into a PINELZ4 raw LZ4 block for pine-shim."""
import ctypes, struct, sys

lib = ctypes.CDLL("/opt/homebrew/lib/liblz4.dylib")
lib.LZ4_compressBound.argtypes = [ctypes.c_int]
lib.LZ4_compressBound.restype = ctypes.c_int
lib.LZ4_compress_default.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int, ctypes.c_int]
lib.LZ4_compress_default.restype = ctypes.c_int
lib.LZ4_decompress_safe.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int, ctypes.c_int]
lib.LZ4_decompress_safe.restype = ctypes.c_int

raw = open(sys.argv[1], "rb").read()
bound = lib.LZ4_compressBound(len(raw))
dst = ctypes.create_string_buffer(bound)
clen = lib.LZ4_compress_default(raw, dst, len(raw), bound)
assert clen > 0, "LZ4 compression failed"
# Round-trip self-test
chk = ctypes.create_string_buffer(len(raw))
assert lib.LZ4_decompress_safe(dst.raw[:clen], chk, clen, len(raw)) == len(raw)
assert chk.raw == raw

out = b"PINELZ4\x00" + struct.pack("<Q", len(raw)) + dst.raw[:clen]
open(sys.argv[2], "wb").write(out)
print(f"PINELZ4: {len(raw):,} -> {len(out):,} bytes ({100*len(out)/len(raw):.1f}%)")
