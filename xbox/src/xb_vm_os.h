/* What xb_vm.c needs from the system. Implemented for the Xbox in
   xb_vm_xbox.c and for Linux in tests/vm_linux.c. */
#ifndef XB_VM_OS_H
#define XB_VM_OS_H
#include <stdint.h>

typedef void *XbOsFile;

enum { XB_PROT_NONE, XB_PROT_READ, XB_PROT_WRITE };

void    *xb_os_reserve(uint32_t size);
void     xb_os_release(void *p, uint32_t size);
int      xb_os_commit(void *p, uint32_t size);              /* read/write */
void     xb_os_decommit(void *p, uint32_t size);
void     xb_os_protect(void *p, uint32_t size, int prot);
XbOsFile xb_os_open(const char *path, uint32_t *size);
int      xb_os_read(XbOsFile f, uint32_t off, void *dst, uint32_t n);
void     xb_os_close(XbOsFile f);
void     xb_os_lock(void);
void     xb_os_unlock(void);
#endif
