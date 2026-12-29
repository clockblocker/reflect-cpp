// Standalone CUDA PTX kernels for all 5 real domains (`geojson`, `simulation`,
// `market`, `logs`, `ml`) compiled directly with Clang 23:
//   clang++ -std=c++20 -O3 --cuda-device-only --cuda-gpu-arch=sm_86
//           -nocudainc -nocudalib -S src/domain_gpu.cu -o build/domain.ptx
// Shares `schema_wire.hpp` verbatim with the CPU reflection executor.

#include "schema_wire.hpp"

using namespace moon::wire;

#define KERNEL extern "C" __attribute__((global))
#define DEVICE __attribute__((device)) inline

DEVICE u32 lane_tid() {
  u32 t;
  asm("mov.u32 %0, %%tid.x;" : "=r"(t));
  return t;
}
DEVICE u32 block_id() {
  u32 b;
  asm("mov.u32 %0, %%ctaid.x;" : "=r"(b));
  return b;
}
DEVICE u32 global_tid() { return block_id() * 256U + lane_tid(); }
DEVICE void sync_cta() { asm volatile("bar.sync 0;" ::: "memory"); }
DEVICE void set_fail(u32* flag) {
  asm volatile("red.global.or.b32 [%0], 1;" :: "l"(flag) : "memory");
}

// CTA-level inclusive/exclusive scan over 256 u32s in shared memory.
// Returns exclusive prefix for `t` and total CTA sum via `total_out`.
DEVICE u32 cta_exclusive_scan_256(u32 val, u32 t, u32* smem, u32& total_out) {
  smem[t] = val;
  sync_cta();
  for (u32 off = 1U; off < 256U; off <<= 1) {
    const u32 add = (t >= off) ? smem[t - off] : 0U;
    sync_cta();
    smem[t] += add;
    sync_cta();
  }
  total_out = smem[255];
  const u32 incl = smem[t];
  return incl - val;
}

// ============================================================================
// 1. 2-Level Parallel Exclusive Prefix Scan (up to 1,048,576 u32 elements)
//    1 CTA (256 threads) scans 1024 elements (4 elements per thread).
// ============================================================================

KERNEL void scan_1024_blocks(const u32* in, u32 n, u32* out, u32* block_sums) {
  __attribute__((shared)) u32 smem[256];
  const u32 t = lane_tid();
  const u32 b = block_id();
  const u32 base = b * 1024U + t * 4U;
  const u32 a0 = (base + 0U < n) ? in[base + 0U] : 0U;
  const u32 a1 = (base + 1U < n) ? in[base + 1U] : 0U;
  const u32 a2 = (base + 2U < n) ? in[base + 2U] : 0U;
  const u32 a3 = (base + 3U < n) ? in[base + 3U] : 0U;
  const u32 sum4 = a0 + a1 + a2 + a3;
  u32 cta_tot = 0;
  const u32 p = cta_exclusive_scan_256(sum4, t, smem, cta_tot);
  if (base + 0U < n) out[base + 0U] = p;
  if (base + 1U < n) out[base + 1U] = p + a0;
  if (base + 2U < n) out[base + 2U] = p + a0 + a1;
  if (base + 3U < n) out[base + 3U] = p + a0 + a1 + a2;
  if (t == 0U) block_sums[b] = cta_tot;
}

KERNEL void scan_1024_add(u32* out, u32 n, const u32* block_offsets) {
  const u32 t = lane_tid();
  const u32 b = block_id();
  const u32 add = block_offsets[b];
  const u32 base = b * 1024U + t * 4U;
  if (base + 0U < n) out[base + 0U] += add;
  if (base + 1U < n) out[base + 1U] += add;
  if (base + 2U < n) out[base + 2U] += add;
  if (base + 3U < n) out[base + 3U] += add;
}

// ============================================================================
// 2. Parallel Delimiter Compaction (4096 bytes / CTA = 16 bytes / thread)
//    mode == 0: byte == '\n' (JSONL line endings)
//    mode == 1: byte == '{'  (speculative simulation object starts)
//    mode == 2: byte == '[' && next is '-' or digit (GeoJSON coord candidates)
// ============================================================================

DEVICE bool match_delim(const char* s, u32 bytes, u32 i, u32 mode) {
  if (i >= bytes) return false;
  const char c = s[i];
  if (mode == 0U) return c == '\n';
  if (mode == 1U) return c == '{';
  if (c != '[' || i + 1U >= bytes) return false;
  const char nx = s[i + 1U];
  return nx == '-' || (static_cast<unsigned>(static_cast<u8>(nx)) - '0' < 10U);
}

KERNEL void count_delim_4k(const char* s, u32 bytes, u32 mode,
                           u32* block_counts) {
  __attribute__((shared)) u32 smem[256];
  const u32 t = lane_tid();
  const u32 b = block_id();
  const u32 start = b * 4096U + t * 16U;
  u32 cnt = 0;
  for (u32 k = 0; k < 16U; ++k) {
    cnt += match_delim(s, bytes, start + k, mode) ? 1U : 0U;
  }
  u32 total = 0;
  (void)cta_exclusive_scan_256(cnt, t, smem, total);
  if (t == 0U) block_counts[b] = total;
}

KERNEL void compact_delim_4k(const char* s, u32 bytes, u32 mode,
                             const u32* block_offsets, u32* out_offsets) {
  __attribute__((shared)) u32 smem[256];
  const u32 t = lane_tid();
  const u32 b = block_id();
  const u32 start = b * 4096U + t * 16U;
  u32 local_idx[16];
  u32 cnt = 0;
  for (u32 k = 0; k < 16U; ++k) {
    if (match_delim(s, bytes, start + k, mode)) {
      local_idx[cnt++] = start + k;
    }
  }
  u32 total = 0;
  const u32 dst = block_offsets[b] + cta_exclusive_scan_256(cnt, t, smem, total);
  for (u32 k = 0; k < cnt; ++k) {
    out_offsets[dst + k] = local_idx[k];
  }
}

// ============================================================================
// 3. Generic Reflection-Driven Record Extraction Kernels
//    Executes `DeviceSchema` derived at C++20 compile time from `rfl::named_tuple_t<T>`.
//    layout_mode == 0: JSONL (line_ends[i] is the '\n' position; line starts at
//                      i==0 ? 0 : line_ends[i-1]+1; trailing EOF check: last '\n' == bytes-1)
//    layout_mode == 1: JSON array of objects (rec_starts[i] is '{'; checks
//                      s[0]=='[' && rec_starts[0]==1, and exact contiguous
//                      `},{` between records and `}]` at EOF!)
// ============================================================================

DEVICE bool compute_record_bounds(const char* s, u32 bytes, u32 n_rows, u32 i,
                                  u32 layout_mode, const u32* pos, u32& rstart,
                                  u32& rend) {
  if (layout_mode == 0U) {
    // JSONL: pos[i] is offset of '\n' ending row i.
    rstart = (i == 0U) ? 0U : (pos[i - 1U] + 1U);
    rend = pos[i];
    if (i + 1U == n_rows && pos[i] + 1U != bytes) return false;
    return rstart < rend;
  }
  // Single-document JSON array: pos[i] is speculative '{' start of row i.
  if (i == 0U && (bytes < 2U || s[0] != '[' || pos[0] != 1U)) return false;
  rstart = pos[i];
  if (i + 1U < n_rows) {
    const u32 nxt = pos[i + 1U];
    if (nxt < rstart + 3U || s[nxt - 1U] != ',') return false;
    rend = nxt - 1U;
  } else {
    if (bytes < rstart + 3U || s[bytes - 1U] != ']') return false;
    rend = bytes - 1U;
  }
  return true;
}

template <bool F64DevMode, int VecPass>
DEVICE void run_schema_kernel(const char* s, u32 bytes, u32 n_rows,
                              u32 layout_mode, const u32* pos,
                              const DeviceSchema* sch_ptr,
                              const u64* pow10_table, u64* u64_out,
                              DecPod* f64_pods, double* f64_vals,
                              StrSpan* str_out, u8* bool_out,
                              u32* vec_counts_or_offs, u32* vec_data,
                              u32* fail_flag) {
  const u32 i = global_tid();
  if (i >= n_rows) return;
  u32 rstart = 0, rend = 0;
  if (!compute_record_bounds(s, bytes, n_rows, i, layout_mode, pos, rstart,
                             rend)) {
    set_fail(fail_flag);
    return;
  }
  const DeviceSchema& sch = *sch_ptr;
  u64* u64_row = sch.num_u64 ? (u64_out + u64(i) * sch.num_u64) : nullptr;
  DecPod* pod_row = (!F64DevMode && sch.num_f64)
                        ? (f64_pods + u64(i) * sch.num_f64)
                        : nullptr;
  double* val_row = (F64DevMode && sch.num_f64)
                        ? (f64_vals + u64(i) * sch.num_f64)
                        : nullptr;
  StrSpan* str_row = sch.num_str ? (str_out + u64(i) * sch.num_str) : nullptr;
  u8* bool_row = sch.num_bool ? (bool_out + u64(i) * sch.num_bool) : nullptr;
  u32* vcnt = (VecPass == 0 && sch.has_u32vec) ? (vec_counts_or_offs + i) : nullptr;
  u32* vdst = (VecPass == 1 && sch.has_u32vec)
                  ? (vec_data + vec_counts_or_offs[i])
                  : nullptr;
  if (!parse_record_with_schema<F64DevMode, VecPass>(
          s, rstart, rend, sch, pow10_table, u64_row, pod_row, val_row, str_row,
          bool_row, vcnt, vdst)) {
    set_fail(fail_flag);
  }
}

KERNEL void extract_records_pod(const char* s, u32 bytes, u32 n_rows,
                                u32 layout_mode, const u32* pos,
                                const DeviceSchema* sch, const u64* pow10,
                                u64* u64_out, DecPod* f64_pods,
                                StrSpan* str_out, u8* bool_out, u32* vec_counts,
                                u32* fail_flag) {
  run_schema_kernel<false, 0>(s, bytes, n_rows, layout_mode, pos, sch, pow10,
                              u64_out, f64_pods, nullptr, str_out, bool_out,
                              vec_counts, nullptr, fail_flag);
}

KERNEL void extract_records_devf64(const char* s, u32 bytes, u32 n_rows,
                                   u32 layout_mode, const u32* pos,
                                   const DeviceSchema* sch, const u64* pow10,
                                   u64* u64_out, double* f64_vals,
                                   StrSpan* str_out, u8* bool_out,
                                   u32* vec_counts, u32* fail_flag) {
  run_schema_kernel<true, 0>(s, bytes, n_rows, layout_mode, pos, sch, pow10,
                             u64_out, nullptr, f64_vals, str_out, bool_out,
                             vec_counts, nullptr, fail_flag);
}

KERNEL void extract_records_vec_pass1(const char* s, u32 bytes, u32 n_rows,
                                      u32 layout_mode, const u32* pos,
                                      const DeviceSchema* sch, const u64* pow10,
                                      const u32* vec_offsets, u32* vec_data,
                                      u32* fail_flag) {
  run_schema_kernel<false, 1>(s, bytes, n_rows, layout_mode, pos, sch, pow10,
                              nullptr, nullptr, nullptr, nullptr, nullptr,
                              const_cast<u32*>(vec_offsets), vec_data,
                              fail_flag);
}

// ============================================================================
// 4. Batched Single-Upload Whole-Document GeoJSON Pair Extraction
//    For every compacted `[` candidate `pos[i]`, parses exact `[<f64>,<f64>]`,
//    validates contiguous link to next pair/ring, and emits a compact tag:
//      flags[i] = 0: invalid pair (host checks if candidate was outside coords,
//                    otherwise declines!)
//      flags[i] = 1: valid pair followed immediately by `,` and `pos[i+1]`
//      flags[i] = 2: valid pair ending a ring (`],[` followed immediately by `pos[i+1]`)
//      flags[i] = 3: valid pair ending feature coordinates (`]]]`); `end_byte[i]`
//                    records exact byte after the third `]`.
// ============================================================================

template <bool F64DevMode>
DEVICE void run_geo_pairs(const char* s, u32 bytes, u32 n_cand, const u32* pos,
                          const u64* pow10, DecPod* pods_out, double* vals_out,
                          u8* flags_out, u32* end_out) {
  const u32 i = global_tid();
  if (i >= n_cand) return;
  const u32 start = pos[i];
  u32 pe = 0;
  u8 host_conv_bit = 0U;
  DecPod* pod_slot = F64DevMode ? nullptr : (pods_out + u64(i) * 2U);
  double* val_slot = F64DevMode ? (vals_out + u64(i) * 2U) : nullptr;
  if constexpr (F64DevMode) {
    // Parse exact decimal pods first so pure integers (e.g. Canada's 46 integer
    // coords) or rare ties/subnormals set bit 0x80 for host canonical
    // conversion without aborting the entire batch or bypassing integer policy.
    u32 p = start;
    DecPod d0{}, d1{};
    if (p >= bytes || s[p++] != '[' || !parse_dec_wire(s, bytes, p, d0) ||
        p >= bytes || s[p++] != ',' || !parse_dec_wire(s, bytes, p, d1) ||
        p >= bytes || s[p++] != ']') {
      flags_out[i] = 0U;
      end_out[i] = 0U;
      return;
    }
    pe = p;
    if (!d0.is_fp || !d1.is_fp ||
        !eisel_lemire_f64(d0.sig, d0.exp10, d0.neg != 0U, pow10, val_slot[0]) ||
        !eisel_lemire_f64(d1.sig, d1.exp10, d1.neg != 0U, pow10, val_slot[1])) {
      host_conv_bit = 0x80U;
    }
  } else {
    if (!parse_geo_pair_wire<false>(s, bytes, start, pow10, pod_slot, nullptr,
                                    pe)) {
      flags_out[i] = 0U;
      end_out[i] = 0U;
      return;
    }
  }
  end_out[i] = pe;
  if (pe < bytes && s[pe] == ',') {
    flags_out[i] =
        (i + 1U < n_cand && pe + 1U == pos[i + 1U]) ? (1U | host_conv_bit) : 0U;
    return;
  }
  if (pe + 1U < bytes && s[pe] == ']') {
    if (pe + 3U < bytes && s[pe + 1U] == ',' && s[pe + 2U] == '[') {
      flags_out[i] = (i + 1U < n_cand && pe + 3U == pos[i + 1U])
                         ? (2U | host_conv_bit)
                         : 0U;
      return;
    }
    if (s[pe + 1U] == ']') {
      flags_out[i] = 3U | host_conv_bit;
      end_out[i] = pe + 2U;  // right past `]]]`
      return;
    }
  }
  flags_out[i] = 0U;
}

KERNEL void extract_geo_pairs_pod(const char* s, u32 bytes, u32 n_cand,
                                  const u32* pos, const u64* pow10,
                                  DecPod* pods_out, u8* flags_out,
                                  u32* end_out) {
  run_geo_pairs<false>(s, bytes, n_cand, pos, pow10, pods_out, nullptr,
                       flags_out, end_out);
}

KERNEL void extract_geo_pairs_devf64(const char* s, u32 bytes, u32 n_cand,
                                     const u32* pos, const u64* pow10,
                                     double* vals_out, u8* flags_out,
                                     u32* end_out) {
  run_geo_pairs<true>(s, bytes, n_cand, pos, pow10, nullptr, vals_out,
                      flags_out, end_out);
}
