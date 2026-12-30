"""Verified NX500 v1.12 P7 night-v4 high-ISO chroma noise reduction patch.

Patches only P7 .rodata ISO tables (zero code edits, zero luma NANR changes).
All borrowed rows come from Samsung's own higher-ISO stock tables:
  - mode==0 Still CNR ctrl (0x80631914): relax lim16/lim24 & enable all 4 stages
  - mode==0 Still CNR FIR/IIR (0x80631A48 / 0x80631D08): shadow/mid-shadow weights & headers
  - CNR Table 7 (0x80631F4C): chroma-diff window (stock ISO 12800/51200 rows)
  - WNR tables (0x80636300 / 0x806364B8 / 0x80636510 / 0x806366C8): copy ISO 6400 -> 3200
    and mildly raise wnr_cnr_th_hi (100->180/240, 256->340)

Measured on-camera (ISO 6400, 549 flat shadow tiles Y=[12,48)):
  C4 -17.0%, C8 -39.4%, C16 -46.9%, C32 -37.3%, luma sharpness unchanged.
"""
from struct import pack_into, unpack_from

P7_BASE = 0x80000000

CNR_M0_CTRL = 0x80631914  # 11 x 28 B (7 x u32)
CNR_M0_FIR = 0x80631A48   # 11 x 64 B (16 x u32)
CNR_M0_IIR = 0x80631D08   # 11 x 52 B (13 x u32)
CNR_TBL7 = 0x80631F4C     # 11 x 80 B (20 x u32)

CNR_M1_CTRL = 0x806307B8  # 11 x 56 B (7 x u32)
CNR_M1_FIR = 0x80630A20   # 11 x 3 x 64 B
CNR_M1_IIR = 0x80631260   # 11 x 3 x 52 B

WNR_TBL_A = 0x80636300    # 11 x 40 B
WNR_TBL_B = 0x806364B8    # 11 x 8 B
WNR_TBL_C = 0x80636510    # 11 x 20 B


def _put_u32(buf, vaddr, value):
    off = vaddr - P7_BASE
    pack_into("<I", buf, off, value)


def _get_u32(buf, vaddr):
    return unpack_from("<I", buf, vaddr - P7_BASE)[0]


def apply_night_v4(p7_image):
    """Apply the night-v4 chroma NR patch in-place to a raw P7 binary buffer.

    Returns the number of 32-bit words modified.
    """
    patches = {}

    # 1. mode==0 Still CNR shadow/mid-shadow weights (V3 curve)
    m0_weights = {
        4: (28, 20, 30, 24),  # ISO 1600
        5: (38, 30, 44, 38),  # ISO 3200
        6: (48, 40, 56, 48),  # ISO 6400 (or ISO 3200 + SmartRange)
        7: (56, 48, 60, 54),  # ISO 12800 (or ISO 6400 + SmartRange)
    }
    for idx, (fw0, fw1, iw0, iw1) in m0_weights.items():
        fb = CNR_M0_FIR + idx * 64 + 12 * 4
        ib = CNR_M0_IIR + idx * 52 + 9 * 4
        patches[fb] = fw0
        patches[fb + 4] = fw1
        patches[ib] = iw0
        patches[ib + 4] = iw1

    # 2. mode==0 Still CNR 4-stage enable & lim16/lim24 clamp
    for idx in (4, 5, 6):
        cb = CNR_M0_CTRL + idx * 28
        patches[cb + 1 * 4] = 1
        patches[cb + 3 * 4] = 1
    for idx, (lim16, lim24) in ((5, (2, 9)), (6, (0, 7)), (7, (0, 5))):
        cb = CNR_M0_CTRL + idx * 28
        patches[cb + 5 * 4] = lim16
        patches[cb + 6 * 4] = lim24

    # 3. mode==0 FIR/IIR header tap weights & scale (borrowed from stock high-ISO rows)
    for idx, hdr in ((5, (5, 5, 1, 4, 6)), (6, (4, 4, 1, 4, 6)), (7, (3, 3, 1, 4, 6))):
        fb = CNR_M0_FIR + idx * 64
        for k, val in enumerate(hdr):
            patches[fb + k * 4] = val
    for idx, hdr in ((5, (12, 12, 1, 4, 6)), (6, (11, 11, 1, 4, 6)), (7, (9, 9, 1, 4, 6))):
        ib = CNR_M0_IIR + idx * 52
        for k, val in enumerate(hdr):
            patches[ib + k * 4] = val

    # 4. CNR Table 7 (chroma-diff window): stock ISO 12800/51200 rows
    t7_idx7 = [0, 42, 24] * 6 + [26, 255]
    t7_idx9 = [0, 21, 48] * 6 + [30, 225]
    for idx, row in ((5, t7_idx7), (6, t7_idx7), (7, t7_idx9)):
        tb = CNR_TBL7 + idx * 80
        for k, val in enumerate(row):
            patches[tb + k * 4] = val

    # 5. mode==1 LiveView CNR 4-stage enable & shadow weights (keep preview aligned)
    for idx, (fw0, fw1, iw0, iw1) in (
        (4, (34, 26, 36, 28)),
        (5, (48, 36, 52, 40)),
        (6, (56, 44, 60, 48)),
    ):
        for sub in range(3):
            fb = CNR_M1_FIR + idx * 3 * 64 + sub * 64 + 12 * 4
            ib = CNR_M1_IIR + idx * 3 * 52 + sub * 52 + 9 * 4
            patches[fb] = fw0
            patches[fb + 4] = fw1
            patches[ib] = iw0
            patches[ib + 4] = iw1
    for idx in (5, 6, 7, 8):
        cb = CNR_M1_CTRL + idx * 56
        patches[cb + 1 * 4] = 1
        patches[cb + 3 * 4] = 1

    # 6. WNR ISO 6400 row -> ISO 3200 + mild wnr_cnr_th_hi bump
    for base, stride in ((WNR_TBL_A, 40), (WNR_TBL_B, 8), (WNR_TBL_C, 20)):
        src = base + 6 * stride
        dst = base + 5 * stride
        for off in range(0, stride, 4):
            patches[dst + off] = _get_u32(p7_image, src + off)
    patches[0x806366E8] = (_get_u32(p7_image, 0x806366E8) & 0x0000FFFF) | (180 << 16)
    patches[0x806366F0] = (_get_u32(p7_image, 0x806366F0) & 0xFFFF0000) | 240
    patches[0x806366F4] = (_get_u32(p7_image, 0x806366F4) & 0x0000FFFF) | (340 << 16)

    changed = 0
    for addr, value in patches.items():
        if _get_u32(p7_image, addr) != value:
            _put_u32(p7_image, addr, value)
            changed += 1
    return changed


BNR_TBL = 0x8062FDA0       # 11 x 11 B (byte-packed per ISO)
NANR_M0_CTRL = 0x80632FAC  # 11 x 4 x 0x2C B (sub=2 active on Still high-ISO)
NANR_M0_T3 = 0x80635104    # 11 x 4 x 36 B   (sub=2 blend/protection curve)
EE_M0_TBL_C = 0x80635F90   # 11 x 16 B (8 x u16 luminance-adaptive coring)


def _pack_u16_words(base_vaddr, values):
    return {
        base_vaddr + i * 2: (values[i] & 0xFFFF) | ((values[i + 1] & 0xFFFF) << 16)
        for i in range(0, len(values), 2)
    }


def apply_night_v5(p7_image):
    """Apply night-v5 (night-v4 + BNR + NANR sub=2 + EE Table C coring).

    Extends apply_night_v4() with verified NX500 v1.12 P7 .rodata edits:
      - CIpcBNRD5 (0x8062FDA0): enable byte2=1 & +1 grade at idx 6/7
      - CIpcNanrD5 mode==0 sub=2 (0x80632FAC / 0x80635104): lower flat residual
        floor t3[0], raise protection gain t3[1] & knees t3[2..4], tighten
        spatial radius ctrl[9] at idx 7/8, restore t3[8]=12288 at idx 7
      - CIpcEeD5 mode==0 Table C (0x80635F90): keep shadow coring [0..1] stock
        and lower mid/bright coring [2..7] on verified idx 0/1 (-25%) and
        idx 6/7/8 (-22%). idx 2..5 are left stock pending on-camera testing.

    Returns the total number of 32-bit words modified relative to input.
    """
    changed = apply_night_v4(p7_image)
    patches = {}

    # 1. CIpcBNRD5 Bayer pre-demosaic NR (11 B/row, aligned 32-bit RMW)
    patches[0x8062FDE0] = (_get_u32(p7_image, 0x8062FDE0) & 0xFF00FFFF) | (6 << 16)
    patches[0x8062FDE4] = (_get_u32(p7_image, 0x8062FDE4) & 0xFFFFFF00) | 1
    patches[0x8062FDEC] = (_get_u32(p7_image, 0x8062FDEC) & 0x00FF00FF) | (7 << 8) | (1 << 24)

    # 2. CIpcNanrD5 mode==0 sub=2 (idx 6, 7, 8)
    for idx, ctrl9, t3_updates in (
        (6, 22, {0: 820, 1: 1024, 2: 80, 3: 144, 4: 208}),
        (7, 34, {0: 900, 1: 1152, 2: 88, 3: 152, 4: 216, 8: 12288}),
        (8, 48, {0: 860, 1: 1280, 3: 152, 4: 216}),
    ):
        c_base = NANR_M0_CTRL + idx * 0xB0 + 2 * 0x2C
        t3_base = NANR_M0_T3 + idx * 144 + 2 * 36
        patches[c_base + 9 * 4] = ctrl9
        for slot, val in t3_updates.items():
            patches[t3_base + slot * 4] = val

    # 3. CIpcEeD5 mode==0 Table C luminance-adaptive coring (shadow [0..1] stock)
    for idx in (0, 1):
        patches.update(_pack_u16_words(
            EE_M0_TBL_C + idx * 16,
            (65, 200, 225, 300, 370, 425, 475, 520),
        ))
    for idx, row in (
        (6, (220, 800, 1000, 1320, 1640, 1870, 2090, 2260)),
        (7, (260, 960, 1150, 1520, 1880, 2150, 2400, 2600)),
        (8, (320, 1190, 1370, 1830, 2220, 2520, 2820, 3130)),
    ):
        patches.update(_pack_u16_words(EE_M0_TBL_C + idx * 16, row))

    for addr, value in patches.items():
        if _get_u32(p7_image, addr) != value:
            _put_u32(p7_image, addr, value)
            changed += 1
    return changed
