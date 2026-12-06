/* Minimal static x86_64 Mach-O "launchd" for the xnulinux bring-up: proves the kernel->userspace transition. No libc, no dyld. */
static long sc3(long n, long a, long b, long c) {
	long r;
	__asm__ volatile("syscall" : "=a"(r) : "a"(0x2000000 + n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory");
	return r;
}
static long sc4(long n, long a, long b, long c, long d) {
	long r;
	register long r10 __asm__("r10") = d;
	__asm__ volatile("syscall" : "=a"(r), "+d"(c) : "a"(0x2000000 + n), "D"(a), "S"(b), "r"(r10) : "rcx", "r11", "memory");
	return r;
}
static long cfd = 1;
static void say(const char *s) { long n = 0; while (s[n]) n++; sc3(4, cfd, (long)s, n); }
void start(void) {
	long fd = sc3(5, (long)"/dev/console", 2, 0); /* open(O_RDWR); like real launchd, init starts without fds */
	if (fd >= 0) cfd = fd;
	say("\n*** xnulinux: hello from userspace (pid 1) ***\n");
	long pid = sc3(20, 0, 0, 0); /* getpid */
	say(pid == 1 ? "getpid() == 1\n" : "getpid() != 1\n");
	if (fd == 0) { sc3(41, 0, 0, 0); sc3(41, 0, 0, 0); } /* dup the console onto stdout and stderr */
	static const char *argv[] = { "/bin/echo", "*** xnulinux: /bin/echo ran through dyld ***", 0 };
	static const char *envp[] = { 0 };
	/* run it in a child: for pid 1, dyld first runs libignition (boot cryptex setup), which this disk does not provide */
	long child, is_child;
	__asm__ volatile("syscall" : "=a"(child), "=d"(is_child) : "a"(0x2000002) : "rcx", "r11", "memory"); /* fork: rdx = 1 in the child */
	if (is_child) {
		sc3(59, (long)argv[0], (long)argv, (long)envp);
		say("execve(/bin/echo) failed\n");
		sc3(1, 127, 0, 0);
	}
	int status = -1;
	sc4(7, child, (long)&status, 0, 0); /* wait4 */
	say(status == 0 ? "child exited 0\n" : "child failed\n");
	sc3(1, fd >= 0 ? 42 : 43, 0, 0);
	for (;;) { }
}
