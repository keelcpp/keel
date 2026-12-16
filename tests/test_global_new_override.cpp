#include "keel/keel.h"

#include <new>

namespace {

struct alignas(64) SimdAlignedWidget {
    keel::u64 lanes[8]{1, 2, 3, 4, 5, 6, 7, 8};
};

struct ViolationState {
    keel::u32 count = 0;
    keel::MemoryViolation last{};
};

bool capture_violation(const keel::MemoryViolation& v, void* ud) noexcept {
    auto* st = static_cast<ViolationState*>(ud);
    ++st->count;
    st->last = v;
    return true;
}

// Breaks compiler pointer-provenance assumptions when intentionally poking guard canaries / double-freeing in tests.
KEEL_NOINLINE void* opaque_test_ptr(void* p, keel::isize byte_offset = 0) noexcept {
    volatile keel::usize addr = reinterpret_cast<keel::usize>(p);
    const keel::usize base = addr;
    return reinterpret_cast<void*>(
        static_cast<keel::usize>(static_cast<keel::isize>(base) + byte_offset));
}

} // namespace

int main(int argc, char** argv) {
    keel::unused(argc, argv);

    ViolationState vst{};
    keel::set_memory_violation_handler(&capture_violation, &vst);

    // 1. Standard `new` / `delete`, `new[]` / `delete[]`, `nothrow`, and `alignas(64)` routed via keel
    {
        keel::LeakCheckScope scope;

        auto* single = new keel::u64(0x1122334455667788ULL);
        KEEL_ASSERT(*single == 0x1122334455667788ULL);

        auto* arr = new keel::u32[16];
        for (keel::u32 i = 0u; i < 16u; ++i) arr[i] = i * 3u;
        KEEL_ASSERT(arr[15] == 45u);

        auto* aligned = new SimdAlignedWidget();
        KEEL_ASSERT((reinterpret_cast<keel::usize>(aligned) & 63u) == 0u);
        KEEL_ASSERT(aligned->lanes[7] == 8ULL);

        auto* nt = new (std::nothrow) keel::u8[37];
        KEEL_ASSERT(nt != nullptr);

        // LeakCheckScope sees all 4 live C++ `operator new` allocations right now!
        KEEL_ASSERT(scope.check() == 4u);

        delete[] nt;
        delete aligned;
        delete[] arr;
        delete single;

        KEEL_ASSERT(scope.check() == 0u);
    }

    // 2. `NoAllocScope` catches raw third-party C++ `new`
    {
        vst.count = 0u;
        keel::u32* p = nullptr;
        {
            keel::NoAllocScope rt_guard;
            p = new keel::u32(99u);
            KEEL_ASSERT(rt_guard.violations() == 1u);
            KEEL_ASSERT(vst.count == 1u && vst.last.kind == keel::MemoryViolationKind::NoAllocViolation);
        }
        delete p;
    }

    // 3. 1-byte overflow past `new u8[19]` and double `delete` caught via `LeakCheckScope` / `FullVerify`
    {
        keel::LeakCheckScope scope(false);

        vst.count = 0u;
        auto* raw_buf = new keel::u8[19];
        auto* tail_probe = static_cast<keel::u8*>(opaque_test_ptr(raw_buf, 19));
        const keel::u8 saved_canary = *tail_probe;
        *tail_probe = static_cast<keel::u8>(saved_canary ^ 0xFFu);
        KEEL_ASSERT(!keel::validate_heap());
        KEEL_ASSERT(vst.count == 1u && vst.last.kind == keel::MemoryViolationKind::BufferOverflow);
        *tail_probe = saved_canary;
        delete[] raw_buf;

        vst.count = 0u;
        auto* dbl = new keel::u64(55ULL);
        void* second_free_target = opaque_test_ptr(dbl, 0);
        delete dbl;
        KEEL_ASSERT(vst.count == 0u);
        ::operator delete(second_free_target);
        KEEL_ASSERT(vst.count == 1u &&
                    (vst.last.kind == keel::MemoryViolationKind::DoubleFree ||
                     vst.last.kind == keel::MemoryViolationKind::InvalidFree));

        KEEL_ASSERT(scope.check() == 0u);
    }

    // 4. Double `delete` and misaligned bogus `delete` in `Off` mode and `Sampled` (GWP-ASan) mode
    //    must NEVER call raw CRT `free` or segfault on a decommitted guard page!
    {
        const keel::MemoryDiagMode prev_mode = keel::memory_diagnostics_mode();

        keel::MemoryDiagConfig off_cfg{};
        off_cfg.mode = keel::MemoryDiagMode::Off;
        keel::configure_memory_diagnostics(off_cfg);

        vst.count = 0u;
        auto* off_p = new keel::u64(0xCAFEBABEULL);
        void* off_dup = opaque_test_ptr(off_p, 0);
        delete off_p;
        KEEL_ASSERT(vst.count == 0u);
        ::operator delete(off_dup);
        KEEL_ASSERT(vst.count == 1u &&
                    (vst.last.kind == keel::MemoryViolationKind::DoubleFree ||
                     vst.last.kind == keel::MemoryViolationKind::InvalidFree));

        vst.count = 0u;
        ::operator delete(reinterpret_cast<void*>(static_cast<keel::usize>(0x13u)));
        KEEL_ASSERT(vst.count == 1u && vst.last.kind == keel::MemoryViolationKind::InvalidFree);

        keel::MemoryDiagConfig sampled_cfg{};
        sampled_cfg.mode = keel::MemoryDiagMode::Sampled;
        sampled_cfg.sample_rate = 1u;
        sampled_cfg.sampled_max_slots = 16u;
        keel::configure_memory_diagnostics(sampled_cfg);

        vst.count = 0u;
        auto* gwp_p = new keel::u64(0xDEADBEEFULL);
        void* gwp_dup = opaque_test_ptr(gwp_p, 0);
        delete gwp_p;
        KEEL_ASSERT(vst.count == 0u);
        ::operator delete(gwp_dup);
        KEEL_ASSERT(vst.count == 1u && vst.last.kind == keel::MemoryViolationKind::DoubleFree);

        keel::MemoryDiagConfig restore_cfg{};
        restore_cfg.mode = prev_mode;
        keel::configure_memory_diagnostics(restore_cfg);
    }

    keel::set_memory_violation_handler(nullptr, nullptr);
    keel::println("test_global_new_override passed");
    return 0;
}
