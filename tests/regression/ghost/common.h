#ifndef _COMMON_H_
#define _COMMON_H_

typedef struct {
  uint64_t src_addr;
  uint64_t dst_addr;
  uint32_t mode;
} kernel_arg_t;

enum {
  GHOST_MODE_DEPENDENCE = 0,
  GHOST_MODE_ALU_REORDER = 1,
  GHOST_REORDER_GROUPS = 128
};

#endif
