#include "keel/tensor_layout.h"

#include "keel/complex.h"
#include "keel/thread_pool.h"

namespace keel {

namespace {

inline constexpr usize kMaxStackTensorRank = 32u;
inline constexpr usize kLayoutParallelBytes = 256u * 1024u;
inline constexpr u32 kLayoutMaxWorkers = 6u;

template <typename Elem, usize kTile>
void transpose_tiled_2d(
    const void* src,
    void* dst,
    usize rows,
    usize cols,
    usize total_bytes
) noexcept {
    const auto* s = static_cast<const Elem*>(src);
    auto* d = static_cast<Elem*>(dst);
    const usize n_blocks = (rows + kTile - 1u) / kTile;
    const usize thresh = (total_bytes >= kLayoutParallelBytes && n_blocks >= 2u) ? usize{2} : (n_blocks + usize{1});

    keel::parallel_for(n_blocks, thresh,
        [=](usize b0, usize b1) noexcept {
            alignas(64) Elem tile[kTile][kTile + 1u];
            for (usize b = b0; b < b1; ++b) {
                const usize i0 = b * kTile;
                const usize i1 = keel::min(i0 + kTile, rows);
                const usize i_len = i1 - i0;
                for (usize j0 = 0u; j0 < cols; j0 += kTile) {
                    const usize j1 = keel::min(j0 + kTile, cols);
                    const usize j_len = j1 - j0;
                    for (usize jj = 0u; jj < j_len; ++jj) {
                        const Elem* sp = s + (j0 + jj) * rows + i0;
                        for (usize ii = 0u; ii < i_len; ++ii) {
                            tile[ii][jj] = sp[ii];
                        }
                    }
                    for (usize ii = 0u; ii < i_len; ++ii) {
                        keel::mem_copy(d + (i0 + ii) * cols + j0, &tile[ii][0], j_len * sizeof(Elem));
                    }
                }
            }
        },
        kLayoutMaxWorkers);
}

template <typename Elem, usize kTile>
void permute_blocked_nd_typed(
    const Elem* src,
    Elem* dst,
    const usize* c_dim,
    const usize* c_in_stride,
    const usize* c_out_stride,
    usize m,
    usize ax_in0,
    usize total_bytes
) noexcept {
    usize o_dim[kMaxStackTensorRank]{};
    usize o_in_stride[kMaxStackTensorRank]{};
    usize o_out_stride[kMaxStackTensorRank]{};
    usize n_outer = 0u;
    usize outer_count = 1u;
    for (usize k = 1u; k < m; ++k) {
        if (k == ax_in0) continue;
        o_dim[n_outer] = c_dim[k];
        o_in_stride[n_outer] = c_in_stride[k];
        o_out_stride[n_outer] = c_out_stride[k];
        outer_count *= c_dim[k];
        ++n_outer;
    }

    const usize d0 = c_dim[0];
    const usize d1 = c_dim[ax_in0];
    const usize s0_in = c_in_stride[0];
    const usize s1_out = c_out_stride[ax_in0];
    const usize n_tiles0 = (d0 + kTile - 1u) / kTile;
    const usize n_tiles1 = (d1 + kTile - 1u) / kTile;
    const usize total_jobs = outer_count * n_tiles0 * n_tiles1;
    const usize thresh = (total_bytes >= kLayoutParallelBytes && total_jobs >= 2u)
                             ? usize{1}
                             : (total_jobs + usize{1});

    keel::parallel_for(total_jobs, thresh,
        [=](usize j0, usize j1) noexcept {
            Elem tile[kTile][kTile + 1u];
            for (usize job = j0; job < j1; ++job) {
                const usize t1 = job % n_tiles1;
                const usize rem1 = job / n_tiles1;
                const usize t0 = rem1 % n_tiles0;
                usize rem_o = rem1 / n_tiles0;

                usize base_in = 0u;
                usize base_out = 0u;
                for (usize ok = 0u; ok < n_outer; ++ok) {
                    const usize coord = rem_o % o_dim[ok];
                    rem_o /= o_dim[ok];
                    base_in += coord * o_in_stride[ok];
                    base_out += coord * o_out_stride[ok];
                }

                const usize i0_start = t0 * kTile;
                const usize i0_len = keel::min(kTile, d0 - i0_start);
                const usize i1_start = t1 * kTile;
                const usize i1_len = keel::min(kTile, d1 - i1_start);

                for (usize a = 0u; a < i0_len; ++a) {
                    const Elem* src_row = src + base_in + (i0_start + a) * s0_in + i1_start;
                    for (usize b = 0u; b < i1_len; ++b) {
                        tile[b][a] = src_row[b];
                    }
                }
                for (usize b = 0u; b < i1_len; ++b) {
                    Elem* dst_col = dst + base_out + (i1_start + b) * s1_out + i0_start;
                    keel::mem_copy(dst_col, &tile[b][0], i0_len * sizeof(Elem));
                }
            }
        },
        kLayoutMaxWorkers);
}

void permute_odometer_nd(
    const void* src,
    void* dst,
    const usize* c_dim,
    const usize* c_in_stride,
    usize m,
    usize total_elems,
    usize elem_size,
    Allocator* mr
) noexcept {
    const auto* s = static_cast<const u8*>(src);
    auto* d = static_cast<u8*>(dst);
    usize stack_coords[kMaxStackTensorRank]{};
    usize* coords = stack_coords;
    Allocator* alloc = nullptr;
    if (m > kMaxStackTensorRank) {
        alloc = mr ? mr : default_allocator();
        coords = alloc->try_alloc_array<usize>(m);
        if (!coords) {
            return;
        }
        keel::mem_zero(coords, m * sizeof(usize));
    }

    usize src_el = 0u;
    for (usize dst_el = 0u; dst_el < total_elems; ++dst_el) {
        keel::mem_copy(d + dst_el * elem_size, s + src_el * elem_size, elem_size);
        for (usize k = 0u; k < m; ++k) {
            if (++coords[k] < c_dim[k]) {
                src_el += c_in_stride[k];
                break;
            }
            src_el -= (c_dim[k] - 1u) * c_in_stride[k];
            coords[k] = 0u;
        }
    }

    if (alloc) {
        alloc->free_array(coords, m);
    }
}

} // namespace

void transpose_bytes_2d(
    const void* src,
    void* dst,
    usize rows,
    usize cols,
    usize elem_size
) noexcept {
    if (src == nullptr || dst == nullptr || rows == 0u || cols == 0u || elem_size == 0u) {
        return;
    }
    const usize total_bytes = rows * cols * elem_size;
    if (rows == 1u || cols == 1u) {
        keel::mem_copy(dst, src, total_bytes);
        return;
    }

    switch (elem_size) {
    case 1u:
        transpose_tiled_2d<u8, 64u>(src, dst, rows, cols, total_bytes);
        return;
    case 2u:
        transpose_tiled_2d<u16, 64u>(src, dst, rows, cols, total_bytes);
        return;
    case 4u:
        transpose_tiled_2d<u32, 64u>(src, dst, rows, cols, total_bytes);
        return;
    case 8u:
        transpose_tiled_2d<u64, 32u>(src, dst, rows, cols, total_bytes);
        return;
    case 16u:
        transpose_tiled_2d<c64, 32u>(src, dst, rows, cols, total_bytes);
        return;
    default:
        break;
    }

    const auto* s = static_cast<const u8*>(src);
    auto* d = static_cast<u8*>(dst);
    for (usize i = 0u; i < rows; ++i) {
        for (usize j = 0u; j < cols; ++j) {
            keel::mem_copy(d + (i * cols + j) * elem_size, s + (j * rows + i) * elem_size, elem_size);
        }
    }
}

void permute_bytes_nd(
    const void* src,
    void* dst,
    ArrayRef<usize> in_dims,
    ArrayRef<usize> perm_0based,
    usize elem_size,
    Allocator* mr
) noexcept {
    const usize nd = in_dims.size();
    if (src == nullptr || dst == nullptr || elem_size == 0u || nd == 0u || perm_0based.size() != nd) {
        return;
    }

    usize total_elems = 1u;
    for (usize i = 0u; i < nd; ++i) {
        if (perm_0based[i] >= nd) {
            return;
        }
        total_elems *= in_dims[i];
    }
    const usize total_bytes = total_elems * elem_size;
    if (total_bytes == 0u) {
        return;
    }

    if (nd > kMaxStackTensorRank) {
        Allocator* alloc = mr ? mr : default_allocator();
        usize* in_strides = alloc->try_alloc_array<usize>(nd);
        usize* c_dim = alloc->try_alloc_array<usize>(nd);
        usize* c_in_stride = alloc->try_alloc_array<usize>(nd);
        if (!in_strides || !c_dim || !c_in_stride) {
            alloc->free_array(in_strides, nd);
            alloc->free_array(c_dim, nd);
            alloc->free_array(c_in_stride, nd);
            return;
        }
        in_strides[0] = 1u;
        for (usize i = 1u; i < nd; ++i) {
            in_strides[i] = in_strides[i - 1u] * in_dims[i - 1u];
        }
        usize m = 0u;
        for (usize k = 0u; k < nd; ++k) {
            const usize dk = in_dims[perm_0based[k]];
            if (dk <= 1u) continue;
            const usize sk = in_strides[perm_0based[k]];
            if (m > 0u && sk == c_in_stride[m - 1u] * c_dim[m - 1u]) {
                c_dim[m - 1u] *= dk;
            } else {
                c_dim[m] = dk;
                c_in_stride[m] = sk;
                ++m;
            }
        }
        if (m <= 1u) {
            keel::mem_copy(dst, src, total_bytes);
        } else {
            permute_odometer_nd(src, dst, c_dim, c_in_stride, m, total_elems, elem_size, alloc);
        }
        alloc->free_array(in_strides, nd);
        alloc->free_array(c_dim, nd);
        alloc->free_array(c_in_stride, nd);
        return;
    }

    usize in_strides[kMaxStackTensorRank]{};
    in_strides[0] = 1u;
    for (usize i = 1u; i < nd; ++i) {
        in_strides[i] = in_strides[i - 1u] * in_dims[i - 1u];
    }

    usize c_dim[kMaxStackTensorRank]{};
    usize c_in_stride[kMaxStackTensorRank]{};
    usize m = 0u;
    for (usize k = 0u; k < nd; ++k) {
        const usize dk = in_dims[perm_0based[k]];
        if (dk <= 1u) {
            continue;
        }
        const usize sk = in_strides[perm_0based[k]];
        if (m > 0u && sk == c_in_stride[m - 1u] * c_dim[m - 1u]) {
            c_dim[m - 1u] *= dk;
        } else {
            c_dim[m] = dk;
            c_in_stride[m] = sk;
            ++m;
        }
    }

    if (m <= 1u) {
        if (total_bytes >= (usize{1} << 20)) {
            const auto* s = static_cast<const u8*>(src);
            auto* d = static_cast<u8*>(dst);
            keel::parallel_for(total_bytes, usize{1} << 19,
                [s, d](usize b0, usize b1) noexcept {
                    keel::mem_copy(d + b0, s + b0, b1 - b0);
                },
                kLayoutMaxWorkers);
        } else {
            keel::mem_copy(dst, src, total_bytes);
        }
        return;
    }

    if (m == 2u && c_in_stride[1] == 1u && c_in_stride[0] == c_dim[1]) {
        transpose_bytes_2d(src, dst, c_dim[1], c_dim[0], elem_size);
        return;
    }

    usize c_out_stride[kMaxStackTensorRank]{};
    c_out_stride[0] = 1u;
    for (usize k = 1u; k < m; ++k) {
        c_out_stride[k] = c_out_stride[k - 1u] * c_dim[k - 1u];
    }

    if (c_in_stride[0] == 1u) {
        const usize col_bytes = c_dim[0] * elem_size;
        const usize outer_count = total_elems / c_dim[0];
        const auto* s = static_cast<const u8*>(src);
        auto* d = static_cast<u8*>(dst);
        const usize thresh = (total_bytes >= kLayoutParallelBytes && outer_count >= 2u)
                                 ? keel::max<usize>(1u, (64u * 1024u) / col_bytes)
                                 : (outer_count + 1u);
        keel::parallel_for(outer_count, thresh,
            [=](usize o0, usize o1) noexcept {
                for (usize o = o0; o < o1; ++o) {
                    usize rem = o;
                    usize src_el = 0u;
                    for (usize k = 1u; k < m; ++k) {
                        const usize ck = rem % c_dim[k];
                        rem /= c_dim[k];
                        src_el += ck * c_in_stride[k];
                    }
                    keel::mem_copy(d + o * col_bytes, s + src_el * elem_size, col_bytes);
                }
            },
            kLayoutMaxWorkers);
        return;
    }

    if (m == 3u && c_in_stride[1] == 1u && c_in_stride[0] == c_dim[1] &&
        c_in_stride[2] == c_dim[0] * c_dim[1]) {
        const usize in_r = c_dim[1];
        const usize in_c = c_dim[0];
        const usize pages = c_dim[2];
        const usize page_bytes = in_r * in_c * elem_size;
        const auto* s = static_cast<const u8*>(src);
        auto* d = static_cast<u8*>(dst);
        if (pages == 1u || page_bytes >= kLayoutParallelBytes) {
            for (usize pp = 0u; pp < pages; ++pp) {
                transpose_bytes_2d(s + pp * page_bytes, d + pp * page_bytes, in_r, in_c, elem_size);
            }
            return;
        }
    }

    usize ax_in0 = 0u;
    for (usize k = 1u; k < m; ++k) {
        if (c_in_stride[k] == 1u) {
            ax_in0 = k;
            break;
        }
    }
    if (ax_in0 > 0u) {
        switch (elem_size) {
        case 1u:
            permute_blocked_nd_typed<u8, 64u>(
                static_cast<const u8*>(src), static_cast<u8*>(dst),
                c_dim, c_in_stride, c_out_stride, m, ax_in0, total_bytes);
            return;
        case 2u:
            permute_blocked_nd_typed<u16, 64u>(
                static_cast<const u16*>(src), static_cast<u16*>(dst),
                c_dim, c_in_stride, c_out_stride, m, ax_in0, total_bytes);
            return;
        case 4u:
            permute_blocked_nd_typed<u32, 64u>(
                static_cast<const u32*>(src), static_cast<u32*>(dst),
                c_dim, c_in_stride, c_out_stride, m, ax_in0, total_bytes);
            return;
        case 8u:
            permute_blocked_nd_typed<u64, 32u>(
                static_cast<const u64*>(src), static_cast<u64*>(dst),
                c_dim, c_in_stride, c_out_stride, m, ax_in0, total_bytes);
            return;
        case 16u:
            permute_blocked_nd_typed<c64, 32u>(
                static_cast<const c64*>(src), static_cast<c64*>(dst),
                c_dim, c_in_stride, c_out_stride, m, ax_in0, total_bytes);
            return;
        default:
            break;
        }
    }

    permute_odometer_nd(src, dst, c_dim, c_in_stride, m, total_elems, elem_size, mr);
}

void flip_bytes_bno(
    const void* src,
    void* dst,
    usize B,
    usize N,
    usize O,
    usize elem_size
) noexcept {
    if (src == nullptr || dst == nullptr || elem_size == 0u || B == 0u || N == 0u || O == 0u) {
        return;
    }
    const usize total_bytes = O * N * B * elem_size;
    if (N <= 1u) {
        keel::mem_copy(dst, src, total_bytes);
        return;
    }

    const auto* s = static_cast<const u8*>(src);
    auto* d = static_cast<u8*>(dst);
    const usize slice_bytes = B * elem_size;

    if (total_bytes >= kLayoutParallelBytes && O >= 2u) {
        keel::parallel_for(O, 1u,
            [=](usize o0, usize o1) noexcept {
                for (usize o = o0; o < o1; ++o) {
                    const usize outer_base = o * N * slice_bytes;
                    for (usize i = 0u; i < N; ++i) {
                        keel::mem_copy(
                            d + outer_base + i * slice_bytes,
                            s + outer_base + (N - 1u - i) * slice_bytes,
                            slice_bytes);
                    }
                }
            },
            kLayoutMaxWorkers);
    } else if (total_bytes >= kLayoutParallelBytes && N >= 2u) {
        keel::parallel_for(N, 1u,
            [=](usize i0, usize i1) noexcept {
                for (usize o = 0u; o < O; ++o) {
                    const usize outer_base = o * N * slice_bytes;
                    for (usize i = i0; i < i1; ++i) {
                        keel::mem_copy(
                            d + outer_base + i * slice_bytes,
                            s + outer_base + (N - 1u - i) * slice_bytes,
                            slice_bytes);
                    }
                }
            },
            kLayoutMaxWorkers);
    } else {
        for (usize o = 0u; o < O; ++o) {
            const usize outer_base = o * N * slice_bytes;
            for (usize i = 0u; i < N; ++i) {
                keel::mem_copy(
                    d + outer_base + i * slice_bytes,
                    s + outer_base + (N - 1u - i) * slice_bytes,
                    slice_bytes);
            }
        }
    }
}

void concat_bytes_bno(
    const void* src,
    void* dst,
    usize B,
    usize N_src,
    usize N_dst,
    usize O,
    usize dst_offset,
    usize elem_size
) noexcept {
    if (src == nullptr || dst == nullptr || elem_size == 0u ||
        B == 0u || N_src == 0u || N_dst == 0u || O == 0u) {
        return;
    }
    if (dst_offset > N_dst || N_src > N_dst - dst_offset) {
        return;
    }

    const usize block_bytes = N_src * B * elem_size;
    if (O == 1u) {
        const auto* s = static_cast<const u8*>(src);
        auto* d = static_cast<u8*>(dst) + dst_offset * B * elem_size;
        keel::mem_copy(d, s, block_bytes);
        return;
    }

    const auto* s = static_cast<const u8*>(src);
    auto* d = static_cast<u8*>(dst);
    const usize src_outer_bytes = block_bytes;
    const usize dst_outer_bytes = N_dst * B * elem_size;
    const usize dst_off_bytes = dst_offset * B * elem_size;
    const usize total_bytes = O * block_bytes;

    if (total_bytes >= kLayoutParallelBytes && O >= 2u) {
        keel::parallel_for(O, 1u,
            [=](usize o0, usize o1) noexcept {
                for (usize o = o0; o < o1; ++o) {
                    keel::mem_copy(
                        d + o * dst_outer_bytes + dst_off_bytes,
                        s + o * src_outer_bytes,
                        block_bytes);
                }
            },
            kLayoutMaxWorkers);
    } else {
        for (usize o = 0u; o < O; ++o) {
            keel::mem_copy(
                d + o * dst_outer_bytes + dst_off_bytes,
                s + o * src_outer_bytes,
                block_bytes);
        }
    }
}

} // namespace keel
