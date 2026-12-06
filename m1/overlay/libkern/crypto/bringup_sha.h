/* BRING-UP ONLY (xnulinux): minimal SHA-1/256/384/512 cores, host-testable (no kernel deps). */
#include "sha_consts.inc"
#include "md5_consts.inc"
#define BU_ROR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
#define BU_ROR64(x, n) (((x) >> (n)) | ((x) << (64 - (n))))
static inline uint32_t bu_be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static inline uint64_t bu_be64(const uint8_t *p) { return (uint64_t)bu_be32(p) << 32 | bu_be32(p + 4); }

static void
bu_sha1_compress(uint32_t *s, size_t nblocks, const void *data)
{
	const uint8_t *d = data;
	while (nblocks--) {
		uint32_t w[80], a = s[0], b = s[1], c = s[2], dd = s[3], e = s[4];
		for (int i = 0; i < 16; i++) { w[i] = bu_be32(d + 4 * i); }
		for (int i = 16; i < 80; i++) { uint32_t t = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]; w[i] = (t << 1) | (t >> 31); }
		for (int i = 0; i < 80; i++) {
			uint32_t f, k;
			if (i < 20) { f = (b & c) | (~b & dd); k = 0x5a827999; }
			else if (i < 40) { f = b ^ c ^ dd; k = 0x6ed9eba1; }
			else if (i < 60) { f = (b & c) | (b & dd) | (c & dd); k = 0x8f1bbcdc; }
			else { f = b ^ c ^ dd; k = 0xca62c1d6; }
			uint32_t t = ((a << 5) | (a >> 27)) + f + e + k + w[i];
			e = dd; dd = c; c = (b << 30) | (b >> 2); b = a; a = t;
		}
		s[0] += a; s[1] += b; s[2] += c; s[3] += dd; s[4] += e;
		d += 64;
	}
}

static void
bu_sha256_compress(uint32_t *s, size_t nblocks, const void *data)
{
	const uint8_t *d = data;
	while (nblocks--) {
		uint32_t w[64], v[8];
		for (int i = 0; i < 16; i++) { w[i] = bu_be32(d + 4 * i); }
		for (int i = 16; i < 64; i++) {
			uint32_t s0 = BU_ROR32(w[i - 15], 7) ^ BU_ROR32(w[i - 15], 18) ^ (w[i - 15] >> 3);
			uint32_t s1 = BU_ROR32(w[i - 2], 17) ^ BU_ROR32(w[i - 2], 19) ^ (w[i - 2] >> 10);
			w[i] = w[i - 16] + s0 + w[i - 7] + s1;
		}
		for (int i = 0; i < 8; i++) { v[i] = s[i]; }
		for (int i = 0; i < 64; i++) {
			uint32_t S1 = BU_ROR32(v[4], 6) ^ BU_ROR32(v[4], 11) ^ BU_ROR32(v[4], 25);
			uint32_t ch = (v[4] & v[5]) ^ (~v[4] & v[6]);
			uint32_t t1 = v[7] + S1 + ch + bu_K256[i] + w[i];
			uint32_t S0 = BU_ROR32(v[0], 2) ^ BU_ROR32(v[0], 13) ^ BU_ROR32(v[0], 22);
			uint32_t mj = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
			uint32_t t2 = S0 + mj;
			v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + t1; v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = t1 + t2;
		}
		for (int i = 0; i < 8; i++) { s[i] += v[i]; }
		d += 64;
	}
}

static void
bu_sha512_compress(uint64_t *s, size_t nblocks, const void *data)
{
	const uint8_t *d = data;
	while (nblocks--) {
		uint64_t w[80], v[8];
		for (int i = 0; i < 16; i++) { w[i] = bu_be64(d + 8 * i); }
		for (int i = 16; i < 80; i++) {
			uint64_t s0 = BU_ROR64(w[i - 15], 1) ^ BU_ROR64(w[i - 15], 8) ^ (w[i - 15] >> 7);
			uint64_t s1 = BU_ROR64(w[i - 2], 19) ^ BU_ROR64(w[i - 2], 61) ^ (w[i - 2] >> 6);
			w[i] = w[i - 16] + s0 + w[i - 7] + s1;
		}
		for (int i = 0; i < 8; i++) { v[i] = s[i]; }
		for (int i = 0; i < 80; i++) {
			uint64_t S1 = BU_ROR64(v[4], 14) ^ BU_ROR64(v[4], 18) ^ BU_ROR64(v[4], 41);
			uint64_t ch = (v[4] & v[5]) ^ (~v[4] & v[6]);
			uint64_t t1 = v[7] + S1 + ch + bu_K512[i] + w[i];
			uint64_t S0 = BU_ROR64(v[0], 28) ^ BU_ROR64(v[0], 34) ^ BU_ROR64(v[0], 39);
			uint64_t mj = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
			uint64_t t2 = S0 + mj;
			v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + t1; v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = t1 + t2;
		}
		for (int i = 0; i < 8; i++) { s[i] += v[i]; }
		d += 128;
	}
}


static void
bu_md5_compress(uint32_t *s, size_t nblocks, const void *data)
{
	static const uint8_t sh[64] = { 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
		                        4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21 };
	const uint8_t *d = data;
	while (nblocks--) {
		uint32_t m[16], a = s[0], b = s[1], c = s[2], dd = s[3];
		for (int i = 0; i < 16; i++) { m[i] = (uint32_t)d[4 * i] | (uint32_t)d[4 * i + 1] << 8 | (uint32_t)d[4 * i + 2] << 16 | (uint32_t)d[4 * i + 3] << 24; }
		for (int i = 0; i < 64; i++) {
			uint32_t f; int g;
			if (i < 16) { f = (b & c) | (~b & dd); g = i; }
			else if (i < 32) { f = (dd & b) | (~dd & c); g = (5 * i + 1) & 15; }
			else if (i < 48) { f = b ^ c ^ dd; g = (3 * i + 5) & 15; }
			else { f = c ^ (b | ~dd); g = (7 * i) & 15; }
			f = f + a + bu_K5[i] + m[g];
			a = dd; dd = c; c = b; b = b + ((f << sh[i]) | (f >> (32 - sh[i])));
		}
		s[0] += a; s[1] += b; s[2] += c; s[3] += dd;
		d += 64;
	}
}
static const uint32_t bu_H5[4] = { 0x67452301U, 0xefcdab89U, 0x98badcfeU, 0x10325476U };

static const uint32_t bu_H1[5] = { 0x67452301U, 0xefcdab89U, 0x98badcfeU, 0x10325476U, 0xc3d2e1f0U };

/*
 * Generic Merkle-Damgard streaming on the corecrypto context layout:
 *   [u64 nbits][state: state_size][buffer: block_size][u32 num]
 */
struct bu_md { size_t out, state, block; void (*compress)(void *st, size_t n, const void *d); const void *iv; int le; };

static void
bu_md_init(const struct bu_md *m, uint8_t *ctx)
{
	uint8_t *st = ctx + 8;
	for (size_t i = 0; i < m->state; i++) { st[i] = ((const uint8_t *)m->iv)[i]; }
	*(uint64_t *)ctx = 0;
	*(uint32_t *)(ctx + 8 + m->state + m->block) = 0;
}

static void
bu_md_update(const struct bu_md *m, uint8_t *ctx, size_t len, const uint8_t *data)
{
	uint8_t *st = ctx + 8, *buf = ctx + 8 + m->state;
	uint32_t *num = (uint32_t *)(buf + m->block);
	*(uint64_t *)ctx += (uint64_t)len * 8;
	while (len) {
		if (*num == 0 && len >= m->block) {
			size_t nb = len / m->block;
			m->compress(st, nb, data);
			data += nb * m->block; len -= nb * m->block;
			continue;
		}
		size_t n = m->block - *num;
		if (n > len) { n = len; }
		for (size_t i = 0; i < n; i++) { buf[*num + i] = data[i]; }
		*num += (uint32_t)n; data += n; len -= n;
		if (*num == m->block) { m->compress(st, 1, buf); *num = 0; }
	}
}

static void
bu_md_final(const struct bu_md *m, uint8_t *ctx, uint8_t *out)
{
	uint8_t *st = ctx + 8, *buf = ctx + 8 + m->state;
	uint32_t *num = (uint32_t *)(buf + m->block);
	uint64_t nbits = *(uint64_t *)ctx;
	size_t lenb = m->block == 128 ? 16 : 8, wsz = m->block == 128 ? 8 : 4;
	buf[(*num)++] = 0x80;
	if (*num > m->block - lenb) {
		while (*num < m->block) { buf[(*num)++] = 0; }
		m->compress(st, 1, buf); *num = 0;
	}
	while (*num < m->block - 8) { buf[(*num)++] = 0; }
	for (int i = 0; i < 8; i++) { buf[m->le ? m->block - 8 + i : m->block - 1 - i] = (uint8_t)(nbits >> (8 * i)); }
	m->compress(st, 1, buf);
	for (size_t i = 0; i < m->out; i++) {
		size_t w = i / wsz, b = i % wsz;
		uint64_t word = wsz == 8 ? ((uint64_t *)st)[w] : ((uint32_t *)st)[w];
		out[i] = (uint8_t)(word >> (8 * (m->le ? b : wsz - 1 - b)));
	}
}
