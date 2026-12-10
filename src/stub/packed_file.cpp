#include "stub/packed_file.h"

namespace tm {
namespace packed {
    enum {
        kFnvPrime = 0x01000193,
        kRelVersion = 3,
        kMaxSections = 64,
        kMaxAlign = 32,
        kMaxBss = 0x100000
    };

    u32 checksum(const void* data, u32 size, u32 seed)
    {
        const u8* p = static_cast<const u8*>(data);
        u32 hash = seed;
        for (u32 i = 0; i < size; i++)
        {
            hash = (hash ^ p[i]) * kFnvPrime;
        }
        return hash;
    }

    // Packed null-delimited error messages (avoids separate lis/addi pairs and
    // .rodata alignment gaps across all 14 rejection reasons).
    static const char kErrs[] =
        "too small\0"
        "wrong module id\0"
        "not a version 3 REL\0"
        "bad fixSize\0"
        "bad section table\0"
        "bad tables\0"
        "alignment above 32\0"
        "bss too big\0"
        "no prolog or epilog\0"
        "no trailer\0"
        "unknown format\0"
        "bad module table\0"
        "out of range\0"
        "checksum mismatch";

    enum {
        kErrTooSmall = 0,
        kErrWrongId = 10,
        kErrNotV3 = 26,
        kErrBadFix = 46,
        kErrBadSec = 58,
        kErrBadTables = 76,
        kErrBadAlign = 87,
        kErrBssBig = 106,
        kErrNoEntry = 118,
        kErrNoTrailer = 138,
        kErrBadFmt = 149,
        kErrBadModTab = 164,
        kErrOutRange = 181,
        kErrChecksum = 194
    };
    typedef char kErrsSizeCheck[kErrChecksum + sizeof("checksum mismatch") == sizeof(kErrs) ? 1 : -1];

    static bool alignmentOk(u32 align)
    {
        return (align - 1u) < kMaxAlign && (align & (align - 1u)) == 0u;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool inside(u32 offset, u32 bytes, u32 size)
    {
        return offset <= size && bytes <= size - offset;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool entryOk(const OSSectionInfo* sections, u32 numSections, u8 sec, u32 off)
    {
        if (sec == 0u || sec >= numSections || (off & 3u) != 0u)
        {
            return false;
        }
        u32 sOff = sections[sec].offset;
        return (sOff & OS_SECTIONINFO_EXEC) != 0u && (sOff & ~OS_SECTIONINFO_EXEC) != 0u && off < sections[sec].size;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    const char* checkHeader(const OSModuleHeader* header, u32 size, u32 moduleId)
    {
        u8 err = 0;
        if (size < sizeof(OSModuleHeader))
        {
            err = kErrTooSmall;
            goto fail;
        }
        {
            const OSModuleInfo& info = header->info;
            if (info.id != moduleId)
            {
                err = kErrWrongId;
                goto fail;
            }
            if (info.version != kRelVersion)
            {
                err = kErrNotV3;
                goto fail;
            }
            // The loader puts .bss at fixSize, so nothing the module needs once
            // linked may lie past it. pack-rel.py also checks the import order
            // and the relocation lists that stay.
            u32 fix = header->fixSize;
            u32 secBytes = info.numSections * sizeof(OSSectionInfo);
            if (fix < sizeof(OSModuleHeader) || fix > size || header->relOffset > size || (header->impOffset & 3u) != 0u
                || (header->impSize % sizeof(OSImportInfo)) != 0u
                || !inside(header->impOffset, header->impSize, fix))
            {
                err = kErrBadFix;
                goto fail;
            }
            if (info.numSections == 0 || info.numSections > kMaxSections || (info.sectionInfoOffset & 3u) != 0u
                || !inside(info.sectionInfoOffset, secBytes, fix))
            {
                err = kErrBadSec;
                goto fail;
            }
            const OSImportInfo* imps = reinterpret_cast<const OSImportInfo*>(
                reinterpret_cast<const u8*>(header) + header->impOffset);
            u32 impCount = header->impSize / sizeof(OSImportInfo);
            bool dropped = false;
            for (u32 i = 0; i < impCount; i++)
            {
                bool drop = (imps[i].id == 0 || imps[i].id == info.id);
                if (drop)
                {
                    dropped = true;
                }
                u32 lim = dropped ? size : fix;
                if ((!drop && dropped) || !inside(imps[i].offset, sizeof(OSRel), lim))
                {
                    err = kErrBadTables;
                    goto fail;
                }
            }
            const OSSectionInfo* sections = reinterpret_cast<const OSSectionInfo*>(
                reinterpret_cast<const u8*>(header) + info.sectionInfoOffset);
            for (u32 i = 0; i < info.numSections; i++)
            {
                u32 at = sections[i].offset & ~OS_SECTIONINFO_EXEC;
                if (at != 0 && !inside(at, sections[i].size, fix))
                {
                    err = kErrBadFix;
                    goto fail;
                }
            }
            if (!alignmentOk(header->align)
                || (header->bssSize != 0u ? !alignmentOk(header->bssAlign) : header->bssAlign > kMaxAlign))
            {
                err = kErrBadAlign;
                goto fail;
            }
            if (header->bssSize > kMaxBss)
            {
                err = kErrBssBig;
                goto fail;
            }
            if (!entryOk(sections, info.numSections, header->prologSection, header->prolog)
                || !entryOk(sections, info.numSections, header->epilogSection, header->epilog))
            {
                err = kErrNoEntry;
                goto fail;
            }
        }
        return NULL;
    fail:
        return kErrs + err;
    }

    const char* inspect(const u8* file, u32 fileSize, Image* images, u32& count)
    {
        count = 0;
        u8 err = kErrNoTrailer;
        if (fileSize < kTrailerSize || (fileSize & 31u) != 0u)
        {
            goto fail;
        }
        {
            u32 end = fileSize - kTrailerSize;
            const Trailer* trailer = reinterpret_cast<const Trailer*>(file + end);
            if (trailer->magic != kTrailerMagic)
            {
                goto fail;
            }
            if (trailer->format != kFormatVersion)
            {
                err = kErrBadFmt;
                goto fail;
            }
            if (trailer->count == 0 || trailer->count > kMaxModules || (trailer->tableOffset & 3u) != 0u
                || trailer->tableOffset > end || end - trailer->tableOffset != trailer->count * kEntrySize)
            {
                err = kErrBadModTab;
                goto fail;
            }
            const Entry* entries = reinterpret_cast<const Entry*>(file + trailer->tableOffset);
            for (u32 i = 0; i < trailer->count; i++)
            {
                const Entry& e = entries[i];
                Image& out = images[i];
                out.id = e.id;
                out.kind = e.kind;
                out.offset = e.offset;
                out.size = e.size;
                out.checksum = e.checksum;
                out.bssSize = 0;
                out.rejected = NULL;
                if ((e.offset & 31) != 0 || (e.size & 31) != 0 || e.size == 0
                    || !inside(e.offset, e.size, trailer->tableOffset))
                {
                    out.rejected = kErrs + kErrOutRange;
                    continue;
                }
                const OSModuleHeader* header = reinterpret_cast<const OSModuleHeader*>(file + e.offset);
                out.rejected = checkHeader(header, e.size, e.id);
                if (out.rejected == NULL && checksum(header, e.size) != e.checksum)
                {
                    out.rejected = kErrs + kErrChecksum;
                }
                if (out.rejected == NULL)
                {
                    out.fixSize = header->fixSize;
                    out.bssSize = header->bssSize;
                }
            }
            count = trailer->count;
        }
        return NULL;
    fail:
        return kErrs + err;
    }
}
}
