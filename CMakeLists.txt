# Zephyr module fragment (zephyr/module.yml), not a standalone project.

zephyr_include_directories(fido/include)

if(CONFIG_CORNE_LAYER_LIGHTING)
  zephyr_library_named(corne_layer_lighting)
  zephyr_library_include_directories(${CMAKE_SOURCE_DIR}/include)
  zephyr_library_sources(lighting/layer_lighting.c)
endif()

if(CONFIG_CORNE_FIDO2)
  get_filename_component(FIDO_EXT ${ZEPHYR_BASE}/../modules/fido ABSOLUTE)
  if(NOT EXISTS ${FIDO_EXT}/canokey-core/applets/ctap/ctap.c)
    message(FATAL_ERROR "FIDO2 sources missing in ${FIDO_EXT}: copy config/west.yml into the workspace and run west update")
  endif()
  set(FIDO_INCLUDES
    ${CMAKE_CURRENT_SOURCE_DIR}/fido/shim          # must stay first: shadows canokey's usbd_ctaphid.h
    ${FIDO_EXT}/canokey-core/include
    ${FIDO_EXT}/canokey-core/applets/ctap
    ${FIDO_EXT}/canokey-core/interfaces/USB/class/ctaphid
    ${FIDO_EXT}/canokey-crypto/include
    ${FIDO_EXT}/tinycbor/src
    ${FIDO_EXT}/monocypher/src
    ${FIDO_EXT}/monocypher/src/optional
    ${ZEPHYR_LITTLEFS_MODULE_DIR})
  set(FIDO_LFS_DEFINES LFS_NO_MALLOC LFS_NO_DEBUG LFS_NO_WARN LFS_NO_ERROR LFS_NO_ASSERT)

  # Third-party code, unmodified. -w: canokey's common.h redefines picolibc's
  # __packed, and GCC has no flag for macro-redefinition warnings.
  zephyr_library_named(corne_fido_vendor)
  zephyr_library_include_directories(${FIDO_INCLUDES})
  zephyr_library_compile_definitions(${FIDO_LFS_DEFINES})
  zephyr_library_compile_options(-w)
  # canokey-crypto's sha.c, aes.c and rand.c are left out on purpose: fido_crypto.c
  # supplies them, so a missing primitive is a link error, not a silent weak stub.
  zephyr_library_sources(
    ${FIDO_EXT}/canokey-core/applets/ctap/ctap.c
    ${FIDO_EXT}/canokey-core/applets/ctap/ctap-parser.c
    ${FIDO_EXT}/canokey-core/applets/ctap/secret.c
    ${FIDO_EXT}/canokey-core/applets/ctap/u2f.c
    ${FIDO_EXT}/canokey-core/interfaces/USB/class/ctaphid/ctaphid.c
    ${FIDO_EXT}/canokey-core/src/fs.c
    ${FIDO_EXT}/canokey-crypto/src/algo.c
    ${FIDO_EXT}/canokey-crypto/src/block-cipher.c
    ${FIDO_EXT}/canokey-crypto/src/crypto-util.c
    ${FIDO_EXT}/canokey-crypto/src/ecc.c
    ${FIDO_EXT}/canokey-crypto/src/hmac.c
    ${FIDO_EXT}/canokey-crypto/src/memzero.c
    ${FIDO_EXT}/canokey-crypto/src/sm3.c
    ${FIDO_EXT}/tinycbor/src/cborencoder.c
    ${FIDO_EXT}/tinycbor/src/cborparser.c
    ${FIDO_EXT}/monocypher/src/monocypher.c
    ${FIDO_EXT}/monocypher/src/optional/monocypher-ed25519.c
    ${ZEPHYR_LITTLEFS_MODULE_DIR}/lfs.c
    ${ZEPHYR_LITTLEFS_MODULE_DIR}/lfs_util.c)

  # The port: USB, user presence, crypto primitives, storage, and &fido_approve.
  zephyr_library_named(corne_fido)
  zephyr_library_link_libraries(mbedTLS)       # mbedtls/ and psa/ headers plus its config defines
  zephyr_library_include_directories(${CMAKE_SOURCE_DIR}/include ${FIDO_INCLUDES})
  zephyr_library_compile_definitions(${FIDO_LFS_DEFINES})
  zephyr_library_sources(
    fido/src/fido_main.c
    fido/src/fido_usb.c
    fido/src/fido_device.c
    fido/src/fido_crypto.c
    fido/src/fido_storage.c
    fido/src/behavior_fido_approve.c)
  zephyr_ld_options(-Wl,--wrap=ctap_process_cbor_with_src)
endif()
