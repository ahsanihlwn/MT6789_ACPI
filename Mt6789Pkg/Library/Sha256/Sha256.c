/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Streaming SHA-256, FIPS 180-4. Kept portable so the exact implementation can
 * be compared with host hashlib before use in the read-only firmware audit.
 */
#include "Sha256.h"
static const MTK_U32 K[64]={
  0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
  0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
  0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
  0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
  0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
  0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
  0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
  0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
static MTK_U32 Rot(MTK_U32 X,unsigned N) {return (X>>N)|(X<<(32-N));}
static void Transform(MTK_SHA256 *S,const MTK_U8 *D) {
  MTK_U32 W[64],A,B,C,E,F,G,H,T1,T2,T;unsigned I;
  for(I=0;I<16;++I) W[I]=((MTK_U32)D[I*4]<<24)|((MTK_U32)D[I*4+1]<<16)|((MTK_U32)D[I*4+2]<<8)|D[I*4+3];
  for(I=16;I<64;++I) W[I]=W[I-16]+(Rot(W[I-15],7)^Rot(W[I-15],18)^(W[I-15]>>3))+
                                  W[I-7]+(Rot(W[I-2],17)^Rot(W[I-2],19)^(W[I-2]>>10));
  A=S->State[0];B=S->State[1];C=S->State[2];T=S->State[3];
  E=S->State[4];F=S->State[5];G=S->State[6];H=S->State[7];
  for(I=0;I<64;++I) {
    T1=H+(Rot(E,6)^Rot(E,11)^Rot(E,25))+((E&F)^(~E&G))+K[I]+W[I];
    T2=(Rot(A,2)^Rot(A,13)^Rot(A,22))+((A&B)^(A&C)^(B&C));
    H=G;G=F;F=E;E=T+T1;T=C;C=B;B=A;A=T1+T2;
  }
  S->State[0]+=A;S->State[1]+=B;S->State[2]+=C;S->State[3]+=T;
  S->State[4]+=E;S->State[5]+=F;S->State[6]+=G;S->State[7]+=H;
}
void MtkSha256Init(MTK_SHA256 *S) {
  static const MTK_U32 Initial[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
  unsigned I;for(I=0;I<8;++I) S->State[I]=Initial[I];S->Used=0;S->Total=0;
}
void MtkSha256Update(MTK_SHA256 *S,const MTK_U8 *Data,MTK_U32 Length) {
  MTK_U32 N,I;S->Total+=Length;
  while(Length) {
    if(!S->Used && Length>=64) {Transform(S,Data);Data+=64;Length-=64;continue;}
    N=64-S->Used;if(N>Length) N=Length;
    for(I=0;I<N;++I) S->Buffer[S->Used+I]=Data[I];
    S->Used+=N;Data+=N;Length-=N;
    if(S->Used==64) {Transform(S,S->Buffer);S->Used=0;}
  }
}
void MtkSha256Final(MTK_SHA256 *S,MTK_U8 Digest[32]) {
  MTK_U64 Bits=S->Total*8;MTK_U8 Pad[64]={0x80},Length[8];unsigned I;
  MTK_U32 N=S->Used<56?56-S->Used:120-S->Used;
  for(I=0;I<8;++I) Length[7-I]=(MTK_U8)(Bits>>(I*8));
  MtkSha256Update(S,Pad,N);MtkSha256Update(S,Length,8);
  for(I=0;I<8;++I) {
    Digest[I*4]=(MTK_U8)(S->State[I]>>24);Digest[I*4+1]=(MTK_U8)(S->State[I]>>16);
    Digest[I*4+2]=(MTK_U8)(S->State[I]>>8);Digest[I*4+3]=(MTK_U8)S->State[I];
  }
}
