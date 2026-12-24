/* Xbox side of xb_vm.c, and the page fault / crash handler.
   Built with -mno-sse -mno-mmx: the handler runs in the middle of arbitrary
   engine code, whose FPU and SSE registers have to survive. */
#include "xbox_compat.h"
#include "xb_vm.h"
#include "xb_vm_os.h"
#include "xb_main.h"
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>
#include <hal/debug.h>
#include <stdbool.h>

static RTL_CRITICAL_SECTION vm_lock;
static bool vm_lock_ready;

void xb_os_lock(void)
{
	if (!vm_lock_ready) { RtlInitializeCriticalSection(&vm_lock); vm_lock_ready = true; } /* first use is single threaded */
	RtlEnterCriticalSection(&vm_lock);
}
void xb_os_unlock(void) { RtlLeaveCriticalSection(&vm_lock); }

void *xb_os_reserve(uint32_t size) { return VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_READWRITE); }
void  xb_os_release(void *p, uint32_t size) { (void)size; VirtualFree(p, 0, MEM_RELEASE); }
int   xb_os_commit(void *p, uint32_t size) { return VirtualAlloc(p, size, MEM_COMMIT, PAGE_READWRITE) != NULL; }
void  xb_os_decommit(void *p, uint32_t size) { VirtualFree(p, size, MEM_DECOMMIT); }
void  xb_os_protect(void *p, uint32_t size, int prot)
{
	static const DWORD flags[] = { PAGE_NOACCESS, PAGE_READONLY, PAGE_READWRITE };
	DWORD old;
	VirtualProtect(p, size, flags[prot], &old);
}

XbOsFile xb_os_open(const char *path, uint32_t *size)
{
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) return NULL;
	*size = GetFileSize(h, NULL);
	return h;
}
int xb_os_read(XbOsFile f, uint32_t off, void *dst, uint32_t n)
{
	/* explicit offset, so the file position needs no locking */
	IO_STATUS_BLOCK io;
	LARGE_INTEGER pos;
	NTSTATUS st;
	pos.QuadPart = off;
	st = NtReadFile(f, NULL, NULL, NULL, &io, dst, n, &pos);
	if (st == STATUS_PENDING) { NtWaitForSingleObject(f, FALSE, NULL); st = io.Status; }
	return NT_SUCCESS(st) && io.Information == n;
}
void xb_os_close(XbOsFile f) { CloseHandle(f); }

void *xb_vm_reserve(uint32_t size) { return xb_os_reserve(size); }
int   xb_vm_commit(void *p, uint32_t size) { return xb_os_commit(p, size); }
void  xb_vm_release(void *p) { VirtualFree(p, 0, MEM_RELEASE); }

/* ---------------------------------------------------------------- faults */

typedef struct XbSehFrame { struct XbSehFrame *prev; void *handler; } XbSehFrame;

static void crash_screen(EXCEPTION_RECORD *r, CONTEXT *c)
{
	extern IMAGE_DOS_HEADER __ImageBase;
	uint32_t *sp = (uint32_t *)c->Esp, lo = 0x10000, hi = 0x10000 + 16 * 1024 * 1024;
	int i, n = 0;
	(void)__ImageBase;

	xb_show_text_screen();
	xb_log("ONI CRASHED  code %08x  at %08x", (unsigned)r->ExceptionCode, (unsigned)c->Eip);
	if (r->ExceptionCode == STATUS_ACCESS_VIOLATION && r->NumberParameters >= 2)
		xb_log("%s address %08x", r->ExceptionInformation[0] ? "writing" : "reading", (unsigned)r->ExceptionInformation[1]);
	xb_log("eax %08x ebx %08x ecx %08x edx %08x", (unsigned)c->Eax, (unsigned)c->Ebx, (unsigned)c->Ecx, (unsigned)c->Edx);
	xb_log("esi %08x edi %08x ebp %08x esp %08x", (unsigned)c->Esi, (unsigned)c->Edi, (unsigned)c->Ebp, (unsigned)c->Esp);
	xb_log("possible callers (look them up in oni.map):");
	for (i = 0; i < 512 && n < 24; i++) {
		if (!MmIsAddressValid(&sp[i])) break;
		/* a return address is in our code and follows a CALL (E8 rel32 or FF /2) */
		uint32_t v = sp[i];
		if (v > lo + 8 && v < hi && MmIsAddressValid((void *)(v - 6)) && MmIsAddressValid((void *)v)) {
			uint8_t *k = (uint8_t *)v;
			if (k[-5] == 0xE8 || (k[-2] == 0xFF && (k[-1] & 0x38) == 0x10) || (k[-3] == 0xFF && (k[-2] & 0x38) == 0x10) || (k[-6] == 0xFF && (k[-5] & 0x38) == 0x10)) {
				xb_log("  %08x", (unsigned)v);
				n++;
			}
		}
	}
	xb_log("The log is in %s", XB_LOG_PATH);
	xb_log_close();
	for (;;) Sleep(1000);
}

static int __cdecl seh_handler(EXCEPTION_RECORD *r, void *frame, CONTEXT *c, void *dispatch)
{
	(void)frame; (void)dispatch;
	if (r->ExceptionFlags & 6) return 1; /* unwinding: nothing to do */

	if (r->ExceptionCode == STATUS_ACCESS_VIOLATION && r->NumberParameters >= 2) {
		uint8_t buf[512 + 16];
		uint8_t *fx = (uint8_t *)(((uintptr_t)buf + 15) & ~15u);
		int ok;
		__asm__ __volatile__("fxsave (%0)\n\tfninit" : : "r"(fx) : "memory");
		ok = xb_vm_fault((void *)r->ExceptionInformation[1], r->ExceptionInformation[0] != 0);
		__asm__ __volatile__("fxrstor (%0)" : : "r"(fx) : "memory");
		if (ok) return 0; /* ExceptionContinueExecution */
	}
	crash_screen(r, c);
	return 1;
}

/* Runs fn(arg) with the fault handler installed on the current thread. */
int xb_guarded_call(int (*fn)(void *), void *arg)
{
	volatile XbSehFrame f;
	int result;
	f.handler = (void *)seh_handler;
	__asm__ __volatile__("movl %%fs:0, %%eax\n\tmovl %%eax, (%0)\n\tmovl %0, %%fs:0" : : "r"(&f) : "eax", "memory");
	result = fn(arg);
	__asm__ __volatile__("movl %0, %%fs:0" : : "r"(f.prev) : "memory");
	return result;
}
