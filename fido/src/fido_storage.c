/* SPDX-License-Identifier: MIT */
/*
 * The credential store: LittleFS on fido_partition (dongle overlay), outside the
 * area settings_reset erases. On first boot it is formatted, canokey's CTAP files
 * are created, and an attestation key with a self-signed certificate is provisioned.
 * A partition that already holds a LittleFS store is never formatted: if it stops
 * mounting, FIDO2 stays off and the credentials stay on flash.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/storage/flash_map.h>

#include <lfs.h>

#include "fido_internal.h"
#include <canokey_compat.h>

LOG_MODULE_REGISTER(corne_fido_storage, CONFIG_ZMK_LOG_LEVEL);

#define FIDO_BLOCK_SIZE 4096
#define FIDO_PARTITION_ID FIXED_PARTITION_ID(fido_partition)

BUILD_ASSERT(FIXED_PARTITION_SIZE(fido_partition) % FIDO_BLOCK_SIZE == 0,
             "fido_partition must be a whole number of 4 KB flash pages");

static const struct flash_area *fa;

static int fa_read(const struct lfs_config *c, lfs_block_t block, lfs_off_t off, void *buffer,
                   lfs_size_t size) {
    return flash_area_read(fa, (off_t)block * FIDO_BLOCK_SIZE + off, buffer, size) == 0
               ? 0
               : LFS_ERR_IO;
}

static int fa_prog(const struct lfs_config *c, lfs_block_t block, lfs_off_t off,
                   const void *buffer, lfs_size_t size) {
    return flash_area_write(fa, (off_t)block * FIDO_BLOCK_SIZE + off, buffer, size) == 0
               ? 0
               : LFS_ERR_IO;
}

static int fa_erase(const struct lfs_config *c, lfs_block_t block) {
    return flash_area_erase(fa, (off_t)block * FIDO_BLOCK_SIZE, FIDO_BLOCK_SIZE) == 0
               ? 0
               : LFS_ERR_IO;
}

static int fa_sync(const struct lfs_config *c) { return 0; }

static uint32_t read_buffer[LFS_CACHE_SIZE / 4];
static uint32_t prog_buffer[LFS_CACHE_SIZE / 4];
static uint32_t lookahead_buffer[8 / 4];

static const struct lfs_config cfg = {
    .read = fa_read,
    .prog = fa_prog,
    .erase = fa_erase,
    .sync = fa_sync,
    .read_size = 16,
    .prog_size = 4,
    .block_size = FIDO_BLOCK_SIZE,
    .block_count = FIXED_PARTITION_SIZE(fido_partition) / FIDO_BLOCK_SIZE,
    .block_cycles = 500,
    /* canokey's file buffers are LFS_CACHE_SIZE bytes, which must equal cache_size. */
    .cache_size = LFS_CACHE_SIZE,
    .lookahead_size = sizeof(lookahead_buffer),
    .read_buffer = read_buffer,
    .prog_buffer = prog_buffer,
    .lookahead_buffer = lookahead_buffer,
};

/*
 * To-be-signed part of the attestation certificate: self-signed X.509 v3, serial 1,
 * ecdsa-with-SHA256, issuer = subject = C=US, O=Corne Dongle,
 * OU=Authenticator Attestation, CN=Corne Dongle FIDO2, valid 2025-01-01 to
 * 2049-12-31, a P-256 key (zero here, written at TBS_PUBKEY_OFFSET), and
 * basicConstraints CA:FALSE.
 */
static const uint8_t tbs_template[368] = {
    0x30, 0x82, 0x01, 0x6c, 0xa0, 0x03, 0x02, 0x01, 0x02, 0x02, 0x01, 0x01, 0x30, 0x0a, 0x06, 0x08,
    0x2a, 0x86, 0x48, 0xce, 0x3d, 0x04, 0x03, 0x02, 0x30, 0x65, 0x31, 0x0b, 0x30, 0x09, 0x06, 0x03,
    0x55, 0x04, 0x06, 0x13, 0x02, 0x55, 0x53, 0x31, 0x15, 0x30, 0x13, 0x06, 0x03, 0x55, 0x04, 0x0a,
    0x0c, 0x0c, 0x43, 0x6f, 0x72, 0x6e, 0x65, 0x20, 0x44, 0x6f, 0x6e, 0x67, 0x6c, 0x65, 0x31, 0x22,
    0x30, 0x20, 0x06, 0x03, 0x55, 0x04, 0x0b, 0x0c, 0x19, 0x41, 0x75, 0x74, 0x68, 0x65, 0x6e, 0x74,
    0x69, 0x63, 0x61, 0x74, 0x6f, 0x72, 0x20, 0x41, 0x74, 0x74, 0x65, 0x73, 0x74, 0x61, 0x74, 0x69,
    0x6f, 0x6e, 0x31, 0x1b, 0x30, 0x19, 0x06, 0x03, 0x55, 0x04, 0x03, 0x0c, 0x12, 0x43, 0x6f, 0x72,
    0x6e, 0x65, 0x20, 0x44, 0x6f, 0x6e, 0x67, 0x6c, 0x65, 0x20, 0x46, 0x49, 0x44, 0x4f, 0x32, 0x30,
    0x1e, 0x17, 0x0d, 0x32, 0x35, 0x30, 0x31, 0x30, 0x31, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x5a,
    0x17, 0x0d, 0x34, 0x39, 0x31, 0x32, 0x33, 0x31, 0x32, 0x33, 0x35, 0x39, 0x35, 0x39, 0x5a, 0x30,
    0x65, 0x31, 0x0b, 0x30, 0x09, 0x06, 0x03, 0x55, 0x04, 0x06, 0x13, 0x02, 0x55, 0x53, 0x31, 0x15,
    0x30, 0x13, 0x06, 0x03, 0x55, 0x04, 0x0a, 0x0c, 0x0c, 0x43, 0x6f, 0x72, 0x6e, 0x65, 0x20, 0x44,
    0x6f, 0x6e, 0x67, 0x6c, 0x65, 0x31, 0x22, 0x30, 0x20, 0x06, 0x03, 0x55, 0x04, 0x0b, 0x0c, 0x19,
    0x41, 0x75, 0x74, 0x68, 0x65, 0x6e, 0x74, 0x69, 0x63, 0x61, 0x74, 0x6f, 0x72, 0x20, 0x41, 0x74,
    0x74, 0x65, 0x73, 0x74, 0x61, 0x74, 0x69, 0x6f, 0x6e, 0x31, 0x1b, 0x30, 0x19, 0x06, 0x03, 0x55,
    0x04, 0x03, 0x0c, 0x12, 0x43, 0x6f, 0x72, 0x6e, 0x65, 0x20, 0x44, 0x6f, 0x6e, 0x67, 0x6c, 0x65,
    0x20, 0x46, 0x49, 0x44, 0x4f, 0x32, 0x30, 0x59, 0x30, 0x13, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce,
    0x3d, 0x02, 0x01, 0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07, 0x03, 0x42, 0x00,
    0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0xa3, 0x0d, 0x30, 0x0b, 0x30, 0x09, 0x06, 0x03, 0x55, 0x1d, 0x13, 0x04, 0x02, 0x30, 0x00,
};

/* X || Y of the uncompressed point, after its 0x04. */
#define TBS_PUBKEY_OFFSET 289

/* AlgorithmIdentifier ecdsa-with-SHA256. */
static const uint8_t sig_alg[] = {0x30, 0x0a, 0x06, 0x08, 0x2a, 0x86,
                                  0x48, 0xce, 0x3d, 0x04, 0x03, 0x02};

/* DER ECDSA signature: at most 2 * 32 + 6 bytes, plus room for sig2ansi to work in place. */
#define DER_SIG_MAX 72
/* SEQUENCE header (4) + TBS + algorithm + BIT STRING header (2) + unused-bits byte. */
#define CERT_MAX (4 + sizeof(tbs_template) + sizeof(sig_alg) + 3 + DER_SIG_MAX)

static int provision_attestation(void) {
    static uint8_t cert[CERT_MAX];
    uint8_t digest[SHA256_DIGEST_LENGTH];
    uint8_t sig[DER_SIG_MAX];
    ecc_key_t key;
    int ret = -EIO;

    if (ecc_generate(SECP256R1, &key) != 0) {
        goto out;
    }

    uint8_t *tbs = &cert[4];
    memcpy(tbs, tbs_template, sizeof(tbs_template));
    memcpy(&tbs[TBS_PUBKEY_OFFSET], key.pub, 2 * PRI_KEY_SIZE);
    sha256_raw(tbs, sizeof(tbs_template), digest);
    if (ecc_sign(SECP256R1, &key, digest, sizeof(digest), sig) != 0) {
        goto out;
    }
    size_t n = ecdsa_sig2ansi(PRI_KEY_SIZE, sig, sig);

    size_t pos = 4 + sizeof(tbs_template);
    memcpy(&cert[pos], sig_alg, sizeof(sig_alg));
    pos += sizeof(sig_alg);
    cert[pos++] = 0x03; /* BIT STRING */
    cert[pos++] = n + 1;
    cert[pos++] = 0x00; /* no unused bits */
    memcpy(&cert[pos], sig, n);
    pos += n;

    size_t body = pos - 4;
    cert[0] = 0x30;
    cert[1] = 0x82;
    cert[2] = body >> 8;
    cert[3] = body & 0xff;

    /* The certificate goes last: a non-empty one marks provisioning as complete. */
    CAPDU c = {.data = key.pri, .lc = PRI_KEY_SIZE};
    RAPDU r = {0};
    if (ctap_install_private_key(&c, &r) != 0 || r.sw != 0) {
        goto out;
    }
    c.data = cert;
    c.lc = pos;
    if (ctap_install_cert(&c, &r) != 0 || r.sw != 0) {
        goto out;
    }
    ret = 0;

out:
    memzero(&key, sizeof(key));
    return ret;
}

/*
 * True if superblock block 0 or 1 carries LittleFS's "littlefs" magic. Where the
 * magic sits in a metadata block depends on its commit history, so both blocks are
 * searched whole. A false match only ever prevents a format.
 */
static bool holds_store(void) {
    static const uint8_t magic[] = {'l', 'i', 't', 't', 'l', 'e', 'f', 's'};
    uint8_t chunk[128];
    /* Consecutive chunks overlap by the magic's length minus one, so no match straddles. */
    const off_t stride = sizeof(chunk) - (sizeof(magic) - 1);

    for (off_t b = 0; b < 2; b++) {
        const off_t end = (b + 1) * FIDO_BLOCK_SIZE;
        for (off_t off = b * FIDO_BLOCK_SIZE; off + (off_t)sizeof(magic) <= end; off += stride) {
            size_t len = MIN(sizeof(chunk), (size_t)(end - off));
            if (flash_area_read(fa, off, chunk, len) != 0) {
                return true; /* unreadable: never format what can't be inspected */
            }
            for (size_t i = 0; i + sizeof(magic) <= len; i++) {
                if (memcmp(&chunk[i], magic, sizeof(magic)) == 0) {
                    return true;
                }
            }
        }
    }
    return false;
}

int fido_storage_init(void) {
    int err = flash_area_open(FIDO_PARTITION_ID, &fa);
    if (err != 0) {
        LOG_ERR("Cannot open fido_partition: %d", err);
        return err;
    }

    /* Only a blank or foreign partition is formatted, never one holding a store. */
    if (fs_mount(&cfg) != 0) {
        if (holds_store()) {
            LOG_ERR("FIDO2 credential store does not mount; leaving it untouched");
            return -EIO;
        }
        LOG_INF("Formatting the FIDO2 credential store");
        if (fs_format(&cfg) != 0 || fs_mount(&cfg) != 0) {
            LOG_ERR("Cannot format the FIDO2 credential store");
            return -EIO;
        }
    }

    /* Creates the CTAP files on a new store; fails, harmlessly, on a half-provisioned one. */
    (void)ctap_install(0);
    if (get_file_size(CTAP_CERT_FILE) <= 0) {
        LOG_INF("Provisioning the FIDO2 attestation key");
        if (provision_attestation() != 0) {
            LOG_ERR("Cannot provision the FIDO2 attestation key");
            return -EIO;
        }
    }
    return ctap_install(0) == 0 ? 0 : -EIO;
}
