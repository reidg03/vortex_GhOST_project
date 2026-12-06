#include <vortex2.h>
#include "VX_types.h"
#include "common.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#define CHECK(expr) do { \
    vx_result_t _r = (expr); \
    if (_r != VX_SUCCESS) { \
        std::fprintf(stderr, "FAIL %s:%d: '%s' returned %s\n", \
                     __FILE__, __LINE__, #expr, vx_result_string(_r)); \
        std::exit(1); \
    } \
} while (0)

namespace {

struct ModeSpec {
  uint32_t mode;
  bool needs_src;
  bool measure_start;
  uint32_t expected;
};

ModeSpec get_mode_spec(uint32_t mode) {
  switch (mode) {
    case GHOST_MODE_ALU_REORDER:
      return ModeSpec{
        GHOST_MODE_ALU_REORDER,
        /*needs_src=*/false,
        /*measure_start=*/true,
        /*expected=*/(((GHOST_REORDER_GROUPS + 1) << 16) | GHOST_REORDER_GROUPS)
      };
    case GHOST_MODE_SIMPLE_OOO:
      return ModeSpec{
        GHOST_MODE_SIMPLE_OOO,
        /*needs_src=*/true,
        /*measure_start=*/true,
        /*expected=*/103
      };
    case GHOST_MODE_CAPACITY_PRESSURE:
      return ModeSpec{
        GHOST_MODE_CAPACITY_PRESSURE,
        /*needs_src=*/true,
        /*measure_start=*/true,
        /*expected=*/87
      };
    case GHOST_MODE_DEPENDENCE:
    default:
      return ModeSpec{
        GHOST_MODE_DEPENDENCE,
        /*needs_src=*/true,
        /*measure_start=*/false,
        /*expected=*/62
      };
  }
}

bool parse_cli_mode(int argc,
                    char** argv,
                    uint32_t* out_mode,
                    uint32_t* out_pressure) {
  *out_mode = GHOST_MODE_DEPENDENCE;
  *out_pressure = 4;
  for (int i = 1; i < argc; ++i) {
    const char* arg = argv[i];
    if (std::strcmp(arg, "--alu-reorder") == 0) {
      *out_mode = GHOST_MODE_ALU_REORDER;
    } else if (std::strncmp(arg, "--pressure=", 11) == 0) {
      char* end = nullptr;
      auto pressure = std::strtoul(arg + 11, &end, 10);
      if (!end || *end != '\0'
       || (pressure != 4 && pressure != 8 && pressure != 16)) {
        std::fprintf(stderr, "Invalid --pressure value: '%s' (expected: 4, 8, or 16)\n", arg + 11);
        return false;
      }
      *out_pressure = static_cast<uint32_t>(pressure);
    } else if (std::strncmp(arg, "--mode=", 7) == 0) {
      if (!ghost_parse_mode(arg + 7, out_mode)) {
        std::fprintf(stderr, "Unknown --mode value: '%s' (expected: dependence, alu-reorder, simple-ooo, capacity-pressure)\n", arg + 7);
        return false;
      }
    } else {
      std::fprintf(stderr, "Unknown argument: '%s'\n", arg);
      return false;
    }
  }
  return true;
}

} // namespace

int main(int argc, char** argv) {
  uint32_t selected_mode = GHOST_MODE_DEPENDENCE;
  uint32_t pressure = 4;
  if (!parse_cli_mode(argc, argv, &selected_mode, &pressure)) {
    return 1;
  }
  const ModeSpec spec = get_mode_spec(selected_mode);

  vx_device_h device = nullptr;
  vx_queue_h queue = nullptr;
  vx_buffer_h src_buffer = nullptr;
  vx_buffer_h dst_buffer = nullptr;
  vx_buffer_h perf_buffer = nullptr;
  vx_module_h module = nullptr;
  vx_kernel_h kernel = nullptr;
  vx_event_h launch_event = nullptr;
  vx_event_h read_event = nullptr;

  CHECK(vx_device_open(0, &device));

  vx_queue_info_t queue_info = { sizeof(queue_info), nullptr, VX_QUEUE_PRIORITY_NORMAL, 0 };
  CHECK(vx_queue_create(device, &queue_info, &queue));

  uint64_t num_threads = 0;
  CHECK(vx_device_query(device, VX_CAPS_NUM_THREADS, &num_threads));
  const uint64_t buffer_size = num_threads * sizeof(uint32_t);
  std::vector<uint32_t> inputs;
  std::vector<uint32_t> results(num_threads, 0);

  CHECK(vx_buffer_create(device, buffer_size, VX_MEM_WRITE, &dst_buffer));
  kernel_arg_t kernel_arg{};
  CHECK(vx_buffer_address(dst_buffer, &kernel_arg.dst_addr));
  std::vector<ghost_perf_t> region_perf;
  if (selected_mode == GHOST_MODE_CAPACITY_PRESSURE) {
    const uint64_t perf_buffer_size = num_threads * sizeof(ghost_perf_t);
    CHECK(vx_buffer_create(device, perf_buffer_size, VX_MEM_WRITE, &perf_buffer));
    CHECK(vx_buffer_address(perf_buffer, &kernel_arg.perf_addr));
    region_perf.resize(num_threads);
  }
  kernel_arg.mode = spec.mode;
  kernel_arg.pressure = pressure;

  if (spec.needs_src) {
    const uint64_t input_words = num_threads + 1;
    const uint64_t src_buffer_size = input_words * sizeof(uint32_t);
    inputs.assign(static_cast<size_t>(input_words), 50u);
    CHECK(vx_buffer_create(device, src_buffer_size, VX_MEM_READ, &src_buffer));
    CHECK(vx_buffer_address(src_buffer, &kernel_arg.src_addr));
    CHECK(vx_enqueue_write(queue, src_buffer, 0, inputs.data(), src_buffer_size,
                           0, nullptr, nullptr));
  }

  CHECK(vx_module_load_file(device, "kernel.vxbin", &module));
  CHECK(vx_module_get_kernel(module, "main", &kernel));

  vx_launch_info_t launch_info{};
  launch_info.struct_size = sizeof(launch_info);
  launch_info.kernel = kernel;
  launch_info.args_host = &kernel_arg;
  launch_info.args_size = sizeof(kernel_arg);
  launch_info.ndim = 1;
  launch_info.grid_dim[0] = 1;
  launch_info.block_dim[0] = static_cast<uint32_t>(num_threads);

  uint64_t cycles_before = 0;
  uint64_t instrs_before = 0;
  if (spec.measure_start) {
    CHECK(vx_device_mpm_query(device, 0, VX_CSR_MCYCLE, 0, &cycles_before));
    CHECK(vx_device_mpm_query(device, 0, VX_CSR_MINSTRET, 0, &instrs_before));
  }
  CHECK(vx_enqueue_launch(queue, &launch_info, 0, nullptr, &launch_event));

  CHECK(vx_event_wait_value(launch_event, 1, VX_TIMEOUT_INFINITE));
  uint64_t cycles_after = 0;
  uint64_t instrs_after = 0;
  if (spec.measure_start) {
    CHECK(vx_device_mpm_query(device, 0, VX_CSR_MCYCLE, 0, &cycles_after));
    CHECK(vx_device_mpm_query(device, 0, VX_CSR_MINSTRET, 0, &instrs_after));
  }

  CHECK(vx_enqueue_read(queue, results.data(), dst_buffer, 0, buffer_size,
                        1, &launch_event, &read_event));
  CHECK(vx_event_wait_value(read_event, 1, VX_TIMEOUT_INFINITE));
  if (read_event) {
    vx_event_release(read_event);
  }
  read_event = nullptr;
  if (perf_buffer) {
    CHECK(vx_enqueue_read(queue, region_perf.data(), perf_buffer, 0,
                          num_threads * sizeof(ghost_perf_t),
                          1, &launch_event, &read_event));
    CHECK(vx_event_wait_value(read_event, 1, VX_TIMEOUT_INFINITE));
  }

  if (!spec.measure_start) {
    CHECK(vx_device_mpm_query(device, 0, VX_CSR_MCYCLE, 0, &cycles_after));
    CHECK(vx_device_mpm_query(device, 0, VX_CSR_MINSTRET, 0, &instrs_after));
  }
  const uint64_t cycles = cycles_after - cycles_before;
  const uint64_t instrs = instrs_after - instrs_before;
  const double ipc = cycles ? (static_cast<double>(instrs) / static_cast<double>(cycles)) : 0.0;
  std::printf("PERF: instrs=%llu cycles=%llu IPC=%.3f\n",
              static_cast<unsigned long long>(instrs),
              static_cast<unsigned long long>(cycles), ipc);
  if (perf_buffer) {
    const auto& region = region_perf.at(0);
    const double region_ipc = region.cycles
        ? static_cast<double>(region.instrs) / region.cycles
        : 0.0;
    std::printf("REGION: instrs=%u cycles=%u IPC=%.3f\n",
                region.instrs, region.cycles, region_ipc);
  }

  int errors = 0;
  for (uint32_t tid = 0; tid < num_threads; ++tid) {
    if (results[tid] != spec.expected) {
      std::fprintf(stderr, "thread %u: expected %u, got %u\n",
                   tid, spec.expected, results[tid]);
      ++errors;
    }
  }

  if (read_event) {
    vx_event_release(read_event);
  }
  vx_event_release(launch_event);
  vx_kernel_release(kernel);
  vx_module_release(module);
  vx_buffer_release(dst_buffer);
  if (perf_buffer) {
    vx_buffer_release(perf_buffer);
  }
  if (src_buffer) {
    vx_buffer_release(src_buffer);
  }
  vx_queue_release(queue);
  vx_device_release(device);

  if (errors != 0) {
    std::printf("FAILED: %d mismatches\n", errors);
    return 1;
  }
  std::printf("PASSED!\n");
  return 0;
}