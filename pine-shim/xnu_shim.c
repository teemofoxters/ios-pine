/*
 * pine (Redmi 7A, SDM439) XNU 4K-page payload loader.
 *
 * Reads the initrd from LK's FDT (0x83400000). Supports:
 *  - raw "SWEETXNU" payload (tools/mkpayload.py)
 *  - LZ4-compressed "PINELZ4\0" payload (decompressed to 0xd0000000 so a
 *    ~20 MiB XNU kernel fits in LK's 20 MiB initrd window 0x83600000..0x84a00000)
 *
 * Loads XNU segments into phys_base (0xa0000000), copies ADT, constructs
 * struct boot_args, logs every step to ramoops (0x9ff00000), and jumps to XNU.
 */
#include <stdint.h>

#define RAMOOPS_BASE        0x9ff00000UL
#define RAMOOPS_CONSOLE_SZ  0x00080000U
#define PERSISTENT_RAM_SIG  0x43474244U

#define DRAM_BASE           0xc0000000UL
#define DRAM_END            0xfe000000UL
#define LZ4_DECOMP_DST      0xa0000000UL
#define FB_PHYS             0x90000000UL
#define FB_W                720U
#define FB_H                1440U
#define FB_STRIDE           (FB_W * 3U)
#define PAGE_SIZE           4096UL
#define BOOT_LINE_LENGTH    608

#define MPM_PS_HOLD         0x004ab000UL
#define PSCI_SYSTEM_RESET   0x84000009UL

#define GCC_SDCC1_CMD_RCGR  0x01842004UL
#define GCC_SDCC1_CFG_RCGR  0x01842008UL
#define GCC_SDCC1_APPS_CBCR 0x01842018UL
#define GCC_SDCC1_AHB_CBCR  0x0184201cUL
#define SDHCI_CORE          0x07824000UL
#define SDHCI_BASE          0x07824900UL

static inline uint32_t rd32(uint64_t a) { return *(volatile uint32_t *)a; }
static inline void wr32(uint64_t a, uint32_t v) { *(volatile uint32_t *)a = v; }
static inline void wr16(uint64_t a, uint16_t v) { *(volatile uint16_t *)a = v; }
static inline void wr8(uint64_t a, uint8_t v)   { *(volatile uint8_t *)a = v; }
static inline uint64_t cntpct(void) { uint64_t v; __asm__ volatile("isb; mrs %0, cntpct_el0" : "=r"(v)); return v; }
static void udelay(uint64_t us) { uint64_t t = cntpct(), d = (us * 192UL) / 10UL; while (cntpct() - t < d) ; }

static void sdhci_pwrctl_ack(void)
{
	uint32_t st = rd32(SDHCI_CORE + 0xdc);
	if (!st) return;
	wr32(SDHCI_CORE + 0xe4, st);
	uint32_t ctl = rd32(SDHCI_CORE + 0xe8);
	if (st & 0x3U) ctl |= 0x1U;
	if (st & 0xcU) ctl |= 0x4U;
	wr32(SDHCI_CORE + 0xe8, ctl);
	__asm__ volatile("dsb sy" ::: "memory");
}

static void sdhci_set_clock(uint32_t div)
{
	wr16(SDHCI_BASE + 0x2c, 0);
	uint16_t clk = (uint16_t)(((div & 0xffU) << 8) | (((div >> 8) & 3U) << 6) | 0x01U);
	wr16(SDHCI_BASE + 0x2c, clk);
	for (int i = 0; i < 10000 && !(rd32(SDHCI_BASE + 0x2c) & 0x02U); i++) udelay(1);
	wr16(SDHCI_BASE + 0x2c, clk | 0x04U);
	udelay(100);
}

static int sdhci_cmd(uint16_t cmd_reg, uint32_t arg, uint32_t *resp0)
{
	for (int i = 0; i < 50000 && (rd32(SDHCI_BASE + 0x24) & 3U); i++) udelay(1);
	wr32(SDHCI_BASE + 0x30, 0xffffffffU);
	wr32(SDHCI_BASE + 0x08, arg);
	wr32(SDHCI_BASE + 0x0c, (uint32_t)cmd_reg << 16);
	for (int i = 0; i < 100000; i++) {
		uint32_t st = rd32(SDHCI_BASE + 0x30);
		if (st & 0x8001U) {
			wr32(SDHCI_BASE + 0x30, st);
			if (st & 0x8000U) { wr8(SDHCI_BASE + 0x2f, 0x06); udelay(100); return -1; }
			if (resp0) *resp0 = rd32(SDHCI_BASE + 0x10);
			return 0;
		}
		udelay(1);
	}
	return -2;
}

static void pine_sdhci_preinit(void)
{
	wr32(GCC_SDCC1_APPS_CBCR, rd32(GCC_SDCC1_APPS_CBCR) | 1U);
	wr32(GCC_SDCC1_AHB_CBCR,  rd32(GCC_SDCC1_AHB_CBCR)  | 1U);
	udelay(100);
	wr32(SDHCI_CORE + 0x00, rd32(SDHCI_CORE + 0x00) | (1U << 7));
	udelay(1000);
	for (int i = 0; i < 1000 && (rd32(SDHCI_CORE + 0x00) & (1U << 7)); i++) udelay(10);
	wr32(SDHCI_BASE + 0x10c, 0x00000a1cU | (1U << 15));
	wr32(SDHCI_BASE + 0x1b0, rd32(SDHCI_BASE + 0x1b0) & ~(1U << 15));
	wr32(SDHCI_CORE + 0x78, 0x1U);
	wr32(SDHCI_CORE + 0x78, 0x1U | (1U << 13));
	sdhci_pwrctl_ack();
	wr8(SDHCI_BASE + 0x2f, 0x01);
	for (int i = 0; i < 1000 && (rd32(SDHCI_BASE + 0x2c) & (1U << 24)); i++) udelay(10);
	sdhci_pwrctl_ack();
	wr8(SDHCI_BASE + 0x28, 0x00);
	wr8(SDHCI_BASE + 0x29, 0x0b);
	udelay(1000);
	sdhci_pwrctl_ack();
	wr8(SDHCI_BASE + 0x2e, 0x0e);
	wr32(SDHCI_BASE + 0x34, 0x027f003bU);
	wr32(SDHCI_BASE + 0x38, 0);
	wr32(GCC_SDCC1_CFG_RCGR, 0);
	wr32(GCC_SDCC1_CMD_RCGR, 1);
	for (int i = 0; i < 1000 && (rd32(GCC_SDCC1_CMD_RCGR) & 1U); i++) udelay(1);
	sdhci_set_clock(24);
	uint32_t r = 0;
	sdhci_cmd((0U << 8) | 0x00U, 0, &r);
	udelay(5000);
	for (int tries = 0; tries < 200; tries++) {
		r = 0;
		if (sdhci_cmd((1U << 8) | 0x02U, 0x40ff8080U, &r) == 0 && (r & 0x80000000U)) break;
		udelay(5000);
	}
	sdhci_cmd((2U << 8) | 0x09U, 0, &r);
	sdhci_cmd((3U << 8) | 0x1aU, 1U << 16, &r);
	sdhci_cmd((7U << 8) | 0x1aU, 1U << 16, &r);
	sdhci_set_clock(0);
}

extern uint64_t smc_call(uint64_t fid, uint64_t a1, uint64_t a2, uint64_t a3);
extern void jump_to_xnu(uintptr_t entry_pa, uintptr_t boot_args_pa) __attribute__((noreturn));

struct payload_seg {
	uint64_t vmaddr, vmsize, file_off, file_size;
};
struct payload {
	char magic[8];
	uint32_t version, nsegs;
	uint64_t virt_base, entry_va, adt_off, adt_size, kernel_end;
	uint64_t phys_base, mem_size;
	char cmdline[BOOT_LINE_LENGTH];
	struct payload_seg segs[];
};
struct boot_video {
	uint64_t v_baseAddr, v_display, v_rowBytes, v_width, v_height, v_depth;
};
struct boot_args {
	uint16_t Revision, Version;
	uint64_t virtBase, physBase, memSize, topOfKernelData;
	struct boot_video Video;
	uint32_t machineType;
	uint64_t deviceTreeP;
	uint32_t deviceTreeLength;
	char CommandLine[BOOT_LINE_LENGTH];
	uint64_t bootFlags, memSizeActual;
};

_Static_assert(__builtin_offsetof(struct payload, segs) == 0x2a8, "payload layout");
_Static_assert(__builtin_offsetof(struct boot_args, CommandLine) == 108, "boot_args layout");
_Static_assert(sizeof(struct boot_args) == 736, "boot_args size");

struct prb { uint32_t sig, start, size; uint8_t data[]; };
static volatile struct prb *g_prb;
static uint32_t g_prb_cap;

static void prb_init(void)
{
	g_prb = (volatile struct prb *)RAMOOPS_BASE;
	g_prb_cap = RAMOOPS_CONSOLE_SZ - 12;
	if (g_prb->sig != PERSISTENT_RAM_SIG) {
		g_prb->sig = PERSISTENT_RAM_SIG;
		g_prb->start = 0;
		g_prb->size = 0;
	}
}

static void log_ch(char c)
{
	uint32_t st = g_prb->start;
	if (st >= g_prb_cap) st = 0;
	g_prb->data[st] = (uint8_t)c;
	if (++st >= g_prb_cap) st = 0;
	g_prb->start = st;
	if (g_prb->size < g_prb_cap) g_prb->size++;
}
static void log_s(const char *s) { while (*s) log_ch(*s++); }
static void log_hex64(uint64_t v)
{
	static const char h[] = "0123456789abcdef";
	log_s("0x");
	for (int i = 60; i >= 0; i -= 4) log_ch(h[(v >> i) & 0xf]);
}
static void log_kv(const char *k, uint64_t v) { log_s(k); log_ch('='); log_hex64(v); log_ch('\n'); }

static int streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int memeq(const char *a, const char *b, unsigned n) { for (unsigned i = 0; i < n; i++) if (a[i] != b[i]) return 0; return 1; }

static uint32_t be32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static uint64_t be64(const uint8_t *p) { return ((uint64_t)be32(p) << 32) | be32(p + 4); }

static int fdt_get_initrd(uint64_t fdt_pa, uint64_t *out_start, uint64_t *out_end)
{
	const uint8_t *b = (const uint8_t *)fdt_pa;
	if (be32(b) != 0xd00dfeedU) return 0;
	const uint8_t *p = b + be32(b + 8);
	const char *str = (const char *)(b + be32(b + 12));
	int depth = 0, in_chosen = 0, got = 0;
	for (;;) {
		uint32_t tok = be32(p); p += 4;
		if (tok == 1) {
			const char *name = (const char *)p;
			uint32_t n = 0; while (name[n]) n++;
			p += (n + 4) & ~3U;
			depth++;
			if (depth == 2) in_chosen = streq(name, "chosen");
		} else if (tok == 2) {
			if (depth == 2) in_chosen = 0;
			depth--;
		} else if (tok == 3) {
			uint32_t len = be32(p), noff = be32(p + 4);
			const uint8_t *val = p + 8;
			const char *pname = str + noff;
			p += 8 + ((len + 3) & ~3U);
			if (in_chosen && depth == 2) {
				if (streq(pname, "linux,initrd-start")) {
					*out_start = (len == 8) ? be64(val) : be32(val);
					got |= 1;
				} else if (streq(pname, "linux,initrd-end")) {
					*out_end = (len == 8) ? be64(val) : be32(val);
					got |= 2;
				}
			}
		} else if (tok == 9) break;
		else if (tok != 4) break;
	}
	return got == 3;
}

/* Standard LZ4 raw block decompressor */
static uint64_t lz4_decompress(const uint8_t *src, uint64_t src_len, uint8_t *dst, uint64_t dst_cap)
{
	const uint8_t *ip = src, *iend = src + src_len;
	uint8_t *op = dst, *oend = dst + dst_cap;
	while (ip < iend) {
		uint32_t token = *ip++;
		uint64_t lit = token >> 4;
		if (lit == 15) {
			uint8_t s;
			do { if (ip >= iend) return 0; s = *ip++; lit += s; } while (s == 255);
		}
		if (ip + lit > iend || op + lit > oend) return 0;
		for (uint64_t i = 0; i < lit; i++) *op++ = *ip++;
		if (ip >= iend) break;
		if (ip + 2 > iend) return 0;
		uint32_t off = ip[0] | ((uint32_t)ip[1] << 8);
		ip += 2;
		if (off == 0 || (uint64_t)(op - dst) < off) return 0;
		uint64_t mlen = (token & 0xf) + 4;
		if ((token & 0xf) == 15) {
			uint8_t s;
			do { if (ip >= iend) return 0; s = *ip++; mlen += s; } while (s == 255);
		}
		if (op + mlen > oend) return 0;
		uint8_t *ref = op - off;
		for (uint64_t i = 0; i < mlen; i++) *op++ = *ref++;
	}
	return (uint64_t)(op - dst);
}

static void copy_bytes(uintptr_t dst, uintptr_t src, uint64_t n)
{
	uint8_t *d = (uint8_t *)dst;
	const uint8_t *s = (const uint8_t *)src;
	while (n && (((uintptr_t)d | (uintptr_t)s) & 7)) { *d++ = *s++; n--; }
	uint64_t *d8 = (uint64_t *)d;
	const uint64_t *s8 = (const uint64_t *)s;
	while (n >= 8) { *d8++ = *s8++; n -= 8; }
	d = (uint8_t *)d8; s = (const uint8_t *)s8;
	while (n--) *d++ = *s++;
}

static void zero_bytes(uintptr_t dst, uint64_t n)
{
	uint8_t *d = (uint8_t *)dst;
	while (n && ((uintptr_t)d & 7)) { *d++ = 0; n--; }
	uint64_t *d8 = (uint64_t *)d;
	while (n >= 8) { *d8++ = 0; n -= 8; }
	d = (uint8_t *)d8;
	while (n--) *d++ = 0;
}

static void clean_bytes(uintptr_t start, uintptr_t end)
{
	uint64_t ctr;
	__asm__ volatile("mrs %0, CTR_EL0" : "=r"(ctr));
	uintptr_t line = 4UL << ((ctr >> 16) & 0xf);
	for (uintptr_t p = start & ~(line - 1); p < end; p += line)
		__asm__ volatile("dc cvac, %0" :: "r"(p) : "memory");
	__asm__ volatile("dsb sy" ::: "memory");
}

static void fail_reset(const char *msg)
{
	log_s("PINE-SHIM FAIL: "); log_s(msg); log_ch('\n');
	__asm__ volatile("dsb sy" ::: "memory");
	smc_call(PSCI_SYSTEM_RESET, 0, 0, 0);
	*(volatile uint32_t *)MPM_PS_HOLD = 0;
	for (;;) __asm__ volatile("wfe");
}

void shim_main(uint64_t dtb, uint64_t el)
{
	prb_init();
	log_s("\n=== PINE XNU LOADER ===\n");
	log_kv("EL", el);
	log_kv("dtb", dtb);

	uint64_t rd_start = 0, rd_end = 0;
	if (!fdt_get_initrd(dtb, &rd_start, &rd_end) || rd_end <= rd_start)
		fail_reset("no initrd in FDT");
	uint64_t rd_len = rd_end - rd_start;
	log_kv("initrd_start", rd_start);
	log_kv("initrd_len", rd_len);

	uintptr_t pay_addr = (uintptr_t)rd_start;
	uint64_t pay_len = rd_len;

	if (rd_len >= 16 && memeq((const char *)rd_start, "PINELZ4\0", 8)) {
		uint64_t raw_sz = *(const uint64_t *)(rd_start + 8);
		log_kv("lz4_raw_sz", raw_sz);
		if (raw_sz == 0 || raw_sz > 0x08000000ULL)
			fail_reset("lz4 raw_sz out of range");
		uint64_t got = lz4_decompress((const uint8_t *)(rd_start + 16), rd_len - 16,
		                              (uint8_t *)LZ4_DECOMP_DST, raw_sz);
		log_kv("lz4_got", got);
		if (got != raw_sz)
			fail_reset("lz4 decompress mismatch");
		pay_addr = LZ4_DECOMP_DST;
		pay_len = raw_sz;
	}

	const struct payload *p = (const struct payload *)pay_addr;
	if (pay_len < sizeof(*p) || !memeq(p->magic, "SWEETXNU", 8) || p->version != 1)
		fail_reset("bad SWEETXNU magic/version");
	if (!p->nsegs || p->nsegs > 32)
		fail_reset("bad nsegs");
	if (p->phys_base < DRAM_BASE || p->phys_base + p->mem_size > DRAM_END)
		fail_reset("phys_base/mem_size out of clean DRAM");

	log_kv("phys_base", p->phys_base);
	log_kv("mem_size", p->mem_size);
	log_kv("virt_base", p->virt_base);
	log_kv("entry_va", p->entry_va);
	log_kv("nsegs", p->nsegs);

	for (uint32_t i = 0; i < p->nsegs; i++) {
		const struct payload_seg *s = &p->segs[i];
		uintptr_t dst = p->phys_base + (s->vmaddr - p->virt_base);
		copy_bytes(dst, pay_addr + s->file_off, s->file_size);
		zero_bytes(dst + s->file_size, s->vmsize - s->file_size);
		clean_bytes(dst, dst + s->vmsize);
	}

	uintptr_t kernel_end = p->phys_base + (p->kernel_end - p->virt_base);
	uintptr_t adt_pa = kernel_end;
	uintptr_t ba_pa = (adt_pa + p->adt_size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
	copy_bytes(adt_pa, pay_addr + p->adt_off, p->adt_size);
	zero_bytes(ba_pa, PAGE_SIZE);

	volatile struct boot_args *ba = (volatile struct boot_args *)ba_pa;
	ba->Revision = 2;
	ba->Version = 2;
	ba->virtBase = p->virt_base;
	ba->physBase = p->phys_base;
	ba->memSize = p->mem_size;
	ba->topOfKernelData = ba_pa + PAGE_SIZE;
	/* Leave ba->Video zeroed (matching a5xelte): pe_serial.c maps a5xelte-fbcon
	 * and SweetFramebuffer.cpp maps 0x90000000 directly; vc_initialize crashes on 24bpp. */
	ba->deviceTreeP = p->virt_base + (adt_pa - p->phys_base);
	ba->deviceTreeLength = (uint32_t)p->adt_size;
	for (unsigned i = 0; i < BOOT_LINE_LENGTH; i++)
		ba->CommandLine[i] = p->cmdline[i];
	ba->memSizeActual = p->mem_size;
	clean_bytes(adt_pa, ba_pa + PAGE_SIZE);

	/* Pre-initialize Qualcomm MSM SDHCI in bare metal for warm handoff to XNU */
	pine_sdhci_preinit();

	uintptr_t entry_pa = p->phys_base + (p->entry_va - p->virt_base);
	log_kv("adt_pa", adt_pa);
	log_kv("ba_pa", ba_pa);
	log_kv("entry_pa", entry_pa);
	log_s("=== JUMPING TO XNU ===\n");
	__asm__ volatile("dsb sy" ::: "memory");

	jump_to_xnu(entry_pa, ba_pa);
}
