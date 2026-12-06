/* BRING-UP ONLY (xnulinux): small byte-oriented AES (ECB/CBC, 128/192/256), table-free except a runtime-built S-box. Not constant-time. */
struct bu_aes { uint32_t nr; uint8_t rk[15 * 16]; };

static uint8_t bu_sbox[256], bu_inv[256];
static int bu_aes_ready;
static uint8_t bu_xt(uint8_t x) { return (uint8_t)((x << 1) ^ ((x >> 7) * 0x1b)); }
static uint8_t bu_mul(uint8_t a, uint8_t b) { uint8_t r = 0; while (b) { if (b & 1) { r ^= a; } a = bu_xt(a); b >>= 1; } return r; }
static void
bu_aes_tables(void)
{
	if (bu_aes_ready) { return; }
	uint8_t p = 1, q = 1;
	do { /* walk the multiplicative group with generator 3 to get inverses */
		p = p ^ (uint8_t)(p << 1) ^ ((p & 0x80) ? 0x1b : 0);
		q ^= q << 1; q ^= q << 2; q ^= q << 4; if (q & 0x80) { q ^= 0x09; }
		uint8_t x = q ^ (uint8_t)((q << 1) | (q >> 7)) ^ (uint8_t)((q << 2) | (q >> 6)) ^ (uint8_t)((q << 3) | (q >> 5)) ^ (uint8_t)((q << 4) | (q >> 4));
		bu_sbox[p] = x ^ 0x63;
	} while (p != 1);
	bu_sbox[0] = 0x63;
	for (int i = 0; i < 256; i++) { bu_inv[bu_sbox[i]] = (uint8_t)i; }
	bu_aes_ready = 1;
}

static int
bu_aes_init(struct bu_aes *c, size_t keylen, const uint8_t *key)
{
	if (keylen != 16 && keylen != 24 && keylen != 32) { return -1; }
	bu_aes_tables();
	uint32_t nk = (uint32_t)keylen / 4; c->nr = nk + 6;
	uint32_t total = 4 * (c->nr + 1);
	for (size_t i = 0; i < keylen; i++) { c->rk[i] = key[i]; }
	uint8_t rcon = 1;
	for (uint32_t i = nk; i < total; i++) {
		uint8_t t[4];
		for (int j = 0; j < 4; j++) { t[j] = c->rk[4 * (i - 1) + j]; }
		if (i % nk == 0) {
			uint8_t u = t[0]; t[0] = bu_sbox[t[1]] ^ rcon; t[1] = bu_sbox[t[2]]; t[2] = bu_sbox[t[3]]; t[3] = bu_sbox[u];
			rcon = bu_xt(rcon);
		} else if (nk > 6 && i % nk == 4) {
			for (int j = 0; j < 4; j++) { t[j] = bu_sbox[t[j]]; }
		}
		for (int j = 0; j < 4; j++) { c->rk[4 * i + j] = c->rk[4 * (i - nk) + j] ^ t[j]; }
	}
	return 0;
}

static void bu_addrk(uint8_t *s, const uint8_t *k) { for (int i = 0; i < 16; i++) { s[i] ^= k[i]; } }

static void
bu_aes_enc_block(const struct bu_aes *c, const uint8_t *in, uint8_t *out)
{
	uint8_t s[16], t[16];
	for (int i = 0; i < 16; i++) { s[i] = in[i]; }
	bu_addrk(s, c->rk);
	for (uint32_t r = 1; r <= c->nr; r++) {
		for (int i = 0; i < 16; i++) { t[i] = bu_sbox[s[i]]; }
		for (int col = 0; col < 4; col++) { for (int row = 0; row < 4; row++) { s[4 * col + row] = t[4 * ((col + row) & 3) + row]; } } /* ShiftRows */
		if (r != c->nr) {
			for (int col = 0; col < 4; col++) {
				uint8_t *p = s + 4 * col, a0 = p[0], a1 = p[1], a2 = p[2], a3 = p[3];
				p[0] = bu_xt(a0) ^ (bu_xt(a1) ^ a1) ^ a2 ^ a3;
				p[1] = a0 ^ bu_xt(a1) ^ (bu_xt(a2) ^ a2) ^ a3;
				p[2] = a0 ^ a1 ^ bu_xt(a2) ^ (bu_xt(a3) ^ a3);
				p[3] = (bu_xt(a0) ^ a0) ^ a1 ^ a2 ^ bu_xt(a3);
			}
		}
		bu_addrk(s, c->rk + 16 * r);
	}
	for (int i = 0; i < 16; i++) { out[i] = s[i]; }
}

static void
bu_aes_dec_block(const struct bu_aes *c, const uint8_t *in, uint8_t *out)
{
	uint8_t s[16], t[16];
	for (int i = 0; i < 16; i++) { s[i] = in[i]; }
	bu_addrk(s, c->rk + 16 * c->nr);
	for (uint32_t r = c->nr; r >= 1; r--) {
		for (int col = 0; col < 4; col++) { for (int row = 0; row < 4; row++) { t[4 * ((col + row) & 3) + row] = s[4 * col + row]; } } /* InvShiftRows */
		for (int i = 0; i < 16; i++) { s[i] = bu_inv[t[i]]; }
		bu_addrk(s, c->rk + 16 * (r - 1));
		if (r != 1) {
			for (int col = 0; col < 4; col++) {
				uint8_t *p = s + 4 * col, a0 = p[0], a1 = p[1], a2 = p[2], a3 = p[3];
				p[0] = bu_mul(a0, 14) ^ bu_mul(a1, 11) ^ bu_mul(a2, 13) ^ bu_mul(a3, 9);
				p[1] = bu_mul(a0, 9) ^ bu_mul(a1, 14) ^ bu_mul(a2, 11) ^ bu_mul(a3, 13);
				p[2] = bu_mul(a0, 13) ^ bu_mul(a1, 9) ^ bu_mul(a2, 14) ^ bu_mul(a3, 11);
				p[3] = bu_mul(a0, 11) ^ bu_mul(a1, 13) ^ bu_mul(a2, 9) ^ bu_mul(a3, 14);
			}
		}
	}
	for (int i = 0; i < 16; i++) { out[i] = s[i]; }
}

static void
bu_aes_cbc_enc(const struct bu_aes *c, uint8_t *iv, size_t n, const uint8_t *in, uint8_t *out)
{
	while (n--) { uint8_t b[16]; for (int i = 0; i < 16; i++) { b[i] = in[i] ^ iv[i]; } bu_aes_enc_block(c, b, out); for (int i = 0; i < 16; i++) { iv[i] = out[i]; } in += 16; out += 16; }
}
static void
bu_aes_cbc_dec(const struct bu_aes *c, uint8_t *iv, size_t n, const uint8_t *in, uint8_t *out)
{
	while (n--) { uint8_t b[16], x[16]; for (int i = 0; i < 16; i++) { x[i] = in[i]; } bu_aes_dec_block(c, x, b); for (int i = 0; i < 16; i++) { out[i] = b[i] ^ iv[i]; iv[i] = x[i]; } in += 16; out += 16; }
}
