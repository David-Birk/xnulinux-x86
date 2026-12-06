/* Minimal static x86_64 Mach-O "launchd" for the xnulinux bring-up: proves the kernel->userspace transition. No libc, no dyld. */
static long sc3(long n, long a, long b, long c) {
	long r;
	__asm__ volatile("syscall" : "=a"(r) : "a"(0x2000000 + n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory");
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
	sc3(1, fd >= 0 ? 42 : 43, 0, 0); /* exit(42): kernel panics with the status, proof for the serial log */
	for (;;) { }
}
