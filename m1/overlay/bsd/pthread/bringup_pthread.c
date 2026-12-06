/*
 * BRING-UP ONLY (xnulinux): stub pthread kext function table so bsd_init() can proceed without com.apple.kec.pthread.
 * Enough for a static, thread-less init; psynch/bsdthread syscalls return ENOSYS. Replace by libpthread/kern later.
 */
#include <kern/debug.h>
#include <kern/startup.h>
#include <sys/errno.h>
#include <sys/param.h>
#include <sys/proc_internal.h>
#include <sys/pthread_shims.h>

static void bu_pth_init(void) {}
static void bu_pth_hash(proc_t p) { (void)p; }
static int bu_nosys_create(struct proc *p, user_addr_t a, user_addr_t b, user_addr_t c, user_addr_t d, uint32_t f, user_addr_t *r) { (void)p; (void)a; (void)b; (void)c; (void)d; (void)f; (void)r; return ENOSYS; }
static int bu_nosys_register2(struct proc *p, user_addr_t a, user_addr_t b, uint32_t f, user_addr_t c, user_addr_t d, uint32_t e, uint32_t g, int32_t *r) { (void)p; (void)a; (void)b; (void)f; (void)c; (void)d; (void)e; (void)g; (void)r; return ENOSYS; }
static int bu_nosys_term(struct proc *p, user_addr_t a, size_t s, uint32_t k, uint32_t m, int32_t *r) { (void)p; (void)a; (void)s; (void)k; (void)m; (void)r; return ENOSYS; }
extern uint64_t thread_tid(thread_t t);
static int bu_selfid(struct proc *p, uint64_t *r) { (void)p; *r = thread_tid(current_thread()); return 0; } /* dyld needs this before TSD exists */
static void bu_find_owner(thread_t t, struct stackshot_thread_waitinfo *w) { (void)t; (void)w; }
static void *bu_get_kwq(thread_t t) { (void)t; return NULL; }

static const struct pthread_functions_s bu_pthread_functions = {
	.version = PTHREAD_FUNCTIONS_TABLE_VERSION,
	.pthread_init = bu_pth_init,
	.pth_proc_hashinit = bu_pth_hash,
	.pth_proc_hashdelete = bu_pth_hash,
	.bsdthread_create = bu_nosys_create,
	.bsdthread_register2 = bu_nosys_register2,
	.bsdthread_terminate = bu_nosys_term,
	.thread_selfid = bu_selfid,
	.pthread_find_owner = bu_find_owner,
	.pthread_get_thread_kwq = bu_get_kwq,
};

__startup_func
static void
bringup_pthread_register(void)
{
	pthread_callbacks_t cb;
	pthread_kext_register(&bu_pthread_functions, &cb);
}
STARTUP(EARLY_BOOT, STARTUP_RANK_MIDDLE, bringup_pthread_register);
