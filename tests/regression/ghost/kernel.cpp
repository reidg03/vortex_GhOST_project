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

namespace {

uint32_t run_alu_reorder() {
  uint32_t result = 0;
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
  return result;
}

uint32_t run_simple_ooo(const uint32_t* src_ptr) {
  uint32_t value = 0;
  asm volatile(
    "lw   t0, 0(%1)\n\t"     // #0: load (stalls dependent t2)
    "addi t2, t0, 5\n\t"     // #1: depends on t0 (RAW)
    "addi t1, zero, 7\n\t"   // #2: independent
    "addi t3, zero, 11\n\t"  // #3: independent
    "addi t4, zero, 13\n\t"  // #4: independent
    "addi t5, zero, 17\n\t"  // #5: independent
    "add  t2, t2, t1\n\t"    // #6: uses t2 + t1
    "add  t3, t3, t4\n\t"    // #7: uses t3 + t4
    "add  t2, t2, t3\n\t"    // #8: combines chains
    "add  %0, t2, t5\n\t"    // #9: final result = (55 + 7) + (11 + 13) + 17 = 103
    : "=r"(value)
    : "r"(src_ptr + threadIdx.x)
    : "t0", "t1", "t2", "t3", "t4", "t5", "memory"
  );
  return value;
}
// uint32_t run_simple_ooo(const uint32_t* src_ptr) {
//   uint32_t value = 0;
//   asm volatile(
//     "lw   t0, 0(%1)\n\t"     // #0: load (stalls dependent use)
//     "addi t2, t0, 5\n\t"     // #1: RAW hazard on t0
//     "addi t1, zero, 7\n\t"   // #2: independent (can issue ahead of #1)
//     "addi t3, zero, 11\n\t"  // #3: independent (can also issue ahead of #1)
//     "add  %0, t2, t1\n\t"    // #4: merges dependent t2 (55) + independent t1 (7) = 62
//     : "=r"(value)
//     : "r"(src_ptr + threadIdx.x)
//     : "t0", "t1", "t2", "t3", "memory"
//   );
//   return value;
// }

uint32_t run_dependence(const uint32_t* src_ptr) {
  uint32_t value = 0;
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
  return value;
}

} // namespace

__kernel void kernel_main(kernel_arg_t* __UNIFORM__ arg) {
  auto dst_ptr = reinterpret_cast<uint32_t*>(arg->dst_addr);
  auto src_ptr = reinterpret_cast<const uint32_t*>(arg->src_addr);

  uint32_t out = 0;
  switch (arg->mode) {
    case GHOST_MODE_ALU_REORDER:
      out = run_alu_reorder();
      break;
    case GHOST_MODE_SIMPLE_OOO:
      out = run_simple_ooo(src_ptr);
      break;
    case GHOST_MODE_DEPENDENCE:
    default:
      out = run_dependence(src_ptr);
      break;
  }

  dst_ptr[threadIdx.x] = out;
}

#undef GHOST_REORDER_REPEAT_128
#undef GHOST_REORDER_REPEAT_64
#undef GHOST_REORDER_REPEAT_32
#undef GHOST_REORDER_REPEAT_16
#undef GHOST_REORDER_REPEAT_8
#undef GHOST_REORDER_REPEAT_4
#undef GHOST_REORDER_REPEAT_2
#undef GHOST_REORDER_GROUP