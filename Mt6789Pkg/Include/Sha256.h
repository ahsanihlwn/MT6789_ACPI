/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MTK_AUDIT_SHA256_H
#define MTK_AUDIT_SHA256_H
#include "BootInfo.h"
typedef struct { MTK_U32 State[8], Used; MTK_U64 Total; MTK_U8 Buffer[64]; } MTK_SHA256;
void MtkSha256Init(MTK_SHA256 *S);
void MtkSha256Update(MTK_SHA256 *S, const MTK_U8 *Data, MTK_U32 Length);
void MtkSha256Final(MTK_SHA256 *S, MTK_U8 Digest[32]);
#endif
