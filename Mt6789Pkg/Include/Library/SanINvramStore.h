/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * SAN I 4 MiB (< 5 MiB) Atomic A/B Persistent NVRAM Store Core.
 *
 * Designed for:
 *   - Tier 1 (Clean-Install): Dedicated 4 MiB GPT partition inside userdata
 *     (Type GUID E9A15A41-1301-4F70-B105-5A4E494E5601, RequiredPartition|NoDriveLetter)
 *   - Tier 2 (Zero-Repartition Fallback): 4 MiB \EFI\SANI\NVRAM.BIN file on ESP
 *
 * Partition / Store Layout (4,194,304 B = 4 MiB):
 *   0x000000 .. 0x07FFFF (512 KiB) : Settings Slot A (CRC32 + generation)
 *   0x080000 .. 0x0FFFFF (512 KiB) : Settings Slot B (atomic ping-pong)
 *   0x100000 .. 0x17FFFF (512 KiB) : Sealed TPM NV Blob Slot A
 *   0x180000 .. 0x1FFFFF (512 KiB) : Sealed TPM NV Blob Slot B (atomic ping-pong)
 *   0x200000 .. 0x27FFFF (512 KiB) : Secure Boot Default Key Backup (reserved)
 *   0x280000 .. 0x3FFFFF (1.5 MiB) : Boot/Crash Ring Log + Splash (reserved)
 */
#ifndef SAN_I_NVRAM_STORE_H_
#define SAN_I_NVRAM_STORE_H_

#include <stdint.h>
#include <stddef.h>

/* Custom GPT Partition Type GUID: E9A15A41-1301-4F70-B105-5A4E494E5601 */
#define SANI_NVRAM_PART_TYPE_GUID_INIT \
  { 0xE9A15A41u, 0x1301u, 0x4F70u, { 0xB1u, 0x05u, 0x5Au, 0x4Eu, 0x49u, 0x4Eu, 0x56u, 0x01u } }

#define SANI_NVRAM_TOTAL_BYTES        (4u * 1024u * 1024u) /* 4 MiB (< 5 MiB) */
#define SANI_NVRAM_BLOCK_SIZE         4096u

#define SANI_NVRAM_SETTINGS_SLOT_A    0x000000u
#define SANI_NVRAM_SETTINGS_SLOT_B    0x080000u
#define SANI_NVRAM_TPM_NV_SLOT_A      0x100000u
#define SANI_NVRAM_TPM_NV_SLOT_B      0x180000u
#define SANI_NVRAM_SLOT_STRIDE        0x080000u            /* 512 KiB per slot */

#define SANI_NVRAM_SETTINGS_MAGIC     0x564E4953u          /* 'SINV' */
#define SANI_NVRAM_TPM_NV_MAGIC       0x564E5453u          /* 'STNV' */
#define SANI_NVRAM_FORMAT_VERSION     1u
#define SANI_NVRAM_MAX_BOOT_ORDER     16u
#define SANI_NVRAM_MAX_TPM_BLOB_BYTES (64u * 1024u)

typedef enum {
  SANI_ORIENT_LANDSCAPE = 0,
  SANI_ORIENT_PORTRAIT  = 1
} SANI_ORIENTATION;

typedef enum {
  SANI_SHELL_STANDARD_80X25 = 0,
  SANI_SHELL_DENSE_120X37   = 1
} SANI_SHELL_DENSITY;

typedef enum {
  SANI_NVRAM_BACKEND_VOLATILE      = 0,
  SANI_NVRAM_BACKEND_GPT_PARTITION = 1,
  SANI_NVRAM_BACKEND_ESP_FILE      = 2
} SANI_NVRAM_BACKEND_KIND;

typedef struct {
  uint8_t  tpm_enable;          /* 1 = enable Path C2 S-EL1 fTPM 2.0 (default 1) */
  uint8_t  secure_boot_enable;  /* 0 = OFF (default 0, keeps custom drivers safe!) */
  uint8_t  tpm_nv_auto_sync;    /* 1 = auto load/save sealed TPM_NV.enc via NVRAM */
  uint8_t  tpm_clear_pending;   /* 1 = clear TPM NV on next startup */
  uint8_t  fast_boot;           /* 1 = skip extra probe delays (default 1) */
  uint8_t  boot_delay_sec;      /* 1, 3, 5, or 10 seconds (default 3) */
  uint8_t  usb_agent_shell;     /* 1 = allow PC `agent devices` auto-Shell hook */
  uint8_t  orientation;         /* SANI_ORIENT_LANDSCAPE / PORTRAIT */
  uint8_t  shell_density;       /* SANI_SHELL_DENSE_120X37 / STANDARD_80X25 */
  uint8_t  boot_order_count;    /* 0..SANI_NVRAM_MAX_BOOT_ORDER */
  uint16_t reserved0;
  uint16_t boot_order[SANI_NVRAM_MAX_BOOT_ORDER];
  uint32_t reserved1[8];
} SANI_BIOS_SETTINGS;

typedef struct {
  uint32_t magic;
  uint32_t version;
  uint64_t generation;
  uint32_t payload_size;
  uint32_t payload_crc32;
  uint32_t header_crc32;
  uint32_t reserved;
} SANI_NVRAM_SLOT_HEADER;

typedef struct {
  /* Read `len` bytes starting at byte offset `offset` into `buf`; return 0 on OK */
  int (*read_at)(void *ctx, uint32_t offset, void *buf, uint32_t len);
  /* Write `len` bytes starting at byte offset `offset` from `buf` + flush; return 0 on OK */
  int (*write_at)(void *ctx, uint32_t offset, const void *buf, uint32_t len);
  void *ctx;
} SANI_NVRAM_IO;

typedef struct {
  int      valid;
  int      active_slot;         /* 0 = Slot A, 1 = Slot B, -1 = none (defaults) */
  uint64_t generation;
  uint32_t crc32;
  int      slot_a_valid;
  int      slot_b_valid;
} SANI_NVRAM_STATUS;

uint32_t SanINvramCrc32(const void *data, size_t len);
void     SanIBiosSettingsInitDefaults(SANI_BIOS_SETTINGS *out);
int      SanIBiosSettingsEqual(const SANI_BIOS_SETTINGS *a, const SANI_BIOS_SETTINGS *b);

/* Load highest valid generation from Settings Slot A/B; falls back to defaults if blank/corrupt */
int SanINvramLoadSettings(const SANI_NVRAM_IO *io, SANI_BIOS_SETTINGS *out, SANI_NVRAM_STATUS *status);

/* Atomically writes to the INACTIVE slot with generation = active_gen + 1 & CRC32 */
int SanINvramSaveSettings(const SANI_NVRAM_IO *io, const SANI_BIOS_SETTINGS *in, SANI_NVRAM_STATUS *status);

/* Load/Save sealed AES-256-GCM TPM NV blob atomically across TPM NV Slot A/B */
int SanINvramLoadTpmBlob(const SANI_NVRAM_IO *io, uint8_t *buf, uint32_t buf_cap,
                         uint32_t *out_len, SANI_NVRAM_STATUS *status);
int SanINvramSaveTpmBlob(const SANI_NVRAM_IO *io, const uint8_t *buf, uint32_t len,
                         SANI_NVRAM_STATUS *status);

#endif /* SAN_I_NVRAM_STORE_H_ */
