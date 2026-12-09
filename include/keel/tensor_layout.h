#pragma once

#include "keel/core.h"
#include "keel/memory.h"
#include "keel/ref.h"

namespace keel {

/// Cache-tiled 2-D byte transpose for a column-major matrix (`rows x cols` -> `cols x rows`).
void transpose_bytes_2d(
    const void* src,
    void* dst,
    usize rows,
    usize cols,
    usize elem_size
) noexcept;

/// Permute an N-D column-major POD byte tensor where `out_dims[k] = in_dims[perm_0based[k]]`.
void permute_bytes_nd(
    const void* src,
    void* dst,
    ArrayRef<usize> in_dims,
    ArrayRef<usize> perm_0based,
    usize elem_size,
    Allocator* mr = nullptr
) noexcept;

/// Reverse slices along the middle axis of a contiguous `B x N x O` POD byte tensor.
void flip_bytes_bno(
    const void* src,
    void* dst,
    usize B,
    usize N,
    usize O,
    usize elem_size
) noexcept;

/// Copy a `B x N_src x O` contiguous POD byte tensor into a slice of a `B x N_dst x O`
/// contiguous destination tensor along the middle axis at `dst_offset`.
void concat_bytes_bno(
    const void* src,
    void* dst,
    usize B,
    usize N_src,
    usize N_dst,
    usize O,
    usize dst_offset,
    usize elem_size
) noexcept;

} // namespace keel
