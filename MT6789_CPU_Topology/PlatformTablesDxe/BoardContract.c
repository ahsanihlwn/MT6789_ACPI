/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "BoardContract.h"
#include <libfdt.h>

STATIC BOOLEAN Word(CONST VOID *F,INT32 N,CONST CHAR8 *Name,UINT32 V) {
  INT32 L; CONST fdt32_t *P=fdt_getprop(F,N,Name,&L);
  return P!=NULL && L==4 && fdt32_to_cpu(P[0])==V;
}
STATIC BOOLEAN Text(CONST VOID *F,INT32 N,CONST CHAR8 *Name,CONST CHAR8 *V) {
  return fdt_stringlist_search(F,N,Name,V)==0;
}
STATIC BOOLEAN Enabled(CONST VOID *F,INT32 N) {
  INT32 L; CONST CHAR8 *P=fdt_getprop(F,N,"status",&L);
  return P==NULL || fdt_stringlist_contains(P,L,"okay") || fdt_stringlist_contains(P,L,"ok");
}
EFI_STATUS ValidateTableBoard(CONST VOID *F,UINT32 Size,UINT64 Mpidr,UINT64 Frequency) {
  INT32 Node,Parent,L; UINT32 Mask=0,Value,I;
  CONST fdt32_t *P;
  STATIC CONST UINT32 GicReg[8]={0,0x0c000000,0,0x40000,0,0x0c040000,0,0x200000};
  STATIC CONST UINT32 TimerIrq[16]={1,13,4,0,1,14,4,0,1,11,4,0,1,10,4,0};
  if (F==NULL || Size<40 || Size>0x400000) return EFI_INVALID_PARAMETER;
  if (fdt_check_header(F) || fdt_totalsize(F)>Size || fdt_totalsize(F)<40) return EFI_COMPROMISED_DATA;
  if (fdt_node_check_compatible(F,0,"mediatek,MT6789") || Mpidr!=0 || Frequency!=13000000) return EFI_UNSUPPORTED;
  Parent=fdt_path_offset(F,"/cpus");
  if (Parent<0 || !Word(F,Parent,"#address-cells",1) || !Word(F,Parent,"#size-cells",0)) return EFI_UNSUPPORTED;
  fdt_for_each_subnode(Node,F,Parent) {
    if (!Text(F,Node,"device_type","cpu")) continue;
    if (!Enabled(F,Node) || !Text(F,Node,"enable-method","psci")) return EFI_UNSUPPORTED;
    P=fdt_getprop(F,Node,"reg",&L);
    if (P==NULL || L!=4) return EFI_UNSUPPORTED;
    Value=fdt32_to_cpu(P[0]);
    if ((Value&0xff)!=0 || Value>0x700 || (Mask&(1U<<(Value>>8)))) return EFI_UNSUPPORTED;
    if (fdt_node_check_compatible(F,Node,Value<0x600 ? "arm,cortex-a55" : "arm,cortex-a76")) return EFI_UNSUPPORTED;
    Mask|=1U<<(Value>>8);
  }
  if (Mask!=255) return EFI_UNSUPPORTED;
  Node=fdt_node_offset_by_compatible(F,-1,"arm,gic-v3");
  if (Node<0 || !Enabled(F,Node) || !Word(F,Node,"#interrupt-cells",4)) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Node,"reg",&L);
  if (P==NULL || L!=sizeof(GicReg)) return EFI_UNSUPPORTED;
  for (I=0; I<8; ++I) if (fdt32_to_cpu(P[I])!=GicReg[I]) return EFI_UNSUPPORTED;
  Node=fdt_path_offset(F,"/timer");
  if (Node<0 || !Enabled(F,Node) || !Text(F,Node,"compatible","arm,armv8-timer") ||
      !Word(F,Node,"clock-frequency",13000000)) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Node,"interrupts",&L);
  if (P==NULL || L!=sizeof(TimerIrq)) return EFI_UNSUPPORTED;
  for (I=0; I<16; ++I) if (fdt32_to_cpu(P[I])!=TimerIrq[I]) return EFI_UNSUPPORTED;
  Node=fdt_path_offset(F,"/psci");
  if (Node<0 || !Text(F,Node,"compatible","arm,psci-1.0") || !Text(F,Node,"method","smc")) return EFI_UNSUPPORTED;
  return EFI_SUCCESS;
}

/* The caller has checked the DTB bounds and validated the board's GIC. */
EFI_STATUS ValidateMaliGpuFdt(CONST VOID *Fdt) {
  STATIC CONST CHAR8 *CONST DmaOverrides[] = {
    "dma-coherent", "iommus", "iommu-map", "dma-ranges"
  };
  INT32 Node, Length;
  CONST fdt32_t *Cells;
  UINT32 Index;

  Node = fdt_path_offset(Fdt, "/soc/mali@13000000");
  if (Node < 0 || !Enabled(Fdt, Node) ||
      fdt_node_check_compatible(Fdt, Node, "mediatek,mali"))
    return EFI_UNSUPPORTED;

  Cells = fdt_getprop(Fdt, Node, "reg", &Length);
  if (Cells == NULL || Length != 16 ||
      fdt32_to_cpu(Cells[0]) != 0 || fdt32_to_cpu(Cells[1]) != 0x13000000 ||
      fdt32_to_cpu(Cells[2]) != 0 || fdt32_to_cpu(Cells[3]) != 0x4000)
    return EFI_UNSUPPORTED;

  Cells = fdt_getprop(Fdt, Node, "interrupts", &Length);
  if (Cells == NULL || Length != 5 * 4 * sizeof(*Cells))
    return EFI_UNSUPPORTED;
  for (Index = 0; Index < 5; ++Index) {
    if (fdt32_to_cpu(Cells[Index * 4]) != 0 ||
        fdt32_to_cpu(Cells[Index * 4 + 1]) != 396 + Index ||
        fdt32_to_cpu(Cells[Index * 4 + 2]) != 4 ||
        fdt32_to_cpu(Cells[Index * 4 + 3]) != 0)
      return EFI_UNSUPPORTED;
  }

  if (fdt_getprop(Fdt, Node, "system-coherency", &Length) != NULL ||
      Length != -FDT_ERR_NOTFOUND)
    return EFI_UNSUPPORTED;

  while (Node >= 0) {
    for (Index = 0; Index < sizeof(DmaOverrides) / sizeof(DmaOverrides[0]); ++Index) {
      if (fdt_getprop(Fdt, Node, DmaOverrides[Index], &Length) != NULL ||
          Length != -FDT_ERR_NOTFOUND)
        return EFI_UNSUPPORTED;
    }
    Node = fdt_parent_offset(Fdt, Node);
  }
  return Node == -FDT_ERR_NOTFOUND ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
}
