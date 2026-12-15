/*
 * pine (Redmi 7A, SDM439) XNU boot shim entry.
 * arm64 Linux Image header so Xiaomi's LK (aboot) treats us like a kernel.
 * LK enters at EL1, MMU/D-cache off, x0 = DTB pointer (0x83400000).
 */
	.section .text.head, "ax"
	.globl _head
_head:
	b	_start			/* code0 */
	.long	0			/* code1 */
	.quad	0			/* text_offset */
	.quad	_end			/* image_size */
	.quad	0xa			/* flags: LE, 4K pages, anywhere */
	.quad	0			/* res2 */
	.long	0			/* res3 lo */
	.long	_end			/* +0x2C: LK appended-DTB offset */
	.quad	0			/* res4 */
	.ascii	"ARM\x64"		/* magic */
	.long	0

	.text
	.globl _start
_start:
	msr	daifset, #0xf
	mov	x19, x0
	adr	x1, _stack_top
	mov	sp, x1
	adr	x1, _bss_start
	adr	x2, _bss_end
1:	cmp	x1, x2
	b.hs	2f
	str	xzr, [x1], #8
	b	1b
2:	mov	x0, x19
	mrs	x1, CurrentEL
	bl	shim_main
3:	wfe
	b	3b

	.globl smc_call
smc_call:
	smc	#0
	ret

/* void jump_to_xnu(uintptr_t entry_pa, uintptr_t boot_args_pa) */
	.globl jump_to_xnu
jump_to_xnu:
	mov	x16, x0
	mov	x0, x1
	mrs	x14, SCTLR_EL1
	bic	x14, x14, #1		/* M = 0 */
	bic	x14, x14, #4		/* C = 0 */
	bic	x14, x14, #0x1000	/* I = 0 */
	msr	SCTLR_EL1, x14
	ic	iallu
	dsb	sy
	isb
	br	x16
