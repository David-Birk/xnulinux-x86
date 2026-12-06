/*
 * Copyright (c) 2016 Apple Computer, Inc. All rights reserved.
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

#include <libkern/crypto/crypto_internal.h>
#include <corecrypto/ccrng.h>
#include <libkern/crypto/rand.h>

/* BRING-UP ONLY (xnulinux): weak xorshift fallback while no corecrypto kext registered g_crypto_funcs. */
static uint64_t bringup_state = 0x9e3779b97f4a7c15ULL;
static uint64_t
bringup_next(uint64_t *st)
{
	uint64_t x = *st ? *st : 0x9e3779b97f4a7c15ULL;
	x ^= x << 13; x ^= x >> 7; x ^= x << 17;
	return *st = x;
}
static void
bringup_fill(uint64_t *st, void *out, size_t n)
{
	uint8_t *o = out;
	while (n) {
		uint64_t r = bringup_next(st);
		for (size_t i = 0; i < 8 && n; i++, n--) {
			*o++ = (uint8_t)(r >> (8 * i));
		}
	}
}

int
cc_rand_generate(void *out, size_t outlen)
{
	struct ccrng_state *rng_state = NULL;
	int error = -1;

	if (!g_crypto_funcs) {
		bringup_fill(&bringup_state, out, outlen);
		return 0;
	}

	if (g_crypto_funcs) {
		rng_state = g_crypto_funcs->ccrng_fn(&error);
		if (rng_state != NULL) {
			error = ccrng_generate(rng_state, outlen, out);
		}
	}

	return error;
}

int
random_buf(void *buf, size_t buflen)
{
	return cc_rand_generate(buf, buflen);
}

void
crypto_random_generate(
	crypto_random_ctx_t ctx,
	void *random,
	size_t random_size)
{
	if (!g_crypto_funcs) {
		bringup_fill((uint64_t *)ctx, random, random_size);
		return;
	}
	g_crypto_funcs->random_generate_fn(ctx, random, random_size);
}

void
crypto_random_uniform(
	crypto_random_ctx_t ctx,
	uint64_t bound,
	uint64_t *random)
{
	if (!g_crypto_funcs) {
		*random = bound ? bringup_next((uint64_t *)ctx) % bound : 0;
		return;
	}
	g_crypto_funcs->random_uniform_fn(ctx, bound, random);
}

size_t
crypto_random_kmem_ctx_size(void)
{
	if (!g_crypto_funcs) {
		return sizeof(uint64_t);
	}
	return g_crypto_funcs->random_kmem_ctx_size_fn();
}

void
crypto_random_kmem_init(
	crypto_random_ctx_t ctx)
{
	if (!g_crypto_funcs) {
		*(uint64_t *)ctx = bringup_next(&bringup_state);
		return;
	}
	g_crypto_funcs->random_kmem_init_fn(ctx);
}
