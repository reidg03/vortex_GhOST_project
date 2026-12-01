#include <vx_spawn2.h>
#include "common.h"

#define GHOST_REORDER_GROUP \
  "mul t0, t0, t1\n\t" \
  "addi t0, t0, 1\n\t" \
  "addi t2, t2, 1\n\t"

#define GHOST_REORDER_REPEAT_2(x) x x
#define GHOST_REORDER_REPEAT_4(x) GHOST_REORDER_REPEAT_2(x) GHOST_REORDER_REPEAT_2(x)
#define GHOST_REORDER_REPEAT_8(x) GHOST_REORDER_REPEAT_4(x) GHOST_REORDER_REPEAT_4(x)
#define GHOST_REORDER_REPEAT_16(x) GHOST_REORDER_REPEAT_8(x) GHOST_REORDER_REPEAT_8(x)
#define GHOST_REORDER_REPEAT_32(x) GHOST_REORDER_REPEAT_16(x) GHOST_REORDER_REPEAT_16(x)
#define GHOST_REORDER_REPEAT_64(x) GHOST_REORDER_REPEAT_32(x) GHOST_REORDER_REPEAT_32(x)
#define GHOST_REORDER_REPEAT_128(x) GHOST_REORDER_REPEAT_64(x) GHOST_REORDER_REPEAT_64(x)

__kernel void kernel_main(kernel_arg_t* __UNIFORM__ arg) {
  auto dst_ptr = reinterpret_cast<uint32_t*>(arg->dst_addr);

  if (arg->mode == GHOST_MODE_ALU_REORDER) {
    uint32_t result;
    asm volatile(
      "addi t0, zero, 1\n\t"
      "addi t1, zero, 1\n\t"
      "addi t2, zero, 0\n\t"
      GHOST_REORDER_REPEAT_128(GHOST_REORDER_GROUP)
      "slli t0, t0, 16\n\t"
      "or t0, t0, t2\n\t"
      "mv %0, t0\n\t"
      : "=r"(result)
      :
      : "t0", "t1", "t2"
    );
    dst_ptr[threadIdx.x] = result;
    return;
  }

  auto src_ptr = reinterpret_cast<const uint32_t*>(arg->src_addr);
  uint32_t value;

  asm volatile(
    "lw   t0, 0(%1)\n\t"
    "addi t2, t0, 5\n\t"
    "addi t1, zero, 7\n\t"
    "csrrs t3, mstatus, zero\n\t"
    "addi t0, zero, 9\n\t"
    "add  %0, t2, t1\n\t"
    "addi t2, zero, 88\n\t"
    : "=r"(value)
    : "r"(src_ptr + threadIdx.x)
    : "t0", "t1", "t2", "t3", "memory"
  );

  dst_ptr[threadIdx.x] = value;
}

#undef GHOST_REORDER_REPEAT_32
#undef GHOST_REORDER_REPEAT_64
#undef GHOST_REORDER_REPEAT_128
#undef GHOST_REORDER_REPEAT_16
#undef GHOST_REORDER_REPEAT_8
#undef GHOST_REORDER_REPEAT_4
#undef GHOST_REORDER_REPEAT_2
#undef GHOST_REORDER_GROUP
