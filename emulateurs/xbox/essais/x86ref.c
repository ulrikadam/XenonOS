/* XBOX.XOA (GPL-2.0): x86ref, the processor trial's native helper: each case's bytes run by the PC's own processor.
 *
 * A 32-bit Windows program, built with Zig from emulateurs/xbox:
 *   zig cc -target x86-windows-gnu -O1 -std=c11 -Wall -Wextra -Werror -I src essais/x86ref.c -o build/x86ref.exe
 * (essais/banc.py, x86ref(), builds it when it is missing or older than this file or src/xbox.h).
 *
 *   x86ref.exe CASES RESULTS   reads whole struct x86_case (src/xbox.h: X86_CASE_BYTES each, little-endian) from
 *                              CASES, runs each on this PC's processor, writes them to RESULTS with what was found
 *                              filled in; exit code 0 (an error: a French message, exit code 1).
 *   x86ref.exe --essai         a few cases built in, checked against values computed here: "x86ref : bon", or the
 *                              differences and exit code 1.
 *
 * For each case: the data window (64 KiB below X86_CASE_DATA_AT and 64 KiB from it) emptied, data_in copied at
 * X86_CASE_DATA_AT; the code copied at X86_CASE_CODE_AT and right after it a jump (FF 25: through a slot holding the
 * exit routine's address); FXRSTOR fx_in, EFLAGS (only X86_CASE_EFLAGS_IN taken, IF and bit 1 set), the eight
 * registers (ESP last), then a jump to the code. At the end: the eight registers stored at absolute addresses (the
 * case's ESP may be anything), the helper's stack and selectors taken back, PUSHFD, FXSAVE into fx_out; eip_out the
 * code's end, fault 0. An exception while a case runs (a vectored handler): the registers, EFLAGS and EIP from the
 * exception's context (eip_out: where it stopped), fx_out from its FXSAVE area, fault 1 + the vector; then the helper
 * goes on from its own saved stack. data_out: what the window holds then (after a fault, the exception's own frame
 * may have been written below the case's ESP). executed: 0 (the helper counts nothing).
 *
 * fault, besides 0 and 1 + a vector: 0x100, an exception whose code is not one of the processor's (its code is said
 * on stderr); 0xFFFFFFFF, the case ran longer than 2 s and was stopped (an endless loop). An INTO that traps (#OF:
 * Windows says "integer overflow", as for a DIV's overflow) is told from a DIV's #DE by its byte (CE) before EIP.
 * A case whose ESP leaves no room under it for Windows' exception frame (outside the committed window) and that
 * faults kills this program: banc.py then runs the cases again in smaller groups to find it.
 *
 * The only executable memory it makes is the code page; it runs nothing but the cases' bytes. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xbox.h"

#define WINDOW_LOW (X86_CASE_DATA_AT - 0x10000u)     /* the committed stack room below the data */
#define WINDOW_BYTES 0x20000u
#define CODE_PAGE_BYTES 0x10000u
#define CODE_CLEAR 4096u                             /* the part of the code page emptied before each case */
#define FAULT_OTHER 0x100u
#define FAULT_ENDLESS 0xFFFFFFFFu

/* Everything the routines in assembly reach by absolute address (the case's registers are all its own then). */
struct block {
    u8 fx_host[512];            /* 0x000: the helper's x87/SSE state while a case runs */
    u8 fx_in[512];              /* 0x200 */
    u8 fx_out[512];             /* 0x400 */
    u32 regs_in[8];             /* 0x600: EAX ECX EDX EBX ESP EBP ESI EDI */
    u32 regs_out[8];            /* 0x620 */
    u32 eflags_in;              /* 0x640 */
    u32 eflags_out;             /* 0x644 */
    u32 host_esp;               /* 0x648 */
    u32 code_at;                /* 0x64C: X86_CASE_CODE_AT, for the jump into the case */
    volatile LONG running;      /* 0x650: 1 while a case runs (its end, the handler or the watchdog clears it) */
    u16 sel[6];                 /* 0x654: the helper's DS ES FS GS CS SS */
    u32 exit_slot;              /* 0x660: the exit routine's address: the case's last jump goes through it */
    u32 pad[3];
};
_Static_assert(__builtin_offsetof(struct block, regs_in) == 0x600, "block");
_Static_assert(__builtin_offsetof(struct block, eflags_in) == 0x640, "block");
_Static_assert(__builtin_offsetof(struct block, running) == 0x650, "block");
_Static_assert(__builtin_offsetof(struct block, sel) == 0x654, "block");
_Static_assert(__builtin_offsetof(struct block, exit_slot) == 0x660, "block");

struct block hb __asm__("x86ref_block") __attribute__((aligned(16), used));
void x86ref_enter(void) __asm__("x86ref_enter");
void x86ref_exit(void) __asm__("x86ref_exit");
void x86ref_recover(void) __asm__("x86ref_recover");

__asm__(".text\n"
        ".globl x86ref_enter\n"
        "x86ref_enter:\n"
        "    pushl %ebp\n"
        "    pushl %ebx\n"
        "    pushl %esi\n"
        "    pushl %edi\n"
        "    pushfl\n"
        "    movw %ds, x86ref_block+0x654\n"
        "    movw %es, x86ref_block+0x656\n"
        "    movw %fs, x86ref_block+0x658\n"
        "    movw %gs, x86ref_block+0x65A\n"
        "    movw %cs, x86ref_block+0x65C\n"
        "    movw %ss, x86ref_block+0x65E\n"
        "    fxsave x86ref_block\n"
        "    movl %esp, x86ref_block+0x648\n"
        "    fxrstor x86ref_block+0x200\n"
        "    pushl x86ref_block+0x640\n"
        "    popfl\n"
        "    movl x86ref_block+0x600, %eax\n"
        "    movl x86ref_block+0x604, %ecx\n"
        "    movl x86ref_block+0x608, %edx\n"
        "    movl x86ref_block+0x60C, %ebx\n"
        "    movl x86ref_block+0x614, %ebp\n"
        "    movl x86ref_block+0x618, %esi\n"
        "    movl x86ref_block+0x61C, %edi\n"
        "    movl x86ref_block+0x610, %esp\n"
        "    jmp *x86ref_block+0x64C\n"
        /* The case's end: nothing of its state is changed before it is stored (no flag either). */
        ".globl x86ref_exit\n"
        "x86ref_exit:\n"
        "    movl $0, %ss:x86ref_block+0x650\n"
        "    movl %eax, %ss:x86ref_block+0x620\n"
        "    movl %ecx, %ss:x86ref_block+0x624\n"
        "    movl %edx, %ss:x86ref_block+0x628\n"
        "    movl %ebx, %ss:x86ref_block+0x62C\n"
        "    movl %esp, %ss:x86ref_block+0x630\n"
        "    movl %ebp, %ss:x86ref_block+0x634\n"
        "    movl %esi, %ss:x86ref_block+0x638\n"
        "    movl %edi, %ss:x86ref_block+0x63C\n"
        "    movw %ss:x86ref_block+0x65E, %ax\n"
        "    movw %ax, %ss\n"
        "    movl %ss:x86ref_block+0x648, %esp\n"
        "    pushfl\n"
        "    popl %ss:x86ref_block+0x644\n"
        "    movw %ss:x86ref_block+0x654, %ax\n"
        "    movw %ax, %ds\n"
        "    movw %ss:x86ref_block+0x656, %ax\n"
        "    movw %ax, %es\n"
        "    movw %ss:x86ref_block+0x658, %ax\n"
        "    movw %ax, %fs\n"
        "    movw %ss:x86ref_block+0x65A, %ax\n"
        "    movw %ax, %gs\n"
        "    fxsave x86ref_block+0x400\n"
        "    fxrstor x86ref_block\n"
        "    popfl\n"
        "    cld\n"
        "    popl %edi\n"
        "    popl %esi\n"
        "    popl %ebx\n"
        "    popl %ebp\n"
        "    ret\n"
        /* After an exception: the handler put ESP back on the helper's saved stack and its selectors back. */
        ".globl x86ref_recover\n"
        "x86ref_recover:\n"
        "    fxrstor x86ref_block\n"
        "    popfl\n"
        "    cld\n"
        "    popl %edi\n"
        "    popl %esi\n"
        "    popl %ebx\n"
        "    popl %ebp\n"
        "    ret\n");

static struct x86_case *current_case;      /* the case running (the handler and the watchdog fill it) */
static volatile LONG taken_over;           /* 1: a fault or the watchdog ended the case, its outputs are written */
static volatile DWORD started_at;
static volatile DWORD endless_ms = 2000;
static HANDLE main_thread;

/* The processor's vector for an exception Windows reports (fault = 1 + it). */
static u32 vector_of(u32 code, const CONTEXT *c, u32 address) {
    switch (code) {
    case 0xC0000094u: return X86_DE;                  /* integer divide by zero */
    case 0xC0000095u: {                               /* integer overflow: a DIV's #DE, or INTO's #OF (a trap) */
        u32 before = c->Eip - 1u;
        if (address == before && before >= X86_CASE_CODE_AT && before < X86_CASE_CODE_AT + CODE_PAGE_BYTES
            && *(const u8 *)(size_t)before == 0xCEu)
            return X86_OF_TRAP;
        return X86_DE;
    }
    case 0x80000004u: return X86_DB;                  /* single step */
    case 0x80000003u: return X86_BP;                  /* breakpoint (INT3) */
    case 0xC000008Cu: return X86_BR;                  /* array bounds exceeded (BOUND) */
    case 0xC000001Du: return X86_UD;                  /* illegal instruction */
    case 0xC0000096u: return X86_GP;                  /* privileged instruction */
    case 0xC0000005u: return X86_PF_FAULT;            /* access violation */
    case 0x80000002u: return X86_AC_FAULT;            /* datatype misalignment (AC set) */
    case 0xC00002B4u: case 0xC00002B5u: return X86_XM; /* SSE: multiple faults, multiple traps */
    default:
        if (code >= 0xC000008Du && code <= 0xC0000093u) return X86_MF;   /* the x87's */
        return FAULT_OTHER - 1u;
    }
}

/* What a context says of the case, as its outputs. */
static void record(const CONTEXT *c, u32 fault) {
    struct x86_case *k = current_case;
    k->r_out[X86_EAX] = c->Eax;
    k->r_out[X86_ECX] = c->Ecx;
    k->r_out[X86_EDX] = c->Edx;
    k->r_out[X86_EBX] = c->Ebx;
    k->r_out[X86_ESP] = c->Esp;
    k->r_out[X86_EBP] = c->Ebp;
    k->r_out[X86_ESI] = c->Esi;
    k->r_out[X86_EDI] = c->Edi;
    k->eflags_out = c->EFlags;
    k->eip_out = c->Eip;
    k->fault = fault;
    if ((c->ContextFlags & CONTEXT_EXTENDED_REGISTERS) == CONTEXT_EXTENDED_REGISTERS) {
        memcpy(k->fx_out, c->ExtendedRegisters, 512);
    } else {                                          /* (never seen: then only the x87's control and status) */
        memset(k->fx_out, 0, 512);
        put16(k->fx_out, (u16)c->FloatSave.ControlWord);
        put16(k->fx_out + 2, (u16)c->FloatSave.StatusWord);
    }
    taken_over = 1;
}

/* The context changed so that the thread goes on in the helper, on its saved stack, its selectors, a clean x87. */
static void back_to_helper(CONTEXT *c) {
    c->Eip = (DWORD)(size_t)x86ref_recover;
    c->Esp = hb.host_esp;
    c->SegDs = hb.sel[0];
    c->SegEs = hb.sel[1];
    c->SegFs = hb.sel[2];
    c->SegGs = hb.sel[3];
    c->SegCs = hb.sel[4];
    c->SegSs = hb.sel[5];
    c->EFlags = 0x202u;
    memcpy(c->ExtendedRegisters, hb.fx_host, 512);
    c->FloatSave.ControlWord = 0x037Fu;
    c->FloatSave.StatusWord = 0;
    c->FloatSave.TagWord = 0xFFFFu;
}

static LONG CALLBACK on_exception(EXCEPTION_POINTERS *e) {
    CONTEXT *c = e->ContextRecord;
    u32 code = (u32)e->ExceptionRecord->ExceptionCode, vector;
    if (InterlockedExchange(&hb.running, 0) != 1) return EXCEPTION_CONTINUE_SEARCH;
    vector = vector_of(code, c, (u32)(size_t)e->ExceptionRecord->ExceptionAddress);
    if (vector == FAULT_OTHER - 1u) fprintf(stderr, "x86ref : exception inattendue %08X a %08X\n", code, (u32)c->Eip);
    record(c, vector + 1u);
    back_to_helper(c);
    return EXCEPTION_CONTINUE_EXECUTION;
}

/* An endless case: after endless_ms, the thread stopped where it is and sent back to the helper. */
static DWORD WINAPI watchdog(LPVOID unused) {
    (void)unused;
    for (;;) {
        Sleep(20);
        if (!hb.running || GetTickCount() - started_at < endless_ms) continue;
        if (SuspendThread(main_thread) == (DWORD)-1) continue;
        if (InterlockedExchange(&hb.running, 0) == 1) {
            CONTEXT c;
            memset(&c, 0, sizeof(c));
            c.ContextFlags = CONTEXT_FULL | CONTEXT_EXTENDED_REGISTERS;
            if (GetThreadContext(main_thread, &c)) {
                record(&c, FAULT_ENDLESS);
                back_to_helper(&c);
                c.ContextFlags = CONTEXT_FULL | CONTEXT_EXTENDED_REGISTERS;
                SetThreadContext(main_thread, &c);
            }
        }
        ResumeThread(main_thread);
    }
    return 0;
}

static int setup(void) {
    void *code = VirtualAlloc((void *)(size_t)X86_CASE_CODE_AT, CODE_PAGE_BYTES, MEM_RESERVE | MEM_COMMIT,
                              PAGE_EXECUTE_READWRITE);
    void *data = VirtualAlloc((void *)(size_t)WINDOW_LOW, WINDOW_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (code != (void *)(size_t)X86_CASE_CODE_AT) {
        fprintf(stderr, "x86ref : la memoire de code a l'adresse %08X ne peut pas etre obtenue\n", X86_CASE_CODE_AT);
        return 0;
    }
    if (data != (void *)(size_t)WINDOW_LOW) {
        fprintf(stderr, "x86ref : la memoire de donnees a l'adresse %08X ne peut pas etre obtenue\n", WINDOW_LOW);
        return 0;
    }
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &main_thread, 0, FALSE,
                         DUPLICATE_SAME_ACCESS)) {
        fprintf(stderr, "x86ref : le fil principal ne peut pas etre surveille\n");
        return 0;
    }
    if (!AddVectoredExceptionHandler(1, on_exception)) {
        fprintf(stderr, "x86ref : le gestionnaire d'exceptions ne peut pas etre pose\n");
        return 0;
    }
    if (!CreateThread(0, 0, watchdog, 0, 0, 0)) {
        fprintf(stderr, "x86ref : le fil de surveillance ne peut pas etre cree\n");
        return 0;
    }
    hb.code_at = X86_CASE_CODE_AT;
    hb.exit_slot = (u32)(size_t)x86ref_exit;
    return 1;
}

/* One case, run by this processor: its outputs filled. */
static void run_case(struct x86_case *k) {
    u8 *code = (u8 *)(size_t)X86_CASE_CODE_AT, *end;
    memset((void *)(size_t)WINDOW_LOW, 0, WINDOW_BYTES);
    memcpy((void *)(size_t)X86_CASE_DATA_AT, k->data_in, X86_CASE_DATA);
    memset(code, 0, CODE_CLEAR);
    memcpy(code, k->code, k->code_bytes);
    end = code + k->code_bytes;
    end[0] = 0xFFu;                                   /* JMP [exit_slot] */
    end[1] = 0x25u;
    put32(end + 2, (u32)(size_t)&hb.exit_slot);
    FlushInstructionCache(GetCurrentProcess(), code, CODE_CLEAR);
    for (u32 i = 0; i < 8u; ++i) hb.regs_in[i] = k->r_in[i];
    hb.eflags_in = (k->eflags_in & X86_CASE_EFLAGS_IN) | 0x202u;
    memcpy(hb.fx_in, k->fx_in, 512);
    memset(k->r_out, 0, sizeof(k->r_out));
    k->eflags_out = k->eip_out = k->fault = k->executed = 0;
    current_case = k;
    taken_over = 0;
    started_at = GetTickCount();
    hb.running = 1;
    x86ref_enter();
    hb.running = 0;
    if (!taken_over) {
        for (u32 i = 0; i < 8u; ++i) k->r_out[i] = hb.regs_out[i];
        k->eflags_out = hb.eflags_out;
        k->eip_out = X86_CASE_CODE_AT + k->code_bytes;
        k->fault = 0;
        memcpy(k->fx_out, hb.fx_out, 512);
    }
    memcpy(k->data_out, (const void *)(size_t)X86_CASE_DATA_AT, X86_CASE_DATA);
}

/* ---------------------------------------------------------------- the built-in trial */

static u32 errors;

static void differ(const char *name, const char *what, u32 found, u32 wanted) {
    if (found == wanted) return;
    printf("x86ref : %s : %s %08X au lieu de %08X\n", name, what, found, wanted);
    errors++;
}

/* A case with everything empty: the x87 as NT gives it to a thread (FCW 0x027F, double precision), MXCSR 0x1F80,
 * ESP in the window, the other registers marked. */
static void case_new(struct x86_case *k, const u8 *code, u32 bytes) {
    memset(k, 0, sizeof(*k));
    k->code_bytes = bytes;
    memcpy(k->code, code, bytes);
    for (u32 i = 0; i < 8u; ++i) k->r_in[i] = 0x01010101u * (i + 1u);
    k->r_in[X86_ESP] = X86_CASE_DATA_AT + 0x200u;
    put16(k->fx_in, 0x027Fu);
    put32(k->fx_in + 24, 0x1F80u);
}

static void check_registers(const char *name, const struct x86_case *k, const u32 wanted[8]) {
    static const char *const names[8] = {"EAX", "ECX", "EDX", "EBX", "ESP", "EBP", "ESI", "EDI"};
    for (u32 i = 0; i < 8u; ++i) differ(name, names[i], k->r_out[i], wanted[i]);
}

/* ADD EAX, EBX: the result and its six flags as the manual says them. */
static void essai_add(u32 a, u32 b, u32 flags_in) {
    static const u8 code[] = {0x01, 0xD8};
    struct x86_case *k = calloc(1, sizeof(*k));
    u32 r = a + b, wanted[8], flags = 0, ones = 0;
    case_new(k, code, sizeof(code));
    k->r_in[X86_EAX] = a;
    k->r_in[X86_EBX] = b;
    k->eflags_in = flags_in;
    run_case(k);
    for (u32 i = 0; i < 8u; ++i) wanted[i] = k->r_in[i];
    wanted[X86_EAX] = r;
    for (u32 i = 0; i < 8u; ++i) ones += (r >> i) & 1u;
    if (r < a) flags |= X86_CF;
    if (!(ones & 1u)) flags |= X86_PF;
    if ((a ^ b ^ r) & 0x10u) flags |= X86_AF;
    if (!r) flags |= X86_ZF;
    if (r >> 31) flags |= X86_SF;
    if (((a ^ r) & (b ^ r)) >> 31) flags |= X86_OF;
    check_registers("ADD", k, wanted);
    differ("ADD", "drapeaux", k->eflags_out & (X86_CF | X86_PF | X86_AF | X86_ZF | X86_SF | X86_OF), flags);
    differ("ADD", "EIP", k->eip_out, X86_CASE_CODE_AT + 2u);
    differ("ADD", "faute", k->fault, 0);
    free(k);
}

/* DIV ECX with ECX 0: #DE on the instruction, every register as it was. */
static void essai_div_zero(void) {
    static const u8 code[] = {0xF7, 0xF1};
    struct x86_case *k = calloc(1, sizeof(*k));
    u32 wanted[8];
    case_new(k, code, sizeof(code));
    k->r_in[X86_EAX] = 100;
    k->r_in[X86_EDX] = 0;
    k->r_in[X86_ECX] = 0;
    run_case(k);
    for (u32 i = 0; i < 8u; ++i) wanted[i] = k->r_in[i];
    check_registers("DIV PAR ZERO", k, wanted);
    differ("DIV PAR ZERO", "faute", k->fault, 1u + X86_DE);
    differ("DIV PAR ZERO", "EIP", k->eip_out, X86_CASE_CODE_AT);
    free(k);
}

/* FLD, an operation on a double of memory (DC /op), FSTP: the double found, the x87 left as it was. */
static void essai_x87(const char *name, u8 modrm, double a, double b, double wanted) {
    u8 code[18];
    struct x86_case *k = calloc(1, sizeof(*k));
    u8 bytes[8];
    code[0] = 0xDD; code[1] = 0x05; put32(code + 2, X86_CASE_DATA_AT);           /* FLD qword [data] */
    code[6] = 0xDC; code[7] = modrm; put32(code + 8, X86_CASE_DATA_AT + 8u);     /* FADD/FDIV qword [data + 8] */
    code[12] = 0xDD; code[13] = 0x1D; put32(code + 14, X86_CASE_DATA_AT + 16u);  /* FSTP qword [data + 16] */
    case_new(k, code, sizeof(code));
    memcpy(k->data_in, &a, 8);
    memcpy(k->data_in + 8, &b, 8);
    run_case(k);
    memcpy(bytes, &wanted, 8);
    differ(name, "resultat (bas)", le32(k->data_out + 16), le32(bytes));
    differ(name, "resultat (haut)", le32(k->data_out + 20), le32(bytes + 4));
    differ(name, "FCW", le16(k->fx_out), 0x027Fu);
    differ(name, "FSW (TOP)", le16(k->fx_out + 2) & 0x3800u, 0);
    differ(name, "etiquettes", k->fx_out[4], 0);
    differ(name, "faute", k->fault, 0);
    free(k);
}

/* MOVUPS XMM0, MOVUPS XMM1, ADDPS XMM0, XMM1, MOVUPS to memory: four sums of single precision numbers. */
static void essai_addps(void) {
    static const float a[4] = {1.5f, -2.25f, 1e10f, 3.0f}, b[4] = {0.25f, 2.25f, 1.0f, -0.5f};
    u8 code[24];
    struct x86_case *k = calloc(1, sizeof(*k));
    code[0] = 0x0F; code[1] = 0x10; code[2] = 0x05; put32(code + 3, X86_CASE_DATA_AT + 0x40u);
    code[7] = 0x0F; code[8] = 0x10; code[9] = 0x0D; put32(code + 10, X86_CASE_DATA_AT + 0x50u);
    code[14] = 0x0F; code[15] = 0x58; code[16] = 0xC1;
    code[17] = 0x0F; code[18] = 0x11; code[19] = 0x05; put32(code + 20, X86_CASE_DATA_AT + 0x60u);
    case_new(k, code, sizeof(code));
    memcpy(k->data_in + 0x40, a, 16);
    memcpy(k->data_in + 0x50, b, 16);
    run_case(k);
    for (u32 i = 0; i < 4u; ++i) {
        volatile float x = a[i], y = b[i];
        float sum = x + y;
        u32 bits;
        memcpy(&bits, &sum, 4);
        differ("ADDPS", "XMM0", le32(k->fx_out + 160 + 4 * i), bits);
        differ("ADDPS", "memoire", le32(k->data_out + 0x60 + 4 * i), bits);
    }
    differ("ADDPS", "faute", k->fault, 0);
    free(k);
}

/* PUSH EAX, PUSH EBX, POP ECX with ESP in the window: the bytes pushed found there. */
static void essai_pile(void) {
    static const u8 code[] = {0x50, 0x53, 0x59};
    struct x86_case *k = calloc(1, sizeof(*k));
    u32 wanted[8];
    case_new(k, code, sizeof(code));
    k->r_in[X86_ESP] = X86_CASE_DATA_AT + 0x100u;
    k->r_in[X86_EAX] = 0x11223344u;
    k->r_in[X86_EBX] = 0x55667788u;
    run_case(k);
    for (u32 i = 0; i < 8u; ++i) wanted[i] = k->r_in[i];
    wanted[X86_ECX] = 0x55667788u;
    wanted[X86_ESP] = X86_CASE_DATA_AT + 0xFCu;
    check_registers("PILE", k, wanted);
    differ("PILE", "memoire FC", le32(k->data_out + 0xFC), 0x11223344u);
    differ("PILE", "memoire F8", le32(k->data_out + 0xF8), 0x55667788u);
    differ("PILE", "faute", k->fault, 0);
    free(k);
}

/* A read of address 0 (#PF), an INT3 (#BP), and an endless JMP $ (stopped by the watchdog). */
static void essai_fautes(void) {
    static const u8 read0[] = {0x8B, 0x05, 0, 0, 0, 0}, int3[] = {0x90, 0xCC}, forever[] = {0xEB, 0xFE};
    struct x86_case *k = calloc(1, sizeof(*k));
    case_new(k, read0, sizeof(read0));
    run_case(k);
    differ("LECTURE A 0", "faute", k->fault, 1u + X86_PF_FAULT);
    differ("LECTURE A 0", "EIP", k->eip_out, X86_CASE_CODE_AT);
    case_new(k, int3, sizeof(int3));
    run_case(k);
    differ("INT3", "faute", k->fault, 1u + X86_BP);
    endless_ms = 300;
    case_new(k, forever, sizeof(forever));
    run_case(k);
    endless_ms = 2000;
    differ("JMP $", "faute", k->fault, FAULT_ENDLESS);
    differ("JMP $", "EIP", k->eip_out, X86_CASE_CODE_AT);
    free(k);
}

static int essai(void) {
    essai_add(0x7FFFFFFFu, 1u, 0);
    essai_add(0xFFFFFFFFu, 1u, X86_CF | X86_ZF);
    essai_add(0x12345678u, 0x0FEDCBA9u, X86_DF);
    essai_div_zero();
    essai_x87("FADD", 0x05, 1.5, 2.25, 3.75);
    essai_x87("FDIV", 0x35, 1.0, 3.0, 1.0 / 3.0);
    essai_addps();
    essai_pile();
    essai_fautes();
    if (errors) {
        printf("x86ref : %u difference(s)\n", errors);
        return 1;
    }
    printf("x86ref : bon\n");
    return 0;
}

/* ---------------------------------------------------------------- the files */

int main(int argc, char **argv) {
    FILE *f;
    long size;
    u8 *all;
    u32 count;
    if (argc == 2 && !strcmp(argv[1], "--essai")) return setup() ? essai() : 1;
    if (argc != 3) {
        fprintf(stderr, "x86ref : usage : x86ref.exe CAS RESULTATS, ou x86ref.exe --essai\n");
        return 1;
    }
    f = fopen(argv[1], "rb");
    if (!f || fseek(f, 0, SEEK_END) || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) {
        fprintf(stderr, "x86ref : le fichier des cas %s ne se lit pas\n", argv[1]);
        return 1;
    }
    if (size % X86_CASE_BYTES) {
        fprintf(stderr, "x86ref : le fichier des cas n'est pas fait de cas entiers (%ld octets, %u par cas)\n", size,
                X86_CASE_BYTES);
        return 1;
    }
    count = (u32)(size / X86_CASE_BYTES);
    all = malloc(size ? (size_t)size : 1u);
    if (!all || (size && fread(all, 1, (size_t)size, f) != (size_t)size)) {
        fprintf(stderr, "x86ref : le fichier des cas %s ne se lit pas\n", argv[1]);
        return 1;
    }
    fclose(f);
    for (u32 i = 0; i < count; ++i) {
        const struct x86_case *k = (const struct x86_case *)(all + (size_t)i * X86_CASE_BYTES);
        if (k->code_bytes < 1u || k->code_bytes > X86_CASE_CODE) {
            fprintf(stderr, "x86ref : cas %u : %u octets de code (de 1 a %u)\n", i, k->code_bytes, X86_CASE_CODE);
            return 1;
        }
    }
    if (!setup()) return 1;
    for (u32 i = 0; i < count; ++i) run_case((struct x86_case *)(all + (size_t)i * X86_CASE_BYTES));
    f = fopen(argv[2], "wb");
    if (!f || (size && fwrite(all, 1, (size_t)size, f) != (size_t)size) || fclose(f)) {
        fprintf(stderr, "x86ref : le fichier des resultats %s ne s'ecrit pas\n", argv[2]);
        return 1;
    }
    free(all);
    return 0;
}
