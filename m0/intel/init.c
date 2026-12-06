// SPDX-License-Identifier: GPL-2.0-only
/* Minimal init for the M0 test guest: load /m0_world.ko with the parameters in /params, then power off. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/syscall.h>
#include <unistd.h>

int main(void)
{
	char params[256] = "";
	int fd, pf;
	ssize_t n;

	mount("proc", "/proc", "proc", 0, NULL);
	mount("sysfs", "/sys", "sysfs", 0, NULL);
	pf = open("/params", O_RDONLY);
	if (pf >= 0) {
		n = read(pf, params, sizeof(params) - 1);
		if (n > 0)
			params[n] = 0;
		params[strcspn(params, "\n")] = 0;
	}
	fd = open("/m0_world.ko", O_RDONLY);
	if (fd < 0) {
		perror("open ko");
		goto off;
	}
	printf("INIT: loading m0_world.ko %s\n", params);
	fflush(stdout);
	if (syscall(SYS_finit_module, fd, params, 0))
		perror("INIT: finit_module");
	else
		printf("INIT: module loaded ok\n");
off:
	printf("INIT: power off\n");
	fflush(stdout);
	sync();
	reboot(RB_POWER_OFF);
	return 0;
}
