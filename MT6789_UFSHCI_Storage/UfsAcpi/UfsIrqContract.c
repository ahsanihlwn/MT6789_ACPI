/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "UfsIrqContract.h"
static unsigned Be32(const unsigned char *P) {
  return ((unsigned)P[0] << 24) | ((unsigned)P[1] << 16) | ((unsigned)P[2] << 8) | P[3];
}
int MtkUfsIrq(const unsigned char *P, unsigned Bytes, unsigned *Gsiv) {
  /* MT6789 GICv3 DT uses four cells: SPI 137, level-high, affinity 0 -> GSIV 169. */
  if (!P || !Gsiv || Bytes != 16 || Be32(P) != 0 || Be32(P + 4) != 137 ||
      Be32(P + 8) != 4 || Be32(P + 12) != 0) {
    return 0;
  }
  *Gsiv = 169;
  return 1;
}
