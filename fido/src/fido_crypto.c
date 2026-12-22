/* SPDX-License-Identifier: MIT */
/*
 * Strong definitions of canokey-crypto's primitives, from what Zephyr already
 * links for Bluetooth: P-256 through PSA (p256-m driver), SHA-256 and AES through
 * mbedTLS, randomness from the nRF hardware RNG. Ed25519 comes from Monocypher,
 * since nothing in Zephyr provides EdDSA. canokey-crypto's own sha.c, aes.c and
 * rand.c are not compiled, so a missing primitive is a link error.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/random/random.h>

#include <mbedtls/aes.h>
#include <mbedtls/sha256.h>
#include <psa/crypto.h>

#include <monocypher-ed25519.h>
#include <monocypher.h>

#include <aes.h>
#include <ecc.h>
#include <memzero.h>
#include <rand.h>
#include <sha.h>

#define P256_SCALAR_SIZE 32
#define P256_POINT_SIZE (1 + 2 * P256_SCALAR_SIZE) /* 0x04 || X || Y */

/* ---- Randomness ---- */

void random_buffer(uint8_t *buf, size_t len) {
    /* Never make a key or nonce from bad randomness. */
    if (sys_csrand_get(buf, len) != 0) {
        k_panic();
    }
}

uint32_t random32(void) {
    uint32_t r;
    random_buffer((uint8_t *)&r, sizeof(r));
    return r;
}

/* ---- SHA-256 (canokey keeps one streaming context; FIDO thread only) ---- */

static mbedtls_sha256_context sha256_ctx;

void sha256_init(void) {
    mbedtls_sha256_init(&sha256_ctx);
    mbedtls_sha256_starts(&sha256_ctx, 0);
}

void sha256_update(const uint8_t *data, uint16_t len) {
    mbedtls_sha256_update(&sha256_ctx, data, len);
}

void sha256_final(uint8_t digest[SHA256_DIGEST_LENGTH]) {
    mbedtls_sha256_finish(&sha256_ctx, digest);
    mbedtls_sha256_free(&sha256_ctx);
}

void sha256_raw(const uint8_t *data, size_t len, uint8_t digest[SHA256_DIGEST_LENGTH]) {
    sha256_init();
    mbedtls_sha256_update(&sha256_ctx, data, len);
    sha256_final(digest);
}

/* ---- AES, one block (canokey's aes.c with its mbedTLS backend) ---- */

static int aes(const uint8_t *in, uint8_t *out, const uint8_t *key, unsigned int keybits,
               int mode) {
    mbedtls_aes_context ctx;
    int ret;

    mbedtls_aes_init(&ctx);
    if (mode == MBEDTLS_AES_ENCRYPT) {
        ret = mbedtls_aes_setkey_enc(&ctx, key, keybits);
    } else {
        ret = mbedtls_aes_setkey_dec(&ctx, key, keybits);
    }
    if (ret == 0) {
        ret = mbedtls_aes_crypt_ecb(&ctx, mode, in, out);
    }
    mbedtls_aes_free(&ctx);
    return ret == 0 ? 0 : -1;
}

int aes128_enc(const uint8_t *in, uint8_t *out, const uint8_t *key) {
    return aes(in, out, key, 128, MBEDTLS_AES_ENCRYPT);
}

int aes128_dec(const uint8_t *in, uint8_t *out, const uint8_t *key) {
    return aes(in, out, key, 128, MBEDTLS_AES_DECRYPT);
}

int aes256_enc(const uint8_t *in, uint8_t *out, const uint8_t *key) {
    return aes(in, out, key, 256, MBEDTLS_AES_ENCRYPT);
}

int aes256_dec(const uint8_t *in, uint8_t *out, const uint8_t *key) {
    return aes(in, out, key, 256, MBEDTLS_AES_DECRYPT);
}

/* ---- P-256 through PSA ---- */

/*
 * PSA's key-slot table is shared with the Bluetooth host and has no locking, so
 * every import -> operation -> destroy sequence runs with the scheduler locked.
 */
static psa_status_t import_p256(const uint8_t *pri, psa_key_usage_t usage, psa_algorithm_t alg,
                                psa_key_id_t *id) {
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;

    psa_set_key_type(&attr, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attr, 256);
    psa_set_key_usage_flags(&attr, usage);
    psa_set_key_algorithm(&attr, alg);
    psa_status_t status = psa_import_key(&attr, pri, P256_SCALAR_SIZE, id);
    psa_reset_key_attributes(&attr);
    return status;
}

int K__short_weierstrass_complete_key(key_type_t type, ecc_key_t *key) {
    uint8_t point[P256_POINT_SIZE];
    size_t point_len = 0;
    psa_key_id_t id;
    psa_status_t status;

    if (type != SECP256R1) {
        return -1;
    }

    k_sched_lock();
    /* Import rejects 0 and scalars >= n; callers then retry with a new one. */
    status = import_p256(key->pri, 0, 0, &id);
    if (status == PSA_SUCCESS) {
        status = psa_export_public_key(id, point, sizeof(point), &point_len);
        psa_destroy_key(id);
    }
    k_sched_unlock();

    if (status != PSA_SUCCESS || point_len != P256_POINT_SIZE) {
        return -1;
    }
    memcpy(key->pub, &point[1], 2 * P256_SCALAR_SIZE);
    return 0;
}

int K__short_weierstrass_generate(key_type_t type, ecc_key_t *key) {
    if (type != SECP256R1) {
        return -1;
    }
    do {
        random_buffer(key->pri, P256_SCALAR_SIZE);
    } while (K__short_weierstrass_complete_key(type, key) != 0);
    return 0;
}

int K__short_weierstrass_sign(key_type_t type, const ecc_key_t *key, const uint8_t *data_or_digest,
                              size_t len, uint8_t *sig) {
    size_t sig_len = 0;
    psa_key_id_t id;
    psa_status_t status;

    ARG_UNUSED(len);
    if (type != SECP256R1) {
        return -1;
    }

    k_sched_lock();
    status = import_p256(key->pri, PSA_KEY_USAGE_SIGN_HASH, PSA_ALG_ECDSA(PSA_ALG_SHA_256), &id);
    if (status == PSA_SUCCESS) {
        /* Raw r || s, 64 bytes, of the 32-byte digest. */
        status = psa_sign_hash(id, PSA_ALG_ECDSA(PSA_ALG_SHA_256), data_or_digest,
                               SHA256_DIGEST_LENGTH, sig, 2 * P256_SCALAR_SIZE, &sig_len);
        psa_destroy_key(id);
    }
    k_sched_unlock();

    return status == PSA_SUCCESS && sig_len == 2 * P256_SCALAR_SIZE ? 0 : -1;
}

int K__short_weierstrass_ecdh(key_type_t type, const uint8_t *priv_key,
                              const uint8_t *receiver_pub_key, uint8_t *out) {
    uint8_t peer[P256_POINT_SIZE];
    size_t out_len = 0;
    psa_key_id_t id;
    psa_status_t status;

    if (type != SECP256R1) {
        return -1;
    }
    peer[0] = 0x04;
    memcpy(&peer[1], receiver_pub_key, 2 * P256_SCALAR_SIZE);

    k_sched_lock();
    status = import_p256(priv_key, PSA_KEY_USAGE_DERIVE, PSA_ALG_ECDH, &id);
    if (status == PSA_SUCCESS) {
        /* The shared X coordinate; callers use only that half of `out`. */
        status = psa_raw_key_agreement(PSA_ALG_ECDH, id, peer, sizeof(peer), out,
                                       P256_SCALAR_SIZE, &out_len);
        psa_destroy_key(id);
    }
    k_sched_unlock();

    memset(&out[P256_SCALAR_SIZE], 0, P256_SCALAR_SIZE);
    return status == PSA_SUCCESS && out_len == P256_SCALAR_SIZE ? 0 : -1;
}

/* ---- Ed25519 through Monocypher (secret key = seed || public key) ---- */

void K__ed25519_publickey(const K__ed25519_secret_key sk, K__ed25519_public_key pk) {
    uint8_t seed[32];
    uint8_t secret64[64];

    memcpy(seed, sk, sizeof(seed));
    crypto_ed25519_key_pair(secret64, pk, seed); /* wipes seed */
    crypto_wipe(secret64, sizeof(secret64));
}

void K__ed25519_sign(const unsigned char *m, size_t mlen, const K__ed25519_secret_key sk,
                     const K__ed25519_public_key pk, K__ed25519_signature rs) {
    uint8_t secret64[64];

    memcpy(secret64, sk, 32);
    memcpy(&secret64[32], pk, 32);
    crypto_ed25519_sign(rs, secret64, m, mlen);
    crypto_wipe(secret64, sizeof(secret64));
}
