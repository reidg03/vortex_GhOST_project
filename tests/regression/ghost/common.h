#ifndef _COMMON_H_
#define _COMMON_H_

#include <cstdint>
#include <cstring>

typedef struct {
  uint64_t src_addr;
  uint64_t dst_addr;
  uint64_t perf_addr;
  uint32_t mode;
  uint32_t pressure;
} kernel_arg_t;

typedef struct {
  uint32_t instrs;
  uint32_t cycles;
} ghost_perf_t;

enum GhostMode : uint32_t {
  GHOST_MODE_DEPENDENCE  = 0,
  GHOST_MODE_ALU_REORDER = 1,
  GHOST_MODE_SIMPLE_OOO  = 2,
  GHOST_MODE_CAPACITY_PRESSURE = 3,
};

enum {
  GHOST_REORDER_GROUPS = 128,
  GHOST_DEFAULT_INPUT_VAL = 50,
};

inline bool ghost_parse_mode(const char* name, uint32_t* out_mode) {
  if (!name || !out_mode) return false;
  if (std::strcmp(name, "dependence") == 0) {
    *out_mode = GHOST_MODE_DEPENDENCE;
    return true;
  }
  if (std::strcmp(name, "alu-reorder") == 0) {
    *out_mode = GHOST_MODE_ALU_REORDER;
    return true;
  }
  if (std::strcmp(name, "simple-ooo") == 0) {
    *out_mode = GHOST_MODE_SIMPLE_OOO;
    return true;
  }
  if (std::strcmp(name, "capacity-pressure") == 0) {
    *out_mode = GHOST_MODE_CAPACITY_PRESSURE;
    return true;
  }
  return false;
}

#endif