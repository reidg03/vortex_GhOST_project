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

#define GHOST_OOO_BLOCK_A \
  "lw   t0, 0(%1)\n\t"     \
  "addi t2, t0, 5\n\t"     \
  "addi t1, zero, 7\n\t"   \
  "addi t3, zero, 11\n\t"  \
  "addi t4, zero, 13\n\t"  \
  "addi t5, zero, 17\n\t"  \
  "add  t1, t1, t3\n\t"    \
  "add  t4, t4, t5\n\t"    \
  "add  t1, t1, t4\n\t"    \
  "add  t2, t2, t1\n\t"    \
  "add  t6, t6, t2\n\t"

#define GHOST_OOO_BLOCK_B \
  "lw   t0, 0(%1)\n\t"     \
  "addi a2, t0, 5\n\t"     \
  "addi a3, zero, 7\n\t"   \
  "addi a4, zero, 11\n\t"  \
  "addi a5, zero, 13\n\t"  \
  "addi t5, zero, 17\n\t"  \
  "add  a3, a3, a4\n\t"    \
  "add  a5, a5, t5\n\t"    \
  "add  a3, a3, a5\n\t"    \
  "add  a2, a2, a3\n\t"    \
  "add  t6, t6, a2\n\t"

#define GHOST_OOO_PAIR \
  GHOST_OOO_BLOCK_A \
  GHOST_OOO_BLOCK_B

#define GHOST_OOO_QUAD \
  GHOST_OOO_PAIR \
  GHOST_OOO_PAIR

#define GHOST_OOO_OCT \
  GHOST_OOO_QUAD \
  GHOST_OOO_QUAD

#define GHOST_CAPACITY_DEPENDENTS_4 \
  "addi t1, t0, 1\n\t" \
  "addi t2, t0, 2\n\t" \
  "addi t3, t0, 3\n\t" \
  "addi t4, t0, 4\n\t"

#define GHOST_CAPACITY_DEPENDENTS_8 \
  GHOST_CAPACITY_DEPENDENTS_4 \
  "addi t5, t0, 5\n\t" \
  "addi t6, t0, 6\n\t" \
  "addi a0, t0, 7\n\t" \
  "addi a1, t0, 8\n\t"

#define GHOST_CAPACITY_DEPENDENTS_16 \
  GHOST_CAPACITY_DEPENDENTS_8 \
  "addi a2, t0, 9\n\t" \
  "addi a3, t0, 10\n\t" \
  "addi a4, t0, 11\n\t" \
  "addi a5, t0, 12\n\t" \
  "addi a6, t0, 13\n\t" \
  "addi a7, t0, 14\n\t" \
  "addi s2, t0, 15\n\t" \
  "addi s3, t0, 16\n\t"

#define GHOST_CAPACITY_INDEPENDENT \
  "addi t5, zero, 1\n\t" \
  "addi t6, zero, 2\n\t" \
  "addi a0, zero, 3\n\t" \
  "addi a1, zero, 4\n\t" \
  "addi a2, zero, 5\n\t" \
  "addi a3, zero, 6\n\t" \
  "addi a4, zero, 7\n\t" \
  "addi a5, zero, 8\n\t" \
  "add  a6, t5, t6\n\t" \
  "add  a6, a6, a0\n\t" \
  "add  a6, a6, a1\n\t" \
  "add  a6, a6, a2\n\t" \
  "add  a6, a6, a3\n\t" \
  "add  a6, a6, a4\n\t" \
  "add  a6, a6, a5\n\t" \
  "add  t1, t1, a6\n\t"

#define GHOST_CAPACITY_ASM(dependents) \
  asm volatile( \
    ".align 6\n\t" \
    "lw   t0, 0(%1)\n\t" \
    dependents \
    GHOST_CAPACITY_INDEPENDENT \
    "mv   %0, t1\n\t" \
    : "=r"(value) \
    : "r"(src_ptr + threadIdx.x) \
    : "t0", "t1", "t2", "t3", "t4", "t5", "t6", \
      "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7", \
      "s2", "s3", "memory")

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

// uint32_t run_simple_ooo(const uint32_t* src_ptr) {
//   uint32_t value = 0;
//   asm volatile(
//     "li   t6, 0\n\t"
//     GHOST_OOO_OCT
//     "mv   %0, t6\n\t"
//     : "=r"(value)
//     : "r"(src_ptr + threadIdx.x)
//     : "t0", "t1", "t2", "t3", "t4", "t5", "t6", "a2", "a3", "a4", "a5", "memory"
//   );
//   return value;
// }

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

uint32_t run_capacity_pressure(const uint32_t* src_ptr, uint32_t pressure) {
  uint32_t value = 0;
  switch (pressure) {
    case 4:
      GHOST_CAPACITY_ASM(GHOST_CAPACITY_DEPENDENTS_4);
      break;
    case 8:
      GHOST_CAPACITY_ASM(GHOST_CAPACITY_DEPENDENTS_8);
      break;
    case 16:
    default:
      GHOST_CAPACITY_ASM(GHOST_CAPACITY_DEPENDENTS_16);
      break;
  }
  return value;
}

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
  auto perf_ptr = reinterpret_cast<ghost_perf_t*>(arg->perf_addr);

  bool measure_region = arg->mode == GHOST_MODE_CAPACITY_PRESSURE;
  uint32_t start_instrs = 0;
  uint32_t start_cycles = 0;
  if (measure_region) {
    asm volatile(
      "fence rw, rw\n\t"
      "csrr %0, minstret\n\t"
      "csrr %1, mcycle\n\t"
      : "=r"(start_instrs), "=r"(start_cycles)
      :
      : "memory"
    );
  }

  uint32_t out = 0;
  switch (arg->mode) {
    case GHOST_MODE_ALU_REORDER:
      out = run_alu_reorder();
      break;
    case GHOST_MODE_SIMPLE_OOO:
      out = run_simple_ooo(src_ptr);
      break;
    case GHOST_MODE_CAPACITY_PRESSURE:
      out = run_capacity_pressure(src_ptr, arg->pressure);
      break;
    case GHOST_MODE_DEPENDENCE:
    default:
      out = run_dependence(src_ptr);
      break;
  }

  if (measure_region) {
    uint32_t end_instrs = 0;
    uint32_t end_cycles = 0;
    asm volatile(
      "fence rw, rw\n\t"
      "csrr %0, minstret\n\t"
      "csrr %1, mcycle\n\t"
      : "=r"(end_instrs), "=r"(end_cycles)
      :
      : "memory"
    );
    perf_ptr[threadIdx.x] = {
      end_instrs - start_instrs,
      end_cycles - start_cycles
    };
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
#undef GHOST_CAPACITY_ASM
#undef GHOST_CAPACITY_INDEPENDENT
#undef GHOST_CAPACITY_DEPENDENTS_16
#undef GHOST_CAPACITY_DEPENDENTS_8
#undef GHOST_CAPACITY_DEPENDENTS_4