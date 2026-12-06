/*
 * xnulinux bring-up: minimal virtio-blk driver (legacy/transitional PCI I/O-port interface, polled, one request at a time).
 * shortcut: no interrupts, 64 KiB bounce buffer, bus-0 PCI scan via ports 0xCF8/0xCFC, legacy interface only
 *   (QEMU: -device virtio-blk-pci,disable-modern=on); replace by an IOKit PCI driver when IOPCIFamily is available.
 * Boot arg `rd=vb0` makes IOFindBSDRoot() call vioblk_probe() and root on the result.
 */
#include <sys/param.h>
#include <sys/kernel.h>
#include <sys/buf.h>
#include <sys/conf.h>
#include <sys/disk.h>
#include <sys/errno.h>
#include <sys/fcntl.h>
#include <libkern/libkern.h>
#include <kern/debug.h>
#include <kern/locks.h>
#include <kern/clock.h>
extern addr64_t kvtophys(vm_offset_t va); /* osfmk/i386/pmap.h, not exported to bsd */
#include <miscfs/devfs/devfs.h>

dev_t vioblk_probe(void);

static inline void outl_(uint16_t p, uint32_t v) { __asm__ volatile ("outl %0,%1" : : "a"(v), "Nd"(p)); }
static inline uint32_t inl_(uint16_t p) { uint32_t v; __asm__ volatile ("inl %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline void outw_(uint16_t p, uint16_t v) { __asm__ volatile ("outw %0,%1" : : "a"(v), "Nd"(p)); }
static inline uint16_t inw_(uint16_t p) { uint16_t v; __asm__ volatile ("inw %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline void outb_(uint16_t p, uint8_t v) { __asm__ volatile ("outb %0,%1" : : "a"(v), "Nd"(p)); }
static inline uint8_t inb_(uint16_t p) { uint8_t v; __asm__ volatile ("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }

#define VB_QMAX   256
#define VB_BOUNCE 65536
#define VRING_NEXT  1
#define VRING_WRITE 2

struct vdesc { uint64_t addr; uint32_t len; uint16_t flags, next; };

static struct vb_mem {
	uint8_t  ring[12288];  /* desc 4096 | avail (pad to 4096) | used at 8192; enough for queue size 256 */
	struct { uint32_t type, reserved; uint64_t sector; } hdr;
	volatile uint8_t status;
	uint8_t  bounce[VB_BOUNCE] __attribute__((aligned(4096)));
} vb_mem __attribute__((aligned(4096)));

LCK_GRP_DECLARE(vb_grp, "vioblk")
LCK_MTX_DECLARE(vb_mtx, &vb_grp);

static uint16_t vb_base, vb_qsize, vb_last_used;
static uint64_t vb_sectors512;
static uint32_t vb_secsize = 512;
static int vb_ready, vb_major = -1;
static struct vdesc *vb_desc;
static volatile uint16_t *vb_avail;  /* flags, idx, ring[] */
static volatile uint16_t *vb_used;   /* flags, idx, then {u32 id,u32 len}[] */

static uint32_t
pci_rd(int bus, int dev, int fn, int reg)
{
	outl_(0xCF8, 0x80000000u | (bus << 16) | (dev << 11) | (fn << 8) | (reg & 0xfc));
	return inl_(0xCFC);
}

static void
pci_wr(int bus, int dev, int fn, int reg, uint32_t v)
{
	outl_(0xCF8, 0x80000000u | (bus << 16) | (dev << 11) | (fn << 8) | (reg & 0xfc));
	outl_(0xCFC, v);
}

/* One request of len <= VB_BOUNCE bytes on the bounce buffer. Caller holds vb_mtx. */
static int
vb_submit(int write, uint64_t sector, uint32_t len)
{
	vb_mem.hdr.type = write ? 1 : 0;
	vb_mem.hdr.reserved = 0;
	vb_mem.hdr.sector = sector;
	vb_mem.status = 0xff;
	vb_desc[0] = (struct vdesc){ kvtophys((vm_offset_t)&vb_mem.hdr), 16, VRING_NEXT, 1 };
	vb_desc[1] = (struct vdesc){ kvtophys((vm_offset_t)vb_mem.bounce), len, (uint16_t)(VRING_NEXT | (write ? 0 : VRING_WRITE)), 2 };
	vb_desc[2] = (struct vdesc){ kvtophys((vm_offset_t)&vb_mem.status), 1, VRING_WRITE, 0 };
	uint16_t idx = vb_avail[1];
	vb_avail[2 + (idx % vb_qsize)] = 0;
	__asm__ volatile ("mfence" ::: "memory");
	vb_avail[1] = idx + 1;
	__asm__ volatile ("mfence" ::: "memory");
	outw_(vb_base + 16, 0);
	for (int i = 0; i < 100000; i++) { /* ~10 s */
		if (vb_used[1] != vb_last_used) {
			vb_last_used++;
			(void)inb_(vb_base + 19); /* ack ISR */
			__asm__ volatile ("mfence" ::: "memory");
			return vb_mem.status == 0 ? 0 : EIO;
		}
		delay(100);
	}
	return EIO;
}

static void
vbstrategy(struct buf *bp)
{
	caddr_t va;
	uint64_t off = (uint64_t)buf_blkno(bp) * vb_secsize, size = vb_sectors512 * 512;
	uint32_t count = buf_count(bp), done = 0;
	int err = 0, rd = (buf_flags(bp) & B_READ) != 0;

	buf_setresid(bp, count);
	if (off >= size) {
		if (off != size) {
			buf_seterror(bp, EINVAL);
		}
		buf_biodone(bp);
		return;
	}
	if (off + count > size) {
		count = (uint32_t)(size - off);
		buf_setcount(bp, count);
	}
	if (buf_map(bp, &va)) {
		buf_seterror(bp, EIO);
		buf_biodone(bp);
		return;
	}
	lck_mtx_lock(&vb_mtx);
	while (done < count && !err) {
		uint32_t n = MIN(count - done, VB_BOUNCE);
		n &= ~511u; /* device works in 512 B sectors; callers use multiples of that */
		if (n == 0) {
			err = EINVAL;
			break;
		}
		if (!rd) {
			bcopy(va + done, vb_mem.bounce, n);
		}
		err = vb_submit(!rd, (off + done) / 512, n);
		if (!err && rd) {
			bcopy(vb_mem.bounce, va + done, n);
		}
		done += n;
	}
	lck_mtx_unlock(&vb_mtx);
	buf_unmap(bp);
	if (err) {
		buf_seterror(bp, err);
	} else {
		buf_setresid(bp, 0);
	}
	buf_biodone(bp);
}

static int
vbopen(dev_t dev, int flags, int devtype, struct proc *p)
{
	(void)flags; (void)devtype; (void)p;
	return (vb_ready && minor(dev) == 0) ? 0 : ENXIO;
}

static int
vbclose(dev_t dev, int flags, int devtype, struct proc *p)
{
	(void)dev; (void)flags; (void)devtype; (void)p;
	return 0;
}

static int
vbioctl(dev_t dev, u_long cmd, caddr_t data, int flag, struct proc *p)
{
	uint32_t *f = (uint32_t *)data;
	uint64_t *o = (uint64_t *)data;
	(void)dev; (void)flag; (void)p;
	switch (cmd) {
	case DKIOCGETBLOCKSIZE: *f = vb_secsize; break;
	case DKIOCSETBLOCKSIZE:
		if (*f < DEV_BSIZE || (*f & 511)) {
			return EINVAL;
		}
		vb_secsize = *f;
		break;
	case DKIOCGETBLOCKCOUNT: *o = vb_sectors512 * 512 / vb_secsize; break;
	case DKIOCISWRITABLE: *f = 1; break;
	case DKIOCGETMAXBLOCKCOUNTREAD:
	case DKIOCGETMAXBLOCKCOUNTWRITE: *o = VB_BOUNCE / 512; break;
	case DKIOCGETMAXSEGMENTCOUNTREAD:
	case DKIOCGETMAXSEGMENTCOUNTWRITE: *o = 1; break;
	default: return ENOTTY;
	}
	return 0;
}

static int
vbsize(dev_t dev)
{
	return minor(dev) == 0 ? (int)vb_secsize : -1;
}

static const struct bdevsw vbbdevsw = {
	.d_open     = vbopen,
	.d_close    = vbclose,
	.d_strategy = vbstrategy,
	.d_ioctl    = vbioctl,
	.d_dump     = eno_dump,
	.d_psize    = vbsize,
	.d_type     = D_DISK,
};

/* Find, initialise and register the first virtio-blk device; returns its dev_t or -1. */
dev_t
vioblk_probe(void)
{
	int bus = 0, dev, fn;
	if (vb_ready) {
		return makedev(vb_major, 0);
	}
	for (dev = 0; dev < 32; dev++) {
		for (fn = 0; fn < 8; fn++) {
			uint32_t id = pci_rd(bus, dev, fn, 0), sub = pci_rd(bus, dev, fn, 0x2c);
			if ((id & 0xffff) != 0x1af4 || (id >> 16) != 0x1001 || (sub >> 16) != 2) { /* legacy virtio-blk, subsystem id 2 */
				continue;
			}
			uint32_t bar = pci_rd(bus, dev, fn, 0x10);
			if (!(bar & 1)) {
				continue;
			}
			vb_base = bar & 0xfffc;
			pci_wr(bus, dev, fn, 4, pci_rd(bus, dev, fn, 4) | 5); /* I/O space + bus master */
			goto found;
		}
	}
	printf("vioblk: no legacy virtio-blk device on PCI bus 0\n");
	return -1;
found:
	outb_(vb_base + 18, 0);          /* reset */
	outb_(vb_base + 18, 1);          /* ACKNOWLEDGE */
	outb_(vb_base + 18, 1 | 2);      /* DRIVER */
	outl_(vb_base + 4, 0);           /* accept no optional features */
	outw_(vb_base + 14, 0);          /* queue 0 */
	vb_qsize = inw_(vb_base + 12);
	if (vb_qsize == 0 || vb_qsize > VB_QMAX || (vb_qsize & (vb_qsize - 1))) {
		printf("vioblk: unusable queue size %d\n", vb_qsize);
		return -1;
	}
	if (kvtophys((vm_offset_t)&vb_mem) % 4096 || kvtophys((vm_offset_t)&vb_mem + sizeof(vb_mem) - 1) - kvtophys((vm_offset_t)&vb_mem) != sizeof(vb_mem) - 1) {
		printf("vioblk: driver memory is not physically contiguous\n");
		return -1;
	}
	vb_desc = (struct vdesc *)vb_mem.ring;
	vb_avail = (volatile uint16_t *)(vb_mem.ring + 16 * vb_qsize);
	vb_used = (volatile uint16_t *)(vb_mem.ring + 8192);
	if (8192 < 16u * vb_qsize + 6 + 2u * vb_qsize || 8192 + 6 + 8u * vb_qsize > sizeof(vb_mem.ring)) {
		return -1;
	}
	outl_(vb_base + 8, (uint32_t)(kvtophys((vm_offset_t)vb_mem.ring) >> 12));
	outb_(vb_base + 18, 1 | 2 | 4);  /* DRIVER_OK */
	vb_sectors512 = (uint64_t)inl_(vb_base + 20) | ((uint64_t)inl_(vb_base + 24) << 32);

	vb_major = bdevsw_add(-1, &vbbdevsw);
	if (vb_major < 0) {
		printf("vioblk: bdevsw_add failed\n");
		return -1;
	}
	devfs_make_node(makedev(vb_major, 0), DEVFS_BLOCK, UID_ROOT, GID_OPERATOR, 0600, "vb0");
	vb_ready = 1;
	printf("vioblk: PCI 0:%d.%d io %#x, %llu sectors (%llu MiB), queue %d\n", dev, fn, vb_base, vb_sectors512, vb_sectors512 / 2048, vb_qsize);
	return makedev(vb_major, 0);
}
