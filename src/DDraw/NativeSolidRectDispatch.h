#pragma once
#include <Windows.h>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Pure-integer x86 entry preflights with ZERO fxsave/fxrstor, ZERO GetLastError/
// SetLastError, ZERO SEH, and ZERO C++ calls on the hot bypass paths.
// Preserves every GPR, EFLAGS (including DF), ESP, LastError, x87, and XMM0..7.
namespace NativeSolidRectDispatch
{
    struct State
    {
        volatile LONG active;           // +0  : 1 when tracked & packed ownership valid (pre-copy or zero-offset post-copy)
        DWORD threadId;                 // +4  : composing thread ID
        uintptr_t pixels;               // +8  : active tracked surface base (g_tracking.pixels or g_tracking.display)
        DWORD surfaceBytes;             // +12 : pitch * height of tracked surface
        int pitch;                      // +16 : pitch of tracked surface
        LONG width;                     // +20 : canvas width
        LONG height;                    // +24 : canvas height
        const DWORD* ownerWords;        // +28 : WorldCoverageBits::Data()
        DWORD ownerPitchBytes;          // +32 : WorldCoverageBits::Pitch() * 4
        volatile DWORD fastBypasses;    // +36 : fast rect bypass counter
        volatile LONG gafFastActive;    // +40 : 1 when pre-copy, !retain, !subject, stockNano.count==0, active==1
        volatile LONG retainGafActive;  // +44 : 1 when retainFrame confirmed & pre-FrameLocked (OmitRetainedWorldSprite)
        volatile DWORD gafFastBypasses; // +48 : fast GAF bypass/skip counter
    };
    static_assert(offsetof(State, active) == 0 && offsetof(State, threadId) == 4 &&
        offsetof(State, pixels) == 8 && offsetof(State, surfaceBytes) == 12 &&
        offsetof(State, pitch) == 16 && offsetof(State, width) == 20 &&
        offsetof(State, height) == 24 && offsetof(State, ownerWords) == 28 &&
        offsetof(State, ownerPitchBytes) == 32 && offsetof(State, fastBypasses) == 36 &&
        offsetof(State, gafFastActive) == 40 && offsetof(State, retainGafActive) == 44 &&
        offsetof(State, gafFastBypasses) == 48,
        "NativeSolidRectDispatch::State layout");

    // SolidRect (0x4BF6F0) and Rect calls taking stdcall(Target* target, RECT* rect, ...).
    // When offscreenRetZero is true (verified for retail 0x4BF6F0 SolidRect), a rect
    // completely clipped out against target->clip returns EAX=0 with RET 12 directly,
    // bypassing even the stock C++ clipping routine.
    // When skipSolidRectCallers is true (verified for retail 0x4CCDEA called from
    // 0x4BF6F0 at 0x4BF754/0x4BF790), calls originating inside SolidRect bypass
    // immediately so filled nanospray/rect draws are never double-observed or
    // misclassified as conservative writes.
    inline BYTE* Create(State* state, const void* bypass, const void* slowObserve,
        bool offscreenRetZero = false, bool skipSolidRectCallers = false)
    {
        if (!state || !bypass || !slowObserve) return nullptr;
        BYTE* code = static_cast<BYTE*>(VirtualAlloc(nullptr, 1024, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!code) return nullptr;
        unsigned n = 0;
        const DWORD s = reinterpret_cast<DWORD>(state);
        auto b = [&](BYTE v) { code[n++] = v; };
        auto w = [&](DWORD v) { memcpy(code + n, &v, 4); n += 4; };
        auto jmp = [&](const void* target) { b(0xE9); w(reinterpret_cast<DWORD>(target) - reinterpret_cast<DWORD>(code + n + 4)); };
        unsigned slow0Patches[4] = {}, slow0Count = 0;
        unsigned slow3Patches[24] = {}, slow3Count = 0;
        unsigned slow6Patches[12] = {}, slow6Count = 0;
        unsigned bypass0Patches[4] = {}, bypass0Count = 0;
        unsigned bypass1Patches[4] = {}, bypass1Count = 0;
        unsigned bypass3Patches[12] = {}, bypass3Count = 0;
        unsigned offscreenPatches[8] = {}, offscreenCount = 0;
        auto jcc = [&](BYTE cc, unsigned* list, unsigned& count) { b(0x0F); b(cc); list[count++] = n; w(0); };
        auto patch = [&](unsigned* list, unsigned count)
        {
            for (unsigned i = 0; i < count; ++i)
                *reinterpret_cast<DWORD*>(code + list[i]) = n - list[i] - 4;
        };

        // Entry: [esp+0]=ret, [esp+4]=target, [esp+8]=rect
        b(0x9C); // pushfd (now [esp+4]=ret)
        if (skipSolidRectCallers)
        {
            b(0x81); b(0x7C); b(0x24); b(4); w(0x004BF759u); // cmp dword ptr [esp+4], 0x4BF759
            jcc(0x84, bypass0Patches, bypass0Count);
            b(0x81); b(0x7C); b(0x24); b(4); w(0x004BF795u); // cmp dword ptr [esp+4], 0x4BF795
            jcc(0x84, bypass0Patches, bypass0Count);
        }
        b(0x83); b(0x3D); w(s + 0); b(0); // cmp dword ptr [state.active], 0
        jcc(0x84, slow0Patches, slow0Count);

        b(0x50); // push eax
        b(0x64); b(0xA1); w(0x24); // mov eax, fs:[0x24]
        b(0x3B); b(0x05); w(s + 4); // cmp eax, [state.threadId]
        jcc(0x85, bypass1Patches, bypass1Count);

        b(0x51); b(0x52); // push ecx; push edx
        b(0x8B); b(0x4C); b(0x24); b(20); // mov ecx, [esp+20] (target)
        b(0x81); b(0xF9); w(0x10000);
        jcc(0x82, slow3Patches, slow3Count);

        b(0x8B); b(0x41); b(8); // target->pitch
        b(0x3B); b(0x05); w(s + 16);
        jcc(0x85, bypass3Patches, bypass3Count);

        b(0x8B); b(0x41); b(12); // target->pixels
        b(0x2B); b(0x05); w(s + 8);
        b(0x3B); b(0x05); w(s + 12);
        jcc(0x83, bypass3Patches, bypass3Count);
        b(0x85); b(0xC0);
        jcc(0x85, slow3Patches, slow3Count);

        b(0x8B); b(0x54); b(0x24); b(24); // mov edx, [esp+24] (rect)
        b(0x81); b(0xFA); w(0x10000);
        jcc(0x82, slow3Patches, slow3Count);

        // Validate rect coordinates in [-32768, 32767] and non-inverted.
        b(0x8B); b(0x02); // left
        b(0x3D); w(0xFFFF8000u); jcc(0x8C, slow3Patches, slow3Count);
        b(0x3B); b(0x42); b(8); jcc(0x8F, slow3Patches, slow3Count);
        b(0x81); b(0x7A); b(8); w(32767); jcc(0x8F, slow3Patches, slow3Count);

        b(0x8B); b(0x42); b(4); // top
        b(0x3D); w(0xFFFF8000u); jcc(0x8C, slow3Patches, slow3Count);
        b(0x3B); b(0x42); b(12); jcc(0x8F, slow3Patches, slow3Count);
        b(0x81); b(0x7A); b(12); w(32767); jcc(0x8F, slow3Patches, slow3Count);

        // Validate target->clip in [0, width) x [0, height) and reject offscreen rects.
        unsigned* offList = offscreenRetZero ? offscreenPatches : bypass3Patches;
        unsigned& offCount = offscreenRetZero ? offscreenCount : bypass3Count;

        b(0x8B); b(0x41); b(28); // clip.left
        b(0x85); b(0xC0); jcc(0x88, slow3Patches, slow3Count);
        b(0x3B); b(0x41); b(36); jcc(0x8F, slow3Patches, slow3Count);
        b(0x39); b(0x42); b(8); jcc(0x8C, offList, offCount); // right < clipL

        b(0x8B); b(0x41); b(36); // clip.right
        b(0x3B); b(0x05); w(s + 20); jcc(0x8D, slow3Patches, slow3Count);
        b(0x39); b(0x02); jcc(0x8F, offList, offCount); // left > clipR

        b(0x8B); b(0x41); b(32); // clip.top
        b(0x85); b(0xC0); jcc(0x88, slow3Patches, slow3Count);
        b(0x3B); b(0x41); b(40); jcc(0x8F, slow3Patches, slow3Count);
        b(0x39); b(0x42); b(12); jcc(0x8C, offList, offCount); // bottom < clipT

        b(0x8B); b(0x41); b(40); // clip.bottom
        b(0x3B); b(0x05); w(s + 24); jcc(0x8D, slow3Patches, slow3Count);
        b(0x39); b(0x42); b(4); jcc(0x8F, offList, offCount); // top > clipB

        // Onscreen rect: fast check ownership bits for rects inside canvas,
        // single 32-bit word horizontally, and <= 4 rows tall.
        b(0x8B); b(0x02); // left
        b(0x85); b(0xC0); jcc(0x88, slow3Patches, slow3Count);
        b(0x8B); b(0x4A); b(8); // right
        b(0x3B); b(0x0D); w(s + 20); jcc(0x8D, slow3Patches, slow3Count);

        b(0x53); b(0x56); b(0x57); // push ebx; push esi; push edi
        b(0x8B); b(0xD8); b(0xC1); b(0xEB); b(5); // ebx = left >> 5
        b(0x8B); b(0xF1); b(0xC1); b(0xEE); b(5); // esi = right >> 5
        b(0x3B); b(0xDE); jcc(0x85, slow6Patches, slow6Count);

        b(0x8B); b(0x72); b(4); // esi = top
        b(0x85); b(0xF6); jcc(0x88, slow6Patches, slow6Count);
        b(0x8B); b(0x52); b(12); // edx = bottom
        b(0x3B); b(0x15); w(s + 24); jcc(0x8D, slow6Patches, slow6Count);
        b(0x2B); b(0xD6); // bottom - top
        b(0x83); b(0xFA); b(3); jcc(0x87, slow6Patches, slow6Count);

        b(0x8B); b(0xFA); // edi = bottom - top (0..3)
        b(0x8B); b(0xD1); // edx = right
        b(0x8B); b(0xC8); // ecx = left
        b(0xB8); w(0xFFFFFFFFu); b(0xD3); b(0xE0); // eax = ~0u << (left&31)
        b(0xB9); w(31); b(0x83); b(0xE2); b(31); b(0x2B); b(0xCA); // cl = 31-(right&31)
        b(0xBA); w(0xFFFFFFFFu); b(0xD3); b(0xEA); // edx = ~0u >> cl
        b(0x23); b(0xC2); // eax = mask

        b(0x0F); b(0xAF); b(0x35); w(s + 32); // esi *= ownerPitchBytes
        b(0xC1); b(0xE3); b(2); // ebx *= 4
        b(0x03); b(0xDE); // ebx += esi
        b(0x03); b(0x1D); w(s + 28); // ebx += ownerWords
        b(0x8B); b(0x0D); w(s + 32); // ecx = ownerPitchBytes

        const unsigned loopTop = n;
        b(0x85); b(0x03); // test [ebx], eax
        jcc(0x85, slow6Patches, slow6Count);
        b(0x03); b(0xD9); // add ebx, ecx
        b(0x4F); // dec edi
        b(0x79); b(static_cast<BYTE>(static_cast<int>(loopTop) - static_cast<int>(n + 1)));

        b(0xFF); b(0x05); w(s + 36); // inc fastBypasses
        b(0x5F); b(0x5E); b(0x5B); b(0x5A); b(0x59); b(0x58); b(0x9D); jmp(bypass);

        if (offscreenRetZero)
        {
            patch(offscreenPatches, offscreenCount);
            b(0xFF); b(0x05); w(s + 36); // inc fastBypasses
            b(0x5A); b(0x59); // pop edx; pop ecx
            b(0x83); b(0xC4); b(4); // add esp, 4 (discard saved eax)
            b(0x9D); // popfd (flags restored; mov eax,0 does not touch flags)
            b(0xB8); w(0); // mov eax, 0
            b(0xC2); b(12); b(0); // ret 12
        }

        patch(bypass3Patches, bypass3Count);
        b(0xFF); b(0x05); w(s + 36);
        b(0x5A); b(0x59); b(0x58); b(0x9D); jmp(bypass);

        patch(bypass1Patches, bypass1Count);
        b(0x58); b(0x9D); jmp(bypass);

        if (skipSolidRectCallers)
        {
            patch(bypass0Patches, bypass0Count);
            b(0x9D); jmp(bypass);
        }

        patch(slow6Patches, slow6Count);
        b(0x5F); b(0x5E); b(0x5B); b(0x5A); b(0x59); b(0x58); b(0x9D); jmp(slowObserve);

        patch(slow3Patches, slow3Count);
        b(0x5A); b(0x59); b(0x58); b(0x9D); jmp(slowObserve);

        patch(slow0Patches, slow0Count);
        b(0x9D); jmp(slowObserve);

        DWORD old = 0;
        if (n > 1024 || !VirtualProtect(code, 1024, PAGE_EXECUTE_READ, &old))
        {
            VirtualFree(code, 0, MEM_RELEASE);
            return nullptr;
        }
        FlushInstructionCache(GetCurrentProcess(), code, n);
        return code;
    }

    // Pure-integer entry preflight for TA's 4 particle-sprite virtual draw methods
    // (thiscall: ECX = particle system*, [ecx+0x10]=first, [ecx+0x14]=last).
    // Bypasses X86InlineHookRouter/fxsave/QPC in ~3 ns whenever there is no active
    // candidate, the frame is retained, or the particle vector is empty (first==last).
    inline BYTE* CreateParticleEmptyGate(const volatile LONG* candidateGate, const volatile LONG* retainGate,
        const void* bypass, const void* slowObserve)
    {
        if (!candidateGate || !retainGate || !bypass || !slowObserve) return nullptr;
        BYTE* code = static_cast<BYTE*>(VirtualAlloc(nullptr, 128, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!code) return nullptr;
        unsigned n = 0;
        auto b = [&](BYTE v) { code[n++] = v; };
        auto w = [&](DWORD v) { memcpy(code + n, &v, 4); n += 4; };
        auto jmp = [&](const void* target) { b(0xE9); w(reinterpret_cast<DWORD>(target) - reinterpret_cast<DWORD>(code + n + 4)); };
        unsigned bypassPatches[6] = {}, bypassCount = 0;
        auto jcc = [&](BYTE cc) { b(0x0F); b(cc); bypassPatches[bypassCount++] = n; w(0); };

        b(0x9C); // pushfd
        b(0x83); b(0x3D); w(reinterpret_cast<DWORD>(candidateGate)); b(0); jcc(0x84); // je bypass
        b(0x83); b(0x3D); w(reinterpret_cast<DWORD>(retainGate)); b(0); jcc(0x85); // jne bypass
        b(0x81); b(0xF9); w(0x10000); jcc(0x82); // cmp ecx, 0x10000; jb bypass
        b(0x50); // push eax
        b(0x8B); b(0x41); b(0x10); // mov eax, [ecx+0x10] (span.first)
        b(0x3B); b(0x41); b(0x14); // cmp eax, [ecx+0x14] (span.last)
        b(0x58); // pop eax (does not affect EFLAGS)
        jcc(0x84); // je bypass (empty particle vector!)
        b(0x9D); jmp(slowObserve);

        for (unsigned i = 0; i < bypassCount; ++i)
            *reinterpret_cast<DWORD*>(code + bypassPatches[i]) = n - bypassPatches[i] - 4;
        b(0x9D); jmp(bypass);

        DWORD old = 0;
        if (n > 128 || !VirtualProtect(code, 128, PAGE_EXECUTE_READ, &old))
        {
            VirtualFree(code, 0, MEM_RELEASE);
            return nullptr;
        }
        FlushInstructionCache(GetCurrentProcess(), code, n);
        return code;
    }

    // Pure-integer entry preflight for Keyed (0x4B7F90), Tinted (0x4B8500), and
    // LightGaf (0x4B8EC0): stdcall(Target* target, Gaf* frame, int x, int y).
    // Handles:
    //  1. Retained-frame world sprites (retainGafActive != 0) -> instant RET 16 (~7 ns)
    //  2. Untracked surfaces -> instant jmp bypass (~5 ns)
    //  3. Clip-offscreen sprites -> instant jmp bypass (~8 ns)
    //  4. Onscreen sprites <= 64 rows & <= 2 DWORDs wide with zero ownership -> jmp bypass (~15 ns)
    // Everything else falls straight through to slowObserve (NativeGafDispatch).
    inline BYTE* CreateGafFastGate(State* state, const void* bypass, const void* slowObserve, bool isLightGaf, DWORD cursorCaller = 0)
    {
        if (!state || !bypass || !slowObserve) return nullptr;
        BYTE* code = static_cast<BYTE*>(VirtualAlloc(nullptr, 1024, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!code) return nullptr;
        unsigned n = 0;
        const DWORD s = reinterpret_cast<DWORD>(state);
        auto b = [&](BYTE v) { code[n++] = v; };
        auto w = [&](DWORD v) { memcpy(code + n, &v, 4); n += 4; };
        auto jmp = [&](const void* target) { b(0xE9); w(reinterpret_cast<DWORD>(target) - reinterpret_cast<DWORD>(code + n + 4)); };
        unsigned slow0[4] = {}, slow0N = 0;
        unsigned slow3[28] = {}, slow3N = 0;
        unsigned slow6[16] = {}, slow6N = 0;
        unsigned byp1[4] = {}, byp1N = 0;
        unsigned byp3[12] = {}, byp3N = 0;
        unsigned ret16_3[4] = {}, ret16_3N = 0;
        auto jcc = [&](BYTE cc, unsigned* list, unsigned& count) { b(0x0F); b(cc); list[count++] = n; w(0); };
        auto patch = [&](unsigned* list, unsigned count)
        {
            for (unsigned i = 0; i < count; ++i)
                *reinterpret_cast<DWORD*>(code + list[i]) = n - list[i] - 4;
        };

        // Entry: [esp+0]=ret, [esp+4]=target, [esp+8]=gaf, [esp+12]=x, [esp+16]=y
        b(0x9C); // pushfd -> +0=eflags, +4=ret, +8=target, +12=gaf, +16=x, +20=y
        b(0x50); // push eax -> +0=eax, +4=eflags, +8=ret, +12=target, +16=gaf, +20=x, +24=y
        b(0x8B); b(0x05); w(s + 40); // mov eax, [state.gafFastActive]
        b(0x0B); b(0x05); w(s + 44); // or  eax, [state.retainGafActive]
        b(0x85); b(0xC0); // test eax, eax
        // If neither active -> pop eax; popfd; jmp slowObserve
        unsigned neitherSlow = 0;
        b(0x0F); b(0x84); neitherSlow = n; w(0);

        // Check threadId
        b(0x64); b(0xA1); w(0x24);
        b(0x3B); b(0x05); w(s + 4);
        jcc(0x85, byp1, byp1N);

        // Check caller outside [0x459200..0x4597E0] (unit body/shadow callers use observer)
        b(0x8B); b(0x44); b(0x24); b(8); // mov eax, [esp+8] (ret)
        b(0x2D); w(0x459200u); // sub eax, 0x459200
        b(0x3D); w(0x5E0u); // cmp eax, 0x5E0
        unsigned bodyCallerSlow = 0;
        b(0x0F); b(0x86); bodyCallerSlow = n; w(0); // jbe slow1
        unsigned cursorCallerSlow = 0;
        if (cursorCaller)
        {
            // Main-thread engine cursor blit (0x4C687D -> ret 0x4C6882) must always
            // reach the observer regardless of unit overlap or frame retention.
            b(0x81); b(0x7C); b(0x24); b(8); w(cursorCaller); // cmp dword ptr [esp+8], cursorCaller
            b(0x0F); b(0x84); cursorCallerSlow = n; w(0); // je slow1
        }

        b(0x51); b(0x52); // push ecx; push edx -> +0=edx, +4=ecx, +8=eax, +12=eflags, +16=ret, +20=target, +24=gaf, +28=x, +32=y
        b(0x8B); b(0x4C); b(0x24); b(20); // ecx = target
        b(0x81); b(0xF9); w(0x10000); jcc(0x82, slow3, slow3N);
        b(0x8B); b(0x54); b(0x24); b(24); // edx = gaf
        b(0x81); b(0xFA); w(0x10000); jcc(0x82, slow3, slow3N);

        // Validate GAF: subimages&0xFF==0, width<=8192, height<=8192, (w&&h -> color!=0)
        b(0xF6); b(0x42); b(10); b(0xFF); // test byte ptr [edx+10], 0xFF
        jcc(0x85, slow3, slow3N);
        b(0x0F); b(0xB7); b(0x02); // movzx eax, word ptr [edx+0] (width)
        b(0x3D); w(8192); jcc(0x87, slow3, slow3N);
        b(0x0F); b(0xB7); b(0x42); b(2); // movzx eax, word ptr [edx+2] (height)
        b(0x3D); w(8192); jcc(0x87, slow3, slow3N);
        // Check color != 0 when width && height
        b(0x66); b(0x83); b(0x3A); b(0); // cmp word ptr [edx+0], 0
        unsigned zeroDimOk = 0;
        b(0x74); zeroDimOk = n; b(0);
        b(0x85); b(0xC0); // test eax, eax (height)
        unsigned zeroDimOk2 = 0;
        b(0x74); zeroDimOk2 = n; b(0);
        b(0x83); b(0x7A); b(16); b(0); // cmp dword ptr [edx+16], 0 (color)
        jcc(0x84, slow3, slow3N);
        code[zeroDimOk] = static_cast<BYTE>(n - zeroDimOk - 1);
        code[zeroDimOk2] = static_cast<BYTE>(n - zeroDimOk2 - 1);

        // Branch A: retained frame fast RET 16
        b(0x83); b(0x3D); w(s + 44); b(0); // cmp [state.retainGafActive], 0
        unsigned notRetain = 0;
        b(0x0F); b(0x84); notRetain = n; w(0);
        // Check target->pitch == state.pitch && target->pixels in [state.pixels, +surfaceBytes)
        b(0x8B); b(0x41); b(8); b(0x3B); b(0x05); w(s + 16); jcc(0x85, slow3, slow3N);
        b(0x8B); b(0x41); b(12); b(0x2B); b(0x05); w(s + 8); b(0x3B); b(0x05); w(s + 12); jcc(0x83, slow3, slow3N);
        // Left-sidebar HUD guard: (target->width < 640 || target->clip.left >= 128)
        b(0x81); b(0x39); w(640); // cmp dword ptr [ecx+0], 640
        jcc(0x82, ret16_3, ret16_3N); // jb ret16 (unsigned < 640)
        b(0x81); b(0x79); b(28); w(128); // cmp dword ptr [ecx+28], 128
        jcc(0x8D, ret16_3, ret16_3N); // jge ret16
        // Inside left sidebar -> let slow observer handle!
        b(0xE9); slow3[slow3N++] = n; w(0);

        // Branch B: active capture non-overlapping bypass
        *reinterpret_cast<DWORD*>(code + notRetain) = n - notRetain - 4;
        b(0x83); b(0x3D); w(s + 40); b(0); // cmp [state.gafFastActive], 0
        jcc(0x84, slow3, slow3N);
        // Check target->pitch & target->pixels (untracked -> bypass immediately!)
        b(0x8B); b(0x41); b(8); b(0x3B); b(0x05); w(s + 16); jcc(0x85, byp3, byp3N);
        b(0x8B); b(0x41); b(12); b(0x2B); b(0x05); w(s + 8); b(0x3B); b(0x05); w(s + 12); jcc(0x83, byp3, byp3N);
        b(0x85); b(0xC0); jcc(0x85, slow3, slow3N); // sub-surface offset -> slow3

        if (isLightGaf)
        {
            // LightGaf >= 256 pixels can be captured independently -> slow3
            b(0x53); // push ebx
            b(0x0F); b(0xB7); b(0x02); // eax = width
            b(0x0F); b(0xB7); b(0x5A); b(2); // ebx = height
            b(0x0F); b(0xAF); b(0xC3); // imul eax, ebx
            b(0x5B); // pop ebx
            b(0x3D); w(256); // cmp eax, 256
            jcc(0x83, slow3, slow3N); // jae slow3
        }

        // Validate target->clip in [0..width-1] x [0..height-1]
        b(0x8B); b(0x41); b(28); b(0x85); b(0xC0); jcc(0x88, slow3, slow3N); // clipL >= 0
        b(0x3B); b(0x41); b(36); jcc(0x8F, slow3, slow3N); // clipL <= clipR
        b(0x8B); b(0x41); b(36); b(0x3B); b(0x05); w(s + 20); jcc(0x8D, slow3, slow3N); // clipR < width
        b(0x8B); b(0x41); b(32); b(0x85); b(0xC0); jcc(0x88, slow3, slow3N); // clipT >= 0
        b(0x3B); b(0x41); b(40); jcc(0x8F, slow3, slow3N); // clipT <= clipB
        b(0x8B); b(0x41); b(40); b(0x3B); b(0x05); w(s + 24); jcc(0x8D, slow3, slow3N); // clipB < height

        // Compute x0 = args[3] - hotX, y0 = args[4] - hotY, validate [-16384..16384], clamp to clip
        b(0x53); b(0x56); b(0x57); // push ebx; push esi; push edi -> stack +12 (x at +40, y at +44)
        b(0x0F); b(0xBF); b(0x5A); b(4); // movsx ebx, word ptr [edx+4] (hotX)
        b(0x8B); b(0x44); b(0x24); b(40); // mov eax, [esp+40] (x)
        b(0x2B); b(0xC3); // eax = x0 = x - hotX
        b(0x3D); w(0xFFFFC000u); jcc(0x8C, slow6, slow6N); // < -16384
        b(0x3D); w(16384); jcc(0x8F, slow6, slow6N); // > 16384
        b(0x0F); b(0xB7); b(0x1A); // movzx ebx, word ptr [edx+0] (width)
        b(0x03); b(0xD8); // ebx = x1 = x0 + width (exclusive)

        // Clamp x0, x1 against clip.left and clip.right+1
        b(0x8B); b(0x71); b(28); // esi = clipL
        b(0x3B); b(0xC6); // cmp x0, clipL
        unsigned x0Ok = 0; b(0x7D); x0Ok = n; b(0);
        b(0x8B); b(0xC6); // x0 = clipL
        code[x0Ok] = static_cast<BYTE>(n - x0Ok - 1);

        b(0x8B); b(0x71); b(36); b(0x46); // esi = clipR + 1
        b(0x3B); b(0xDE); // cmp x1, clipR+1
        unsigned x1Ok = 0; b(0x7E); x1Ok = n; b(0);
        b(0x8B); b(0xDE); // x1 = clipR + 1
        code[x1Ok] = static_cast<BYTE>(n - x1Ok - 1);

        b(0x3B); b(0xC3); // cmp x0, x1
        unsigned byp6[4] = {}, byp6N = 0;
        jcc(0x8D, byp6, byp6N); // jge byp6 (completely offscreen horizontally!)

        // Compute y0 = y - hotY, y1 = y0 + height
        b(0x0F); b(0xBF); b(0x72); b(6); // movsx esi, word ptr [edx+6] (hotY)
        b(0x8B); b(0x7C); b(0x24); b(44); // mov edi, [esp+44] (y)
        b(0x2B); b(0xFE); // edi = y0
        b(0x81); b(0xFF); w(0xFFFFC000u); jcc(0x8C, slow6, slow6N);
        b(0x81); b(0xFF); w(16384); jcc(0x8F, slow6, slow6N);
        b(0x0F); b(0xB7); b(0x72); b(2); // movzx esi, word ptr [edx+2] (height)
        b(0x03); b(0xF7); // esi = y1 = y0 + height (exclusive)

        // Clamp y0, y1 against clip.top and clip.bottom+1 (use edx as temp — gaf* no longer needed!)
        b(0x8B); b(0x51); b(32); // edx = clipT
        b(0x3B); b(0xFA);
        unsigned y0Ok = 0; b(0x7D); y0Ok = n; b(0);
        b(0x8B); b(0xFA); // y0 = clipT
        code[y0Ok] = static_cast<BYTE>(n - y0Ok - 1);

        b(0x8B); b(0x51); b(40); b(0x42); // edx = clipB + 1
        b(0x3B); b(0xF2);
        unsigned y1Ok = 0; b(0x7E); y1Ok = n; b(0);
        b(0x8B); b(0xF2); // y1 = clipB + 1
        code[y1Ok] = static_cast<BYTE>(n - y1Ok - 1);

        b(0x3B); b(0xFE); // cmp y0, y1
        jcc(0x8D, byp6, byp6N); // jge byp6 (completely offscreen vertically!)

        // Onscreen clamped rect: eax=x0, ebx=x1 (excl), edi=y0, esi=y1 (excl)
        // All guaranteed inside [0..width) x [0..height)!
        // Check rows <= 64 and wordSpan <= 1 (1 or 2 DWORDs wide = covers up to 64x64 sprites!).
        b(0x2B); b(0xF7); // esi = rows = y1 - y0 (>= 1)
        b(0x83); b(0xFE); b(64); jcc(0x87, slow6, slow6N); // rows > 64 -> slow6

        b(0x4B); // ebx = x1 - 1 (inclusive right)
        b(0x8B); b(0xC8); b(0xC1); b(0xE9); b(5); // ecx = firstWord = x0 >> 5
        b(0x8B); b(0xD3); b(0xC1); b(0xEA); b(5); // edx = lastWord  = (x1-1) >> 5
        b(0x2B); b(0xD1); // edx = wordSpan = lastWord - firstWord
        b(0x83); b(0xFA); b(1); jcc(0x87, slow6, slow6N); // spans > 2 DWORDs -> slow6

        // Compute row pointer: edi = &ownerWords[y0 * ownerPitch + firstWord]
        b(0x0F); b(0xAF); b(0x3D); w(s + 32); // imul edi, [state.ownerPitchBytes]
        b(0xC1); b(0xE1); b(2); // ecx = firstWord * 4
        b(0x03); b(0xF9); // edi += firstWord * 4
        b(0x03); b(0x3D); w(s + 28); // edi += ownerWords

        // Build leftMask (in eax) and rightMask (in ebx):
        // Currently: eax = x0, ebx = x1-1, edx = wordSpan (0 or 1), esi = rows (1..64), edi = rowPtr
        b(0x8B); b(0xC8); // ecx = x0 (cl = x0 & 31)
        b(0xB8); w(0xFFFFFFFFu); b(0xD3); b(0xE0); // eax = leftMask = ~0u << (x0 & 31)

        b(0xB9); w(31); b(0x83); b(0xE3); b(31); b(0x2B); b(0xCB); // cl = 31 - ((x1-1) & 31)
        b(0xBB); w(0xFFFFFFFFu); b(0xD3); b(0xEB); // ebx = rightMask = ~0u >> cl

        b(0x8B); b(0x0D); w(s + 32); // ecx = ownerPitchBytes
        b(0x85); b(0xD2); // test wordSpan, wordSpan
        unsigned twoWordPath = 0;
        b(0x75); twoWordPath = n; b(0);

        // Single-word path (wordSpan == 0): mask = eax & ebx
        b(0x23); b(0xC3); // eax &= ebx
        const unsigned loop1 = n;
        b(0x85); b(0x07); // test [edi], eax
        jcc(0x85, slow6, slow6N);
        b(0x03); b(0xF9); // add edi, ecx
        b(0x4E); // dec esi
        b(0x75); b(static_cast<BYTE>(static_cast<int>(loop1) - static_cast<int>(n + 1)));
        b(0xE9); byp6[byp6N++] = n; w(0);

        // Two-word path (wordSpan == 1): test [edi] with eax AND [edi+4] with ebx
        code[twoWordPath] = static_cast<BYTE>(n - twoWordPath - 1);
        const unsigned loop2 = n;
        b(0x85); b(0x07); // test [edi], eax
        jcc(0x85, slow6, slow6N);
        b(0x85); b(0x5F); b(4); // test [edi+4], ebx
        jcc(0x85, slow6, slow6N);
        b(0x03); b(0xF9); // add edi, ecx
        b(0x4E); // dec esi
        b(0x75); b(static_cast<BYTE>(static_cast<int>(loop2) - static_cast<int>(n + 1)));

        // byp6:
        patch(byp6, byp6N);
        b(0xFF); b(0x05); w(s + 48); // inc gafFastBypasses
        b(0x5F); b(0x5E); b(0x5B); b(0x5A); b(0x59); b(0x58); b(0x9D); jmp(bypass);

        // byp3:
        patch(byp3, byp3N);
        b(0xFF); b(0x05); w(s + 48);
        b(0x5A); b(0x59); b(0x58); b(0x9D); jmp(bypass);

        // byp1:
        patch(byp1, byp1N);
        b(0x58); b(0x9D); jmp(bypass);

        // ret16_3 (retained world sprite omitted -> RET 16, original EAX & flags preserved!):
        patch(ret16_3, ret16_3N);
        b(0xFF); b(0x05); w(s + 48);
        b(0x5A); b(0x59); b(0x58); b(0x9D); b(0xC2); b(16); b(0);

        // slow6:
        patch(slow6, slow6N);
        b(0x5F); b(0x5E); b(0x5B); b(0x5A); b(0x59); b(0x58); b(0x9D); jmp(slowObserve);

        // slow3:
        patch(slow3, slow3N);
        b(0x5A); b(0x59); b(0x58); b(0x9D); jmp(slowObserve);

        // slow1 (neither active OR body caller OR cursor caller):
        *reinterpret_cast<DWORD*>(code + neitherSlow) = n - neitherSlow - 4;
        *reinterpret_cast<DWORD*>(code + bodyCallerSlow) = n - bodyCallerSlow - 4;
        if (cursorCaller)
            *reinterpret_cast<DWORD*>(code + cursorCallerSlow) = n - cursorCallerSlow - 4;
        b(0x58); b(0x9D); jmp(slowObserve);

        patch(slow0, slow0N);
        b(0x9D); jmp(slowObserve);

        DWORD old = 0;
        if (n > 1024 || !VirtualProtect(code, 1024, PAGE_EXECUTE_READ, &old))
        {
            VirtualFree(code, 0, MEM_RELEASE);
            return nullptr;
        }
        FlushInstructionCache(GetCurrentProcess(), code, n);
        return code;
    }
}
