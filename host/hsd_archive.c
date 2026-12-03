/* SPDX-License-Identifier: GPL-3.0-or-later */
/* HSD_Archive on the port.
 *
 * The decomp's archive.c is the console's, and builds to nothing with
 * TARGET_PC: a PC build supplies the functions. Here they read the native
 * copy of each archive the converter made (HSD_ArchiveNative, archives.c):
 * little-endian, with 8-byte pointers, and every extern slot listed rather
 * than chained through the data.
 */
#include <sysdolphin/baselib/archive.h>

#include <string.h>

#include <dolphin/os.h>

#include "host_game.h"

static void locate(HSD_Archive* archive)
{
    for (u32 i = 0; i < archive->header.nb_reloc; i++) {
        uintptr_t* ptr = (uintptr_t*) (archive->data + archive->reloc_info[i].offset);
        *ptr += (uintptr_t) archive->data;
    }
}

s32 HSD_ArchiveParse(HSD_Archive* archive, u8* src, size_t file_size)
{
    if (archive == NULL) {
        return -1;
    }
    size_t native_size;
    u8* native = HSD_ArchiveNative(src, file_size, &native_size);
    if (native == NULL) {
        OSReport("HSD_ArchiveParse: no native copy of this archive\n");
        return -1;
    }
    src = native;
    file_size = native_size;

    memset(archive, 0, sizeof(HSD_Archive));
    archive->flags |= 1;
    memcpy(archive, src, sizeof(HSD_ArchiveHeader));

    if (archive->header.file_size != file_size) {
        OSReport("HSD_ArchiveParse: byte-order mismatch! Please check data "
                 "format %x %x\n",
            archive->header.file_size, file_size);
        return -1;
    }

    u32 offset = sizeof(HSD_ArchiveHeader);
    if (archive->header.data_size != 0) {
        archive->data = src + sizeof(HSD_ArchiveHeader);
        offset = archive->header.data_size + sizeof(HSD_ArchiveHeader);
    }
    if (archive->header.nb_reloc != 0) {
        archive->reloc_info = (HSD_ArchiveRelocationInfo*) (src + offset);
        offset += archive->header.nb_reloc * sizeof(HSD_ArchiveRelocationInfo);
    }
    if (archive->header.nb_public != 0) {
        archive->public_info = (HSD_ArchivePublicInfo*) (src + offset);
        offset += archive->header.nb_public * sizeof(HSD_ArchivePublicInfo);
    }
    if (archive->header.nb_extern != 0) {
        archive->extern_info = (HSD_ArchiveExternInfo*) (src + offset);
        offset += archive->header.nb_extern * sizeof(HSD_ArchiveExternInfo);
    }
    if (offset < archive->header.file_size) {
        archive->symbols = (char*) (src + offset);
    }

    archive->top_ptr = src;
    locate(archive);
    return 0;
}

void* HSD_ArchiveGetPublicAddress(HSD_Archive* archive, const char* symbols)
{
    for (u32 i = 0; i < archive->header.nb_public; i++) {
        if (strcmp(archive->symbols + archive->public_info[i].symbol, symbols) == 0) {
            return archive->data + archive->public_info[i].offset;
        }
    }
    return NULL;
}

/* The converter already laid every public out as its type, so the type the
 * game asks for changes nothing */
void* HSD_ArchiveGetPublicTyped(HSD_Archive* archive, const char* name, const char* type)
{
    (void) type;
    return HSD_ArchiveGetPublicAddress(archive, name);
}

/* The native copies belong to archives.c, which frees them */
void HSD_ArchiveReleaseNative(HSD_Archive* archive)
{
    (void) archive;
}

char* HSD_ArchiveGetExtern(HSD_Archive* archive, int index)
{
    if (index < 0 || archive->header.nb_extern <= (u32) index) {
        return NULL;
    }
    return archive->symbols + archive->extern_info[index].symbol;
}

void HSD_ArchiveLocateExtern(HSD_Archive* archive, const char* symbols, void* addr)
{
    for (u32 i = 0; i < archive->header.nb_extern; i++) {
        if (strcmp(symbols, archive->symbols + archive->extern_info[i].symbol) == 0) {
            *(void**) (archive->data + archive->extern_info[i].offset) = addr;
        }
    }
}
