#!/usr/bin/env python3
"""Stream a raw (or gzipped) filesystem image to an Android sparse image (.simg)
so `fastboot flash userdata` skips empty space and auto-chunks to max-download-size."""
import gzip, struct, sys

BLK = 4096
MAGIC = 0xed26ff3a
CHUNK_RAW  = 0xCAC1
CHUNK_FILL = 0xCAC2

def convert(src_path, dst_path):
    if src_path == "-":
        f_in = sys.stdin.buffer
    elif src_path.endswith(".gz"):
        f_in = gzip.open(src_path, "rb")
    else:
        f_in = open(src_path, "rb")
    # Pass 1: write chunks after a placeholder 28-byte header
    with open(dst_path, "wb") as f_out:
        f_out.write(b"\0" * 28)
        total_blks = 0
        total_chunks = 0
        raw_buf = bytearray()
        zero_run = 0
        zero_blk = b"\0" * BLK

        def flush_raw():
            nonlocal total_chunks
            if not raw_buf: return
            n = len(raw_buf) // BLK
            f_out.write(struct.pack("<HHII", CHUNK_RAW, 0, n, 12 + len(raw_buf)))
            f_out.write(raw_buf)
            raw_buf.clear()
            total_chunks += 1

        def flush_zero():
            nonlocal zero_run, total_chunks
            if not zero_run: return
            f_out.write(struct.pack("<HHIII", CHUNK_FILL, 0, zero_run, 16, 0))
            zero_run = 0
            total_chunks += 1

        while True:
            b = f_in.read(BLK)
            if not b: break
            if len(b) < BLK: b = b.ljust(BLK, b"\0")
            total_blks += 1
            if b == zero_blk:
                flush_raw()
                zero_run += 1
                if zero_run == 0x80000:  # 2 GiB cap per fill chunk
                    flush_zero()
            else:
                flush_zero()
                raw_buf.extend(b)
                if len(raw_buf) >= 16 * 1024 * 1024:  # 16 MiB raw chunk cap
                    flush_raw()
        flush_raw()
        flush_zero()

        # Write Android sparse file header
        f_out.seek(0)
        f_out.write(struct.pack("<IHHHHIIII", MAGIC, 1, 0, 28, 12, BLK, total_blks, total_chunks, 0))
    f_in.close()
    print(f"Wrote {dst_path}: {total_blks} blocks ({total_blks*BLK/(1<<20):.1f} MiB), {total_chunks} chunks")

if __name__ == "__main__":
    convert(sys.argv[1], sys.argv[2])
