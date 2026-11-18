// Stage 1: safely decode D3DMCommandListMTL at the MPL replay boundary.
// Diagnostic only: exits 125 after capture, never pretends that commands ran.
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <mach-o/dyld.h>
#include <dlfcn.h>
#include <libkern/OSCacheControl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>

static uintptr_t imageBase;
extern void bridgeEncode(uintptr_t base, void *closure, void **command);
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int rd(uintptr_t address, void *out, size_t size) {
    mach_vm_size_t got = 0;
    return mach_vm_read_overwrite(mach_task_self(), address, size,
                                 (mach_vm_address_t)out, &got) == KERN_SUCCESS && got == size;
}
static uintptr_t pointer(uintptr_t at) {
    uintptr_t value = 0;
    if (!rd(at, &value, sizeof value)) { fprintf(stderr, "BRIDGE unreadable pointer @%lx\n", at); _exit(126); }
    return value;
}
static void capture(void *closure, void **commandPtr) {
    if (getenv("D3DM_BRIDGE_EXECUTE")) {
        bridgeEncode(imageBase, closure, commandPtr);
        return;
    }
    (void)closure;
    pthread_mutex_lock(&lock);
    FILE *out = fopen(getenv("D3DM_BRIDGE_LOG") ? getenv("D3DM_BRIDGE_LOG") : "/dev/stderr", "w");
    if (!out) _exit(126);
    uintptr_t command = pointer((uintptr_t)commandPtr);
    uintptr_t begin = pointer(command + 0x18), end = pointer(command + 0x20);
    if (end < begin || (end - begin) % 8 || end - begin > 8 * 4096) _exit(126);
    fprintf(out, "BRIDGE captured %lu command lists\n", (end-begin)/8);
    size_t index = 0;
    for (uintptr_t entry = begin; entry < end; entry += 8, ++index) {
        uintptr_t list = pointer(entry), sentinel = list + 0x58;
        uintptr_t node = pointer(sentinel + 8); // libc++ list sentinel.next
        fprintf(out, "LIST %zu addr=%lx vtable=%lx device=%lx type=%lu chunks=%lu\n",
                index, list, pointer(list)-imageBase, pointer(list+8),
                pointer(list+0x10)&0xffffffff, pointer(list+0x68));
        unsigned chunks = 0, commands = 0;
        while (node != sentinel) {
            if (++chunks > 4096) _exit(126);
            uintptr_t data = pointer(node + 0x10), used = pointer(node + 0x18);
            if (used < data || used-data > 64*1024*1024) _exit(126);
            fprintf(out, "CHUNK %u bytes=%lu\n", chunks, used-data);
            size_t length = used-data;
            uint8_t *bytes = malloc(length ? length : 1);
            if (!bytes || !rd(data, bytes, length)) _exit(126);
            for (size_t pos = 0; pos < length;) {
                if (length-pos < 8 || ++commands > 1000000) _exit(126);
                uint64_t header;
                memcpy(&header, bytes+pos, 8);
                size_t size = header & UINT64_C(0xffffffffffff);
                unsigned opcode = header >> 56, flags = (header >> 48) & 255;
                if (size < 8 || size > length-pos || size%8) _exit(126);
                // _EncodeCommandMap has 180 entries in this exact framework build.
                if (opcode >= 180) _exit(126);
                uintptr_t fn = pointer(imageBase + 0x52d980 + opcode*8);
                Dl_info info = {0}; dladdr((void*)fn, &info);
                fprintf(out, "OP %u flags=%u size=%zu fn=%lx name=%s payload=",
                        opcode, flags, size, fn-imageBase, info.dli_sname ? info.dli_sname : "?");
                for (size_t j=8; j<size && j<256; ++j) fprintf(out, "%02x", bytes[pos+j]);
                fprintf(out, "\n");
                pos += size;
            }
            free(bytes);
            node = pointer(node+8);
        }
    }
    fprintf(out, "RESULT=CAPTURE_ONLY (no GPU execution)\n");
    fclose(out);
    _exit(125);
}
static void onImage(const struct mach_header *header, intptr_t slide) {
    Dl_info info = {0};
    if (!dladdr(header, &info) || !info.dli_fname ||
        !strstr(info.dli_fname, "/experimental-bridge/D3DMetal.framework/")) return;
    if (imageBase) return;
    imageBase = (uintptr_t)slide; // D3DMetal __TEXT vmaddr is zero.
    uint8_t *site = (uint8_t *)(imageBase + 0x170768);
    const uint8_t expected[14] = {0x55,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x83,0xec,0x18};
    if (memcmp(site, expected, sizeof expected)) { fprintf(stderr, "BRIDGE unexpected entry bytes\n"); _exit(126); }
    uintptr_t page = (uintptr_t)site & ~(uintptr_t)(getpagesize()-1);
    kern_return_t kr = mach_vm_protect(mach_task_self(), page, getpagesize(), FALSE,
                                      VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
    if (kr != KERN_SUCCESS) { fprintf(stderr, "BRIDGE mprotect=%d\n", kr); _exit(126); }
    // Absolute indirect jump with an inline 64-bit pointer; no register clobber.
    uint8_t jump[14] = {0xff,0x25,0,0,0,0};
    uintptr_t replacement = (uintptr_t)&capture;
    memcpy(jump+6, &replacement, 8); memcpy(site, jump, sizeof jump);
    sys_icache_invalidate(site, sizeof jump);
    kr = mach_vm_protect(mach_task_self(), page, getpagesize(), FALSE, VM_PROT_READ|VM_PROT_EXECUTE);
    if (kr != KERN_SUCCESS) { fprintf(stderr, "BRIDGE restore protection=%d\n", kr); _exit(126); }
    fprintf(stderr, "BRIDGE diagnostic replay hook installed pid=%d slide=%lx\n", getpid(), imageBase);
}
__attribute__((constructor)) static void init(void) {
    _dyld_register_func_for_add_image(onImage);
}
