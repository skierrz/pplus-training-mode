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

    static bool alignmentOk(u32 align)
    {
        return align != 0u && align <= kMaxAlign && (align & (align - 1u)) == 0u;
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

    const char* checkHeader(const OSModuleHeader* header, u32 size, u32 moduleId)
    {
        if (size < sizeof(OSModuleHeader))
        {
            return "too small";
        }
        const OSModuleInfo& info = header->info;
        if (info.id != moduleId)
        {
            return "wrong module id";
        }
        if (info.version != kRelVersion)
        {
            return "not a version 3 REL";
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
            return "bad fixSize";
        }
        if (info.numSections == 0 || info.numSections > kMaxSections || (info.sectionInfoOffset & 3u) != 0u
            || !inside(info.sectionInfoOffset, secBytes, fix))
        {
            return "bad section table";
        }
        const OSImportInfo* imps = reinterpret_cast<const OSImportInfo*>(
            reinterpret_cast<const u8*>(header) + header->impOffset);
        u32 impCount = header->impSize / sizeof(OSImportInfo);
        bool dropped = false;
        for (u32 i = 0; i < impCount; i++)
        {
            if (imps[i].id == 0 || imps[i].id == info.id)
            {
                dropped = true;
            }
            else if (dropped)
            {
                return "bad tables";
            }
            u32 lim = dropped ? size : fix;
            if (!inside(imps[i].offset, sizeof(OSRel), lim))
            {
                return "bad tables";
            }
        }
        const OSSectionInfo* sections = reinterpret_cast<const OSSectionInfo*>(
            reinterpret_cast<const u8*>(header) + info.sectionInfoOffset);
        for (u32 i = 0; i < info.numSections; i++)
        {
            u32 at = sections[i].offset & ~OS_SECTIONINFO_EXEC;
            if (at != 0 && !inside(at, sections[i].size, fix))
            {
                return "bad fixSize";
            }
        }
        if (!alignmentOk(header->align)
            || (header->bssSize != 0u ? !alignmentOk(header->bssAlign) : header->bssAlign > kMaxAlign))
        {
            return "alignment above 32";
        }
        if (header->bssSize > kMaxBss)
        {
            return "bss too big";
        }
        if (header->prologSection == 0 || header->prologSection >= info.numSections
            || header->epilogSection == 0 || header->epilogSection >= info.numSections
            || (sections[header->prologSection].offset & OS_SECTIONINFO_EXEC) == 0u
            || (sections[header->prologSection].offset & ~OS_SECTIONINFO_EXEC) == 0u
            || (header->prolog & 3u) != 0u
            || header->prolog >= sections[header->prologSection].size
            || (sections[header->epilogSection].offset & OS_SECTIONINFO_EXEC) == 0u
            || (sections[header->epilogSection].offset & ~OS_SECTIONINFO_EXEC) == 0u
            || (header->epilog & 3u) != 0u
            || header->epilog >= sections[header->epilogSection].size)
        {
            return "no prolog or epilog";
        }
        return NULL;
    }

    const char* inspect(const u8* file, u32 fileSize, Image* images, u32& count)
    {
        count = 0;
        if (fileSize < kTrailerSize || (fileSize & 31u) != 0u)
        {
            return "no trailer";
        }
        u32 end = fileSize - kTrailerSize;
        const Trailer* trailer = reinterpret_cast<const Trailer*>(file + end);
        if (trailer->magic != kTrailerMagic)
        {
            return "no trailer";
        }
        if (trailer->format != kFormatVersion)
        {
            return "unknown format";
        }
        if (trailer->count == 0 || trailer->count > kMaxModules || (trailer->tableOffset & 3u) != 0u
            || trailer->tableOffset > end || end - trailer->tableOffset != trailer->count * kEntrySize)
        {
            return "bad module table";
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
                out.rejected = "out of range";
                continue;
            }
            const OSModuleHeader* header = reinterpret_cast<const OSModuleHeader*>(file + e.offset);
            out.rejected = checkHeader(header, e.size, e.id);
            if (out.rejected == NULL && checksum(header, e.size) != e.checksum)
            {
                out.rejected = "checksum mismatch";
            }
            if (out.rejected == NULL)
            {
                out.fixSize = header->fixSize;
                out.bssSize = header->bssSize;
            }
        }
        count = trailer->count;
        return NULL;
    }
}
}
