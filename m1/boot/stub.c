/* m1 boot stub: multiboot1 loader for a bare XNU x86_64 Mach-O (no boot.efi). 32-bit, freestanding.
 * Contract (osfmk/x86_64/start.s): protected mode, no paging, flat segments, %eax = physical boot_args, entry = phys 0x100000. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64;

#define KERNEL_BASE 0xffffff8000000000ULL
static u32 BA_ADDR, MM_ADDR, DT_ADDR;  /* boot_args, memory map, device tree: right behind the kernel, inside kaddr+ksize (the only part mapped early) */
#define LOADER_LO 0x3F00000u

struct mb_info { u32 flags, mem_lower, mem_upper, boot_dev, cmdline, mods_count, mods_addr, rest[20]; };
struct mb_mod { u32 start, end, cmdline, pad; };
struct macho_hdr { u32 magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved; };
struct lc { u32 cmd, cmdsize; };
struct seg64 { u32 cmd, cmdsize; char name[16]; u64 vmaddr, vmsize, fileoff, filesize; u32 maxprot, initprot, nsects, flags; };
struct efi_md { u32 type, pad; u64 phys, virt, pages, attr; } __attribute__((packed, aligned(8)));
_Static_assert(sizeof(struct efi_md) == 40, "EFI descriptor");

/* boot_args (pexpert/i386/boot.h): 4096 bytes; offsets measured with the real header on the host. */
#define BA_SIZE 4096
#define BA_REVISION 0
#define BA_VERSION 2
#define BA_EFIMODE 4
#define BA_CMDLINE 8
#define BA_MEMMAP 1032
#define BA_MEMMAPSZ 1036
#define BA_MEMMAPDESC 1040
#define BA_MEMMAPVER 1044
#define BA_EFIST 1104
#define BA_KCHDR 1256
#define BA_DT 1072
#define BA_DTLEN 1076
#define BA_KADDR 1080
#define BA_KSIZE 1084
#define BA_PHYSMEM 1144
#define BA_FSB 1152
#define BA_FLAGS 6
#define BA_CSR 1176
static inline void outb(u16 p, u8 v) { __asm__ volatile("outb %0,%1" ::"a"(v), "Nd"(p)); }
static inline u8 inb(u16 p) { u8 v; __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static void putc(char c) { while (!(inb(0x3fd) & 0x20)) {} outb(0x3f8, c); }
static void puts(const char *s) { while (*s) putc(*s++); }
static void puthex(u64 v) { puts("0x"); for (int i = 60; i >= 0; i -= 4) putc("0123456789abcdef"[(v >> i) & 15]); }
static void mcpy(void *d, const void *s, u32 n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; }
static void mset(void *d, int c, u32 n) { u8 *a = d; while (n--) *a++ = c; }

static struct efi_md *mm; static int nmm;
static void add(u32 type, u64 start, u64 end) {
	if (end <= start) return;
	mm[nmm].type = type; mm[nmm].phys = start; mm[nmm].virt = 0; mm[nmm].pages = (end - start) >> 12; mm[nmm].attr = 0xF; nmm++;
}


/* Minimal XNU device tree (pexpert/device_tree.h): node = {u32 nProps, u32 nChildren, props[name[32], u32 len, value padded to 4], children[]} */
static u8 *dtp;
static void dt_u32(u32 v) { *(u32 *)dtp = v; dtp += 4; }
static void dt_prop(const char *n, const void *v, u32 len) {
	mset(dtp, 0, 32); for (int i = 0; n[i] && i < 31; i++) dtp[i] = n[i]; dtp += 32;
	dt_u32(len); mcpy(dtp, v, len); dtp += (len + 3) & ~3u;
}
static void dt_name(const char *n) { u32 l = 0; while (n[l]) l++; dt_prop("name", n, l + 1); }
static void dt_node(const char *name, u32 extra_props, u32 children) { dt_u32(1 + extra_props); dt_u32(children); dt_name(name); }
static u32 build_dt(u8 *at, u64 fsb, u64 rd_addr, u64 rd_size) {
	u8 seed[64]; u64 x = 0x9e3779b97f4a7c15ULL; /* fixed: keeps the kernel's randomized layout (double map) identical between boots for debugging */
	for (int i = 0; i < 64; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; seed[i] = (u8)(x >> 8) | 1; }
	dtp = at;
	dt_node("device-tree", 1, 2);            /* root */
	  dt_prop("compatible", "m1-x86\0", 7);
	  dt_node("chosen", 1, 1);
	    dt_prop("random-seed", seed, 64);
	    dt_node("memory-map", rd_size ? 1 : 0, 0);
	    if (rd_size) { u64 rd[2] = { rd_addr, rd_size }; dt_prop("RAMDisk", rd, 16); }
	  dt_node("efi", 0, 1);
	    dt_node("platform", 1, 0);
	      dt_prop("FSBFrequency", &fsb, 8);
	return (u32)(dtp - at);
}


/* Fake EFI system table (EFI_SYSTEM_TABLE_64, 120 bytes) with one configuration table entry: the ACPI RSDP found in the BIOS area. */
static u32 crc32z(const u8 *p, u32 n) { u32 c = ~0u; while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1)); } return ~c; }
static u32 find_rsdp(void) {
	for (u32 a = 0xE0000; a < 0x100000; a += 16) {
		const u8 *p = (const u8 *)a;
		if (p[0]=='R'&&p[1]=='S'&&p[2]=='D'&&p[3]==' '&&p[4]=='P'&&p[5]=='T'&&p[6]=='R'&&p[7]==' ') { u8 s = 0; for (int i = 0; i < 20; i++) s += p[i]; if (!s) return a; }
	}
	return 0;
}
static void build_est(u8 *est, u32 rsdp) {
	static const u8 g1[16] = {0x30,0x2d,0x9d,0xeb,0x88,0x2d,0xd3,0x11,0x9a,0x16,0x00,0x90,0x27,0x3f,0xc1,0x4d};
	static const u8 g2[16] = {0x71,0xe8,0x68,0x88,0xf1,0xe4,0xd3,0x11,0xbc,0x22,0x00,0x80,0xc7,0x3c,0x88,0x81};
	u8 *cfg = est + 0x100; mset(est, 0, 0x200);
	u8 rev = ((const u8 *)rsdp)[15];
	mcpy(cfg, rev >= 2 ? g2 : g1, 16); *(u64 *)(cfg + 16) = rsdp;
	*(u64 *)(est + 0) = 0x5453595320494249ULL; *(u32 *)(est + 8) = (2 << 16) | 70; *(u32 *)(est + 12) = 120;
	*(u64 *)(est + 104) = 1; *(u64 *)(est + 112) = (u32)cfg;
	*(u32 *)(est + 16) = 0; *(u32 *)(est + 16) = crc32z(est, 120);
}


/* Minimal boot kernel collection header: MH_FILESET with one LC_FILESET_ENTRY ("com.apple.kernel") whose vmaddr is the kernel's own mach header.
 * XNU requires the primary KC to be MH_FILESET (pexpert/gen/kcformat.c) and the kernel header to carry MH_DYLIB_IN_CACHE (kernel_mach_header_is_in_fileset). */
static void build_kc(u8 *kc, u64 kernel_mh_vmaddr) {
  mset(kc, 0, 0x300);
  *(u32*)(kc+0)=0xfeedfacf; *(u32*)(kc+4)=0x01000007; *(u32*)(kc+8)=3; *(u32*)(kc+12)=0xc;
  *(u32*)(kc+16)=4; *(u32*)(kc+20)=72+152+72+48;
  u8 *g=kc+32; /* LC_SEGMENT_64 __TEXT */
  *(u32*)(g+0)=0x19; *(u32*)(g+4)=72; mcpy(g+8,"__TEXT",7); *(u64*)(g+24)=kernel_mh_vmaddr; *(u64*)(g+32)=0x1000;
  u8 *p=g+72; /* LC_SEGMENT_64 __PRELINK_INFO with an empty __info section: readStartupExtensions derefs it */
  *(u32*)(p+0)=0x19; *(u32*)(p+4)=152; mcpy(p+8,"__PRELINK_INFO",15); *(u64*)(p+24)=kernel_mh_vmaddr; *(u32*)(p+64)=1;
  mcpy(p+72,"__info",7); mcpy(p+88,"__PRELINK_INFO",15); *(u64*)(p+104)=kernel_mh_vmaddr; /* addr, size(+112)=0 */
  u8 *l=p+152; /* LC_SEGMENT_64 __LINKEDIT, empty: OSKext::jettisonFileSetLinkeditSegment() panics without it and frees vmsize bytes */
  *(u32*)(l+0)=0x19; *(u32*)(l+4)=72; mcpy(l+8,"__LINKEDIT",11); *(u64*)(l+24)=kernel_mh_vmaddr;
  u8 *e=l+72; /* LC_FILESET_ENTRY */
  *(u32*)(e+0)=0x80000035; *(u32*)(e+4)=48; *(u64*)(e+8)=kernel_mh_vmaddr; *(u64*)(e+16)=0; *(u32*)(e+24)=32;
  mcpy(e+32,"com.apple.kernel",17);
}

__attribute__((noreturn)) static void die(const char *m) { puts("m1stub: "); puts(m); puts("\n"); for (;;) __asm__("hlt"); }

void stub_main(u32 magic, struct mb_info *mbi) {
	outb(0x3f9, 0); outb(0x3fb, 3); /* COM1 8N1; QEMU ignores divisor */
	puts("m1stub: start\n");
	if (magic != 0x2BADB002) die("not multiboot");
	if (!(mbi->flags & 8) || mbi->mods_count < 1) die("no kernel module (-initrd)");
	struct mb_mod *mod = (struct mb_mod *)mbi->mods_addr;
	const u8 *img = (const u8 *)mod->start; u32 imglen = mod->end - mod->start;
	u64 ram_top = 0x100000ull + ((u64)mbi->mem_upper << 10);

	struct macho_hdr *h = (struct macho_hdr *)img;
	if (h->magic != 0xfeedfacf) die("not a 64-bit Mach-O");
	u64 kend = 0; u32 off = sizeof *h; u64 entry = 0;
	for (u32 i = 0; i < h->ncmds; i++) {
		struct lc *c = (struct lc *)(img + off);
		if (c->cmd == 0x19) {
			struct seg64 *s = (struct seg64 *)c;
			if (s->vmaddr >= KERNEL_BASE && s->vmsize) {
				u64 pa = s->vmaddr - KERNEL_BASE;
				if (pa + s->vmsize > LOADER_LO) die("kernel overlaps loader area");
				if (s->fileoff + s->filesize > imglen) die("segment outside image");
				mcpy((void *)(u32)pa, img + s->fileoff, (u32)s->filesize);
				mset((void *)(u32)(pa + s->filesize), 0, (u32)(s->vmsize - s->filesize));
				if (pa + s->vmsize > kend) kend = pa + s->vmsize;
				puts("  seg "); puts(s->name); puts(" pa="); puthex(pa); puts(" size="); puthex(s->vmsize); puts("\n");
			}
		} else if (c->cmd == 5) { entry = *(u64 *)((u8 *)c + 8 + 8 + 16 * 8); } /* x86_thread_state64 rip */
		off += c->cmdsize;
	}
	kend = (kend + 0xfff) & ~0xfffull;
	puts("m1stub: kernel end "); puthex(kend); puts(" entry "); puthex(entry); puts("\n");
	u32 pstart = (u32)(entry - KERNEL_BASE);

	BA_ADDR = (u32)kend; MM_ADDR = BA_ADDR + 0x1000; DT_ADDR = BA_ADDR + 0x2000;
	u64 rd_addr = 0, rd_size = 0; u32 last_end = mod->end;
	u64 efi_end = kend + 0x6000;
	if (mbi->mods_count >= 2) { /* only [kaddr, kaddr+ksize) is mapped early: park the RAM disk right behind the boot structures */
		u32 src = mod[1].start; rd_size = mod[1].end - mod[1].start; last_end = mod[1].end;
		rd_addr = (efi_end + 0xfff) & ~0xfffull;
		if (rd_addr + rd_size > LOADER_LO) die("ramdisk too large for the early mapping");
		mcpy((void *)(u32)rd_addr, (const void *)src, (u32)rd_size);
		efi_end = rd_addr + ((rd_size + 0xfff) & ~0xfffull);
		puts("m1stub: ramdisk copied to "); puthex(rd_addr); puts(" size "); puthex(rd_size); puts("\n");
	}
	mm = (struct efi_md *)MM_ADDR;
	add(7, 0x1000, 0x9f000);
	add(2, 0x100000, efi_end);
	add(7, efi_end, LOADER_LO);
	u64 mod_end = ((u64)last_end + 0xfff) & ~0xfffull;
	add(2, LOADER_LO, mod_end);
	add(7, mod_end, ram_top);
	u64 ram_end = (ram_top + 0x20000 + 0xfffff) & ~0xfffffull;   /* QEMU puts the ACPI tables in the last 128 KB below the RAM end */
	add(9, ram_top, ram_end);

	u8 *ba = (u8 *)BA_ADDR; mset(ba, 0, BA_SIZE);
	*(u16 *)(ba + BA_REVISION) = 1; *(u16 *)(ba + BA_VERSION) = 2; ba[BA_EFIMODE] = 64;
	if (mbi->flags & 4) { const char *cl = (const char *)mbi->cmdline; int i = 0; while (cl[i] && i < 1023) { ba[BA_CMDLINE + i] = cl[i]; i++; } }
	*(u32 *)(ba + BA_MEMMAP) = MM_ADDR; *(u32 *)(ba + BA_MEMMAPSZ) = nmm * sizeof(struct efi_md);
	*(u32 *)(ba + BA_MEMMAPDESC) = sizeof(struct efi_md); *(u32 *)(ba + BA_MEMMAPVER) = 1;
	*(u32 *)(ba + BA_KADDR) = 0x200000; *(u32 *)(ba + BA_KSIZE) = (u32)(efi_end - 0x200000);
	*(u16 *)(ba + BA_FLAGS) = 1 << 3; *(u32 *)(ba + BA_CSR) = 0x7f; /* SIP off (kBootArgsFlagCSRActiveConfig): test images are not SIP-protected */
	*(u32 *)(ba + BA_DT) = DT_ADDR; *(u32 *)(ba + BA_DTLEN) = build_dt((u8 *)DT_ADDR, 100000000ull, rd_addr, rd_size);
	{ u32 rsdp = find_rsdp(); puts("m1stub: RSDP at "); puthex(rsdp); puts("\n"); if (rsdp) { u8 *rc = (u8 *)(BA_ADDR + 0x4300); mset(rc, 0, 36); mcpy(rc, (const u8 *)rsdp, ((const u8 *)rsdp)[15] >= 2 ? 36 : 20); /* XNU checksums 36 bytes even for a v1 RSDP */ build_est((u8 *)(BA_ADDR + 0x4000), (u32)rc); *(u32 *)(ba + BA_EFIST) = BA_ADDR + 0x4000; } }
	build_kc((u8 *)(BA_ADDR + 0x5000), KERNEL_BASE + 0x200000); *(u32 *)(0x200000 + 24) |= 0x80000000u; /* MH_DYLIB_IN_CACHE */
	*(u64 *)(ba + BA_KCHDR) = KERNEL_BASE + BA_ADDR + 0x5000;
	*(u64 *)(ba + BA_PHYSMEM) = ram_end; *(u64 *)(ba + BA_FSB) = 100000000ull;
	puts("m1stub: cmdline '"); puts((char *)ba + BA_CMDLINE); puts("' ram "); puthex(ram_top); puts(" map entries "); puthex(nmm); puts("\n");
	outb(0x21, 0xff); outb(0xa1, 0xff); /* mask legacy 8259: its IRQ0 lands on vector 8 (= XNU #DF gate) */
	puts("m1stub: jumping to pstart "); puthex(pstart); puts("\n");
	__asm__ volatile("jmp *%1" ::"a"(BA_ADDR), "r"(pstart));
	for (;;) {}
}

__asm__(".section .multiboot,\"a\"\n.align 4\n.long 0x1BADB002\n.long 0x00000003\n.long -(0x1BADB002+0x00000003)\n"
        ".text\n.globl _start\n_start:\n cli\n mov $0x3e00000,%esp\n push %ebx\n push %eax\n call stub_main\n");
