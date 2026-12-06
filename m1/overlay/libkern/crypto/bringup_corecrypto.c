/*
 * BRING-UP ONLY (xnulinux): minimal stand-in for the closed com.apple.kec.corecrypto kext so the
 * kernel can boot without it. Provides SHA-1/256/384/512, random and ccrng. NOT secure; no AES/HMAC/RSA yet.
 */
#include <stdint.h>
#include <stddef.h>
#include <libkern/libkern.h>
#include <kern/startup.h>
#include <kern/debug.h>
#include <corecrypto/ccdigest.h>
#include <corecrypto/ccrng.h>
#include <libkern/crypto/register_crypto.h>
#include <libkern/crypto/rand.h>
#include "bringup_sha.h"
#include <corecrypto/ccmode.h>
#include <corecrypto/ccmode_impl.h>
#include "bringup_aes.h"

static void bu_c1(ccdigest_state_t s, size_t n, const void *d) { bu_sha1_compress((uint32_t *)s, n, d); }
static void bu_c256(ccdigest_state_t s, size_t n, const void *d) { bu_sha256_compress((uint32_t *)s, n, d); }
static void bu_c5(ccdigest_state_t s, size_t n, const void *d) { bu_md5_compress((uint32_t *)s, n, d); }
static void bu_c512(ccdigest_state_t s, size_t n, const void *d) { bu_sha512_compress((uint64_t *)s, n, d); }
static void bu_final(const struct ccdigest_info *di, ccdigest_ctx_t ctx, unsigned char *out);

#define BU_DI(o, s, b, c, iv) { .output_size = (o), .state_size = (s), .block_size = (b), .oid_size = 0, .oid = NULL, \
	                        .initial_state = (iv), .compress = (c), .final = bu_final }
static const struct ccdigest_info bu_di[5] = {
	BU_DI(20, 20, 64, bu_c1, bu_H1),
	BU_DI(32, 32, 64, bu_c256, bu_H256),
	BU_DI(48, 64, 128, bu_c512, bu_H384),
	BU_DI(64, 64, 128, bu_c512, bu_H512),
	BU_DI(16, 16, 64, bu_c5, bu_H5),
};

static struct bu_md
bu_md_of(const struct ccdigest_info *di)
{
	return (struct bu_md){ di->output_size, di->state_size, di->block_size, (void *)di->compress, di->initial_state, di->initial_state == (const void *)bu_H5 };
}

static void
bu_final(const struct ccdigest_info *di, ccdigest_ctx_t ctx, unsigned char *out)
{
	struct bu_md m = bu_md_of(di);
	bu_md_final(&m, (uint8_t *)ctx, out);
}
static void
bu_dinit(const struct ccdigest_info *di, ccdigest_ctx_t ctx)
{
	struct bu_md m = bu_md_of(di);
	bu_md_init(&m, (uint8_t *)ctx);
}
static void
bu_dupdate(const struct ccdigest_info *di, ccdigest_ctx_t ctx, unsigned long len, const void *data)
{
	struct bu_md m = bu_md_of(di);
	bu_md_update(&m, (uint8_t *)ctx, len, data);
}
static void
bu_dfinal(const struct ccdigest_info *di, ccdigest_ctx_t ctx, void *digest)
{
	bu_final(di, ctx, digest);
}
static void
bu_dall(const struct ccdigest_info *di, unsigned long len, const void *data, void *digest)
{
	uint8_t ctx[8 + 64 + 128 + 4 + 4];
	bu_dinit(di, (ccdigest_ctx_t)ctx);
	bu_dupdate(di, (ccdigest_ctx_t)ctx, len, data);
	bu_final(di, (ccdigest_ctx_t)ctx, digest);
}

/* algorithm-switched digest API (crypto_digest_*) */
static const struct ccdigest_info *
bu_alg(crypto_digest_alg_t a)
{
	switch (a) {
	case CRYPTO_DIGEST_ALG_MD5: return &bu_di[4];
	case CRYPTO_DIGEST_ALG_SHA1: return &bu_di[0];
	case CRYPTO_DIGEST_ALG_SHA256: return &bu_di[1];
	case CRYPTO_DIGEST_ALG_SHA384: return &bu_di[2];
	case CRYPTO_DIGEST_ALG_SHA512: return &bu_di[3];
	default: panic("bringup corecrypto: unsupported digest alg %u", a);
	}
}
static size_t bu_ctx_size(crypto_digest_alg_t a) { return ccdigest_di_size(bu_alg(a)); }
static void bu_i(crypto_digest_alg_t a, void *c, size_t cs) { (void)cs; bu_dinit(bu_alg(a), c); }
static void bu_u(crypto_digest_alg_t a, void *c, size_t cs, const void *d, size_t n) { (void)cs; bu_dupdate(bu_alg(a), c, n, d); }
static void
bu_f(crypto_digest_alg_t a, void *c, size_t cs, void *out, size_t outsz)
{
	uint8_t t[64];
	const struct ccdigest_info *di = bu_alg(a);
	(void)cs;
	bu_final(di, c, t);
	for (size_t i = 0; i < outsz && i < di->output_size; i++) { ((uint8_t *)out)[i] = t[i]; }
}
static void
bu_d(crypto_digest_alg_t a, const void *d, size_t n, void *out, size_t outsz)
{
	uint8_t t[64];
	const struct ccdigest_info *di = bu_alg(a);
	bu_dall(di, n, d, t);
	for (size_t i = 0; i < outsz && i < di->output_size; i++) { ((uint8_t *)out)[i] = t[i]; }
}

/* weak xorshift RNG (state is one u64) */
static uint64_t bu_rng_state = 0x243f6a8885a308d3ULL;
static uint64_t
bu_next(uint64_t *st)
{
	uint64_t x = *st ? *st : 0x9e3779b97f4a7c15ULL;
	x ^= x << 13; x ^= x >> 7; x ^= x << 17;
	return *st = x;
}
static void
bu_gen(crypto_random_ctx_t ctx, void *out, size_t n)
{
	uint64_t *st = ctx ? ctx : &bu_rng_state;
	uint8_t *o = out;
	while (n) {
		uint64_t r = bu_next(st);
		for (int i = 0; i < 8 && n; i++, n--) { *o++ = (uint8_t)(r >> (8 * i)); }
	}
}
static void bu_uni(crypto_random_ctx_t ctx, uint64_t bound, uint64_t *r) { *r = bound ? bu_next(ctx) % bound : 0; }
static size_t bu_kctx(void) { return sizeof(uint64_t); }
static void bu_kinit(crypto_random_ctx_t ctx) { *(uint64_t *)ctx = bu_next(&bu_rng_state) ^ 0xa5a5a5a5a5a5a5a5ULL; }
static int bu_ccrng_gen(struct ccrng_state *r, size_t n, void *out) { (void)r; bu_gen(NULL, out, n); return 0; }
static struct ccrng_state bu_ccrng = { .generate = bu_ccrng_gen };
static struct ccrng_state *bu_ccrng_get(int *err) { *err = 0; return &bu_ccrng; }

/* AES modes (the same ctx layout serves encrypt and decrypt; the mode picks the direction) */
static int
bu_cbc_init(const struct ccmode_cbc *m, cccbc_ctx *ctx, size_t kl, const void *key) { (void)m; return bu_aes_init((struct bu_aes *)ctx, kl, key); }
static int
bu_cbc_enc(const cccbc_ctx *ctx, cccbc_iv *iv, size_t n, const void *in, void *out) { bu_aes_cbc_enc((const struct bu_aes *)ctx, (uint8_t *)iv, n, in, out); return 0; }
static int
bu_cbc_dec(const cccbc_ctx *ctx, cccbc_iv *iv, size_t n, const void *in, void *out) { bu_aes_cbc_dec((const struct bu_aes *)ctx, (uint8_t *)iv, n, in, out); return 0; }
static const struct ccmode_cbc bu_cbc_e = { .size = sizeof(struct bu_aes), .block_size = 16, .init = bu_cbc_init, .cbc = bu_cbc_enc };
static const struct ccmode_cbc bu_cbc_d = { .size = sizeof(struct bu_aes), .block_size = 16, .init = bu_cbc_init, .cbc = bu_cbc_dec };
static int
bu_ecb_init(const struct ccmode_ecb *m, ccecb_ctx *ctx, size_t kl, const void *key) { (void)m; return bu_aes_init((struct bu_aes *)ctx, kl, key); }
static int
bu_ecb_enc(const ccecb_ctx *ctx, size_t n, const void *in, void *out) { const uint8_t *i = in; uint8_t *o = out; while (n--) { bu_aes_enc_block((const struct bu_aes *)ctx, i, o); i += 16; o += 16; } return 0; }
static int
bu_ecb_dec(const ccecb_ctx *ctx, size_t n, const void *in, void *out) { const uint8_t *i = in; uint8_t *o = out; while (n--) { bu_aes_dec_block((const struct bu_aes *)ctx, i, o); i += 16; o += 16; } return 0; }
static const struct ccmode_ecb bu_ecb_e = { .size = sizeof(struct bu_aes), .block_size = 16, .init = bu_ecb_init, .ecb = bu_ecb_enc };
static const struct ccmode_ecb bu_ecb_d = { .size = sizeof(struct bu_aes), .block_size = 16, .init = bu_ecb_init, .ecb = bu_ecb_dec };

static struct crypto_functions bu_funcs = {
	.ccdigest_init_fn = bu_dinit, .ccdigest_update_fn = bu_dupdate, .ccdigest_final_fn = bu_dfinal, .ccdigest_fn = bu_dall,
	.ccmd5_di = &bu_di[4], .ccsha1_di = &bu_di[0], .ccsha256_di = &bu_di[1], .ccsha384_di = &bu_di[2], .ccsha512_di = &bu_di[3],
	.ccaes_ecb_encrypt = &bu_ecb_e, .ccaes_ecb_decrypt = &bu_ecb_d, .ccaes_cbc_encrypt = &bu_cbc_e, .ccaes_cbc_decrypt = &bu_cbc_d,
	.ccrng_fn = bu_ccrng_get,
	.random_generate_fn = bu_gen, .random_uniform_fn = bu_uni, .random_kmem_ctx_size_fn = bu_kctx, .random_kmem_init_fn = bu_kinit,
	.digest_ctx_size_fn = bu_ctx_size, .digest_init_fn = bu_i, .digest_update_fn = bu_u, .digest_final_fn = bu_f, .digest_fn = bu_d,
};

__startup_func
static void
bringup_corecrypto_register(void)
{
	register_crypto_functions(&bu_funcs);
}
STARTUP(TUNABLES, STARTUP_RANK_FIRST, bringup_corecrypto_register);
