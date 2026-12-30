#ifndef PABL_AK3_ZIP_H
#define PABL_AK3_ZIP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PABL_AK3_ZIP_MAX_FILE_BYTES    (256ULL * 1024ULL * 1024ULL)
#define PABL_AK3_ZIP_MAX_UNCOMP_BYTES  (512ULL * 1024ULL * 1024ULL)
#define PABL_AK3_ZIP_MAX_ENTRIES       4096U

/* Extract every regular file/directory entry of an AnyKernel3 zip into
 * dest_dir. Rejects path traversal, symlink entries, encrypted/unsupported
 * compression and oversized archives. Preserves unix mode bits. */
int pabl_ak3_zip_extract_all(const char *zip_path, const char *dest_dir,
                             uint64_t max_zip_bytes, uint64_t max_uncomp_bytes,
                             char *err, size_t err_sz);

/* Check whether an archive contains an exact entry name. */
int pabl_ak3_zip_find_entry(const char *zip_path, const char *entry_name,
                            int *out_found, char *err, size_t err_sz);

/* Inject `cp -f '<wrapper>' "$AKHOME/tools/mkbootfs";` right before the
 * `chmod -R 755 tools bin;` anchor line inside an AnyKernel3 update-binary
 * (mirrors SukiSU-Nova AnyKernelPatcher.injectMkbootfsCopy). Returns 0 when
 * patched, 1 when the anchor was not found (file left untouched), -1 error. */
int pabl_ak3_patch_update_binary_mkbootfs(const char *update_binary_path,
                                          const char *mkbootfs_wrapper_path,
                                          char *err, size_t err_sz);

#ifdef __cplusplus
}
#endif

#endif /* PABL_AK3_ZIP_H */
