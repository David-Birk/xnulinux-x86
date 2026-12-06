/* BRING-UP ONLY (xnulinux): register the open-source HFS+ (apple-oss-distributions/hfs core/) with the VFS without IOKit glue. */
#include "kext-config.h"
#include <sys/param.h>
#include <sys/mount.h>
#include <sys/vnode.h>
#include <sys/vnode_if.h>
#include <sys/systm.h>
#include "hfs.h"
#include "hfs_iokit.h"

extern struct vnodeopv_desc hfs_vnodeop_opv_desc;
extern struct vnodeopv_desc hfs_specop_opv_desc;
extern struct vnodeopv_desc hfs_fifoop_opv_desc;
extern struct vfsops hfs_vfsops;

void
bringup_hfs_register(void)
{
	static vfstable_t handle;
	static int done;
	if (done) {
		return;
	}
	done = 1;
	struct vnodeopv_desc *op_descs[] = { &hfs_vnodeop_opv_desc, &hfs_specop_opv_desc, &hfs_fifoop_opv_desc };
	struct vfs_fsentry vfe = {
		.vfe_vfsops = &hfs_vfsops,
		.vfe_vopcnt = sizeof(op_descs) / sizeof(op_descs[0]),
		.vfe_opvdescs = op_descs,
		.vfe_fsname = "hfs",
		.vfe_flags = (VFS_TBLNOTYPENUM | VFS_TBLLOCALVOL | VFS_TBLREADDIR_EXTENDED | VFS_TBL64BITREADY | VFS_TBLVNOP_PAGEOUTV2 |
		    VFS_TBLVNOP_PAGEINV2 | VFS_TBLTHREADSAFE | VFS_TBLCANMOUNTROOT | VFS_TBLNATIVEXATTR)
	};
	int ret = vfs_fsadd(&vfe, &handle);
	if (ret) {
		printf("hfs: vfs_fsadd failed: %d\n", ret);
		return;
	}
	hfs_init_zones();
	/* hfs_sysctl_register() skipped: dynamic registration of permanent OIDs panics when built into the kernel */
	printf("hfs: registered (bring-up)\n");
}

/* Stubs for the IOKit glue (hfs_iokit.cpp) that HFS core references. */
#include <kern/kern_types.h>
#include <sys/errno.h>
int hfs_is_ejectable(const char *cdev_name) { (void)cdev_name; return 0; }
void hfs_iterate_media_with_content(const char *u, int (*f)(const char *, const char *, void *), void *a) { (void)u; (void)f; (void)a; }
kern_return_t hfs_get_platform_serial_number(char *s, uint32_t len) { if (len) { s[0] = 0; } return KERN_FAILURE; }
int hfs_unwrap_key(aks_cred_t a, const aks_wrapped_key_t w, aks_raw_key_t k) { (void)a; (void)w; (void)k; return ENOTSUP; }
int hfs_rewrap_key(aks_cred_t a, cp_key_class_t c, const aks_wrapped_key_t w, aks_wrapped_key_t o) { (void)a; (void)c; (void)w; (void)o; return ENOTSUP; }
int hfs_new_key(aks_cred_t a, cp_key_class_t c, aks_raw_key_t k, aks_wrapped_key_t w) { (void)a; (void)c; (void)k; (void)w; return ENOTSUP; }
int hfs_backup_key(aks_cred_t a, const aks_wrapped_key_t w, aks_wrapped_key_t o) { (void)a; (void)w; (void)o; return ENOTSUP; }

extern uint64_t max_mem;
int
hfs_bringup_sysctlbyname(const char *name, void *oldp, unsigned long *oldlenp, void *newp, unsigned long newlen)
{
	(void)newp; (void)newlen;
	if (oldp && oldlenp && *oldlenp >= sizeof(uint64_t) && name && !strcmp(name, "hw.memsize")) {
		*(uint64_t *)oldp = max_mem;
		*oldlenp = sizeof(uint64_t);
		return 0;
	}
	return ENOENT;
}

#undef panic_on_assert
_Bool panic_on_assert = 0; /* defined in hfs_iokit.cpp upstream */
