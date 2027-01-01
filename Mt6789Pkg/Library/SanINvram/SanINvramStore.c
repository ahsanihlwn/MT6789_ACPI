/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Freestanding implementation of SAN I 4 MiB Atomic A/B Persistent NVRAM Store.
 */
#include "SanINvramStore.h"

static void ZeroBytes(void *dst, size_t n) {
  uint8_t *d = (uint8_t *)dst;
  while (n--) *d++ = 0u;
}

static void CopyBytes(void *dst, const void *src, size_t n) {
  uint8_t *d = (uint8_t *)dst;
  const uint8_t *s = (const uint8_t *)src;
  while (n--) *d++ = *s++;
}

uint32_t SanINvramCrc32(const void *data, size_t len) {
  const uint8_t *p = (const uint8_t *)data;
  uint32_t crc = 0xFFFFFFFFu;
  size_t i;
  int bit;
  for (i = 0; i < len; ++i) {
    crc ^= (uint32_t)p[i];
    for (bit = 0; bit < 8; ++bit) {
      if (crc & 1u) {
        crc = (crc >> 1) ^ 0xEDB88320u;
      } else {
        crc >>= 1;
      }
    }
  }
  return ~crc;
}

void SanIBiosSettingsInitDefaults(SANI_BIOS_SETTINGS *out) {
  if (!out) return;
  ZeroBytes(out, sizeof(*out));
  out->tpm_enable         = 1u;
  out->secure_boot_enable = 0u; /* Safe default: never breaks custom test-signed drivers */
  out->tpm_nv_auto_sync   = 1u;
  out->tpm_clear_pending  = 0u;
  out->fast_boot          = 1u;
  out->boot_delay_sec     = 3u;
  out->usb_agent_shell    = 1u;
  out->orientation        = (uint8_t)SANI_ORIENT_LANDSCAPE;
  out->shell_density      = (uint8_t)SANI_SHELL_DENSE_120X37;
  out->boot_order_count   = 0u;
}

int SanIBiosSettingsEqual(const SANI_BIOS_SETTINGS *a, const SANI_BIOS_SETTINGS *b) {
  const uint8_t *x = (const uint8_t *)a;
  const uint8_t *y = (const uint8_t *)b;
  size_t i;
  if (!a || !b) return 0;
  for (i = 0; i < sizeof(SANI_BIOS_SETTINGS); ++i) {
    if (x[i] != y[i]) return 0;
  }
  return 1;
}

static uint32_t ComputeHeaderCrc(const SANI_NVRAM_SLOT_HEADER *hdr) {
  SANI_NVRAM_SLOT_HEADER tmp = *hdr;
  tmp.header_crc32 = 0u;
  return SanINvramCrc32(&tmp, sizeof(tmp));
}

static void SanitizeSettings(SANI_BIOS_SETTINGS *s) {
  s->tpm_enable         = s->tpm_enable ? 1u : 0u;
  s->secure_boot_enable = s->secure_boot_enable ? 1u : 0u;
  s->tpm_nv_auto_sync   = s->tpm_nv_auto_sync ? 1u : 0u;
  s->tpm_clear_pending  = s->tpm_clear_pending ? 1u : 0u;
  s->fast_boot          = s->fast_boot ? 1u : 0u;
  if (s->boot_delay_sec != 1u && s->boot_delay_sec != 3u &&
      s->boot_delay_sec != 5u && s->boot_delay_sec != 10u) {
    s->boot_delay_sec = 3u;
  }
  s->usb_agent_shell = s->usb_agent_shell ? 1u : 0u;
  s->orientation     = (s->orientation == (uint8_t)SANI_ORIENT_PORTRAIT)
                       ? (uint8_t)SANI_ORIENT_PORTRAIT : (uint8_t)SANI_ORIENT_LANDSCAPE;
  s->shell_density   = (s->shell_density == (uint8_t)SANI_SHELL_STANDARD_80X25)
                       ? (uint8_t)SANI_SHELL_STANDARD_80X25 : (uint8_t)SANI_SHELL_DENSE_120X37;
  if (s->boot_order_count > SANI_NVRAM_MAX_BOOT_ORDER) {
    s->boot_order_count = SANI_NVRAM_MAX_BOOT_ORDER;
  }
}

static int ReadSettingsSlot(const SANI_NVRAM_IO *io, uint32_t base_off,
                            SANI_NVRAM_SLOT_HEADER *hdr_out, SANI_BIOS_SETTINGS *payload_out) {
  uint8_t block[SANI_NVRAM_BLOCK_SIZE];
  SANI_NVRAM_SLOT_HEADER hdr;
  if (!io || !io->read_at) return 0;
  if (io->read_at(io->ctx, base_off, block, sizeof(block)) != 0) return 0;

  CopyBytes(&hdr, block, sizeof(hdr));
  if (hdr.magic != SANI_NVRAM_SETTINGS_MAGIC ||
      hdr.version != SANI_NVRAM_FORMAT_VERSION ||
      hdr.generation == 0ULL ||
      hdr.payload_size != (uint32_t)sizeof(SANI_BIOS_SETTINGS)) {
    return 0;
  }
  if (ComputeHeaderCrc(&hdr) != hdr.header_crc32) return 0;
  if (SanINvramCrc32(block + sizeof(hdr), sizeof(SANI_BIOS_SETTINGS)) != hdr.payload_crc32) {
    return 0;
  }
  if (hdr_out) *hdr_out = hdr;
  if (payload_out) {
    CopyBytes(payload_out, block + sizeof(hdr), sizeof(SANI_BIOS_SETTINGS));
    SanitizeSettings(payload_out);
  }
  return 1;
}

int SanINvramLoadSettings(const SANI_NVRAM_IO *io, SANI_BIOS_SETTINGS *out, SANI_NVRAM_STATUS *status) {
  SANI_NVRAM_SLOT_HEADER ha, hb;
  SANI_BIOS_SETTINGS sa, sb;
  int va, vb;

  if (!out) return -1;
  SanIBiosSettingsInitDefaults(out);
  if (status) {
    ZeroBytes(status, sizeof(*status));
    status->active_slot = -1;
  }
  if (!io || !io->read_at) return -1;

  va = ReadSettingsSlot(io, SANI_NVRAM_SETTINGS_SLOT_A, &ha, &sa);
  vb = ReadSettingsSlot(io, SANI_NVRAM_SETTINGS_SLOT_B, &hb, &sb);
  if (status) {
    status->slot_a_valid = va;
    status->slot_b_valid = vb;
  }

  if (!va && !vb) {
    return 1; /* Blank/uninitialized store -> safe defaults returned */
  }
  if (va && (!vb || ha.generation >= hb.generation)) {
    *out = sa;
    if (status) {
      status->valid       = 1;
      status->active_slot = 0;
      status->generation  = ha.generation;
      status->crc32       = ha.payload_crc32;
    }
    return 0;
  } else {
    *out = sb;
    if (status) {
      status->valid       = 1;
      status->active_slot = 1;
      status->generation  = hb.generation;
      status->crc32       = hb.payload_crc32;
    }
    return 0;
  }
}

int SanINvramSaveSettings(const SANI_NVRAM_IO *io, const SANI_BIOS_SETTINGS *in, SANI_NVRAM_STATUS *status) {
  SANI_BIOS_SETTINGS cur, clean;
  SANI_NVRAM_STATUS cur_st;
  uint8_t block[SANI_NVRAM_BLOCK_SIZE];
  SANI_NVRAM_SLOT_HEADER hdr;
  int target_slot;
  uint32_t target_off;

  if (!io || !io->read_at || !io->write_at || !in) return -1;
  clean = *in;
  SanitizeSettings(&clean);

  ZeroBytes(&cur_st, sizeof(cur_st));
  (void)SanINvramLoadSettings(io, &cur, &cur_st);

  /* Ping-pong into the INACTIVE slot so power loss never corrupts the active slot */
  target_slot = (cur_st.active_slot == 0) ? 1 : 0;
  target_off  = (target_slot == 0) ? SANI_NVRAM_SETTINGS_SLOT_A : SANI_NVRAM_SETTINGS_SLOT_B;

  ZeroBytes(block, sizeof(block));
  ZeroBytes(&hdr, sizeof(hdr));
  hdr.magic         = SANI_NVRAM_SETTINGS_MAGIC;
  hdr.version       = SANI_NVRAM_FORMAT_VERSION;
  hdr.generation    = cur_st.generation + 1ULL;
  hdr.payload_size  = (uint32_t)sizeof(SANI_BIOS_SETTINGS);
  hdr.payload_crc32 = SanINvramCrc32(&clean, sizeof(clean));
  hdr.header_crc32  = ComputeHeaderCrc(&hdr);

  CopyBytes(block, &hdr, sizeof(hdr));
  CopyBytes(block + sizeof(hdr), &clean, sizeof(clean));

  if (io->write_at(io->ctx, target_off, block, sizeof(block)) != 0) {
    return -2;
  }

  /* Readback verify */
  {
    SANI_NVRAM_SLOT_HEADER vh;
    SANI_BIOS_SETTINGS vs;
    if (!ReadSettingsSlot(io, target_off, &vh, &vs) ||
        vh.generation != hdr.generation ||
        vh.payload_crc32 != hdr.payload_crc32) {
      return -3;
    }
  }

  if (status) {
    status->valid       = 1;
    status->active_slot = target_slot;
    status->generation  = hdr.generation;
    status->crc32       = hdr.payload_crc32;
    status->slot_a_valid = (target_slot == 0) ? 1 : cur_st.slot_a_valid;
    status->slot_b_valid = (target_slot == 1) ? 1 : cur_st.slot_b_valid;
  }
  return 0;
}

static int ProbeTpmSlot(const SANI_NVRAM_IO *io, uint32_t base_off,
                        SANI_NVRAM_SLOT_HEADER *hdr_out, uint8_t *buf, uint32_t buf_cap) {
  uint8_t first_blk[SANI_NVRAM_BLOCK_SIZE];
  SANI_NVRAM_SLOT_HEADER hdr;
  uint32_t total_aligned;

  if (!io || !io->read_at) return 0;
  if (io->read_at(io->ctx, base_off, first_blk, sizeof(first_blk)) != 0) return 0;
  CopyBytes(&hdr, first_blk, sizeof(hdr));

  if (hdr.magic != SANI_NVRAM_TPM_NV_MAGIC ||
      hdr.version != SANI_NVRAM_FORMAT_VERSION ||
      hdr.generation == 0ULL ||
      hdr.payload_size == 0u ||
      hdr.payload_size > SANI_NVRAM_MAX_TPM_BLOB_BYTES ||
      hdr.payload_size > buf_cap) {
    return 0;
  }
  if (ComputeHeaderCrc(&hdr) != hdr.header_crc32) return 0;

  /* Read full aligned region containing header + payload */
  total_aligned = ((uint32_t)sizeof(hdr) + hdr.payload_size + SANI_NVRAM_BLOCK_SIZE - 1u)
                  & ~(SANI_NVRAM_BLOCK_SIZE - 1u);
  if (total_aligned > SANI_NVRAM_SLOT_STRIDE) return 0;

  if (buf) {
    uint32_t in_first = SANI_NVRAM_BLOCK_SIZE - (uint32_t)sizeof(hdr);
    uint32_t copy0 = (hdr.payload_size < in_first) ? hdr.payload_size : in_first;
    CopyBytes(buf, first_blk + sizeof(hdr), copy0);
    if (hdr.payload_size > copy0) {
      uint32_t rem = hdr.payload_size - copy0;
      uint32_t off = SANI_NVRAM_BLOCK_SIZE;
      uint32_t pos = copy0;
      while (rem > 0u) {
        uint8_t blk[SANI_NVRAM_BLOCK_SIZE];
        uint32_t chunk = (rem < SANI_NVRAM_BLOCK_SIZE) ? rem : SANI_NVRAM_BLOCK_SIZE;
        if (io->read_at(io->ctx, base_off + off, blk, sizeof(blk)) != 0) return 0;
        CopyBytes(buf + pos, blk, chunk);
        off += SANI_NVRAM_BLOCK_SIZE;
        pos += chunk;
        rem -= chunk;
      }
    }
    if (SanINvramCrc32(buf, hdr.payload_size) != hdr.payload_crc32) return 0;
  }

  if (hdr_out) *hdr_out = hdr;
  return 1;
}

int SanINvramLoadTpmBlob(const SANI_NVRAM_IO *io, uint8_t *buf, uint32_t buf_cap,
                         uint32_t *out_len, SANI_NVRAM_STATUS *status) {
  SANI_NVRAM_SLOT_HEADER ha, hb;
  int va, vb, pick;

  if (!io || !buf || !out_len) return -1;
  *out_len = 0u;
  if (status) {
    ZeroBytes(status, sizeof(*status));
    status->active_slot = -1;
  }

  va = ProbeTpmSlot(io, SANI_NVRAM_TPM_NV_SLOT_A, &ha, buf, buf_cap);
  vb = ProbeTpmSlot(io, SANI_NVRAM_TPM_NV_SLOT_B, &hb, buf, buf_cap);
  if (status) {
    status->slot_a_valid = va;
    status->slot_b_valid = vb;
  }
  if (!va && !vb) return 1;

  pick = (va && (!vb || ha.generation >= hb.generation)) ? 0 : 1;
  /* Always re-read Slot A if it won, since probing Slot B may have written into buf before CRC check */
  if (pick == 0) {
    if (!ProbeTpmSlot(io, SANI_NVRAM_TPM_NV_SLOT_A, &ha, buf, buf_cap)) return -2;
  }
  if (pick == 0) {
    *out_len = ha.payload_size;
    if (status) {
      status->valid = 1; status->active_slot = 0;
      status->generation = ha.generation; status->crc32 = ha.payload_crc32;
    }
  } else {
    *out_len = hb.payload_size;
    if (status) {
      status->valid = 1; status->active_slot = 1;
      status->generation = hb.generation; status->crc32 = hb.payload_crc32;
    }
  }
  return 0;
}

int SanINvramSaveTpmBlob(const SANI_NVRAM_IO *io, const uint8_t *buf, uint32_t len,
                         SANI_NVRAM_STATUS *status) {
  static uint8_t probe_tmp[SANI_NVRAM_MAX_TPM_BLOB_BYTES];
  uint32_t cur_len = 0u;
  SANI_NVRAM_STATUS cur_st;
  SANI_NVRAM_SLOT_HEADER hdr;
  uint8_t blk[SANI_NVRAM_BLOCK_SIZE];
  int target_slot;
  uint32_t target_off, written, off;

  if (!io || !io->read_at || !io->write_at || !buf || len == 0u || len > SANI_NVRAM_MAX_TPM_BLOB_BYTES) {
    return -1;
  }
  ZeroBytes(&cur_st, sizeof(cur_st));
  (void)SanINvramLoadTpmBlob(io, probe_tmp, sizeof(probe_tmp), &cur_len, &cur_st);

  target_slot = (cur_st.active_slot == 0) ? 1 : 0;
  target_off  = (target_slot == 0) ? SANI_NVRAM_TPM_NV_SLOT_A : SANI_NVRAM_TPM_NV_SLOT_B;

  ZeroBytes(&hdr, sizeof(hdr));
  hdr.magic         = SANI_NVRAM_TPM_NV_MAGIC;
  hdr.version       = SANI_NVRAM_FORMAT_VERSION;
  hdr.generation    = cur_st.generation + 1ULL;
  hdr.payload_size  = len;
  hdr.payload_crc32 = SanINvramCrc32(buf, len);
  hdr.header_crc32  = ComputeHeaderCrc(&hdr);

  /* Write block 0 (header + first chunk) and remaining 4 KiB blocks */
  ZeroBytes(blk, sizeof(blk));
  CopyBytes(blk, &hdr, sizeof(hdr));
  {
    uint32_t in_first = SANI_NVRAM_BLOCK_SIZE - (uint32_t)sizeof(hdr);
    uint32_t c0 = (len < in_first) ? len : in_first;
    CopyBytes(blk + sizeof(hdr), buf, c0);
    if (io->write_at(io->ctx, target_off, blk, sizeof(blk)) != 0) return -2;
    written = c0;
    off = SANI_NVRAM_BLOCK_SIZE;
  }
  while (written < len) {
    uint32_t chunk = ((len - written) < SANI_NVRAM_BLOCK_SIZE) ? (len - written) : SANI_NVRAM_BLOCK_SIZE;
    ZeroBytes(blk, sizeof(blk));
    CopyBytes(blk, buf + written, chunk);
    if (io->write_at(io->ctx, target_off + off, blk, sizeof(blk)) != 0) return -2;
    written += chunk;
    off += SANI_NVRAM_BLOCK_SIZE;
  }

  /* Verify written slot */
  if (!ProbeTpmSlot(io, target_off, &hdr, probe_tmp, sizeof(probe_tmp))) return -3;
  if (status) {
    status->valid = 1;
    status->active_slot = target_slot;
    status->generation = hdr.generation;
    status->crc32 = hdr.payload_crc32;
    status->slot_a_valid = (target_slot == 0) ? 1 : cur_st.slot_a_valid;
    status->slot_b_valid = (target_slot == 1) ? 1 : cur_st.slot_b_valid;
  }
  return 0;
}
