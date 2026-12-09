#pragma once

/*
 * Look up a function exported by one of the game's modules (main, nnSdk, ...).
 *
 * Reads the module's ELF dynamic symbol table straight from its MOD0 header.
 * exl::reloc::GetSymbol goes through rtld's ModuleObject, whose layout differs
 * on BotW 1.0.0's old SDK (in-game run 3: it found nothing), so don't use it.
 *
 * Note which module defines what on 1.0.0: the game's main executable defines
 * malloc/aligned_alloc/free (nnSdk only imports them), while nnSdk defines
 * nn::os and friends.
 */

#include "lib/reloc/reloc.hpp"  /* Elf_* types, exl::util::GetModuleInfo */
#include <cstring>

namespace albw::game {

    /* Absolute address of `name` in module `index`, or 0 if it isn't exported there. */
    inline uintptr_t FindExport(exl::util::ModuleIndex index, const char* name) {
        using namespace exl::util;
        if (!HasModule(index))
            return 0;
        const auto& info = GetModuleInfo(index);
        const uintptr_t base = info.m_Total.m_Start;

        const Elf_Sym* symtab = nullptr;
        const char* strtab = nullptr;
        for (const Elf_Dyn* d = info.m_Mod->GetDynamic(); d->d_tag != DT_NULL; d++) {
            if (d->d_tag == DT_SYMTAB) symtab = reinterpret_cast<const Elf_Sym*>(base + d->d_un.d_val);
            if (d->d_tag == DT_STRTAB) strtab  = reinterpret_cast<const char*>(base + d->d_un.d_val);
        }
        /* .dynsym sits right before .dynstr (checked on 1.0.0's main and sdk), so that bounds the table. */
        if (!symtab || !strtab || reinterpret_cast<uintptr_t>(strtab) <= reinterpret_cast<uintptr_t>(symtab))
            return 0;
        const size_t count = (reinterpret_cast<uintptr_t>(strtab) - reinterpret_cast<uintptr_t>(symtab)) / sizeof(Elf_Sym);

        for (size_t i = 1; i < count; i++) {
            const Elf_Sym& s = symtab[i];
            if (s.st_value == 0 || s.st_shndx == SHN_UNDEF)
                continue;
            if (std::strcmp(strtab + s.st_name, name) == 0)
                return base + s.st_value;
        }
        return 0;
    }

    /*
     * Page-aligned memory from the game's own heap, or null. Never freed.
     *
     * The module's malloc is exlaunch's fake heap, which lives in the module's
     * .bss. nn::os::CreateThread can't use that for a stack: it aliases the
     * stack with svcMapMemory, which only accepts heap memory (first in-game
     * test: 64x MapMemory() = InvalidMemoryRegion, then an assertion abort).
     * On 1.0.0 the main executable defines aligned_alloc/malloc (nnSdk only
     * imports them). Only call this once the game's heap is up; see the
     * CreateThread hook in main.cpp.
     */
    inline void* AllocGameHeap(size_t size) {
        using exl::util::ModuleIndex;
        if (uintptr_t fn = FindExport(ModuleIndex::Main, "aligned_alloc"))
            return reinterpret_cast<void* (*)(size_t, size_t)>(fn)(0x1000, size);
        if (uintptr_t fn = FindExport(ModuleIndex::Main, "malloc")) {
            uintptr_t raw = reinterpret_cast<uintptr_t>(reinterpret_cast<void* (*)(size_t)>(fn)(size + 0x1000));
            return raw ? reinterpret_cast<void*>((raw + 0xFFF) & ~uintptr_t(0xFFF)) : nullptr;
        }
        return nullptr;
    }

}
