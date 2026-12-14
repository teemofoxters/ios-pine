#!/usr/bin/env python3
"""Build the Apple Device Tree (ADT) for Xiaomi Redmi 7A (pine, SDM439).

Hardware parameters verified on pine bare metal (Stages 0-1c):
- RAM: 0xa0000000..0xfe000000 (1504 MiB clean contiguous DRAM above all reserved regions)
- CPUs: 8x Cortex-A53 r0p4, boot CPU MPIDR 0x100 (cluster 1: 0x100..0x103, cluster 0: 0x000..0x003)
- Timer: ARMv8 architected timer, 19.2 MHz, virtual timer PPI 4 (INTID 20)
- GIC: Qualcomm QGIC2 (GICv2) at GICD=0x0b000000, GICC=0x0b002000
- Display: 720x1440 video-mode ILI9881C panel, LK continuous splash at 0x90000000 (RGB888, stride 2160)
- Storage: Qualcomm MSM SDHCI at 0x07824900 (core 0x07824000, GCC SDCC1 0x01842000)
"""
import argparse
import os
from pathlib import Path

import adt
import mkadt

DRAM_BASE = 0xc0000000
DRAM_SIZE = 0x3e000000  # 992 MiB clean 1 GiB-aligned DRAM (fits 1 single 4K L2 table!)
FB_PHYS   = 0x90000000
FB_W      = 720
FB_H      = 1440
FB_STRIDE = FB_W * 3


def set_prop(node, name, value):
    for i, (key, flags, _) in enumerate(node.props):
        if key == name:
            node.props[i] = (key, flags, value)
            return
    node.props.append((name, 0, value))


def child(node, name):
    for candidate in node.children:
        if candidate.prop('name') == mkadt.cstr(name):
            return candidate
    raise ValueError(f'missing donor ADT node {name}')


def build():
    root = mkadt.build(seed=os.urandom(64), qemu=True)
    set_prop(root, 'compatible', mkadt.cstr('samsung,a5xelte') +
             mkadt.cstr('xiaomi,pine') + mkadt.cstr('qcom,sdm439') + mkadt.cstr('AppleARM'))
    chosen = child(root, 'chosen')
    buttons = child(root, 'buttons')
    set_prop(buttons, 'home-button-type', mkadt.u32(2))
    set_prop(buttons, 'button-names', b''.join(mkadt.cstr(name) for name in
                                       ('volup', 'voldown', 'hold')))
    set_prop(chosen, 'dram-base', mkadt.u64(DRAM_BASE))
    set_prop(chosen, 'dram-size', mkadt.u64(DRAM_SIZE))
    set_prop(chosen, 'firmware-version', mkadt.cstr('pine-ios16'))
    set_prop(chosen, 'system-firmware-version', mkadt.cstr('pine-ios16'))

    # Boot CPU is cluster 1 core 0 (MPIDR 0x100)
    mpidrs = [0x100, 0x101, 0x102, 0x103, 0x000, 0x001, 0x002, 0x003]
    cpus = child(root, 'cpus')
    cpu0 = child(cpus, 'cpu0')
    set_prop(cpu0, 'compatible', mkadt.cstr('arm,cortex-a53') + mkadt.cstr('ARM,v8'))
    set_prop(cpu0, 'reg', mkadt.u32(mpidrs[0]))
    set_prop(cpu0, 'timebase-frequency', mkadt.u32(19200000))
    set_prop(cpu0, 'clock-frequency', mkadt.u32(2016000000))
    for logical in range(1, 8):
        mpidr = mpidrs[logical]
        cluster = (mpidr >> 8) & 0xff
        core = mpidr & 0xff
        cpus.children.append(mkadt.node(f'cpu{logical}', [
            ('device_type', mkadt.cstr('cpu')),
            ('compatible', mkadt.cstr('arm,cortex-a53') + mkadt.cstr('ARM,v8')),
            ('reg', mkadt.u32(mpidr)),
            ('cpu-id', mkadt.u32(logical)),
            ('cluster-id', mkadt.u32(cluster)),
            ('cluster-type', mkadt.u32(0)),
            ('die-cluster-id', mkadt.cstr('') if False else mkadt.u32(cluster)),
            ('cluster-core-id', mkadt.u32(core)),
            ('l2-cache-id', mkadt.u32(cluster)),
            ('l3-cache-id', mkadt.u32(0)),
            ('state', mkadt.cstr('stopped')),
            ('timebase-frequency', mkadt.u32(19200000)),
            ('clock-frequency', mkadt.u32(1958400000 if cluster == 1 else 1459200000)),
            ('bus-frequency', mkadt.u32(100000000)),
            ('memory-frequency', mkadt.u32(933000000)),
            ('peripheral-frequency', mkadt.u32(19200000)),
            ('fixed-frequency', mkadt.u32(19200000)),
        ]))

    arm_io = child(root, 'arm-io')
    set_prop(arm_io, 'device_type', mkadt.cstr('a5xelte-io'))
    set_prop(arm_io, 'compatible', mkadt.cstr('qcom,sdm439-io') + mkadt.cstr('arm-io'))
    # Non-zero arm-io base required: pe_arm_get_soc_base_phys() returns 0 -> serial_init aborts!
    set_prop(arm_io, 'ranges', mkadt.u64(0, 0x01000000, 0x20000000))
    arm_io.children = [n for n in arm_io.children if n.prop('name') == mkadt.cstr('wdt')]
    arm_io.children.append(mkadt.node('gic', [
        ('compatible', mkadt.cstr('arm,cortex-a15-gic')),
        ('interrupt-controller', mkadt.cstr('master')),
        ('virtual-timer-intid', mkadt.u32(20)),
        ('reg', mkadt.u64(0x0a000000, 0x1000, 0x0a002000, 0x1000)),
    ]))
    arm_io.children.append(mkadt.node('disp0', [
        ('device_type', mkadt.cstr('display-subsystem')),
        ('compatible', mkadt.cstr('samsung,a5xelte-display')),
        ('canvas-width', mkadt.u32(FB_W)),
        ('canvas-height', mkadt.u32(FB_H)),
    ]))
    root.children = [n for n in root.children if n.prop('name') not in
                     (mkadt.cstr('sweet-fbcon'), mkadt.cstr('sweet-ufs'))]
    # Publish both a5xelte-fbcon (24bpp) and sweet-fbcon (width=540, stride=2160 = 540*4)
    root.children.append(mkadt.node('a5xelte-fbcon', [
        ('reg', mkadt.u64(FB_PHYS, FB_STRIDE * FB_H)),
        ('width', mkadt.u32(FB_W)),
        ('height', mkadt.u32(FB_H)),
        ('stride', mkadt.u32(FB_STRIDE)),
    ]))
    root.children.append(mkadt.node('sweet-fbcon', [
        ('reg', mkadt.u64(FB_PHYS, FB_STRIDE * FB_H)),
        ('width', mkadt.u32(FB_STRIDE // 4)),
        ('height', mkadt.u32(FB_H)),
        ('stride', mkadt.u32(FB_STRIDE)),
    ]))
    root.children.append(mkadt.node('a5xelte-emmc', [
        ('reg', mkadt.u64(0x07824900, 0x1000)),
    ]))
    return root


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    blob = adt.serialize(build())
    args.output.write_bytes(blob)
    print(f'{args.output}: {len(blob)} bytes')
