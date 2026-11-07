/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * macOS backend: what the runtime reads from Mach-O files. A mod's records come
 * out of its library's "tggdecls" section (in __DATA) before the library is
 * loaded.
 */
#include "platform.h"

#include <mach-o/loader.h>
#include <stdlib.h>
#include <string.h>

const char* tgg_plat_read_records(
    const uint8_t* lib, size_t size, tgg_decl** records, int* n, uint64_t* addr)
{
    struct mach_header_64 mh;
    *n = 0;
    if (size < sizeof mh) {
        return "its library is not a Mach-O file";
    }
    memcpy(&mh, lib, sizeof mh);
    if (mh.magic != MH_MAGIC_64) {
        return "its library is not a 64-bit Mach-O file";
    }
    if (mh.cputype != CPU_TYPE_ARM64 || (mh.filetype != MH_BUNDLE && mh.filetype != MH_DYLIB)) {
        return "its library is not an arm64 bundle or dynamic library";
    }
    if (mh.sizeofcmds > size - sizeof mh) {
        return "its library's load commands are damaged";
    }
    /* Section addresses are relative to __TEXT, where the image starts. */
    uint64_t text = 0;
    const struct section_64* found = NULL;
    size_t at = sizeof mh;
    for (uint32_t i = 0; i < mh.ncmds; i++) {
        struct load_command lc;
        if (at + sizeof lc > sizeof mh + mh.sizeofcmds) {
            return "its library's load commands are damaged";
        }
        memcpy(&lc, lib + at, sizeof lc);
        if (lc.cmdsize < sizeof lc || at + lc.cmdsize > sizeof mh + mh.sizeofcmds) {
            return "its library's load commands are damaged";
        }
        if (lc.cmd == LC_SEGMENT_64) {
            struct segment_command_64 seg;
            if (lc.cmdsize < sizeof seg) {
                return "its library's load commands are damaged";
            }
            memcpy(&seg, lib + at, sizeof seg);
            if (strncmp(seg.segname, "__TEXT", sizeof seg.segname) == 0) {
                text = seg.vmaddr;
            }
            if (seg.nsects > (lc.cmdsize - sizeof seg) / sizeof(struct section_64)) {
                return "its library's load commands are damaged";
            }
            const struct section_64* sects = (const struct section_64*) (lib + at + sizeof seg);
            for (uint32_t k = 0; k < seg.nsects; k++) {
                if (strncmp(sects[k].sectname, "tggdecls", sizeof sects[k].sectname) == 0) {
                    found = &sects[k];
                }
            }
        }
        at += lc.cmdsize;
    }
    if (found == NULL) {
        return NULL;
    }
    struct section_64 sec;
    memcpy(&sec, found, sizeof sec);
    const uint32_t type = sec.flags & SECTION_TYPE;
    if (type == S_ZEROFILL || sec.offset > size || sec.size > size - sec.offset ||
        sec.size % sizeof(tgg_decl) != 0 || sec.addr < text) {
        return "its library's records are damaged";
    }
    *records = malloc(sec.size > 0 ? sec.size : 1);
    if (*records == NULL) {
        abort();
    }
    memcpy(*records, lib + sec.offset, sec.size);
    *n = (int) (sec.size / sizeof(tgg_decl));
    *addr = sec.addr - text;
    return NULL;
}
