/*
 * Copyright (c) 2015 Apple Inc. All rights reserved.
 *
 * @APPLE_OSREFERENCE_LICENSE_HEADER_START@
 *
 * This file contains Original Code and/or Modifications of Original Code
 * as defined in and that are subject to the Apple Public Source License
 * Version 2.0 (the 'License'). You may not use this file except in
 * compliance with the License. The rights granted to you under the License
 * may not be used to create, or enable the creation or redistribution of,
 * unlawful or unlicensed copies of an Apple operating system, or to
 * circumvent, violate, or enable the circumvention or violation of, any
 * terms of an Apple operating system software license agreement.
 *
 * Please obtain a copy of the License at
 * http://www.opensource.apple.com/apsl/ and read it before using this file.
 *
 * The Original Code and all software distributed under the License are
 * distributed on an 'AS IS' basis, WITHOUT WARRANTY OF ANY KIND, EITHER
 * EXPRESS OR IMPLIED, AND APPLE HEREBY DISCLAIMS ALL SUCH WARRANTIES,
 * INCLUDING WITHOUT LIMITATION, ANY WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE, QUIET ENJOYMENT OR NON-INFRINGEMENT.
 * Please see the License for the specific language governing rights and
 * limitations under the License.
 *
 * @APPLE_OSREFERENCE_LICENSE_HEADER_END@
 */

#ifndef _hfs_config_
#define _hfs_config_

#define TARGET_OS_IPHONE 0
#define TARGET_OS_SIMULATOR 0

#define HFS_COMPRESSION 1
#define FIFO 1

// #define HFS_LEAK_DEBUG 1

#if (TARGET_OS_IPHONE && !TARGET_OS_SIMULATOR) // iOS (real hardware)

#define QUOTA 0
#define CONFIG_PROTECT 1
#define CONFIG_SECLUDED_RENAME 1


#else // OS X

#define QUOTA 1
#define NAMEDSTREAMS 1
#define CONFIG_HFS_DIRLINK 1
#define CONFIG_SEARCHFS 1

#endif

/* xnulinux bring-up: building inside the kernel, undo kernel-config defaults the kext never saw */
#undef CONFIG_PROTECT
#define CONFIG_PROTECT 0
#define OSKextGetCurrentLoadTag() 0
int hfs_bringup_sysctlbyname(const char *name, void *oldp, unsigned long *oldlenp, void *newp, unsigned long newlen);
#define sysctlbyname hfs_bringup_sysctlbyname

/* the kext saw these via KPI headers + private macros; in-kernel we pull the internal definitions directly */
#include <sys/param.h>
#include <sys/proc_internal.h>
#include <sys/vnode_internal.h>
#include <sys/kauth.h>
#include <sys/ubc_internal.h>
#include <vm/vm_kern_xnu.h>
#define ubc_create_upl(vp, off, sz, upl, pl, fl) ubc_create_upl_kernel(vp, off, sz, upl, pl, fl, VM_KERN_MEMORY_FILE)
#define proc_ucred(p) proc_ucred_unsafe(p) /* kernproc's credential never changes (as the hfs comments say) */

#endif /* defined(_hfs_config_) */
