/* XBOX.XOA (GPL-2.0): an emulator of the first Xbox (2001) for XenonOS, written from nothing, as PS1.XOA.
 * 18 December 2026, the user's "commence l'emulateur xbox 1gen": its first step.
 *
 * This file is the whole machine as its parts see it, and the only file they share: nobody but its designer edits
 * it. The parts (LISEZMOI.md says who writes which, and the trials of each):
 *   x86.c (+ x87.c, sse.c)  the processor: an Intel Pentium III (i686 in 32-bit flat protected mode, x87, MMX, SSE),
 *                           interpreted; its exceptions reported to the host;
 *   mem.c                   the memory (64 MiB) seen through a page table, the devices' registers (stubs), the I/O
 *                           ports (stubs), the memory manager behind the kernel's Nt and Mm functions, the picture
 *                           the screen shows;
 *   xbe.c, xiso.c           the program's loader (XBE) and the disc's file system (XDVDFS, an "XISO");
 *   kernel.c (+ kthread.c)  the Xbox kernel, emulated at a high level (HLE): its exports, its threads, its objects,
 *                           its time, and the machine's main loop.
 * No BIOS, no kernel image, no key and no game is ever part of this program: the kernel is written here, its key
 * exports are zeros, and a game is the user's own disc image.
 *
 * Rules for every part:
 * - C11 without any library and without any header (this file defines what they need); every file is built with
 *   -std=c11 -O2 -Wall -Wextra -Wshadow -Werror for the PC (x86-64, little-endian: the trials) and for the console
 *   (32-bit PowerPC, big-endian: XBOX.XOA, with the processor's floating point).
 * - The guest's memory is little-endian bytes in `ram`, read and written only through the helpers of this file and
 *   mem.c's functions: never through a cast of a host pointer to a wider type.
 * - On the console: no 64-bit division or remainder (xbox_udiv64 below instead), no conversion between double and a
 *   64-bit or an unsigned integer (go through s32, or write it), no sqrt nor any other library function (write
 *   them), no large local array (64 KiB of stack in all).
 * - Every address, length, count or index that comes from the guest (its memory, its registers, its disc) is
 *   untrusted: checked or masked so that nothing is ever read or written outside the machine's own buffers, and no
 *   loop it drives runs without a bound.
 * - The machine's state is this struct and the two buffers the host gives (`ram`, `pages`): no pointer in it but
 *   those and the host's callbacks, so that it can be kept whole (later: a game kept where it was left).
 * - Each part writes only its own fields (said at each); any part may read any field.
 */
#ifndef XBOX_H
#define XBOX_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed char s8;
typedef short s16;
typedef int s32;
typedef unsigned long long u64;
typedef long long s64;

/* ================================================================ the machine's numbers */
#define XBOX_CPU_HZ 733333333u                  /* the Pentium III's clock; here one instruction a cycle */
#define XBOX_FRAME_CYCLES (XBOX_CPU_HZ / 60u)   /* a picture of the screen, 60 a second: 12 222 222 cycles */
#define XBOX_SLICE 200000u                      /* instructions a thread runs before another of its priority may */
#define XBOX_RAM_BYTES (64u << 20)              /* a retail Xbox's memory, shared by the processor and the GPU */
#define XBOX_PAGE 4096u
#define XBOX_RAM_PAGES (XBOX_RAM_BYTES / XBOX_PAGE)
#define XBOX_PAGE_ENTRIES (1u << 20)            /* the page table: one u32 for each 4 KiB page of the 4 GiB */
#define XBOX_PAGE_TABLE_BYTES (XBOX_PAGE_ENTRIES * 4u)
#define XBOX_BOUNCE_BYTES 16384u                /* x->bounce: bytes carried between the disc and the guest's memory */

/* ================================================================ the guest's addresses (the map an XBE expects) */
#define XBOX_USER_LOWEST 0x00010000u            /* NtAllocateVirtualMemory hands out addresses from here */
#define XBOX_USER_HIGHEST 0x7FFEFFFFu           /* to here */
#define XBOX_XBE_BASE 0x00010000u               /* where an XBE asks to be: its headers, then its sections */
#define XBOX_CONTIGUOUS 0x80000000u             /* the whole physical memory, seen again from here (Mm functions) */
#define XBOX_WRITE_COMBINED 0xF0000000u         /* and from here (the "shadow" view the graphics code uses) */
#define XBOX_NV2A 0xFD000000u                   /* the graphics chip's registers, 16 MiB (stubs) */
#define XBOX_NV2A_BYTES 0x01000000u
#define XBOX_NV2A_PMC_BOOT_0 0xFD000000u        /* the chip's identity */
#define XBOX_NV2A_DMA_PUT 0xFD003240u           /* PFIFO's push buffer: where the processor wrote up to */
#define XBOX_NV2A_DMA_GET 0xFD003244u           /* and where the chip has read up to (here: at once, as far) */
#define XBOX_NV2A_PTIMER_TIME_0 0xFD009400u     /* the chip's clock, in nanoseconds (low, then high word) */
#define XBOX_NV2A_PTIMER_TIME_1 0xFD009410u
#define XBOX_NV2A_PCRTC_INTR 0xFD600100u        /* bit 0: a vertical blank happened (written 1 to clear) */
#define XBOX_NV2A_PCRTC_START 0xFD600800u       /* the physical address where the screen's picture starts */
#define XBOX_APU 0xFE800000u                    /* the sound processor, 512 KiB (stubs) */
#define XBOX_APU_BYTES 0x00080000u
#define XBOX_ACI 0xFEC00000u                    /* the AC97 sound output, 4 KiB (stubs) */
#define XBOX_USB0 0xFED00000u                   /* the two USB controllers (OHCI), 4 KiB each (stubs) */
#define XBOX_USB1 0xFED08000u
#define XBOX_NIC 0xFEF00000u                    /* the network chip, 1 KiB (stubs) */
#define XBOX_FLASH 0xFF000000u                  /* the flash memory, 16 MiB: no BIOS here, read as zeros */
/* The HLE kernel's own guest memory, filled by kernel.c: physical XBOX_KERNEL_PHYS, seen at XBOX_KERNEL_BASE, where
 * the real kernel's image is. Its first 4 KiB are the trap stubs: number n at XBOX_TRAP_ADDRESS(n), the four bytes
 * FE 38 lo hi (below); the rest is kernel.c's (its variables, its strings, its threads' blocks). */
#define XBOX_KERNEL_PHYS 0x00010000u
#define XBOX_KERNEL_BASE (XBOX_CONTIGUOUS + XBOX_KERNEL_PHYS)
#define XBOX_KERNEL_BYTES 0x00040000u
#define XBOX_TRAPS 0x400u
#define XBOX_TRAP_ADDRESS(n) (XBOX_KERNEL_BASE + 4u * (u32)(n))
#define XBOX_TRAP_BYTE0 0xFEu                   /* FE /7 with ModRM 0x38: an invalid encoding on a real Pentium */
#define XBOX_TRAP_BYTE1 0x38u                   /* III (#UD), never in a real program; then the number, 16 bits */
/* The trap numbers past the exports (1-378): the kernel's own returns from guest code it called. */
#define XBOX_TRAP_THREAD_END 0x200u             /* a thread's start routine returned (EAX: its exit status) */
#define XBOX_TRAP_DPC_DONE 0x201u               /* a DPC's routine returned (the kernel's DPC thread) */
#define XBOX_TRAP_APC_DONE 0x202u               /* an APC's routine returned */
#define XBOX_TRAP_CALLBACK_DONE 0x203u          /* any other guest routine the kernel called returned */
/* The top of the physical memory, kept for the graphics chip's instance memory (MmClaimGpuInstanceMemory). */
#define XBOX_GPU_INSTANCE_BYTES 0x00010000u
/* The trial programs built here (essais/programmes) carry this title (two letters, "XB", and a number): XBOX.XOA
 * writes their DbgPrint text to the journal; for any other XBE only counts (never a game's own words). */
#define XBOX_TRIAL_TITLE_ID 0x58424F58u

/* ================================================================ the page table (mem.c writes it; all may read it)
 * One u32 for each 4 KiB page of the 4 GiB, indexed by (address >> 12). */
#define XBOX_PTE_PRESENT 0x001u                 /* the page is there */
#define XBOX_PTE_WRITE 0x002u                   /* and may be written */
#define XBOX_PTE_RAM 0x004u                     /* a page of `ram`: its physical address in XBOX_PTE_RAM_FRAME */
#define XBOX_PTE_DEVICE 0x008u                  /* a device's page: mem_read and mem_write serve it (its physical
                                                 * address is its own address: the devices' windows are fixed) */
#define XBOX_PTE_CODE 0x010u                    /* (later, the translator) holds translated code: writes go slow */
#define XBOX_PTE_RESERVED 0x020u                /* reserved address space, not committed (not present) */
#define XBOX_PTE_PROTECT 0xF00u                 /* mem.c's own code of the page's protection */
#define XBOX_PTE_FRAME 0xFFFFF000u
#define XBOX_PTE_RAM_FRAME (XBOX_RAM_BYTES - XBOX_PAGE)   /* 0x03FFF000: what keeps a RAM page inside `ram` */

/* ================================================================ the guest's ABI: NT's numbers, as the Xbox has them */
#define XBOX_STATUS_SUCCESS 0x00000000u         /* also STATUS_WAIT_0 (+ n: the n-th object of a WaitAny) */
#define XBOX_STATUS_ABANDONED 0x00000080u       /* (+ n) */
#define XBOX_STATUS_USER_APC 0x000000C0u
#define XBOX_STATUS_ALERTED 0x00000101u
#define XBOX_STATUS_TIMEOUT 0x00000102u
#define XBOX_STATUS_PENDING 0x00000103u
#define XBOX_STATUS_NO_YIELD_PERFORMED 0x40000024u
#define XBOX_STATUS_BREAKPOINT 0x80000003u
#define XBOX_STATUS_BUFFER_OVERFLOW 0x80000005u
#define XBOX_STATUS_NO_MORE_FILES 0x80000006u
#define XBOX_STATUS_UNSUCCESSFUL 0xC0000001u
#define XBOX_STATUS_NOT_IMPLEMENTED 0xC0000002u
#define XBOX_STATUS_INVALID_INFO_CLASS 0xC0000003u
#define XBOX_STATUS_INFO_LENGTH_MISMATCH 0xC0000004u
#define XBOX_STATUS_ACCESS_VIOLATION 0xC0000005u
#define XBOX_STATUS_INVALID_HANDLE 0xC0000008u
#define XBOX_STATUS_INVALID_PARAMETER 0xC000000Du
#define XBOX_STATUS_NO_SUCH_FILE 0xC000000Fu
#define XBOX_STATUS_INVALID_DEVICE_REQUEST 0xC0000010u
#define XBOX_STATUS_END_OF_FILE 0xC0000011u
#define XBOX_STATUS_NO_MEMORY 0xC0000017u
#define XBOX_STATUS_CONFLICTING_ADDRESSES 0xC0000018u
#define XBOX_STATUS_UNABLE_TO_FREE_VM 0xC000001Au
#define XBOX_STATUS_ILLEGAL_INSTRUCTION 0xC000001Du
#define XBOX_STATUS_NOT_COMMITTED 0xC000002Du
#define XBOX_STATUS_ACCESS_DENIED 0xC0000022u
#define XBOX_STATUS_BUFFER_TOO_SMALL 0xC0000023u
#define XBOX_STATUS_OBJECT_TYPE_MISMATCH 0xC0000024u
#define XBOX_STATUS_OBJECT_NAME_INVALID 0xC0000033u
#define XBOX_STATUS_OBJECT_NAME_NOT_FOUND 0xC0000034u
#define XBOX_STATUS_OBJECT_NAME_COLLISION 0xC0000035u
#define XBOX_STATUS_OBJECT_PATH_NOT_FOUND 0xC000003Au
#define XBOX_STATUS_INVALID_PAGE_PROTECTION 0xC0000045u
#define XBOX_STATUS_MUTANT_NOT_OWNED 0xC0000046u
#define XBOX_STATUS_SEMAPHORE_LIMIT_EXCEEDED 0xC0000047u
#define XBOX_STATUS_DISK_FULL 0xC000007Fu
#define XBOX_STATUS_INTEGER_DIVIDE_BY_ZERO 0xC0000094u
#define XBOX_STATUS_INTEGER_OVERFLOW 0xC0000095u
#define XBOX_STATUS_PRIVILEGED_INSTRUCTION 0xC0000096u
#define XBOX_STATUS_INSUFFICIENT_RESOURCES 0xC000009Au
#define XBOX_STATUS_DEVICE_DATA_ERROR 0xC000009Cu
#define XBOX_STATUS_FREE_VM_NOT_AT_BASE 0xC000009Fu
#define XBOX_STATUS_MEMORY_NOT_ALLOCATED 0xC00000A0u
#define XBOX_STATUS_MEDIA_WRITE_PROTECTED 0xC00000A2u
#define XBOX_STATUS_DEVICE_NOT_READY 0xC00000A3u
#define XBOX_STATUS_FILE_IS_A_DIRECTORY 0xC00000BAu
#define XBOX_STATUS_NOT_SUPPORTED 0xC00000BBu
#define XBOX_STATUS_NOT_A_DIRECTORY 0xC0000103u
#define XBOX_STATUS_TOO_MANY_OPENED_FILES 0xC000011Fu
#define XBOX_STATUS_CANCELLED 0xC0000120u
#define XBOX_STATUS_UNRECOGNIZED_VOLUME 0xC000014Fu
/* NtAllocateVirtualMemory's kinds, and the protections (PAGE_*). */
#define XBOX_MEM_COMMIT 0x00001000u
#define XBOX_MEM_RESERVE 0x00002000u
#define XBOX_MEM_DECOMMIT 0x00004000u
#define XBOX_MEM_RELEASE 0x00008000u
#define XBOX_MEM_FREE 0x00010000u
#define XBOX_MEM_PRIVATE 0x00020000u
#define XBOX_MEM_MAPPED 0x00040000u
#define XBOX_MEM_RESET 0x00080000u
#define XBOX_MEM_TOP_DOWN 0x00100000u
#define XBOX_MEM_NOZERO 0x00800000u             /* the Xbox's own: the committed pages need not be zeros */
#define XBOX_MEM_IMAGE 0x01000000u
#define XBOX_PAGE_NOACCESS 0x01u
#define XBOX_PAGE_READONLY 0x02u
#define XBOX_PAGE_READWRITE 0x04u
#define XBOX_PAGE_WRITECOPY 0x08u
#define XBOX_PAGE_EXECUTE 0x10u
#define XBOX_PAGE_EXECUTE_READ 0x20u
#define XBOX_PAGE_EXECUTE_READWRITE 0x40u
#define XBOX_PAGE_EXECUTE_WRITECOPY 0x80u
#define XBOX_PAGE_GUARD 0x100u
#define XBOX_PAGE_NOCACHE 0x200u
#define XBOX_PAGE_WRITECOMBINE 0x400u
/* Files: CreateDisposition, CreateOptions, what IoStatusBlock.Information says after an open, attributes, access,
 * share, the information classes. The Xbox's object names are ANSI strings (OBJECT_STRING: u16 Length, u16
 * MaximumLength, the address of its characters), and its OBJECT_ATTRIBUTES is 12 bytes: RootDirectory, ObjectName,
 * Attributes. */
#define XBOX_FILE_SUPERSEDE 0u
#define XBOX_FILE_OPEN 1u
#define XBOX_FILE_CREATE 2u
#define XBOX_FILE_OPEN_IF 3u
#define XBOX_FILE_OVERWRITE 4u
#define XBOX_FILE_OVERWRITE_IF 5u
#define XBOX_FILE_DIRECTORY_FILE 0x00000001u
#define XBOX_FILE_SYNCHRONOUS_IO_ALERT 0x00000010u
#define XBOX_FILE_SYNCHRONOUS_IO_NONALERT 0x00000020u
#define XBOX_FILE_NON_DIRECTORY_FILE 0x00000040u
#define XBOX_FILE_OPENED 1u
#define XBOX_FILE_ATTRIBUTE_READONLY 0x01u
#define XBOX_FILE_ATTRIBUTE_HIDDEN 0x02u
#define XBOX_FILE_ATTRIBUTE_SYSTEM 0x04u
#define XBOX_FILE_ATTRIBUTE_DIRECTORY 0x10u
#define XBOX_FILE_ATTRIBUTE_ARCHIVE 0x20u
#define XBOX_FILE_ATTRIBUTE_NORMAL 0x80u
#define XBOX_GENERIC_READ 0x80000000u
#define XBOX_GENERIC_WRITE 0x40000000u
#define XBOX_SYNCHRONIZE 0x00100000u
#define XBOX_FILE_SHARE_READ 1u
#define XBOX_FILE_SHARE_WRITE 2u
#define XBOX_OBJ_CASE_INSENSITIVE 0x40u
#define XBOX_FILE_DIRECTORY_INFORMATION 1u
#define XBOX_FILE_BASIC_INFORMATION 4u
#define XBOX_FILE_STANDARD_INFORMATION 5u
#define XBOX_FILE_POSITION_INFORMATION 14u
#define XBOX_FILE_END_OF_FILE_INFORMATION 20u
#define XBOX_FILE_NETWORK_OPEN_INFORMATION 34u
#define XBOX_FILE_FS_VOLUME_INFORMATION 1u
#define XBOX_FILE_FS_SIZE_INFORMATION 3u
#define XBOX_FILE_FS_DEVICE_INFORMATION 4u
#define XBOX_FILE_FS_ATTRIBUTE_INFORMATION 5u
/* The dispatcher objects (their DISPATCHER_HEADER: u8 Type, u8 Absolute, u8 Size in words, u8 Inserted, s32
 * SignalState, then the wait list's two links: 16 bytes, in the guest's memory). */
#define XBOX_EVENT_NOTIFICATION_OBJECT 0u
#define XBOX_EVENT_SYNCHRONIZATION_OBJECT 1u
#define XBOX_MUTANT_OBJECT 2u
#define XBOX_QUEUE_OBJECT 4u
#define XBOX_SEMAPHORE_OBJECT 5u
#define XBOX_THREAD_OBJECT 6u
#define XBOX_TIMER_NOTIFICATION_OBJECT 8u
#define XBOX_TIMER_SYNCHRONIZATION_OBJECT 9u
#define XBOX_WAIT_ALL 0u
#define XBOX_WAIT_ANY 1u
/* HalReturnToFirmware's routines. */
#define XBOX_HAL_HALT 0u
#define XBOX_HAL_REBOOT 1u
#define XBOX_HAL_QUICK_REBOOT 2u                /* back to the dashboard */
#define XBOX_HAL_FATAL_ERROR 4u

/* ================================================================ the formats the screen may show
 * The linear colour formats of the Xbox's Direct3D (D3DFMT_LIN_*, the NV2A's texture format numbers), as
 * AvSetDisplayMode's Format; to be checked against a real game's call in a later step: the trial programs use them. */
#define XBOX_FMT_LIN_A1R5G5B5 0x10u             /* 2 bytes a point: bits 0-4 blue, 5-9 green, 10-14 red */
#define XBOX_FMT_LIN_R5G6B5 0x11u               /* 2 bytes: bits 0-4 blue, 5-10 green, 11-15 red */
#define XBOX_FMT_LIN_A8R8G8B8 0x12u             /* 4 bytes: blue, green, red, alpha (in memory order) */
#define XBOX_FMT_LIN_X1R5G5B5 0x1Cu             /* as A1R5G5B5 */
#define XBOX_FMT_LIN_X8R8G8B8 0x1Eu             /* as A8R8G8B8 */

/* ================================================================ the formats on the disc (public descriptions;
 * xbe.c and xiso.c read them, essais/xbe.py and essais/xiso.py write them; all little-endian)
 *
 * XBE image header (at the file's start, and copied to the base address with the rest of its headers):
 *   0x000 "XBEH"           0x104 base address         0x108 size of headers      0x10C size of image
 *   0x110 size of image header                         0x114 time and date        0x118 certificate's address
 *   0x11C sections         0x120 section headers' address                        0x124 initialization flags
 *   0x128 entry point (XOR a key)                      0x12C TLS directory's address (0: none)
 *   0x130 stack size       0x134 PE heap reserve      0x138 PE heap commit       0x13C PE base address
 *   0x140 PE size of image 0x144 PE checksum          0x148 PE time and date
 *   0x14C debug path's address   0x150 debug file name's address   0x154 debug UTF-16 file name's address
 *   0x158 kernel thunk table's address (XOR a key)    0x15C non-kernel import directory's address
 *   0x160 library versions 0x164 their address        0x168 kernel library version's address
 *   0x16C XAPI library version's address              0x170 logo bitmap's address  0x174 its size
 * Every address is the guest's (base + offset in the headers). The keys: the entry point's and the thunk table's
 * address are XORed with the retail, debug or beta key; the right one gives an address inside the image.
 * Certificate: 0x000 its size, 0x004 time and date, 0x008 title ID, 0x00C title name (40 UTF-16 characters),
 *   0x05C alternate title IDs (16), 0x09C allowed media, 0x0A0 game region, 0x0A4 ratings, 0x0A8 disc number,
 *   0x0AC version, 0x0B0 LAN key (16 bytes), 0x0C0 signature key (16), 0x0D0 alternate signature keys (16 x 16).
 * Section header (0x38 bytes): 0x00 flags (XBOX_XBE_SECTION_*), 0x04 virtual address, 0x08 virtual size, 0x0C file
 *   offset, 0x10 file size, 0x14 name's address, 0x18 the section's reference count (u32), 0x1C head shared page
 *   reference count's address, 0x20 tail's (u16 counters), 0x24 SHA-1 digest (20 bytes).
 * TLS directory (0x18 bytes): data start, data end, the TLS index's address, the callbacks' address (a list ended
 *   by 0), size of zero fill, characteristics.
 * Library version (0x10 bytes): name (8 bytes), major, minor, build (u16), flags (u16: QFE 0x1FFF, approved 0x6000,
 *   debug 0x8000).
 * Kernel thunk table: u32 entries, 0x80000000 | ordinal, ended by 0; the loader writes in each the address of that
 *   export (kernel_export_address).
 *
 * XDVDFS (an XISO): sectors of 2048 bytes. The volume descriptor at sector 32 of the partition: "MICROSOFT*XBOX*MEDIA"
 *   (20 bytes), the root directory table's sector (u32), its size in bytes (u32), a file time (8), and the same 20
 *   bytes again at 0x7EC. A full disc's image has its game partition further on (XBOX_XISO_PARTITIONS).
 * Directory entry (in its directory's table, 4-byte aligned, never across a sector: 0xFF fills the rest): u16 left,
 *   u16 right (offsets in the table, in 4-byte units; 0: none; 0xFFFF: no entry here), u32 sector, u32 size,
 *   u8 attributes (XBOX_FILE_ATTRIBUTE_*), u8 name length, the name's bytes (no zero). The entries form a binary tree
 *   from offset 0, ordered by their names compared without case: each ASCII letter a-z upper-cased (as NT's
 *   RtlUpperChar does), then the bytes compared unsigned, a shorter prefix first (xiso.c and essais/xiso.py). */
#define XBOX_XBE_MAGIC 0x48454258u              /* "XBEH", read as a little-endian u32 */
#define XBOX_XBE_ENTRY_RETAIL 0xA8FC57ABu
#define XBOX_XBE_ENTRY_DEBUG 0x94859D4Bu
#define XBOX_XBE_ENTRY_BETA 0xE682F45Bu
#define XBOX_XBE_THUNK_RETAIL 0x5B6D40B6u
#define XBOX_XBE_THUNK_DEBUG 0xEFB1F152u
#define XBOX_XBE_THUNK_BETA 0x46437DCDu
#define XBOX_XBE_SECTION_WRITABLE 0x01u
#define XBOX_XBE_SECTION_PRELOAD 0x02u
#define XBOX_XBE_SECTION_EXECUTABLE 0x04u
#define XBOX_XBE_SECTION_INSERTED_FILE 0x08u
#define XBOX_XBE_SECTION_HEAD_READ_ONLY 0x10u
#define XBOX_XBE_SECTION_TAIL_READ_ONLY 0x20u
#define XBOX_XISO_SECTOR 2048u
#define XBOX_XISO_VOLUME_SECTOR 32u
#define XBOX_XISO_PARTITIONS 4u                 /* where an XDVDFS partition may start in an image, tried in order */
#define XBOX_XISO_PARTITION_AT { 0x00000000ull, 0x18300000ull, 0x0FD90000ull, 0x02080000ull }

/* ================================================================ the processor's state */
enum { X86_EAX, X86_ECX, X86_EDX, X86_EBX, X86_ESP, X86_EBP, X86_ESI, X86_EDI };   /* the encoding's order */
enum { X86_ES, X86_CS, X86_SS, X86_DS, X86_FS, X86_GS };
#define X86_CF 0x00000001u
#define X86_PF 0x00000004u
#define X86_AF 0x00000010u
#define X86_ZF 0x00000040u
#define X86_SF 0x00000080u
#define X86_TF 0x00000100u
#define X86_IF 0x00000200u
#define X86_DF 0x00000400u
#define X86_OF 0x00000800u
#define X86_IOPL 0x00003000u
#define X86_NT 0x00004000u
#define X86_RF 0x00010000u
#define X86_AC 0x00040000u
#define X86_ID 0x00200000u
/* The exceptions' vectors (x->fault.vector). */
enum { X86_DE = 0, X86_DB = 1, X86_BP = 3, X86_OF_TRAP = 4, X86_BR = 5, X86_UD = 6, X86_NM = 7, X86_GP = 13,
       X86_PF_FAULT = 14, X86_MF = 16, X86_AC_FAULT = 17, X86_XM = 19 };

/* A thread's registers: what x86_run runs, what a thread switch saves and puts back (kernel.c). */
struct x86 {
    u32 r[8];                   /* EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI */
    u32 eip;
    u32 eflags;                 /* as the processor's EFLAGS, bit 1 always set; whole at every return of x86_run */
    u32 fs_base, gs_base;       /* FS's base: the thread's KPCR (kernel.c). ES, CS, SS and DS have base 0 (flat). */
    u32 sreg[6];                /* the selectors as last loaded (MOV r/m, Sreg reads them): ES, CS, SS, DS, FS, GS */
    u32 fcw, fsw;               /* x87 control word; status word (TOP in bits 11-13, C0 8, C1 9, C2 10, C3 14; its C1
                                 * not yet worked out while c1_op is not 0: x87.c's x87_fsw gives it whole) */
    u32 fpu_empty;              /* bit i: the physical register R i is empty (its tag 11) */
    u32 raw_live;               /* bit i: R i holds an 80-bit image as it was given: mm[i] with sign and exponent raw_se[i]
                                 * (MMX wrote it: 0xFFFF; or FLD m80, FRSTOR, FXRSTOR loaded an encoding a double cannot
                                 * carry: exponent 0xFFFF, or an unnormal, a pseudo-infinity, a pseudo-NaN). Moves keep
                                 * it whole; an operation that reads it decodes it (an unsupported encoding: IE). */
    u32 fop, fip, fdp;          /* the last x87 instruction's opcode (11 bits), its address, its operand's (best effort) */
    u32 mxcsr;
    u32 c1_op;                  /* x87.c's: the last rounding whose C1 is worked out only when the status word is read
                                 * (PE was set already: nothing else to learn from it); 0 none. Its operands, result: */
    double c1_a, c1_b, c1_r;
    double st[8];               /* R0-R7: the 80-bit values as double (53 bits kept); ST(i) is st[(TOP + i) & 7] */
    u64 mm[8];                  /* MM0-MM7 (MM i is R i's 64-bit mantissa) */
    u16 raw_se[8];              /* R i's sign and exponent when raw_live has bit i */
    u32 xmm[8][4];              /* XMM0-XMM7: four single-precision numbers each, as their bits, lane 0 first */
};

/* The processor's own state that is not a thread's (x86.c). */
#define X86_MSRS 32u
#define X86_TRAIL 32u
struct x86_system {
    u32 cr0, cr2, cr3, cr4;     /* MOV CRn reads them back; writes are kept, change nothing */
    u32 dr[8];
    u32 msr_index[X86_MSRS], msr_low[X86_MSRS], msr_high[X86_MSRS], msrs;   /* WRMSR's, read back by RDMSR */
    u32 trail[X86_TRAIL], trail_at;     /* the last jumps' targets (only when built with XBOX_TRACE) */
    u32 counts[16];             /* x86.c's own counters (for the journal: unmasked FPU exceptions, I/O...) */
    u32 own[64];                /* x86.c's own use */
};

/* What x86_run says when it returns, and what the kernel or a device may set in x->stop. */
enum { XBOX_STOP_DONE, XBOX_STOP_KERNEL, XBOX_STOP_INT3, XBOX_STOP_HALT, XBOX_STOP_FAULT, XBOX_STOP_REQUEST };

/* An exception the processor reported (x86.c; mem.c raises `pending` for a page fault, x86.c completes it). */
struct xbox_fault {
    u32 pending;                /* a memory access failed in the current instruction (mem_read, mem_write) */
    u32 vector;                 /* X86_DE ... X86_XM, or an INT n's n */
    u32 code;                   /* #PF: bit 0 the page was present, bit 1 a write, bit 4 a fetch; #GP: 0 */
    u32 address;                /* #PF: the address (CR2) */
    u32 eip;                    /* the instruction that faulted */
};

/* ================================================================ the memory (mem.c) */
#define XBOX_REGIONS 4096u
#define XBOX_MMIO_CELLS 4096u
enum { XBOX_REGION_FREE, XBOX_REGION_RESERVED, XBOX_REGION_IMAGE, XBOX_REGION_CONTIGUOUS, XBOX_REGION_SYSTEM };
struct xbox_region { u32 base, pages, kind, protect; };   /* a piece of the address space given out */
struct xbox_mmio_cell { u32 address, value; };            /* a device's register written (address 0: free) */
struct xbox_mem {
    u32 used[XBOX_RAM_PAGES / 32u];     /* the physical pages given out or kept (bit set) */
    u32 free_pages;
    struct xbox_region region[XBOX_REGIONS];
    u32 regions;                        /* the table's entries in use (mem.c may keep it as it likes) */
    u32 generation;                     /* changes whenever the page table does: pointers from mem_host expire */
    struct xbox_mmio_cell cell[XBOX_MMIO_CELLS];
    u32 dma_put, dma_get;               /* the NV2A's push buffer (stub: GET follows PUT at once) */
    u32 crtc_intr;                      /* PCRTC_INTR's pending bits */
    u32 pci_address;                    /* the I/O port 0xCF8 */
    u32 device_reads, device_writes, port_reads, port_writes, device_last, port_last;   /* for the journal */
    u32 own[64];
};

/* The picture the screen shows (xbox_display). */
struct xbox_display {
    u32 phys;                   /* its first point's physical address (a point of row y: phys + y * pitch) */
    u32 width, height;          /* points */
    u32 pitch;                  /* bytes a row */
    u32 format;                 /* XBOX_FMT_* */
    u32 bytes;                  /* bytes a point: 2 or 4 */
};

/* What AvSetDisplayMode said and where the screen's picture starts: kernel.c writes mode, format, pitch, frame,
 * set (and crtc_start, at AvSetDisplayMode, as the real kernel does); mem.c writes crtc_start and flips when the
 * guest writes XBOX_NV2A_PCRTC_START; kernel.c counts vblank. */
struct xbox_video {
    u32 mode, format, pitch, frame, set;
    u32 crtc_start, flips;
    u32 vblank;
};

/* ================================================================ the disc (xiso.c) */
#define XBOX_NAME_MOST 255u
#define XBOX_DISC_CACHE 8u
/* A file or a directory of the disc, as its directory entry says. */
struct xbox_dirent {
    u32 sector, bytes;          /* where it is (in the partition), how long (a directory: its table's bytes) */
    u32 attributes;             /* XBOX_FILE_ATTRIBUTE_* */
    u32 name_bytes;
    char name[XBOX_NAME_MOST + 1];   /* its name, ended by 0 */
};
struct xbox_disc {
    u32 found;                  /* 1: an XDVDFS volume was found */
    u32 partition;              /* which of XBOX_XISO_PARTITION_AT */
    u64 base;                   /* its byte offset in the image */
    struct xbox_dirent root;
    u64 cache_at[XBOX_DISC_CACHE];       /* the directory sectors read last (offset in the image; ~0: none) */
    u32 cache_age[XBOX_DISC_CACHE];
    u8 cache[XBOX_DISC_CACHE][XBOX_XISO_SECTOR];
    u32 reads, failures;        /* calls to the host, those that gave less than asked */
    u64 bytes_read;
};

/* ================================================================ the program (xbe.c) */
#define XBOX_XBE_SECTIONS 96u
#define XBOX_XBE_LIBRARIES 48u
enum { XBOX_XBE_NONE, XBOX_XBE_RETAIL, XBOX_XBE_DEBUG, XBOX_XBE_BETA };      /* x->xbe.kind: the keys that fit */
enum { XBOX_XBE_OK, XBOX_XBE_READ, XBOX_XBE_MAGIC_BAD, XBOX_XBE_HEADER, XBOX_XBE_KEYS, XBOX_XBE_SECTION,
       XBOX_XBE_MEMORY, XBOX_XBE_IMPORTS, XBOX_XBE_TOO_MANY };           /* x->xbe.error */
struct xbox_xbe_section {
    u32 flags, va, vsize, raw, rsize;   /* as its header says */
    u32 header;                 /* its header's guest address (what XeLoadSection is given) */
    u32 loaded;                 /* 1: its bytes are in memory now */
};
struct xbox_xbe_library { char name[9]; u8 debug; u16 major, minor, build, qfe; };
struct xbox_xbe {
    u32 loaded;                 /* 1 once xbe_load took it */
    u32 kind;                   /* XBOX_XBE_RETAIL, _DEBUG, _BETA */
    u32 error;                  /* XBOX_XBE_* when refused */
    u32 base, image_bytes, header_bytes;
    u32 entry, thunk;           /* decoded */
    u32 stack_bytes;            /* the header's stack size */
    u32 init_flags;
    u32 tls;                    /* the TLS directory's address (0: none), and its fields */
    u32 tls_start, tls_end, tls_index, tls_callbacks, tls_zero;
    u32 cert, title_id, region, media, version, disc_number;
    u32 imports;                /* kernel thunks resolved */
    u32 sections;
    struct xbox_xbe_section section[XBOX_XBE_SECTIONS];
    u32 libraries;
    struct xbox_xbe_library library[XBOX_XBE_LIBRARIES];
    struct xbox_dirent file;    /* where it is on the disc (XeLoadSection reads it again) */
};

/* ================================================================ the kernel (kernel.c, kthread.c) */
#define XBOX_THREADS 64u
#define XBOX_WAIT_MOST 64u                      /* MAXIMUM_WAIT_OBJECTS */
#define XBOX_HANDLES 1024u
#define XBOX_FILES 64u
#define XBOX_LINKS 16u
#define XBOX_TIMERS 128u                        /* armed at once; beyond, refused and counted (timers_refused) */
#define XBOX_DPCS 64u
#define XBOX_POOL 4096u
#define XBOX_DEBUG_BYTES 4096u
#define XBOX_SETTINGS 32u
#define XBOX_MISSING 16u
enum { XBOX_THREAD_FREE, XBOX_THREAD_READY, XBOX_THREAD_WAITING, XBOX_THREAD_ENDED };
struct xbox_thread {
    u32 state;                  /* XBOX_THREAD_* */
    u32 id;                     /* the guest's thread number (ETHREAD's UniqueThread) */
    u32 ethread, kpcr;          /* its KTHREAD/ETHREAD and its processor block (its FS base), in the guest's memory */
    u32 stack_base, stack_limit;    /* its stack, from stack_limit up to stack_base */
    u32 tls;                    /* its TLS area (KTHREAD.TlsData), 0: none */
    s32 priority;
    u32 suspend;                /* its suspend count */
    u32 internal;               /* 1: the kernel's own (the DPC thread): no ETHREAD, not counted as the game's */
    u32 handles;                /* handles that name it */
    u32 wait_count, wait_all, wait_alertable;
    u32 wait_object[XBOX_WAIT_MOST];     /* the dispatcher objects it waits for (guest addresses) */
    u32 wait_status;            /* what its wait gives when it ends (written then) */
    u32 exit_status;
    u64 wait_until;             /* when its wait times out (the kernel's time, 100 ns), ~0: never */
    u64 instructions;           /* run in this slot so far (for the journal): not emptied when a thread ended and
                                 * the slot is given to another, so that the sum over the slots is every
                                 * instruction the machine ran */
    struct x86 cpu;             /* its registers while it does not run */
};
struct xbox_handle { u32 kind, object, refs, extra; };    /* kernel.c's: what it names (kind 0: free) */
struct xbox_file {              /* an open file or directory of the disc */
    u32 used, device, flags;
    u32 cursor;                 /* a directory's listing: xiso_list's cursor */
    u64 position;
    struct xbox_dirent entry;
    char mask[64];              /* a directory's listing: its mask */
};
struct xbox_link { char name[64], target[64]; };          /* a symbolic link ("\??\D:" -> "\Device\CdRom0") */
struct xbox_timer { u32 used, timer, dpc, period; u64 due; };   /* an armed KTIMER (guest address) */
struct xbox_block { u32 va, bytes; };                     /* a block of the kernel's pool (ExAllocatePool) */
struct xbox_kernel {
    struct xbox_thread thread[XBOX_THREADS];
    u32 current;                /* the thread whose registers are in x->cpu (XBOX_THREADS: none) */
    u32 alive;                  /* the game's threads not ended */
    u32 next_id;
    u32 dpc_thread;             /* the kernel's DPC thread (XBOX_THREADS: none) */
    struct xbox_handle handle[XBOX_HANDLES];
    struct xbox_file file[XBOX_FILES];
    struct xbox_link link[XBOX_LINKS];
    struct xbox_timer timer[XBOX_TIMERS];
    u32 dpc[XBOX_DPCS], dpc_head, dpc_count;     /* KDPCs queued (guest addresses), round */
    struct xbox_block pool[XBOX_POOL];
    u32 pool_count;
    u32 irql;
    u64 time;                   /* the system time: 100 ns since 1 January 1601 */
    u64 time_cycles;            /* x->cycles when `time` was last brought up to it */
    u64 interrupt_time;         /* 100 ns since the machine started */
    u32 tick_count;             /* milliseconds since the machine started (KeTickCount) */
    u32 calls_total;
    u32 calls[XBOX_TRAPS];      /* each trap number's calls (the exports: 1-378) */
    u32 missing[XBOX_MISSING], missing_count;   /* exports called that are not written yet (the first ones) */
    u32 export_address[XBOX_TRAPS];             /* what kernel_export_address gives */
    char debug[XBOX_DEBUG_BYTES];               /* DbgPrint's text, round: byte n of all at debug[n % XBOX_DEBUG_BYTES] */
    u32 debug_total;            /* bytes written since the start */
    u32 debug_lines;
    u32 setting_index[XBOX_SETTINGS], setting_value[XBOX_SETTINGS], settings;   /* ExSaveNonVolatileSetting's */
    u32 timers_refused;         /* timers not armed: the table (XBOX_TIMERS) was full (for the journal) */
    u32 dpcs_refused;           /* DPCs not queued: the queue (XBOX_DPCS) was full, or no DPC thread (for the journal) */
    u32 own[256];               /* kernel.c's own use */
};

/* ================================================================ the pads (the host writes them; nothing reads them in
 * this first step: XInput lives in the game's own libraries and talks to the USB controller) */
#define XBOX_PAD_UP 0x0001u
#define XBOX_PAD_DOWN 0x0002u
#define XBOX_PAD_LEFT 0x0004u
#define XBOX_PAD_RIGHT 0x0008u
#define XBOX_PAD_START 0x0010u
#define XBOX_PAD_BACK 0x0020u
#define XBOX_PAD_LEFT_THUMB 0x0040u
#define XBOX_PAD_RIGHT_THUMB 0x0080u
enum { XBOX_PAD_A, XBOX_PAD_B, XBOX_PAD_X, XBOX_PAD_Y, XBOX_PAD_BLACK, XBOX_PAD_WHITE, XBOX_PAD_LEFT_TRIGGER,
       XBOX_PAD_RIGHT_TRIGGER };                /* analog[]'s order: 0-255 each */
struct xbox_pad {
    u32 present;
    u32 buttons;                /* XBOX_PAD_UP ... XBOX_PAD_RIGHT_THUMB */
    u8 analog[8];
    s16 lx, ly, rx, ry;         /* the sticks, up and right positive */
};

/* ================================================================ the host's (the program or the bench) */
struct xbox_host {
    void *self;                 /* given back to each callback */
    /* The disc's image (an XISO, or a whole disc's image): up to `bytes` bytes from byte `offset` into `out`;
     * returns how many were read (fewer at its end, 0 past it or on an error). */
    u32 (*disc_read)(void *self, u64 offset, void *out, u32 bytes);
    u64 disc_bytes;             /* the image's size; 0: no disc */
    /* Seconds since 1 January 1970 (universal time) now, or 0 when unknown; read once, at xbox_start. */
    u32 (*utc)(void *self);
};

/* ================================================================ the whole machine */
enum { XBOX_OFF, XBOX_RUNNING, XBOX_STUCK, XBOX_ENDED };  /* x->state: STUCK: every thread waits and nothing will
                                                           * wake one (no timeout, no timer): time goes on, empty */
enum { XBOX_END_NONE, XBOX_END_RETURN, XBOX_END_THREADS, XBOX_END_FAULT, XBOX_END_BUGCHECK, XBOX_END_MISSING,
       XBOX_END_INT3, XBOX_END_BOOT };
struct xbox_end {
    u32 reason;                 /* XBOX_END_*: HalReturnToFirmware, every thread ended, an exception, KeBugCheck(Ex),
                                 * an export that cannot be called (kind U), an INT3, xbox_boot's failure */
    u32 code;                   /* the routine, the vector, the bug check code, the ordinal, 3, XBOX_BOOT_* */
    u32 eip, address;           /* where; the fault's address (or the bug check's first parameter) */
    u32 thread;                 /* which thread (its index) */
};
enum { XBOX_BOOT_OK, XBOX_BOOT_NO_DISC, XBOX_BOOT_NO_VOLUME, XBOX_BOOT_NO_XBE, XBOX_BOOT_BAD_XBE, XBOX_BOOT_NO_MEMORY };

struct xbox {
    struct x86 cpu;             /* the running thread's registers: x86.c while it runs, kernel.c between runs */
    u64 cycles;                 /* the machine's time: instructions run since the start, and idle time skipped */
    u32 executed;               /* instructions the last x86_run ran (x86.c) */
    u32 stop;                   /* not 0: the run ends after the current instruction and x86_run returns this */
    struct xbox_fault fault;
    struct x86_system sys;      /* (x86.c) */
    u32 state;                  /* XBOX_OFF ... XBOX_ENDED (kernel.c) */
    struct xbox_end end;        /* (kernel.c) */
    u32 frames;                 /* (kernel.c) pictures of the screen since the start */
    struct xbox_mem mem;        /* (mem.c) */
    struct xbox_disc disc;      /* (xiso.c) */
    struct xbox_xbe xbe;        /* (xbe.c) */
    struct xbox_video video;    /* (kernel.c and mem.c: see there) */
    struct xbox_kernel k;       /* (kernel.c, kthread.c) */
    struct xbox_pad pad[4];     /* (the host) */
    u8 bounce[XBOX_BOUNCE_BYTES];   /* for any part, between two of its own calls: never kept across a call to
                                     * another part */
    /* The host's: given to xbox_start, never part of a kept state. */
    u8 *ram;                    /* XBOX_RAM_BYTES */
    u32 *pages;                 /* XBOX_PAGE_ENTRIES */
    struct xbox_host host;
};

/* ================================================================ x86.c (+ x87.c, sse.c): the processor
 * It calls nothing of the other parts but mem_read, mem_write, mem_host, mem_port_read, mem_port_write and
 * kernel_call (and the helpers of this file). */

/* The processor as the kernel leaves it for a program: flat 32-bit protected mode with paging (CR0 0x80010033, CR4
 * 0x00000610, CR3 0), x->cpu as x86_thread_state(&x->cpu, 0, 0, 0) gives it, the MSRs and the trail emptied. */
void x86_reset(struct xbox *x);
/* A new thread's registers in *c: all zero but EIP and ESP; EFLAGS 0x00000202; selectors CS 0x08, SS DS ES 0x10,
 * FS 0x20, GS 0; FS's base; the x87 as NT gives a new thread (FCW 0x027F, FSW 0, every register empty); MXCSR
 * 0x1F80; MMX and XMM registers 0. */
void x86_thread_state(struct x86 *c, u32 eip, u32 esp, u32 fs_base);
/* Runs x->cpu for at most `instructions` instructions (a REP string instruction counts each of its turns, and may
 * stop between two: EIP then still on it, its registers as far as it went). Returns:
 *   XBOX_STOP_DONE     they ran;
 *   XBOX_STOP_KERNEL   (or any value) what kernel_call returned when not 0: the run ended after the trap;
 *   XBOX_STOP_INT3     an INT3 (CC) ran: EIP after it;
 *   XBOX_STOP_HALT     HLT ran: EIP after it;
 *   XBOX_STOP_FAULT    an exception: x->fault says which (vector, code, address; eip: the instruction's address),
 *                      EIP is on that instruction (its registers may be partly changed: a fault is reported, not
 *                      resumed, in this step);
 *   x->stop's value    when another part set it (x86_run then clears it).
 * x->executed: the instructions run; x->cycles grew by as many. The kernel's trap: the bytes FE 38 lo hi (an
 * invalid encoding on a real Pentium III); x86_run sets EIP after its four bytes, then calls kernel_call(x, lo | hi
 * << 8). Whenever x86_run calls another part (kernel_call, mem_read or mem_write on a device, a port), x->cpu holds
 * every register as it is now (EFLAGS whole), and x->cycles counts every instruction run so far; when that part
 * returns, x86_run takes every register again from x->cpu, and x->cycles too (the kernel may have changed any of
 * them, or added time: KeStallExecutionProcessor). */
u32 x86_run(struct xbox *x, u32 instructions);
/* The x87, MMX and SSE state to and from FXSAVE's 512-byte image (little-endian, as the processor writes it): FCW,
 * FSW, the abridged tag byte, FOP, FIP, FCS 0, FDP, FDS 0, MXCSR, MXCSR_MASK 0x0000FFBF, the eight registers (ST0
 * first) in their 80-bit form, XMM0-XMM7; the rest zeros. FXSAVE and FXRSTOR use them, and the trials. */
void x86_fx_save(const struct x86 *c, u8 image[512]);
void x86_fx_load(struct x86 *c, const u8 image[512]);

/* ================================================================ mem.c: the memory, the devices, the memory manager */

/* Called by xbox_start (x->ram, x->pages set): every byte of `ram` 0, the page table empty but the fixed windows
 * (XBOX_CONTIGUOUS and XBOX_WRITE_COMBINED: all the physical memory, present and writable; the devices' windows:
 * XBOX_PTE_DEVICE), the physical pages kept: the first 64 KiB, the kernel's (XBOX_KERNEL_PHYS, XBOX_KERNEL_BYTES),
 * the GPU's at the top (XBOX_GPU_INSTANCE_BYTES). */
void mem_start(struct xbox *x);
/* The processor's slow path, for 1, 2 or 4 bytes (little-endian): across two pages, a device's page, a write to a
 * page that is not writable or holds code. An access that fails (not present, not writable) sets x->fault.pending,
 * x->fault.vector X86_PF_FAULT, its code and address; a read then gives 0, a write does nothing. Devices: the NV2A,
 * the APU, AC97, USB, the network chip, the flash, as stubs: a register reads back what was written (or its known
 * value); XBOX_NV2A_PCRTC_START written sets x->video.crtc_start (flips + 1); XBOX_NV2A_DMA_PUT written: DMA_GET
 * follows; the PTIMER counts the machine's time in nanoseconds. Counted (x->mem.device_*). */
u32 mem_read(struct xbox *x, u32 va, u32 bytes);
void mem_write(struct xbox *x, u32 va, u32 bytes, u32 value);
/* The host's byte for `va` when its page is present RAM (and, with `write`, writable and not code); the bytes up
 * to the page's end follow it. 0 otherwise. Valid while x->mem.generation is the same. */
u8 *mem_host(struct xbox *x, u32 va, u32 write);
/* IN and OUT (and their string forms): ports as stubs (the PCI configuration's 0xCF8/0xCFC: no device answers,
 * 0xFFFFFFFF; the others: what was written, or 0). Counted. */
u32 mem_port_read(struct xbox *x, u32 port, u32 bytes);
void mem_port_write(struct xbox *x, u32 port, u32 bytes, u32 value);
/* For the kernel and the loaders: guest bytes copied out, in, or filled (mem_fill: with the low byte of `value`),
 * page by page through the page table, without raising any fault and without touching a device (its pages count as
 * absent). 1 when every byte was there (present, and writable for mem_put and mem_fill); else 0, and the bytes
 * before the first bad page are done. */
u32 mem_get(struct xbox *x, u32 va, void *out, u32 bytes);
u32 mem_put(struct xbox *x, u32 va, const void *in, u32 bytes);
u32 mem_fill(struct xbox *x, u32 va, u32 value, u32 bytes);
/* NtAllocateVirtualMemory's work, in the user space (XBOX_USER_LOWEST to XBOX_USER_HIGHEST): `type`
 * XBOX_MEM_RESERVE and/or XBOX_MEM_COMMIT (with XBOX_MEM_TOP_DOWN, XBOX_MEM_NOZERO); *base 0: the place is chosen
 * (bottom up, or top down). A reservation starts on 64 KiB and is whole pages; a commit is whole pages, inside one
 * reservation (or reserves too: a commit without an address reserves first, as NT does), each committed page a
 * fresh physical one, zeros. *base and *bytes then say what was done. Returns an NTSTATUS: SUCCESS, NO_MEMORY,
 * CONFLICTING_ADDRESSES, INVALID_PARAMETER, INVALID_PAGE_PROTECTION. */
u32 mem_virtual_alloc(struct xbox *x, u32 *base, u32 *bytes, u32 type, u32 protect);
/* NtFreeVirtualMemory's: XBOX_MEM_DECOMMIT (the pages back to reserved, their physical pages freed) or
 * XBOX_MEM_RELEASE (a whole reservation, from its base, *bytes 0). Returns an NTSTATUS (SUCCESS, INVALID_PARAMETER,
 * MEMORY_NOT_ALLOCATED, FREE_VM_NOT_AT_BASE, UNABLE_TO_FREE_VM: pages past the reservation). */
u32 mem_virtual_free(struct xbox *x, u32 *base, u32 *bytes, u32 type);
/* NtProtectVirtualMemory's: the committed pages' protection changed (*old: the first page's before); a page not
 * committed: XBOX_STATUS_NOT_COMMITTED. */
u32 mem_virtual_protect(struct xbox *x, u32 *base, u32 *bytes, u32 protect, u32 *old);
/* NtQueryVirtualMemory's MEMORY_BASIC_INFORMATION for `va`: BaseAddress, AllocationBase, AllocationProtect,
 * RegionSize, State (MEM_COMMIT, MEM_RESERVE, MEM_FREE), Protect, Type (MEM_PRIVATE, MEM_IMAGE). An address of the
 * user space (up to XBOX_USER_HIGHEST); above it INVALID_PARAMETER, as NT. */
u32 mem_virtual_query(struct xbox *x, u32 va, u32 info[7]);
/* MmAllocateContiguousMemoryEx's: whole physical pages between `lowest` and `highest` (physical addresses, the
 * last byte at most highest), aligned on `align` (0: a page), seen at XBOX_CONTIGUOUS + their physical address,
 * not cleared. Returns that address, or 0 when there is no such room. */
u32 mem_contiguous_alloc(struct xbox *x, u32 bytes, u32 lowest, u32 highest, u32 align, u32 protect);
/* The kernel's own memory (its pool's pages, the threads' stacks, MmAllocateSystemMemory): whole physical pages,
 * zeros, seen at XBOX_CONTIGUOUS + their physical address. Returns that address, or 0. */
u32 mem_system_alloc(struct xbox *x, u32 bytes, u32 protect);
/* A contiguous or system allocation given back whole, from its first address: its bytes, or 0 when none starts at va. */
u32 mem_free(struct xbox *x, u32 va);
/* The bytes of the allocation (any kind) that starts at `va` (MmQueryAllocationSize), 0 when none does. */
u32 mem_allocation_bytes(struct xbox *x, u32 va);
/* MmGetPhysicalAddress: `va`'s physical address when its page is present RAM, else 0. */
u32 mem_physical(struct xbox *x, u32 va);
/* MmQueryAddressProtect and MmSetAddressProtect (PAGE_* codes; 0 for an address not present, a committed page made
 * PAGE_NOACCESS included). mem_set_protect: 1 when every page of the range was RAM and took the protection; 0, and
 * nothing changed, otherwise. */
u32 mem_protect_of(struct xbox *x, u32 va);
u32 mem_set_protect(struct xbox *x, u32 va, u32 bytes, u32 protect);
/* MmMapIoSpace: an address that sees that physical range: the same address inside a device's window (always
 * there), XBOX_CONTIGUOUS + physical inside the memory; 0 otherwise. */
u32 mem_map_io(struct xbox *x, u32 physical, u32 bytes, u32 protect);
/* MmQueryStatistics' MM_STATISTICS, nine u32: its length (36), total physical pages, available pages, virtual
 * memory bytes committed, reserved, cache pages, pool pages, stack pages, image pages. */
void mem_statistics(struct xbox *x, u32 out[9]);
/* The picture the screen shows now: where x->video.crtc_start says, with what AvSetDisplayMode said (its format,
 * its pitch: width = pitch / bytes a point, at most 1920; height 480 for a width up to 720, 720 up to 1280, 1080
 * beyond, until the video modes' table is known), cut so that every row lies inside `ram`. 1 when there is one to
 * show; 0 before AvSetDisplayMode, or for a format not among XBOX_FMT_*. */
u32 xbox_display(const struct xbox *x, struct xbox_display *d);

/* ================================================================ xiso.c: the disc's file system */

/* Looks for the XDVDFS volume on the host's disc, at each of XBOX_XISO_PARTITION_AT in turn: fills x->disc (its
 * root); 1 when found. */
u32 xiso_open(struct xbox *x);
/* The file or directory at `path` (from the directory `from`, or from the root when `from` is 0): names separated
 * by '\' or '/', compared without case (ASCII); "" or "\" is that directory itself. 1 when found (*out filled). */
u32 xiso_find(struct xbox *x, const struct xbox_dirent *from, const char *path, struct xbox_dirent *out);
/* A directory's entries one by one, in its table's order: *cursor starts at 0; 1 with the next entry in *out, 0
 * when there is no more. */
u32 xiso_list(struct xbox *x, const struct xbox_dirent *dir, u32 *cursor, struct xbox_dirent *out);
/* A file's bytes from `offset`, at most `bytes`, into the host's `out`, or into the guest's memory at `va`
 * (through mem_put, x->bounce): the bytes given (0 at or past its end; fewer at its end, at a disc error, or at a
 * guest page that is not there). */
u32 xiso_read(struct xbox *x, const struct xbox_dirent *file, u32 offset, void *out, u32 bytes);
u32 xiso_read_guest(struct xbox *x, const struct xbox_dirent *file, u32 offset, u32 va, u32 bytes);

/* ================================================================ xbe.c: the program's loader */

/* The XBE `file` of the disc, loaded as the real kernel does: its headers read and checked, its keys found (retail,
 * debug, beta), its image's memory reserved and committed at its base (mem_virtual_alloc), its headers copied
 * there, its sections with the PRELOAD flag (and those that overlap no other) read in and their rest zeros, their
 * reference counts set (its own to 1, its head and tail shared pages' + 1), every kernel thunk resolved
 * (kernel_export_address), the TLS index written 0, x->xbe filled. Returns XBOX_XBE_OK or why it was refused
 * (x->xbe.error too). */
u32 xbe_load(struct xbox *x, const struct xbox_dirent *file);
/* Section `index` read again from the disc (XeLoadSection): its bytes, then zeros to its virtual size. 1 when done. */
u32 xbe_load_section(struct xbox *x, u32 index);

/* ================================================================ kernel.c, kthread.c: the kernel and the machine */

/* A new machine: every field of *x emptied, `ram` and `pages` and the host's callbacks kept in it, mem_start,
 * x86_reset, the kernel's own memory made (its trap stubs, its variables). x->state XBOX_OFF. */
void xbox_start(struct xbox *x, u8 *ram, u32 *pages, const struct xbox_host *host);
/* The disc's volume (xiso_open), its "\default.xbe" (xiso_find), loaded (xbe_load), the link "\??\D:" to
 * "\Device\CdRom0", its main thread made (its stack: the XBE's stack size, 64 KiB at least; its TLS; its KPCR) at its
 * entry point, its return address XBOX_TRAP_ADDRESS(XBOX_TRAP_THREAD_END). XBOX_BOOT_OK and x->state XBOX_RUNNING; or
 * why not (XBOX_BOOT_*), x->state XBOX_ENDED and x->end XBOX_END_BOOT. */
u32 xbox_boot(struct xbox *x);
/* The machine for `cycles` of its time: its threads in turn (priorities, waits, XBOX_SLICE), its timers, its
 * timeouts, its DPCs, the idle time skipped to the next event, the screen's pictures counted (x->frames,
 * x->video.vblank), the guest's time variables brought up to date. Returns x->state. */
u32 xbox_run(struct xbox *x, u32 cycles);
/* Up to the screen's next picture (x->cycles reaching the next multiple of XBOX_FRAME_CYCLES). Returns x->state. */
u32 xbox_run_frame(struct xbox *x);
/* The trap `number` ran (x86.c): an export of the kernel (1-378), or one of the kernel's own (XBOX_TRAP_*). x->cpu
 * is the calling thread's: ESP points at the return address and the arguments follow it (stdcall, cdecl), or the
 * first two are in ECX and EDX (fastcall). It does the work, puts the result in EAX (EDX:EAX for 64 bits), pops what
 * the convention says and sets EIP to the return address. An export not written yet: popped as its convention says,
 * nothing written, EAX STATUS_NOT_IMPLEMENTED for one that returns an NTSTATUS (kernel.c's list), 0 for the others
 * (VOID, BOOLEAN, a pointer, a count), noted in x->k.missing, the machine goes on; one of kind U ends it
 * (XBOX_END_MISSING). Returns 0 to go on, or XBOX_STOP_KERNEL to end the run (the thread waits, yields or ended; the
 * machine ended). */
u32 kernel_call(struct xbox *x, u32 number);
/* What the XBE's thunk for `ordinal` gets: the variable's address for a data export, XBOX_TRAP_ADDRESS(ordinal)
 * for a function (written or not); 0 for any number but the exports' (1 to XBOX_EXPORTS_LAST): xbe_load then
 * refuses the XBE (no XBE may import the kernel's own traps, XBOX_TRAP_THREAD_END and after). */
u32 kernel_export_address(struct xbox *x, u32 ordinal);

/* ================================================================ helpers for every part */

/* A guest word at p, low byte first, whatever the processor this runs on. */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
static inline u32 le32(const u8 *p) { u32 v; __builtin_memcpy(&v, p, 4); return __builtin_bswap32(v); }
static inline u16 le16(const u8 *p) { u16 v; __builtin_memcpy(&v, p, 2); return __builtin_bswap16(v); }
static inline void put32(u8 *p, u32 v) { v = __builtin_bswap32(v); __builtin_memcpy(p, &v, 4); }
static inline void put16(u8 *p, u16 v) { v = __builtin_bswap16(v); __builtin_memcpy(p, &v, 2); }
#else
static inline u32 le32(const u8 *p) { u32 v; __builtin_memcpy(&v, p, 4); return v; }
static inline u16 le16(const u8 *p) { u16 v; __builtin_memcpy(&v, p, 2); return v; }
static inline void put32(u8 *p, u32 v) { __builtin_memcpy(p, &v, 4); }
static inline void put16(u8 *p, u16 v) { __builtin_memcpy(p, &v, 2); }
#endif
static inline u64 le64(const u8 *p) { return (u64)le32(p) | ((u64)le32(p + 4) << 32); }
static inline void put64(u8 *p, u64 v) { put32(p, (u32)v); put32(p + 4, (u32)(v >> 32)); }

/* n / d for a 64-bit n and a 32-bit d (not 0), without the compiler's 64-bit division (the console has none); the
 * remainder in *rem when rem is not 0. Slow (32 turns): not for every instruction. */
static inline u64 xbox_udiv64(u64 n, u32 d, u32 *rem) {
    u32 hi = (u32)(n >> 32), lo = (u32)n, q_hi = hi / d, r = hi % d, q_lo = 0;
    for (u32 i = 0; i < 32u; ++i) {
        u32 carry = r >> 31;
        r = (r << 1) | (lo >> 31);
        lo <<= 1;
        q_lo <<= 1;
        if (carry || r >= d) {
            r -= d;
            q_lo |= 1u;
        }
    }
    if (rem) *rem = r;
    return ((u64)q_hi << 32) | q_lo;
}

/* The processor's fast path: a guest byte, word or double word inside one present RAM page (writable and not code
 * for a write); everything else through mem_read and mem_write. */
#define XBOX_PTE_READ_FAST (XBOX_PTE_PRESENT | XBOX_PTE_RAM)
#define XBOX_PTE_WRITE_MASK (XBOX_PTE_PRESENT | XBOX_PTE_RAM | XBOX_PTE_WRITE | XBOX_PTE_CODE)
#define XBOX_PTE_WRITE_FAST (XBOX_PTE_PRESENT | XBOX_PTE_RAM | XBOX_PTE_WRITE)
static inline u32 xbox_read8(struct xbox *x, u32 va) {
    u32 e = x->pages[va >> 12];
    if ((e & XBOX_PTE_READ_FAST) == XBOX_PTE_READ_FAST) return x->ram[(e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu)];
    return mem_read(x, va, 1u);
}
static inline u32 xbox_read16(struct xbox *x, u32 va) {
    u32 e = x->pages[va >> 12];
    if ((e & XBOX_PTE_READ_FAST) == XBOX_PTE_READ_FAST && (va & 0xFFFu) <= 0xFFEu)
        return le16(x->ram + ((e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu)));
    return mem_read(x, va, 2u);
}
static inline u32 xbox_read32(struct xbox *x, u32 va) {
    u32 e = x->pages[va >> 12];
    if ((e & XBOX_PTE_READ_FAST) == XBOX_PTE_READ_FAST && (va & 0xFFFu) <= 0xFFCu)
        return le32(x->ram + ((e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu)));
    return mem_read(x, va, 4u);
}
static inline void xbox_write8(struct xbox *x, u32 va, u32 value) {
    u32 e = x->pages[va >> 12];
    if ((e & XBOX_PTE_WRITE_MASK) == XBOX_PTE_WRITE_FAST) x->ram[(e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu)] = (u8)value;
    else mem_write(x, va, 1u, value & 0xFFu);
}
static inline void xbox_write16(struct xbox *x, u32 va, u32 value) {
    u32 e = x->pages[va >> 12];
    if ((e & XBOX_PTE_WRITE_MASK) == XBOX_PTE_WRITE_FAST && (va & 0xFFFu) <= 0xFFEu)
        put16(x->ram + ((e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu)), (u16)value);
    else mem_write(x, va, 2u, value & 0xFFFFu);
}
static inline void xbox_write32(struct xbox *x, u32 va, u32 value) {
    u32 e = x->pages[va >> 12];
    if ((e & XBOX_PTE_WRITE_MASK) == XBOX_PTE_WRITE_FAST && (va & 0xFFFu) <= 0xFFCu)
        put32(x->ram + ((e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu)), value);
    else mem_write(x, va, 4u, value);
}

/* For the kernel and the loaders: a guest value of 1, 2 or 4 bytes through mem_get and mem_put (no fault raised);
 * 1 when it was there (*value 0 otherwise). */
static inline u32 xbox_peek(struct xbox *x, u32 va, u32 bytes, u32 *value) {
    u8 b[4] = {0, 0, 0, 0};
    u32 ok = mem_get(x, va, b, bytes);
    *value = ok ? (bytes == 1u ? b[0] : bytes == 2u ? le16(b) : le32(b)) : 0u;
    return ok;
}
static inline u32 xbox_poke(struct xbox *x, u32 va, u32 bytes, u32 value) {
    u8 b[4];
    put32(b, value);
    return mem_put(x, va, b, bytes);
}

/* ================================================================ the kernel's exports
 * Every export of the retail kernel, from the public lists (xboxdevwiki's "Kernel" page): its ordinal, its name, its
 * kind, its arguments in 32-bit words.
 *   S stdcall (the callee pops its arguments), result in EAX;   Q the same with a 64-bit result in EDX:EAX;
 *   F fastcall (the first two words in ECX and EDX, the callee pops the others);   G the same, 64-bit result;
 *   C cdecl (the caller pops; DbgPrint's family; the count is of the fixed arguments);
 *   D a variable (its thunk holds its address);   U unknown or unused: calling it ends the machine.
 * Notes: 32 ExfInterlockedInsertHeadList is said stdcall on that page, fastcall here, as its "f" and its siblings 33
 * and 34; 19 ExInterlockedAddLargeInteger: Addend and an 8-byte Increment, no spin lock (as 21 has none): both to be
 * checked against a game. kernel.c implements them, essais/xbe.py builds the trial programs' calls from this list,
 * the journal names them: X(ordinal, name, kind, words). */
#define XBOX_KERNEL_EXPORTS(X) \
    X(1, AvGetSavedDataAddress, S, 0) \
    X(2, AvSendTVEncoderOption, S, 4) \
    X(3, AvSetDisplayMode, S, 6) \
    X(4, AvSetSavedDataAddress, S, 1) \
    X(5, DbgBreakPoint, S, 0) \
    X(6, DbgBreakPointWithStatus, S, 1) \
    X(7, DbgLoadImageSymbols, S, 3) \
    X(8, DbgPrint, C, 1) \
    X(9, HalReadSMCTrayState, S, 2) \
    X(10, DbgPrompt, S, 3) \
    X(11, DbgUnLoadImageSymbols, S, 3) \
    X(12, ExAcquireReadWriteLockExclusive, S, 1) \
    X(13, ExAcquireReadWriteLockShared, S, 1) \
    X(14, ExAllocatePool, S, 1) \
    X(15, ExAllocatePoolWithTag, S, 2) \
    X(16, ExEventObjectType, D, 0) \
    X(17, ExFreePool, S, 1) \
    X(18, ExInitializeReadWriteLock, S, 1) \
    X(19, ExInterlockedAddLargeInteger, Q, 3) \
    X(20, ExInterlockedAddLargeStatistic, F, 2) \
    X(21, ExInterlockedCompareExchange64, G, 3) \
    X(22, ExMutantObjectType, D, 0) \
    X(23, ExQueryPoolBlockSize, S, 1) \
    X(24, ExQueryNonVolatileSetting, S, 5) \
    X(25, ExReadWriteRefurbInfo, S, 3) \
    X(26, ExRaiseException, S, 1) \
    X(27, ExRaiseStatus, S, 1) \
    X(28, ExReleaseReadWriteLock, S, 1) \
    X(29, ExSaveNonVolatileSetting, S, 4) \
    X(30, ExSemaphoreObjectType, D, 0) \
    X(31, ExTimerObjectType, D, 0) \
    X(32, ExfInterlockedInsertHeadList, F, 2) \
    X(33, ExfInterlockedInsertTailList, F, 2) \
    X(34, ExfInterlockedRemoveHeadList, F, 1) \
    X(35, FscGetCacheSize, S, 0) \
    X(36, FscInvalidateIdleBlocks, S, 0) \
    X(37, FscSetCacheSize, S, 1) \
    X(38, HalClearSoftwareInterrupt, F, 1) \
    X(39, HalDisableSystemInterrupt, S, 1) \
    X(40, HalDiskCachePartitionCount, D, 0) \
    X(41, HalDiskModelNumber, D, 0) \
    X(42, HalDiskSerialNumber, D, 0) \
    X(43, HalEnableSystemInterrupt, S, 2) \
    X(44, HalGetInterruptVector, S, 2) \
    X(45, HalReadSMBusValue, S, 4) \
    X(46, HalReadWritePCISpace, S, 6) \
    X(47, HalRegisterShutdownNotification, S, 2) \
    X(48, HalRequestSoftwareInterrupt, F, 1) \
    X(49, HalReturnToFirmware, S, 1) \
    X(50, HalWriteSMBusValue, S, 4) \
    X(51, InterlockedCompareExchange, F, 3) \
    X(52, InterlockedDecrement, F, 1) \
    X(53, InterlockedIncrement, F, 1) \
    X(54, InterlockedExchange, F, 2) \
    X(55, InterlockedExchangeAdd, F, 2) \
    X(56, InterlockedFlushSList, F, 1) \
    X(57, InterlockedPopEntrySList, F, 1) \
    X(58, InterlockedPushEntrySList, F, 2) \
    X(59, IoAllocateIrp, S, 1) \
    X(60, IoBuildAsynchronousFsdRequest, S, 6) \
    X(61, IoBuildDeviceIoControlRequest, S, 9) \
    X(62, IoBuildSynchronousFsdRequest, S, 7) \
    X(63, IoCheckShareAccess, S, 5) \
    X(64, IoCompletionObjectType, D, 0) \
    X(65, IoCreateDevice, S, 6) \
    X(66, IoCreateFile, S, 10) \
    X(67, IoCreateSymbolicLink, S, 2) \
    X(68, IoDeleteDevice, S, 1) \
    X(69, IoDeleteSymbolicLink, S, 1) \
    X(70, IoDeviceObjectType, D, 0) \
    X(71, IoFileObjectType, D, 0) \
    X(72, IoFreeIrp, S, 1) \
    X(73, IoInitializeIrp, S, 3) \
    X(74, IoInvalidDeviceRequest, S, 2) \
    X(75, IoQueryFileInformation, S, 5) \
    X(76, IoQueryVolumeInformation, S, 5) \
    X(77, IoQueueThreadIrp, S, 1) \
    X(78, IoRemoveShareAccess, S, 2) \
    X(79, IoSetIoCompletion, S, 5) \
    X(80, IoSetShareAccess, S, 4) \
    X(81, IoStartNextPacket, S, 1) \
    X(82, IoStartNextPacketByKey, S, 2) \
    X(83, IoStartPacket, S, 3) \
    X(84, IoSynchronousDeviceIoControlRequest, S, 8) \
    X(85, IoSynchronousFsdRequest, S, 5) \
    X(86, IofCallDriver, F, 2) \
    X(87, IofCompleteRequest, F, 2) \
    X(88, KdDebuggerEnabled, D, 0) \
    X(89, KdDebuggerNotPresent, D, 0) \
    X(90, IoDismountVolume, S, 1) \
    X(91, IoDismountVolumeByName, S, 1) \
    X(92, KeAlertResumeThread, S, 1) \
    X(93, KeAlertThread, S, 2) \
    X(94, KeBoostPriorityThread, S, 2) \
    X(95, KeBugCheck, S, 1) \
    X(96, KeBugCheckEx, S, 5) \
    X(97, KeCancelTimer, S, 1) \
    X(98, KeConnectInterrupt, S, 1) \
    X(99, KeDelayExecutionThread, S, 3) \
    X(100, KeDisconnectInterrupt, S, 1) \
    X(101, KeEnterCriticalRegion, S, 0) \
    X(102, MmGlobalData, D, 0) \
    X(103, KeGetCurrentIrql, S, 0) \
    X(104, KeGetCurrentThread, S, 0) \
    X(105, KeInitializeApc, S, 7) \
    X(106, KeInitializeDeviceQueue, S, 1) \
    X(107, KeInitializeDpc, S, 3) \
    X(108, KeInitializeEvent, S, 3) \
    X(109, KeInitializeInterrupt, S, 7) \
    X(110, KeInitializeMutant, S, 2) \
    X(111, KeInitializeQueue, S, 2) \
    X(112, KeInitializeSemaphore, S, 3) \
    X(113, KeInitializeTimerEx, S, 2) \
    X(114, KeInsertByKeyDeviceQueue, S, 3) \
    X(115, KeInsertDeviceQueue, S, 2) \
    X(116, KeInsertHeadQueue, S, 2) \
    X(117, KeInsertQueue, S, 2) \
    X(118, KeInsertQueueApc, S, 4) \
    X(119, KeInsertQueueDpc, S, 3) \
    X(120, KeInterruptTime, D, 0) \
    X(121, KeIsExecutingDpc, S, 0) \
    X(122, KeLeaveCriticalRegion, S, 0) \
    X(123, KePulseEvent, S, 3) \
    X(124, KeQueryBasePriorityThread, S, 1) \
    X(125, KeQueryInterruptTime, Q, 0) \
    X(126, KeQueryPerformanceCounter, Q, 0) \
    X(127, KeQueryPerformanceFrequency, Q, 0) \
    X(128, KeQuerySystemTime, S, 1) \
    X(129, KeRaiseIrqlToDpcLevel, S, 0) \
    X(130, KeRaiseIrqlToSynchLevel, S, 0) \
    X(131, KeReleaseMutant, S, 4) \
    X(132, KeReleaseSemaphore, S, 4) \
    X(133, KeRemoveByKeyDeviceQueue, S, 2) \
    X(134, KeRemoveDeviceQueue, S, 1) \
    X(135, KeRemoveEntryDeviceQueue, S, 2) \
    X(136, KeRemoveQueue, S, 3) \
    X(137, KeRemoveQueueDpc, S, 1) \
    X(138, KeResetEvent, S, 1) \
    X(139, KeRestoreFloatingPointState, S, 1) \
    X(140, KeResumeThread, S, 1) \
    X(141, KeRundownQueue, S, 1) \
    X(142, KeSaveFloatingPointState, S, 1) \
    X(143, KeSetBasePriorityThread, S, 2) \
    X(144, KeSetDisableBoostThread, S, 2) \
    X(145, KeSetEvent, S, 3) \
    X(146, KeSetEventBoostPriority, S, 2) \
    X(147, KeSetPriorityProcess, S, 2) \
    X(148, KeSetPriorityThread, S, 2) \
    X(149, KeSetTimer, S, 4) \
    X(150, KeSetTimerEx, S, 5) \
    X(151, KeStallExecutionProcessor, S, 1) \
    X(152, KeSuspendThread, S, 1) \
    X(153, KeSynchronizeExecution, S, 3) \
    X(154, KeSystemTime, D, 0) \
    X(155, KeTestAlertThread, S, 1) \
    X(156, KeTickCount, D, 0) \
    X(157, KeTimeIncrement, D, 0) \
    X(158, KeWaitForMultipleObjects, S, 8) \
    X(159, KeWaitForSingleObject, S, 5) \
    X(160, KfRaiseIrql, F, 1) \
    X(161, KfLowerIrql, F, 1) \
    X(162, KiBugCheckData, D, 0) \
    X(163, KiUnlockDispatcherDatabase, F, 1) \
    X(164, LaunchDataPage, D, 0) \
    X(165, MmAllocateContiguousMemory, S, 1) \
    X(166, MmAllocateContiguousMemoryEx, S, 5) \
    X(167, MmAllocateSystemMemory, S, 2) \
    X(168, MmClaimGpuInstanceMemory, S, 2) \
    X(169, MmCreateKernelStack, S, 2) \
    X(170, MmDeleteKernelStack, S, 2) \
    X(171, MmFreeContiguousMemory, S, 1) \
    X(172, MmFreeSystemMemory, S, 2) \
    X(173, MmGetPhysicalAddress, S, 1) \
    X(174, MmIsAddressValid, S, 1) \
    X(175, MmLockUnlockBufferPages, S, 3) \
    X(176, MmLockUnlockPhysicalPage, S, 2) \
    X(177, MmMapIoSpace, S, 3) \
    X(178, MmPersistContiguousMemory, S, 3) \
    X(179, MmQueryAddressProtect, S, 1) \
    X(180, MmQueryAllocationSize, S, 1) \
    X(181, MmQueryStatistics, S, 1) \
    X(182, MmSetAddressProtect, S, 3) \
    X(183, MmUnmapIoSpace, S, 2) \
    X(184, NtAllocateVirtualMemory, S, 5) \
    X(185, NtCancelTimer, S, 2) \
    X(186, NtClearEvent, S, 1) \
    X(187, NtClose, S, 1) \
    X(188, NtCreateDirectoryObject, S, 2) \
    X(189, NtCreateEvent, S, 4) \
    X(190, NtCreateFile, S, 9) \
    X(191, NtCreateIoCompletion, S, 4) \
    X(192, NtCreateMutant, S, 3) \
    X(193, NtCreateSemaphore, S, 4) \
    X(194, NtCreateTimer, S, 3) \
    X(195, NtDeleteFile, S, 1) \
    X(196, NtDeviceIoControlFile, S, 10) \
    X(197, NtDuplicateObject, S, 3) \
    X(198, NtFlushBuffersFile, S, 2) \
    X(199, NtFreeVirtualMemory, S, 3) \
    X(200, NtFsControlFile, S, 10) \
    X(201, NtOpenDirectoryObject, S, 2) \
    X(202, NtOpenFile, S, 6) \
    X(203, NtOpenSymbolicLinkObject, S, 2) \
    X(204, NtProtectVirtualMemory, S, 4) \
    X(205, NtPulseEvent, S, 2) \
    X(206, NtQueueApcThread, S, 5) \
    X(207, NtQueryDirectoryFile, S, 10) \
    X(208, NtQueryDirectoryObject, S, 6) \
    X(209, NtQueryEvent, S, 2) \
    X(210, NtQueryFullAttributesFile, S, 2) \
    X(211, NtQueryInformationFile, S, 5) \
    X(212, NtQueryIoCompletion, S, 2) \
    X(213, NtQueryMutant, S, 2) \
    X(214, NtQuerySemaphore, S, 2) \
    X(215, NtQuerySymbolicLinkObject, S, 3) \
    X(216, NtQueryTimer, S, 2) \
    X(217, NtQueryVirtualMemory, S, 2) \
    X(218, NtQueryVolumeInformationFile, S, 5) \
    X(219, NtReadFile, S, 8) \
    X(220, NtReadFileScatter, S, 8) \
    X(221, NtReleaseMutant, S, 2) \
    X(222, NtReleaseSemaphore, S, 3) \
    X(223, NtRemoveIoCompletion, S, 5) \
    X(224, NtResumeThread, S, 2) \
    X(225, NtSetEvent, S, 2) \
    X(226, NtSetInformationFile, S, 5) \
    X(227, NtSetIoCompletion, S, 5) \
    X(228, NtSetSystemTime, S, 2) \
    X(229, NtSetTimerEx, S, 8) \
    X(230, NtSignalAndWaitForSingleObjectEx, S, 5) \
    X(231, NtSuspendThread, S, 2) \
    X(232, NtUserIoApcDispatcher, S, 3) \
    X(233, NtWaitForSingleObject, S, 3) \
    X(234, NtWaitForSingleObjectEx, S, 4) \
    X(235, NtWaitForMultipleObjectsEx, S, 6) \
    X(236, NtWriteFile, S, 8) \
    X(237, NtWriteFileGather, S, 8) \
    X(238, NtYieldExecution, S, 0) \
    X(239, ObCreateObject, S, 4) \
    X(240, ObDirectoryObjectType, D, 0) \
    X(241, ObInsertObject, S, 4) \
    X(242, ObMakeTemporaryObject, S, 1) \
    X(243, ObOpenObjectByName, S, 4) \
    X(244, ObOpenObjectByPointer, S, 3) \
    X(245, ObpObjectHandleTable, D, 0) \
    X(246, ObReferenceObjectByHandle, S, 3) \
    X(247, ObReferenceObjectByName, S, 5) \
    X(248, ObReferenceObjectByPointer, S, 2) \
    X(249, ObSymbolicLinkObjectType, D, 0) \
    X(250, ObfDereferenceObject, F, 1) \
    X(251, ObfReferenceObject, F, 1) \
    X(252, PhyGetLinkState, S, 1) \
    X(253, PhyInitialize, S, 2) \
    X(254, PsCreateSystemThread, S, 5) \
    X(255, PsCreateSystemThreadEx, S, 10) \
    X(256, PsQueryStatistics, S, 1) \
    X(257, PsSetCreateThreadNotifyRoutine, S, 1) \
    X(258, PsTerminateSystemThread, S, 1) \
    X(259, PsThreadObjectType, D, 0) \
    X(260, RtlAnsiStringToUnicodeString, S, 3) \
    X(261, RtlAppendStringToString, S, 2) \
    X(262, RtlAppendUnicodeStringToString, S, 2) \
    X(263, RtlAppendUnicodeToString, S, 2) \
    X(264, RtlAssert, S, 4) \
    X(265, RtlCaptureContext, S, 1) \
    X(266, RtlCaptureStackBackTrace, S, 4) \
    X(267, RtlCharToInteger, S, 3) \
    X(268, RtlCompareMemory, S, 3) \
    X(269, RtlCompareMemoryUlong, S, 3) \
    X(270, RtlCompareString, S, 3) \
    X(271, RtlCompareUnicodeString, S, 3) \
    X(272, RtlCopyString, S, 2) \
    X(273, RtlCopyUnicodeString, S, 2) \
    X(274, RtlCreateUnicodeString, S, 2) \
    X(275, RtlDowncaseUnicodeChar, S, 1) \
    X(276, RtlDowncaseUnicodeString, S, 3) \
    X(277, RtlEnterCriticalSection, S, 1) \
    X(278, RtlEnterCriticalSectionAndRegion, S, 1) \
    X(279, RtlEqualString, S, 3) \
    X(280, RtlEqualUnicodeString, S, 3) \
    X(281, RtlExtendedIntegerMultiply, Q, 3) \
    X(282, RtlExtendedLargeIntegerDivide, Q, 4) \
    X(283, RtlExtendedMagicDivide, Q, 5) \
    X(284, RtlFillMemory, S, 3) \
    X(285, RtlFillMemoryUlong, S, 3) \
    X(286, RtlFreeAnsiString, S, 1) \
    X(287, RtlFreeUnicodeString, S, 1) \
    X(288, RtlGetCallersAddress, S, 2) \
    X(289, RtlInitAnsiString, S, 2) \
    X(290, RtlInitUnicodeString, S, 2) \
    X(291, RtlInitializeCriticalSection, S, 1) \
    X(292, RtlIntegerToChar, S, 4) \
    X(293, RtlIntegerToUnicodeString, S, 3) \
    X(294, RtlLeaveCriticalSection, S, 1) \
    X(295, RtlLeaveCriticalSectionAndRegion, S, 1) \
    X(296, RtlLowerChar, S, 1) \
    X(297, RtlMapGenericMask, S, 2) \
    X(298, RtlMoveMemory, S, 3) \
    X(299, RtlMultiByteToUnicodeN, S, 5) \
    X(300, RtlMultiByteToUnicodeSize, S, 3) \
    X(301, RtlNtStatusToDosError, S, 1) \
    X(302, RtlRaiseException, S, 1) \
    X(303, RtlRaiseStatus, S, 1) \
    X(304, RtlTimeFieldsToTime, S, 2) \
    X(305, RtlTimeToTimeFields, S, 2) \
    X(306, RtlTryEnterCriticalSection, S, 1) \
    X(307, RtlUlongByteSwap, F, 1) \
    X(308, RtlUnicodeStringToAnsiString, S, 3) \
    X(309, RtlUnicodeStringToInteger, S, 3) \
    X(310, RtlUnicodeToMultiByteN, S, 5) \
    X(311, RtlUnicodeToMultiByteSize, S, 3) \
    X(312, RtlUnwind, S, 4) \
    X(313, RtlUpcaseUnicodeChar, S, 1) \
    X(314, RtlUpcaseUnicodeString, S, 3) \
    X(315, RtlUpcaseUnicodeToMultiByteN, S, 5) \
    X(316, RtlUpperChar, S, 1) \
    X(317, RtlUpperString, S, 2) \
    X(318, RtlUshortByteSwap, F, 1) \
    X(319, RtlWalkFrameChain, S, 3) \
    X(320, RtlZeroMemory, S, 2) \
    X(321, XboxEEPROMKey, D, 0) \
    X(322, XboxHardwareInfo, D, 0) \
    X(323, XboxHDKey, D, 0) \
    X(324, XboxKrnlVersion, D, 0) \
    X(325, XboxSignatureKey, D, 0) \
    X(326, XeImageFileName, D, 0) \
    X(327, XeLoadSection, S, 1) \
    X(328, XeUnloadSection, S, 1) \
    X(329, READ_PORT_BUFFER_UCHAR, S, 3) \
    X(330, READ_PORT_BUFFER_USHORT, S, 3) \
    X(331, READ_PORT_BUFFER_ULONG, S, 3) \
    X(332, WRITE_PORT_BUFFER_UCHAR, S, 3) \
    X(333, WRITE_PORT_BUFFER_USHORT, S, 3) \
    X(334, WRITE_PORT_BUFFER_ULONG, S, 3) \
    X(335, XcSHAInit, S, 1) \
    X(336, XcSHAUpdate, S, 3) \
    X(337, XcSHAFinal, S, 2) \
    X(338, XcRC4Key, S, 3) \
    X(339, XcRC4Crypt, S, 3) \
    X(340, XcHMAC, S, 7) \
    X(341, XcPKEncPublic, S, 3) \
    X(342, XcPKDecPrivate, S, 3) \
    X(343, XcPKGetKeyLen, S, 1) \
    X(344, XcVerifyPKCS1Signature, S, 3) \
    X(345, XcModExp, S, 5) \
    X(346, XcDESKeyParity, S, 2) \
    X(347, XcKeyTable, S, 3) \
    X(348, XcBlockCrypt, S, 5) \
    X(349, XcBlockCryptCBC, S, 7) \
    X(350, XcCryptService, S, 2) \
    X(351, XcUpdateCrypto, S, 2) \
    X(352, RtlRip, S, 3) \
    X(353, XboxLANKey, D, 0) \
    X(354, XboxAlternateSignatureKeys, D, 0) \
    X(355, XePublicKeyData, D, 0) \
    X(356, HalBootSMCVideoMode, D, 0) \
    X(357, IdexChannelObject, D, 0) \
    X(358, HalIsResetOrShutdownPending, S, 0) \
    X(359, IoMarkIrpMustComplete, S, 1) \
    X(360, HalInitiateShutdown, S, 0) \
    X(361, RtlSnprintf, C, 3) \
    X(362, RtlSprintf, C, 2) \
    X(363, RtlVsnprintf, C, 4) \
    X(364, RtlVsprintf, C, 3) \
    X(365, HalEnableSecureTrayEject, S, 0) \
    X(366, HalWriteSMCScratchRegister, S, 1) \
    X(367, Unknown367, U, 0) \
    X(368, Unknown368, U, 0) \
    X(369, Unknown369, U, 0) \
    X(370, XProfpControl, U, 0) \
    X(371, XProfpGetData, U, 0) \
    X(372, IrtClientInitFast, U, 0) \
    X(373, IrtSweep, U, 0) \
    X(374, MmDbgAllocateMemory, S, 2) \
    X(375, MmDbgFreeMemory, S, 2) \
    X(376, MmDbgQueryAvailablePages, S, 0) \
    X(377, MmDbgReleaseAddress, S, 2) \
    X(378, MmDbgWriteCheck, S, 2)

#define XBOX_EXPORTS_LAST 378u
/* The kinds as numbers (XBOX_KIND_##kind), and each export's ordinal as XK_<name>. */
enum { XBOX_KIND_S = 1, XBOX_KIND_Q, XBOX_KIND_F, XBOX_KIND_G, XBOX_KIND_C, XBOX_KIND_D, XBOX_KIND_U };
#define XBOX_ORDINAL_OF(ordinal, name, kind, words) XK_##name = ordinal,
enum xbox_ordinal { XBOX_KERNEL_EXPORTS(XBOX_ORDINAL_OF) XK_LAST = 378 };
#undef XBOX_ORDINAL_OF

/* ================================================================ the processor's differential trial
 * One case: the same instructions run by the emulator (essais/x86_portes.c, through x86_run) and by the PC's own
 * processor (essais/x86ref.c, a 32-bit Windows program); their registers, flags, x87/MMX/SSE state and data compared.
 * Both put the code at X86_CASE_CODE_AT and the data window at X86_CASE_DATA_AT (the native helper keeps 64 KiB
 * committed below and above it, for a stack), and stop at X86_CASE_CODE_AT + code_bytes. Cases go between them as
 * files of these structs, little-endian, one after the other (every field a u32 or a u8 array of a multiple of 4:
 * no padding anywhere; X86_CASE_BYTES each). */
#define X86_CASE_CODE_AT 0x30000000u
#define X86_CASE_DATA_AT 0x30100000u
#define X86_CASE_CODE 240u
#define X86_CASE_DATA 1024u
#define X86_CASE_EFLAGS_IN 0x00000CD5u          /* the flags a case may give: CF PF AF ZF SF DF OF */
/* struct x86_case's fault, besides 0 (the code's end reached) and 1 + an exception's vector: */
#define X86_CASE_FAULT_OTHER 0x100u             /* x86ref: an exception that is none of the processor's */
#define X86_CASE_FAULT_ENDLESS 0xFFFFFFFFu      /* x86ref: stopped after 2 s; the emulator: its limit reached */
#define X86_CASE_FAULT_HELPER_DIED 0xFFFFFFFEu  /* essais/banc.py: the case killed x86ref (no room for Windows'
                                                 * exception frame below its ESP): not compared */
struct x86_case {
    /* given */
    u32 code_bytes;             /* 1 to X86_CASE_CODE */
    u32 most;                   /* the emulator's limit of instructions (0: 100 000) */
    u32 r_in[8];                /* EAX ECX EDX EBX ESP EBP ESI EDI */
    u32 eflags_in;              /* only X86_CASE_EFLAGS_IN is taken (IF stays set) */
    u8 code[X86_CASE_CODE];
    u8 data_in[X86_CASE_DATA];
    u8 fx_in[512];              /* given to FXRSTOR first: x87, MMX, SSE */
    /* found */
    u32 r_out[8], eflags_out, eip_out;
    u32 fault;                  /* 0: it reached the end; else 1 + the exception's vector */
    u32 executed;               /* instructions the emulator ran (x86ref: 0) */
    u8 data_out[X86_CASE_DATA];
    u8 fx_out[512];
};
#define X86_CASE_BYTES 3404u
_Static_assert(sizeof(struct x86_case) == X86_CASE_BYTES, "struct x86_case: no padding");

#endif
