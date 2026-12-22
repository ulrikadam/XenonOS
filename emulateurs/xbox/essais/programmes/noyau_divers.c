/* XBOX.XOA (GPL-2.0): trial program noyau_divers: the kernel's other functions.
 *
 * DbgPrint's formats (lines "FORMATn ...": essai_noyau.py compares them exactly), RtlAssert, the Rtl strings and
 * memory, Interlocked and the SLists, the lists, SHA-1 of "abc", HMAC-SHA1 and RC4 on public test vectors,
 * XboxKrnlVersion 1.0.5838.1, the IRQL, ExQueryNonVolatileSetting's language, ExSaveNonVolatileSetting,
 * AvSetDisplayMode (640 x 480, 32 bits: essai_noyau.py reads it back by m_display), the data exports, the SMC, a
 * function not written yet (the machine goes on). Says "OK ..." or "FAUX ...", returns its failures. */
#include "xboxkrnl.h"

static int failures;
struct counted { u16 length, maximum; u32 buffer; };
static const u16 wide_large[] = {'l', 'a', 'r', 'g', 'e', 0};
static const u16 wide_aussi[] = {'a', 'u', 's', 's', 'i', 0xE9u, 0};
static const u16 wide_unicode[] = {'u', 'n', 'i', 'c', 'o', 'd', 'e', 0};
static const char compte[] = "compte!!";
static struct counted ansi_compte = {6, 9, 0}, unicode_word = {14, 16, 0};
static u8 sha_context[128];

static void check(int ok, const char *what, u32 a, u32 b) {
    if (ok) {
        DbgPrint("OK %s\n", what);
    } else {
        DbgPrint("FAUX %s %x %x\n", what, a, b);
        failures++;
    }
}

static int bytes_are(const u8 *a, const u8 *b, u32 n) {
    for (u32 i = 0; i < n; ++i)
        if (a[i] != b[i]) return 0;
    return 1;
}

static u32 fs_byte(u32 offset) {
    u32 v;
    __asm__ volatile("movzbl %%fs:(%1), %0" : "=r"(v) : "r"(offset));
    return v;
}

int main(void) {
    u32 status;

    /* DbgPrint's formats. */
    ansi_compte.buffer = (u32)compte;
    unicode_word.buffer = (u32)wide_unicode;
    DbgPrint("FORMAT1 [%d] [%i] [%u] [%x] [%X] [%o] [%c] [%s] [%%]\n", -42, 42, 3000000000u, 0xbeefu, 0xBEEFu, 8u, 'Z',
             "chaine");
    DbgPrint("FORMAT2 [%5d] [%-5d] [%05d] [%+d] [% d] [%#x] [%#o] [%.3d] [%8.3s] [%-8s]\n", 42, 42, -42, 42, 42, 255u,
             8u, 7, "abcdef", "ab");
    DbgPrint("FORMAT3 [%*d] [%-*d] [%.*s] [%p] [%#X]\n", 6, 12, 6, 12, 2, "xyz", 0x1234u, 0xABu);
    DbgPrint("FORMAT4 [%hd] [%hhu] [%ld] [%lld] [%I64x] [%llu] [%lu]\n", 0x12345, 0x1FF, -5L, -1234567890123LL,
             0x123456789ABCDEFull, 18446744073709551615ull, 4000000000u);
    DbgPrint("FORMAT5 [%S] [%ws] [%Z] [%s] [%wZ]\n", (u32)wide_large, (u32)wide_aussi, (u32)&ansi_compte, 0u,
             (u32)&unicode_word);
    DbgPrint("FORMAT6 [%c%c%c] [%5c] [%-3c|] [%.0d] [%x]\n", 'a', 'b', 'c', 'q', 'r', 0, 0);
    DbgPrint("FORMAT7 [%s] [%5s]\n", 0x10u, "");
    RtlAssert((u32)"x == 1", (u32)"divers.c", 77, (u32)"un message");

    /* Strings. */
    {
        struct counted a = {0, 0, 0}, u = {0, 0, 0}, b = {0, 0, 0}, upper = {0, 0, 0};
        char buffer[16];
        RtlInitAnsiString((u32)&a, (u32)"Bonjour");
        check(a.length == 7u && a.maximum == 8u, "RtlInitAnsiString", a.length, a.maximum);
        status = RtlAnsiStringToUnicodeString((u32)&u, (u32)&a, 1);
        check(status == 0 && u.length == 14u && ((u16 *)u.buffer)[3] == 'j', "RtlAnsiStringToUnicodeString", status,
              u.length);
        status = RtlUnicodeStringToAnsiString((u32)&b, (u32)&u, 1);
        check(status == 0 && b.length == 7u && RtlEqualString((u32)&a, (u32)&b, 0) == 1, "RtlUnicodeStringToAnsiString",
              status, b.length);
        RtlInitAnsiString((u32)&upper, (u32)"BONJOUR");
        check(RtlEqualString((u32)&a, (u32)&upper, 1) == 1 && RtlEqualString((u32)&a, (u32)&upper, 0) == 0,
              "RtlEqualString (avec et sans casse)", 0, 0);
        RtlFreeUnicodeString((u32)&u);
        RtlFreeAnsiString((u32)&b);
        check(u.buffer == 0 && b.buffer == 0, "RtlFree*String", u.buffer, b.buffer);
        b.length = 0;
        b.maximum = 4;
        b.buffer = (u32)buffer;
        RtlCopyString((u32)&b, (u32)&a);
        check(b.length == 4u && buffer[0] == 'B' && buffer[3] == 'j', "RtlCopyString (coupe a 4)", b.length, 0);
        check(RtlCompareMemory((u32)"abcdef", (u32)"abcxef", 6) == 3u, "RtlCompareMemory", 0, 0);
        {
            char m[12] = "0123456789";
            RtlMoveMemory((u32)m + 2u, (u32)m, 8);
            check(bytes_are((const u8 *)m, (const u8 *)"0101234567", 10), "RtlMoveMemory (chevauchement)", m[2], m[9]);
            RtlFillMemory((u32)m, 3, 'z');
            RtlZeroMemory((u32)m + 3u, 2);
            check(m[0] == 'z' && m[2] == 'z' && m[3] == 0 && m[4] == 0 && m[5] == '3', "RtlFillMemory, RtlZeroMemory",
                  m[2], m[5]);
        }
        check(RtlNtStatusToDosError(XBOX_STATUS_OBJECT_NAME_NOT_FOUND) == 2u &&
                  RtlNtStatusToDosError(XBOX_STATUS_ACCESS_DENIED) == 5u && RtlNtStatusToDosError(0xC0001234u) == 317u,
              "RtlNtStatusToDosError", RtlNtStatusToDosError(XBOX_STATUS_OBJECT_NAME_NOT_FOUND), 2);
        {
            u32 v = 0;
            check(RtlCharToInteger((u32)"  -0x1F", 0, (u32)&v) == 0 && v == 0xFFFFFFE1u, "RtlCharToInteger", v, 0);
            check(RtlIntegerToChar(255, 16, 8, (u32)buffer) == 0 && buffer[0] == 'F' && buffer[1] == 'F' && !buffer[2],
                  "RtlIntegerToChar", buffer[0], buffer[2]);
        }
    }

    /* Interlocked, SLists, lists. */
    {
        u32 v = 5, list[3] = {0, 0, 0}, e1[2], e2[2], head[2];
        check(InterlockedIncrement((u32)&v) == 6u && v == 6u, "InterlockedIncrement", v, 6);
        check(InterlockedDecrement((u32)&v) == 5u, "InterlockedDecrement", v, 5);
        check(InterlockedCompareExchange((u32)&v, 9, 4) == 5u && v == 5u, "InterlockedCompareExchange (different)", v,
              5);
        check(InterlockedCompareExchange((u32)&v, 9, 5) == 5u && v == 9u, "InterlockedCompareExchange (egal)", v, 9);
        check(InterlockedExchange((u32)&v, 3) == 9u && v == 3u, "InterlockedExchange", v, 3);
        check(InterlockedExchangeAdd((u32)&v, 10) == 3u && v == 13u, "InterlockedExchangeAdd", v, 13);
        check(InterlockedPushEntrySList((u32)list, (u32)e1) == 0 &&
                  InterlockedPushEntrySList((u32)list, (u32)e2) == (u32)e1 && (list[1] & 0xFFFFu) == 2u,
              "InterlockedPushEntrySList", list[0], list[1]);
        check(InterlockedPopEntrySList((u32)list) == (u32)e2 && (list[1] & 0xFFFFu) == 1u, "InterlockedPopEntrySList",
              list[0], list[1]);
        check(InterlockedFlushSList((u32)list) == (u32)e1 && list[0] == 0 && (list[1] & 0xFFFFu) == 0,
              "InterlockedFlushSList", list[0], list[1]);
        check(InterlockedPopEntrySList((u32)list) == 0, "InterlockedPopEntrySList d'une liste vide", 0, 0);
        head[0] = head[1] = (u32)head;
        check(ExfInterlockedInsertTailList((u32)head, (u32)e1) == 0 &&
                  ExfInterlockedInsertHeadList((u32)head, (u32)e2) == (u32)e1,
              "ExfInterlockedInsert*List", head[0], head[1]);
        check(head[0] == (u32)e2 && head[1] == (u32)e1 && e2[0] == (u32)e1 && e1[1] == (u32)e2, "liste a deux elements",
              e2[0], e1[1]);
        check(ExfInterlockedRemoveHeadList((u32)head) == (u32)e2 &&
                  ExfInterlockedRemoveHeadList((u32)head) == (u32)e1 && ExfInterlockedRemoveHeadList((u32)head) == 0 &&
                  head[0] == (u32)head,
              "ExfInterlockedRemoveHeadList", head[0], 0);
        {
            u64 big = 0xFFFFFFFFull, exchange = 7, comparand = 0x1FFFFFFFFull;
            ExInterlockedAddLargeStatistic((u32)&big, 2);
            check(big == 0x100000001ull, "ExInterlockedAddLargeStatistic", (u32)(big >> 32), (u32)big);
            check(ExInterlockedCompareExchange64((u32)&big, (u32)&exchange, (u32)&comparand) == 0x100000001ull &&
                      big == 0x100000001ull,
                  "ExInterlockedCompareExchange64 (different)", (u32)big, 0);
            comparand = 0x100000001ull;
            check(ExInterlockedCompareExchange64((u32)&big, (u32)&exchange, (u32)&comparand) == 0x100000001ull &&
                      big == 7u,
                  "ExInterlockedCompareExchange64 (egal)", (u32)big, 7);
        }
    }

    /* SHA-1, HMAC-SHA1, RC4. */
    {
        static const u8 abc_digest[20] = {0xa9, 0x99, 0x3e, 0x36, 0x47, 0x06, 0x81, 0x6a, 0xba, 0x3e,
                                          0x25, 0x71, 0x78, 0x50, 0xc2, 0x6c, 0x9c, 0xd0, 0xd8, 0x9d};
        static const u8 hmac_digest[20] = {0xb6, 0x17, 0x31, 0x86, 0x55, 0x05, 0x72, 0x64, 0xe2, 0x8b,
                                           0xc0, 0xb6, 0xfb, 0x37, 0x8c, 0x8e, 0xf1, 0x46, 0xbe, 0x00};
        static const u8 rc4_out[9] = {0xBB, 0xF3, 0x16, 0xE8, 0xD9, 0x40, 0xAF, 0x0A, 0xD3};
        u8 digest[20], key[20], text[10] = "Plaintext", rc4[260];
        XcSHAInit((u32)sha_context);
        XcSHAUpdate((u32)sha_context, (u32)"a", 1);
        XcSHAUpdate((u32)sha_context, (u32)"bc", 2);
        XcSHAFinal((u32)sha_context, (u32)digest);
        check(bytes_are(digest, abc_digest, 20), "SHA-1 de abc = a9993e36 4706816a ba3e2571 7850c26c 9cd0d89d",
              digest[0], digest[19]);
        for (u32 i = 0; i < 20u; ++i) key[i] = 0x0b;
        XcHMAC((u32)key, 20, (u32)"Hi ", 3, (u32)"There", 5, (u32)digest);
        check(bytes_are(digest, hmac_digest, 20), "HMAC-SHA1 (RFC 2202, cas 1)", digest[0], digest[19]);
        XcRC4Key((u32)rc4, 3, (u32)"Key");
        XcRC4Crypt((u32)rc4, 9, (u32)text);
        check(bytes_are(text, rc4_out, 9), "RC4 (cle Key, texte Plaintext)", text[0], text[8]);
    }

    /* The kernel's version, its variables, the IRQL. */
    {
        volatile u16 *version = (volatile u16 *)&XboxKrnlVersion;
        check(version[0] == 1u && version[1] == 0 && version[2] == 5838u && version[3] == 1u,
              "XboxKrnlVersion 1.0.5838.1", version[2], version[3]);
        check((*(volatile u8 *)&KdDebuggerNotPresent) == 1u && (*(volatile u8 *)&KdDebuggerEnabled) == 0,
              "KdDebuggerNotPresent 1, KdDebuggerEnabled 0", 0, 0);
        check(HalDiskCachePartitionCount == 3u && LaunchDataPage == 0, "HalDiskCachePartitionCount, LaunchDataPage", 0,
              0);
        {
            volatile struct counted *name = (volatile struct counted *)&XeImageFileName;
            const char *chars = (const char *)name->buffer;
            check(name->length == 26u && chars[0] == '\\' && chars[8] == 'C' && chars[25] == 'e',
                  "XeImageFileName \\Device\\CdRom0\\default.xbe", name->length, 26);
        }
        {
            volatile u8 *k = (volatile u8 *)&XboxHDKey;
            u32 all = 0;
            for (u32 i = 0; i < 16u; ++i) all |= k[i];
            check(all == 0, "XboxHDKey : des zeros", all, 0);
        }
        check(ExEventObjectType == 0 && (u32)&ExEventObjectType != (u32)&PsThreadObjectType, "types d'objets distincts",
              0, 0);
        check(KeGetCurrentIrql() == 0 && fs_byte(0x24u) == 0, "IRQL 0 (PASSIVE_LEVEL)", KeGetCurrentIrql(), 0);
        u32 old = KfRaiseIrql(2);
        check(old == 0 && KeGetCurrentIrql() == 2 && fs_byte(0x24u) == 2, "KfRaiseIrql(2)", old, KeGetCurrentIrql());
        KfLowerIrql(old);
        check(KeGetCurrentIrql() == 0, "KfLowerIrql", KeGetCurrentIrql(), 0);
        old = KeRaiseIrqlToDpcLevel();
        check(old == 0 && KeGetCurrentIrql() == 2, "KeRaiseIrqlToDpcLevel", old, 0);
        KfLowerIrql(0);
    }

    /* The settings. */
    {
        u32 type = 0, value = 0, length = 0, one = 1;
        status = ExQueryNonVolatileSetting(7, (u32)&type, (u32)&value, 4, (u32)&length);
        check(status == 0 && value == 4u && type == 4u && length == 4u, "ExQueryNonVolatileSetting : langue francaise",
              value, type);
        check(ExSaveNonVolatileSetting(7, 4, (u32)&one, 4) == 0 &&
                  ExQueryNonVolatileSetting(7, (u32)&type, (u32)&value, 4, (u32)&length) == 0 && value == 1u,
              "ExSaveNonVolatileSetting puis relue", value, 1);
        value = 4;
        ExSaveNonVolatileSetting(7, 4, (u32)&value, 4);
        u8 eeprom[256];
        status = ExQueryNonVolatileSetting(0xFFFF, (u32)&type, (u32)eeprom, 256, (u32)&length);
        check(status == 0 && length == 256u && eeprom[0x90] == 4u && eeprom[0x58] == 0x00 && eeprom[0x59] == 0x01 &&
                  eeprom[0x5A] == 0x40,
              "l'EEPROM entiere (langue, NTSC-M)", eeprom[0x90], eeprom[0x5A]);
        u32 all = 0;
        for (u32 i = 0x1Cu; i < 0x2Cu; ++i) all |= eeprom[i];
        check(all == 0, "la cle du disque dans l'EEPROM : des zeros", all, 0);
        status = ExQueryNonVolatileSetting(7, (u32)&type, (u32)&value, 2, (u32)&length);
        check(status == XBOX_STATUS_BUFFER_TOO_SMALL, "place trop petite : BUFFER_TOO_SMALL", status, 0);
    }

    /* The SMC, the screen. */
    {
        u32 state = 0, count = 0, pack = 0;
        check(HalReadSMCTrayState((u32)&state, (u32)&count) == 0 && state == 0x60u && count == 1u,
              "HalReadSMCTrayState : ferme, un disque", state, count);
        check(HalReadSMBusValue(0x20, 4, 0, (u32)&pack) == 0 && pack == 6u, "HalReadSMBusValue : prise AV standard",
              pack, 6);
        u32 picture = MmAllocateContiguousMemoryEx(640u * 480u * 4u, 0, 0x03FFAFFFu, 0, XBOX_PAGE_READWRITE);
        AvSetDisplayMode(XBOX_NV2A, 0, 0, XBOX_FMT_LIN_X8R8G8B8, 640u * 4u, MmGetPhysicalAddress(picture));
        DbgPrint("IMAGE %x\n", MmGetPhysicalAddress(picture));
        AvSetSavedDataAddress(0x12345678u);
        check(AvGetSavedDataAddress() == 0x12345678u, "AvGet/SetSavedDataAddress", AvGetSavedDataAddress(), 0);
    }

    /* XeLoadSection, XeUnloadSection: the first section's reference count (its header in the XBE's headers). */
    {
        u32 header = *(volatile u32 *)0x00010120u, count = *(volatile u32 *)(header + 0x18u);
        status = XeLoadSection(header);
        check(status == 0 && *(volatile u32 *)(header + 0x18u) == count + 1u, "XeLoadSection : compte + 1", status,
              *(volatile u32 *)(header + 0x18u));
        status = XeUnloadSection(header);
        check(status == 0 && *(volatile u32 *)(header + 0x18u) == count, "XeUnloadSection : compte - 1", status,
              *(volatile u32 *)(header + 0x18u));
        status = XeLoadSection(0x00012345u);
        check(status == XBOX_STATUS_INVALID_PARAMETER, "XeLoadSection d'une adresse inconnue : INVALID_PARAMETER",
              status, 0);
    }

    /* A function not written yet: 0, and the machine goes on. */
    check(FscGetCacheSize() == 0, "une fonction non ecrite rend 0", 0, 0);
    DbgBreakPoint();
    check(KeGetCurrentIrql() == 0, "la machine continue", 0, 0);
    return failures;
}
