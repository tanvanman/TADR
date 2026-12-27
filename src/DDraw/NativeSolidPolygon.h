#pragma once
#include "NativeStockDraws.h"
#include <array>
#include <cstring>
#include <mutex>

namespace NativeSolidPolygon
{
    using Target = NativeStockDraws::Target;
    using Kernel = void (__stdcall*)(Target*, const LONG*, int, BYTE);

    struct Command
    {
        Kernel kernel = nullptr;
        std::array<LONG, 8> points{};
        unsigned count = 0;
        BYTE color = 0;
        std::once_flag ready;
        bool painted = false;
    };

    inline bool RetailKernelMatches()
    {
        // Verify the complete non-null-target polygon routine, its clip
        // reader, and stack probe. The null-target path is never invoked.
        struct Code { DWORD start, length; uint64_t checksum; };
        constexpr Code expected[] = {
            {0x4C0330, 0x478, 0x7d1e08515930364full},
            {0x4C6AE0, 0x24, 0x18e03d44e14cc643ull},
            {0x4E4B20, 0x2f, 0x7c52c4c6f72c1a6cull}
        };
        __try
        {
            for (const auto& code : expected)
            {
                const BYTE* bytes = reinterpret_cast<const BYTE*>(code.start);
                uint64_t hash = 14695981039346656037ull;
                for (DWORD i = 0; i < code.length; ++i)
                    hash = (hash ^ bytes[i]) * 1099511628211ull;
                if (hash != code.checksum) return false;
            }
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    inline bool Rasterize(const Command& command, BYTE* pixels, int width, int height, BYTE key)
    {
        __try
        {
            memset(pixels, key, size_t(width) * height);
            Target target{width, height, width, pixels, {}, {0, 0, width - 1, height - 1}, 0};
            command.kernel(&target, command.points.data(), command.count, command.color);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
}
