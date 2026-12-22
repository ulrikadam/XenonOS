/* XBOX.XOA (GPL-2.0): trial program noyau_memoire: the kernel's memory functions.
 *
 * NtAllocateVirtualMemory (reserve, commit), NtQueryVirtualMemory, NtProtectVirtualMemory, NtFreeVirtualMemory;
 * MmAllocateContiguousMemoryEx's alignment and MmGetPhysicalAddress; the pool (ExAllocatePool, ExFreePool,
 * ExQueryPoolBlockSize); MmQueryStatistics; the system memory, a kernel stack, MmIsAddressValid,
 * MmClaimGpuInstanceMemory; memory written and read back. Says "OK ..." or "FAUX ...", returns its failures. */
#include "xboxkrnl.h"

#define KIB 1024u
#define MIB (1024u * 1024u)

static int failures;

static void check(int ok, const char *what, u32 a, u32 b) {
    if (ok) {
        DbgPrint("OK %s\n", what);
    } else {
        DbgPrint("FAUX %s %x %x\n", what, a, b);
        failures++;
    }
}

/* Writes a pattern of `bytes` from va and reads it back: 1 when it matches. */
static int written_read(u32 va, u32 bytes, u32 seed) {
    volatile u32 *p = (volatile u32 *)va;
    for (u32 i = 0; i < bytes / 4u; ++i) p[i] = seed + i * 0x01010101u;
    for (u32 i = 0; i < bytes / 4u; ++i)
        if (p[i] != seed + i * 0x01010101u) return 0;
    return 1;
}

int main(void) {
    u32 status, base, size, info[7], old;

    /* A reservation, a commit inside it. */
    base = 0;
    size = MIB;
    status = NtAllocateVirtualMemory((u32)&base, 0, (u32)&size, XBOX_MEM_RESERVE, XBOX_PAGE_READWRITE);
    check(status == 0 && base && (base & 0xFFFFu) == 0 && size == MIB, "NtAllocateVirtualMemory (reserve 1 Mio)", base,
          size);
    {
        u32 at = base + 64u * KIB, bytes = 8u * KIB;
        status = NtAllocateVirtualMemory((u32)&at, 0, (u32)&bytes, XBOX_MEM_COMMIT, XBOX_PAGE_READWRITE);
        check(status == 0 && at == base + 64u * KIB && bytes == 8u * KIB, "NtAllocateVirtualMemory (commit 8 Kio)",
              status, at);
        check(written_read(at, bytes, 0x12345678u), "memoire engagee ecrite et relue", 0, 0);
        status = NtQueryVirtualMemory(at, (u32)info);
        check(status == 0 && info[0] == at && info[1] == base && info[3] == 8u * KIB && info[4] == XBOX_MEM_COMMIT &&
                  info[5] == XBOX_PAGE_READWRITE,
              "NtQueryVirtualMemory (engagee)", info[4], info[5]);
        status = NtQueryVirtualMemory(base, (u32)info);
        check(status == 0 && info[4] == XBOX_MEM_RESERVE, "NtQueryVirtualMemory (reservee)", status, info[4]);
        {
            u32 pat = at, pbytes = 4u * KIB;
            status = NtProtectVirtualMemory((u32)&pat, (u32)&pbytes, XBOX_PAGE_READONLY, (u32)&old);
            check(status == 0 && old == XBOX_PAGE_READWRITE, "NtProtectVirtualMemory", status, old);
            NtQueryVirtualMemory(at, (u32)info);
            check(info[5] == XBOX_PAGE_READONLY, "protection lue : lecture seule", info[5], XBOX_PAGE_READONLY);
        }
        status = NtFreeVirtualMemory((u32)&at, (u32)&bytes, XBOX_MEM_DECOMMIT);
        check(status == 0, "NtFreeVirtualMemory (MEM_DECOMMIT)", status, 0);
    }
    {
        u32 at = base, bytes = 0;
        status = NtFreeVirtualMemory((u32)&at, (u32)&bytes, XBOX_MEM_RELEASE);
        check(status == 0, "NtFreeVirtualMemory (MEM_RELEASE)", status, 0);
        NtQueryVirtualMemory(base, (u32)info);
        check(info[4] == XBOX_MEM_FREE, "NtQueryVirtualMemory (libre)", info[4], XBOX_MEM_FREE);
    }
    base = 0;
    size = 3u * KIB;
    status = NtAllocateVirtualMemory((u32)&base, 0, (u32)&size, XBOX_MEM_RESERVE | XBOX_MEM_COMMIT,
                                     XBOX_PAGE_READWRITE);
    check(status == 0 && size == 4u * KIB && written_read(base, size, 0xA5A5A5A5u), "reserve et engage d'un coup",
          status, size);
    status = NtAllocateVirtualMemory(0x10u, 0, (u32)&size, XBOX_MEM_COMMIT, XBOX_PAGE_READWRITE);
    check(status == XBOX_STATUS_ACCESS_VIOLATION, "mauvais pointeur : ACCESS_VIOLATION", status, 0);

    /* Contiguous memory. */
    {
        u32 va = MmAllocateContiguousMemoryEx(64u * KIB, 0, 0x03FFFFFFu, 64u * KIB, XBOX_PAGE_READWRITE);
        u32 phys = MmGetPhysicalAddress(va);
        check(va >= XBOX_CONTIGUOUS && (phys & 0xFFFFu) == 0 && phys == va - XBOX_CONTIGUOUS,
              "MmAllocateContiguousMemoryEx (aligne sur 64 Kio)", va, phys);
        check(written_read(va, 64u * KIB, 0x0BADF00Du), "memoire contigue ecrite et relue", 0, 0);
        check(MmQueryAllocationSize(va) == 64u * KIB, "MmQueryAllocationSize", MmQueryAllocationSize(va), 64u * KIB);
        MmFreeContiguousMemory(va);
        va = MmAllocateContiguousMemory(5000);
        check(va >= XBOX_CONTIGUOUS && written_read(va, 5000, 7), "MmAllocateContiguousMemory", va, 0);
        MmFreeContiguousMemory(va);
    }

    /* The pool. */
    {
        u32 p = ExAllocatePool(100), q = ExAllocatePoolWithTag(5000, 0x54534554u), small[64], distinct = 1;
        check(p && (p & 15u) == 0 && ExQueryPoolBlockSize(p) >= 100u && written_read(p, 100, 3),
              "ExAllocatePool (100 octets)", p, ExQueryPoolBlockSize(p));
        check(q && ExQueryPoolBlockSize(q) >= 5000u && written_read(q, 5000, 4), "ExAllocatePoolWithTag (5000 octets)",
              q, ExQueryPoolBlockSize(q));
        for (u32 i = 0; i < 64u; ++i) {
            small[i] = ExAllocatePool(40);
            if (!small[i]) distinct = 0;
            for (u32 j = 0; j < i && distinct; ++j)
                if (small[j] + 48u > small[i] && small[i] + 48u > small[j]) distinct = 0;
        }
        check(distinct, "64 petits blocs distincts", small[0], small[63]);
        for (u32 i = 0; i < 64u; ++i) ExFreePool(small[i]);
        ExFreePool(p);
        ExFreePool(q);
        check(ExQueryPoolBlockSize(p) == 0, "un bloc rendu n'a plus de taille", ExQueryPoolBlockSize(p), 0);
        u32 again = ExAllocatePool(40);
        check(again == p || again == small[0] || (again >= small[0] && again < small[0] + 64u * 48u),
              "la place rendue resert", again, p);
        ExFreePool(again);
    }

    /* Statistics, system memory, a kernel stack, addresses. */
    {
        u32 stats[9] = {36, 0, 0, 0, 0, 0, 0, 0, 0};
        status = MmQueryStatistics((u32)stats);
        check(status == 0 && stats[1] == 16384u && stats[2] > 0 && stats[2] < stats[1], "MmQueryStatistics", stats[1],
              stats[2]);
        stats[0] = 0;
        check(MmQueryStatistics((u32)stats) == XBOX_STATUS_INVALID_PARAMETER, "MmQueryStatistics sans sa longueur", 0,
              0);
        u32 va = MmAllocateSystemMemory(8192, XBOX_PAGE_READWRITE);
        check(va && written_read(va, 8192, 9) && MmFreeSystemMemory(va, 8192) == 2u, "MmAllocateSystemMemory", va, 0);
        u32 top = MmCreateKernelStack(16384, 0);
        check(top && written_read(top - 16384u, 16384u, 1), "MmCreateKernelStack", top, 0);
        MmDeleteKernelStack(top, top - 16384u);
        check(MmIsAddressValid((u32)&status) == 1 && MmIsAddressValid(0) == 0, "MmIsAddressValid", 0, 0);
        u32 pad = 9, gpu = MmClaimGpuInstanceMemory(0x5000, (u32)&pad);
        check(gpu == 0x84000000u - 0x5000u && pad == 0, "MmClaimGpuInstanceMemory", gpu, pad);
        check(MmQueryAddressProtect((u32)&status) != 0, "MmQueryAddressProtect", MmQueryAddressProtect((u32)&status),
              0);
    }
    return failures;
}
