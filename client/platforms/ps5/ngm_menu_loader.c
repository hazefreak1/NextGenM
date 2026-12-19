/* Loads the position-independent in-game menu module into GTA VI and
 * bridges controller events/menu snapshots to the existing ngm_menu core. */
#include "ngm_menu_loader.h"
#include "ngm_menu_bridge.h"

#include <elf.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef NGM_PS5
#include <ps5/kernel.h>
#endif

#define GAME_PAD_CALLBACK_SLOT UINT64_C(0x0A7EA780)
#define GAME_NATIVE_LOCK UINT64_C(0x00401050)
#define MENU_PAGE_SIZE 0x4000u
#define MENU_BRIDGE_SLOT_OFFSET 0x1F0u
#define MENU_READ_PROT 1
#define MENU_EXEC_PROT 4
#define MENU_RWX_PROT 7
#define MENU_RW_PROT 3

extern const uint8_t ngm_menu_elf_start[];
extern const uint8_t ngm_menu_elf_end[];

#ifdef NGM_PS5
static int g_menu_pid = -1;
static uint64_t g_bridge_addr;
static uint64_t g_last_pad_seq;
static uint64_t g_last_toggle_seq;
static uint32_t g_heartbeat_seq;
static uint64_t g_last_heartbeat_ms;
static uint32_t g_prev_buttons;
static uint64_t g_repeat_at;
static int g_text_active;
static char g_text[NGM_MENU_BRIDGE_TEXT_LEN];
static ngm_menu_bridge g_last_published;
static int g_have_published;
_Static_assert(NGM_MENU_MAX_LINES == NGM_MENU_BRIDGE_MAX_LINES, "menu bridge line count mismatch");
_Static_assert(sizeof(ngm_menu_bridge) <= MENU_PAGE_SIZE, "menu bridge exceeds its allocation page");
static int g_kb_row = 1;
static int g_kb_col;
static int g_kb_shift;
static uint64_t g_retry_after_ms;
static int g_install_failed_pid = -1;
#endif

#ifdef NGM_PS5
typedef struct menu_symbols {
    uint64_t pad_hook;
    uint64_t script_hook;
    uint64_t bridge_address;
} menu_symbols;

static uint64_t menu_elf_fingerprint(const uint8_t *data, size_t size) {
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static int remote_read(int pid, uint64_t address, void *out, size_t size) {
    return kernel_proc_copyout(pid, (intptr_t)address, out, size);
}

static int remote_write(int pid, uint64_t address, const void *data, size_t size) {
    return kernel_proc_copyin(pid, (void *)data, (intptr_t)address, size);
}

static int write_code(int pid, uint64_t address, const void *data, size_t size) {
    uint64_t page = address & ~(uint64_t)(MENU_PAGE_SIZE - 1);
    uint8_t verify[128];
    int write_rc, restore_rc;
    if (!data || !size || size > sizeof(verify) ||
        ((address + size - 1) & ~(uint64_t)(MENU_PAGE_SIZE - 1)) != page)
        return -1;
    if (kernel_mprotect(pid, (intptr_t)page, MENU_PAGE_SIZE, MENU_RWX_PROT) != 0) return -1;
    write_rc = remote_write(pid, address, data, size);
    if (write_rc == 0 &&
        (remote_read(pid, address, verify, size) != 0 || memcmp(verify, data, size) != 0))
        write_rc = -1;
    restore_rc = kernel_mprotect(pid, (intptr_t)page, MENU_PAGE_SIZE, MENU_EXEC_PROT);
    return write_rc == 0 && restore_rc == 0 ? 0 : -1;
}

static int protect_image_segments(int pid, const uint8_t *elf, size_t elf_size,
                                  uint64_t image, uint64_t image_size) {
    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)elf;
    if (elf_size < sizeof(*eh) || eh->e_phentsize != sizeof(Elf64_Phdr) ||
        eh->e_phoff > elf_size || (uint64_t)eh->e_phnum * sizeof(Elf64_Phdr) > elf_size - eh->e_phoff)
        return -1;
    const Elf64_Phdr *ph = (const Elf64_Phdr *)(elf + eh->e_phoff);
    for (uint64_t page_off = 0; page_off < image_size; page_off += MENU_PAGE_SIZE) {
        uint64_t page_end = page_off + MENU_PAGE_SIZE;
        int prot = 0, mapped = 0;
        for (uint16_t i = 0; i < eh->e_phnum; ++i) {
            if (ph[i].p_type != PT_LOAD || !ph[i].p_memsz) continue;
            uint64_t seg_start = ph[i].p_vaddr;
            uint64_t seg_end = seg_start + ph[i].p_memsz;
            if (seg_start >= page_end || seg_end <= page_off) continue;
            mapped = 1;
            if (ph[i].p_flags & PF_R) prot |= 1;
            if (ph[i].p_flags & PF_W) prot |= 2;
            if (ph[i].p_flags & PF_X) prot |= 4;
        }
        if (!mapped) prot = MENU_READ_PROT;
        if (kernel_mprotect(pid, (intptr_t)(image + page_off), MENU_PAGE_SIZE, prot) != 0)
            return -1;
    }
    return 0;
}

/* The controller callback slot is in the game's read-only constants
 * mapping (page 0x0A7E8000). Temporarily make only that page writable. */
static int write_readonly_data(int pid, uint64_t address, const void *data, size_t size) {
    uint64_t page = address & ~(uint64_t)(MENU_PAGE_SIZE - 1);
    uint8_t verify[128];
    int write_rc, restore_rc;
    if (!data || !size || size > sizeof(verify) ||
        ((address + size - 1) & ~(uint64_t)(MENU_PAGE_SIZE - 1)) != page)
        return -1;
    if (kernel_mprotect(pid, (intptr_t)page, MENU_PAGE_SIZE, MENU_RW_PROT) != 0) return -1;
    write_rc = remote_write(pid, address, data, size);
    if (write_rc == 0 &&
        (remote_read(pid, address, verify, size) != 0 || memcmp(verify, data, size) != 0))
        write_rc = -1;
    restore_rc = kernel_mprotect(pid, (intptr_t)page, MENU_PAGE_SIZE, MENU_READ_PROT);
    return write_rc == 0 && restore_rc == 0 ? 0 : -1;
}

static int symbol_find(const uint8_t *elf, size_t elf_size, const Elf64_Ehdr *eh,
                       const char *wanted, uint64_t *value) {
    const Elf64_Shdr *sh;
    if (!eh->e_shoff || eh->e_shentsize != sizeof(Elf64_Shdr) ||
        eh->e_shoff > elf_size || (uint64_t)eh->e_shnum * sizeof(Elf64_Shdr) > elf_size - eh->e_shoff)
        return -1;
    sh = (const Elf64_Shdr *)(elf + eh->e_shoff);
    for (uint16_t si = 0; si < eh->e_shnum; ++si) {
        if (sh[si].sh_type != SHT_SYMTAB && sh[si].sh_type != SHT_DYNSYM) continue;
        if (sh[si].sh_link >= eh->e_shnum || sh[si].sh_entsize != sizeof(Elf64_Sym) ||
            sh[si].sh_offset > elf_size || sh[si].sh_size > elf_size - sh[si].sh_offset)
            continue;
        const Elf64_Shdr *str = &sh[sh[si].sh_link];
        if (str->sh_offset > elf_size || str->sh_size > elf_size - str->sh_offset) continue;
        const char *strings = (const char *)(elf + str->sh_offset);
        const Elf64_Sym *syms = (const Elf64_Sym *)(elf + sh[si].sh_offset);
        size_t count = sh[si].sh_size / sizeof(Elf64_Sym);
        for (size_t i = 0; i < count; ++i) {
            if (syms[i].st_shndx == SHN_UNDEF || syms[i].st_name >= str->sh_size) continue;
            const char *name = strings + syms[i].st_name;
            if (strcmp(name, wanted) == 0) {
                *value = syms[i].st_value;
                return 0;
            }
        }
    }
    return -1;
}

static int elf_prepare(const uint8_t *elf, size_t elf_size, uint64_t remote_base,
                       uint8_t **out_image, uint64_t *out_size, menu_symbols *symbols) {
    const Elf64_Ehdr *eh;
    const Elf64_Phdr *ph;
    const Elf64_Shdr *sh;
    uint64_t end = 0, image_size;
    uint8_t *image;

    if (!elf || elf_size < sizeof(Elf64_Ehdr)) return -1;
    eh = (const Elf64_Ehdr *)elf;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0 || eh->e_ident[EI_CLASS] != ELFCLASS64 ||
        eh->e_ident[EI_DATA] != ELFDATA2LSB || eh->e_type != ET_DYN || eh->e_machine != EM_X86_64 ||
        eh->e_phentsize != sizeof(Elf64_Phdr) || !eh->e_phnum ||
        eh->e_phoff > elf_size || (uint64_t)eh->e_phnum * sizeof(Elf64_Phdr) > elf_size - eh->e_phoff)
        return -1;
    ph = (const Elf64_Phdr *)(elf + eh->e_phoff);
    for (uint16_t i = 0; i < eh->e_phnum; ++i) {
        if (ph[i].p_type != PT_LOAD) continue;
        if (ph[i].p_vaddr > UINT64_MAX - ph[i].p_memsz) return -1;
        if (ph[i].p_vaddr + ph[i].p_memsz > end) end = ph[i].p_vaddr + ph[i].p_memsz;
    }
    if (!end || end > UINT32_MAX - MENU_PAGE_SIZE) return -1;
    image_size = (end + MENU_PAGE_SIZE - 1) & ~(uint64_t)(MENU_PAGE_SIZE - 1);
    image = (uint8_t *)calloc(1, (size_t)image_size);
    if (!image) return -1;

    for (uint16_t i = 0; i < eh->e_phnum; ++i) {
        if (ph[i].p_type != PT_LOAD) continue;
        if (ph[i].p_offset > elf_size || ph[i].p_filesz > elf_size - ph[i].p_offset ||
            ph[i].p_filesz > ph[i].p_memsz || ph[i].p_vaddr > image_size ||
            ph[i].p_memsz > image_size - ph[i].p_vaddr) {
            free(image);
            return -1;
        }
        memcpy(image + ph[i].p_vaddr, elf + ph[i].p_offset, (size_t)ph[i].p_filesz);
    }

    if (!eh->e_shoff || eh->e_shentsize != sizeof(Elf64_Shdr) ||
        eh->e_shoff > elf_size || (uint64_t)eh->e_shnum * sizeof(Elf64_Shdr) > elf_size - eh->e_shoff) {
        free(image);
        return -1;
    }
    sh = (const Elf64_Shdr *)(elf + eh->e_shoff);
    for (uint16_t si = 0; si < eh->e_shnum; ++si) {
        if (sh[si].sh_type != SHT_RELA) continue;
        if (sh[si].sh_entsize != sizeof(Elf64_Rela) || sh[si].sh_offset > elf_size ||
            sh[si].sh_size > elf_size - sh[si].sh_offset) {
            free(image);
            return -1;
        }
        const Elf64_Rela *relas = (const Elf64_Rela *)(elf + sh[si].sh_offset);
        size_t count = sh[si].sh_size / sizeof(Elf64_Rela);
        for (size_t ri = 0; ri < count; ++ri) {
            unsigned type = ELF64_R_TYPE(relas[ri].r_info);
            if (type == R_X86_64_NONE) continue;
            if (type != R_X86_64_RELATIVE || relas[ri].r_offset > image_size ||
                sizeof(uint64_t) > image_size - relas[ri].r_offset) {
                free(image);
                return -1;
            }
            *(uint64_t *)(image + relas[ri].r_offset) = remote_base + (uint64_t)relas[ri].r_addend;
        }
    }

    if (symbol_find(elf, elf_size, eh, "pad_hook", &symbols->pad_hook) != 0 ||
        symbol_find(elf, elf_size, eh, "script_hook", &symbols->script_hook) != 0 ||
        symbol_find(elf, elf_size, eh, "ngm_menu_bridge_address", &symbols->bridge_address) != 0 ||
        symbols->pad_hook >= image_size || symbols->script_hook >= image_size ||
        symbols->bridge_address > image_size - sizeof(uintptr_t)) {
        free(image);
        return -1;
    }
    *out_image = image;
    *out_size = image_size;
    return 0;
}

static int find_native_lock_call(int pid, uint64_t function, uint64_t *call_address, int32_t *original_rel) {
    uint8_t code[0x40];
    int found = -1;
    if (remote_read(pid, function, code, sizeof(code)) != 0) return -1;
    for (int i = 0; i <= 0x3a; ++i) {
        if (code[i] != 0xE8) continue;
        int32_t rel;
        memcpy(&rel, code + i + 1, sizeof(rel));
        uint64_t target = function + (uint64_t)i + 5 + (int64_t)rel;
        if (target != GAME_NATIVE_LOCK) continue;
        if (found >= 0) return -1; /* ambiguous signature */
        found = i;
        *original_rel = rel;
    }
    if (found < 0) return -1;
    *call_address = function + (uint64_t)found;
    return 0;
}

static int install_existing(int pid, const gta6_offsets *off, const menu_symbols *sym, uint64_t fingerprint) {
    uint64_t bridge_addr = 0, pad_ptr = 0, bridge_ptr = 0;
    ngm_menu_bridge b;
    int32_t rel, lock_rel;
    uint8_t opcode = 0, actual_trampoline[0x48], expected_trampoline[0x48] = {0};
    uint8_t stub[13] = {0x57, 0xff, 0x15, 0x39, 0x00, 0x00, 0x00, 0x5f, 0xe9};
    uint64_t expected_trampoline_address = off->ped.script_cave + 0x100;
    if (remote_read(pid, off->ped.mailbox + MENU_BRIDGE_SLOT_OFFSET, &bridge_addr, sizeof(bridge_addr)) != 0 ||
        !bridge_addr || remote_read(pid, bridge_addr, &b, sizeof(b)) != 0 ||
        b.magic != NGM_MENU_BRIDGE_MAGIC || b.module_fingerprint != fingerprint ||
        !b.image_base || !b.image_size || !b.original_pad ||
        b.trampoline != expected_trampoline_address)
        return -1;
    if (remote_read(pid, b.image_base + sym->bridge_address, &bridge_ptr, sizeof(bridge_ptr)) != 0 ||
        bridge_ptr != bridge_addr ||
        remote_read(pid, GAME_PAD_CALLBACK_SLOT, &pad_ptr, sizeof(pad_ptr)) != 0 ||
        pad_ptr != b.image_base + sym->pad_hook ||
        b.script_call_address < off->ped.script_site ||
        b.script_call_address > off->ped.script_site + 0x3b ||
        remote_read(pid, b.script_call_address, &opcode, sizeof(opcode)) != 0 || opcode != 0xE8 ||
        remote_read(pid, b.script_call_address + 1, &rel, sizeof(rel)) != 0 ||
        b.script_call_address + 5 + (int64_t)rel != b.trampoline ||
        b.script_call_address + 5 + (int64_t)b.original_script_rel != GAME_NATIVE_LOCK ||
        sym->pad_hook >= b.image_size || sym->script_hook >= b.image_size ||
        b.image_size < sizeof(uintptr_t) ||
        sym->bridge_address > b.image_size - sizeof(uintptr_t))
        return -1;
    int64_t lock_rel64 = (int64_t)GAME_NATIVE_LOCK - (int64_t)(b.trampoline + sizeof(stub));
    if (lock_rel64 < INT32_MIN || lock_rel64 > INT32_MAX) return -1;
    lock_rel = (int32_t)lock_rel64;
    memcpy(stub + 9, &lock_rel, sizeof(lock_rel));
    memcpy(expected_trampoline, stub, sizeof(stub));
    memcpy(expected_trampoline + 0x40, &(uint64_t){b.image_base + sym->script_hook}, sizeof(uint64_t));
    if (remote_read(pid, b.trampoline, actual_trampoline, sizeof(actual_trampoline)) != 0 ||
        memcmp(actual_trampoline, expected_trampoline, sizeof(actual_trampoline)) != 0)
        return -1;

    g_menu_pid = pid;
    g_bridge_addr = bridge_addr;
    g_last_pad_seq = b.pad_seq;
    g_last_toggle_seq = b.toggle_seq;
    g_heartbeat_seq = b.heartbeat_seq;
    g_last_heartbeat_ms = 0;
    g_prev_buttons = b.pad_buttons;
    return 0;
}

static int menu_install_fresh(int pid, const gta6_offsets *off, uint64_t fingerprint) {
    const uint8_t *elf = ngm_menu_elf_start;
    size_t elf_size = (size_t)(ngm_menu_elf_end - ngm_menu_elf_start);
    menu_symbols sym = {0};
    uint8_t *local_image = NULL;
    uint64_t image_size = 0, image = 0, trampoline = off->ped.script_cave + 0x100, bridge_addr = 0;
    uint64_t allocation_size;
    uint64_t player = 0, original_pad = 0, installed_pad;
    uint64_t call_address = 0, script_target;
    uint64_t verify_bridge_ptr = 0, verify_magic = 0, verify_fingerprint = 0, verify_slot = 0;
    int32_t original_rel = 0, new_rel;
    uint8_t stub[13] = {0x57, 0xff, 0x15, 0x39, 0x00, 0x00, 0x00, 0x5f, 0xe9};
    uint8_t trampoline_old[0x48], trampoline_code[0x48] = {0};
    ngm_menu_bridge b;
    int pad_patched = 0, script_patched = 0, slot_published = 0, trampoline_written = 0;

    if (remote_read(pid, off->ped.player_ped, &player, sizeof(player)) != 0 || !player)
        return NGM_ERR_STATE;
    if (gta6_natives_ready(pid, off) != 0) {
        printf("[NextGenM] in-game menu: script-thread hook unavailable: %s\n", gta6_ped_error());
        return NGM_ERR_STATE;
    }
    if (elf_prepare(elf, elf_size, 0, &local_image, &image_size, &sym) != 0) {
        printf("[NextGenM] in-game menu: invalid embedded ELF or unsupported relocation\n");
        return NGM_ERR_IO;
    }

    allocation_size = image_size + MENU_PAGE_SIZE;
    if (allocation_size < image_size ||
        gta6_game_alloc(pid, off, allocation_size, MENU_PAGE_SIZE, &image) != 0) {
        printf("[NextGenM] in-game menu: game heap allocation failed: %s\n", gta6_ped_error());
        free(local_image);
        return NGM_ERR_IO;
    }
    bridge_addr = image + image_size;
    if ((image & (MENU_PAGE_SIZE - 1)) || (bridge_addr & (MENU_PAGE_SIZE - 1)) ||
        kernel_mprotect(pid, (intptr_t)image, image_size, MENU_RWX_PROT) != 0 ||
        kernel_mprotect(pid, (intptr_t)bridge_addr, MENU_PAGE_SIZE, MENU_RW_PROT) != 0) {
        printf("[NextGenM] in-game menu: could not prepare executable game memory\n");
        free(local_image);
        return NGM_ERR_IO;
    }

    /* Relocations are relative to the final game-process base. */
    free(local_image);
    local_image = NULL;
    if (elf_prepare(elf, elf_size, image, &local_image, &image_size, &sym) != 0) {
        printf("[NextGenM] in-game menu: relocation failed\n");
        return NGM_ERR_IO;
    }
    if (remote_write(pid, image, local_image, (size_t)image_size) != 0) {
        free(local_image);
        return NGM_ERR_IO;
    }
    free(local_image);
    if (protect_image_segments(pid, elf, elf_size, image, image_size) != 0) {
        printf("[NextGenM] in-game menu: could not apply ELF segment protections\n");
        return NGM_ERR_IO;
    }

    if (remote_read(pid, GAME_PAD_CALLBACK_SLOT, &original_pad, sizeof(original_pad)) != 0 || !original_pad ||
        find_native_lock_call(pid, off->ped.script_site, &call_address, &original_rel) != 0) {
        printf("[NextGenM] in-game menu: game hook signatures did not match this build\n");
        return NGM_ERR_VERSION;
    }
    if (remote_read(pid, trampoline, trampoline_old, sizeof(trampoline_old)) != 0) {
        printf("[NextGenM] in-game menu: adjacent trampoline cave is unreadable\n");
        return NGM_ERR_IO;
    }
    for (size_t i = 0; i < sizeof(trampoline_old); ++i) {
        if (trampoline_old[i]) {
            printf("[NextGenM] in-game menu: adjacent trampoline cave is occupied\n");
            return NGM_ERR_VERSION;
        }
    }
    script_target = trampoline;
    int64_t call_rel64 = (int64_t)script_target - (int64_t)(call_address + 5);
    int64_t lock_rel64 = (int64_t)GAME_NATIVE_LOCK - (int64_t)(trampoline + sizeof(stub));
    if (call_rel64 < INT32_MIN || call_rel64 > INT32_MAX ||
        lock_rel64 < INT32_MIN || lock_rel64 > INT32_MAX) {
        printf("[NextGenM] in-game menu: trampoline is outside rel32 reach\n");
        return NGM_ERR_IO;
    }
    new_rel = (int32_t)call_rel64;
    memcpy(stub + 9, &(int32_t){(int32_t)lock_rel64}, sizeof(int32_t));
    memcpy(trampoline_code, stub, sizeof(stub));
    memcpy(trampoline_code + 0x40, &(uint64_t){image + sym.script_hook}, sizeof(uint64_t));

    memset(&b, 0, sizeof(b));
    b.image_base = image;
    b.image_size = image_size;
    b.module_fingerprint = fingerprint;
    b.trampoline = trampoline;
    b.original_pad = original_pad;
    b.script_call_address = call_address;
    b.original_script_rel = original_rel;
    b.magic = NGM_MENU_BRIDGE_MAGIC;
    if (remote_write(pid, bridge_addr, &b, sizeof(b)) != 0 ||
        remote_write(pid, image + sym.bridge_address, &bridge_addr, sizeof(bridge_addr)) != 0 ||
        remote_read(pid, bridge_addr + offsetof(ngm_menu_bridge, magic), &verify_magic, sizeof(verify_magic)) != 0 ||
        remote_read(pid, bridge_addr + offsetof(ngm_menu_bridge, module_fingerprint),
                    &verify_fingerprint, sizeof(verify_fingerprint)) != 0 ||
        remote_read(pid, image + sym.bridge_address, &verify_bridge_ptr, sizeof(verify_bridge_ptr)) != 0 ||
        verify_magic != NGM_MENU_BRIDGE_MAGIC || verify_fingerprint != fingerprint ||
        verify_bridge_ptr != bridge_addr)
        return NGM_ERR_IO;
    trampoline_written = 1;
    if (write_code(pid, trampoline, trampoline_code, sizeof(trampoline_code)) != 0)
        goto rollback;

    slot_published = 1;
    if (remote_write(pid, off->ped.mailbox + MENU_BRIDGE_SLOT_OFFSET, &bridge_addr, sizeof(bridge_addr)) != 0 ||
        remote_read(pid, off->ped.mailbox + MENU_BRIDGE_SLOT_OFFSET, &verify_slot, sizeof(verify_slot)) != 0 ||
        verify_slot != bridge_addr)
        goto rollback;

    installed_pad = image + sym.pad_hook;
    pad_patched = 1;
    if (write_readonly_data(pid, GAME_PAD_CALLBACK_SLOT, &installed_pad, sizeof(installed_pad)) != 0)
        goto rollback;
    script_patched = 1;
    if (write_code(pid, call_address + 1, &new_rel, sizeof(new_rel)) != 0)
        goto rollback;

    g_menu_pid = pid;
    g_bridge_addr = bridge_addr;
    g_last_pad_seq = 0;
    g_last_toggle_seq = 0;
    g_heartbeat_seq = 0;
    g_last_heartbeat_ms = 0;
    g_prev_buttons = 0;
    g_text_active = 0;
    g_retry_after_ms = 0;
    printf("[NextGenM] native in-game menu installed (L3 + Square)\n");
    return NGM_OK;

rollback:
    if (slot_published) {
        uint64_t zero = 0;
        (void)remote_write(pid, off->ped.mailbox + MENU_BRIDGE_SLOT_OFFSET, &zero, sizeof(zero));
    }
    if (script_patched) (void)write_code(pid, call_address + 1, &original_rel, sizeof(original_rel));
    if (pad_patched) (void)write_readonly_data(pid, GAME_PAD_CALLBACK_SLOT, &original_pad, sizeof(original_pad));
    if (trampoline_written) (void)write_code(pid, trampoline, trampoline_old, sizeof(trampoline_old));
    {
        uint64_t zero = 0;
        (void)remote_write(pid, bridge_addr, &zero, sizeof(zero));
    }
    printf("[NextGenM] native in-game menu install rolled back\n");
    return NGM_ERR_IO;
}
#endif

void ps5_menu_process_reset(void) {
#ifdef NGM_PS5
    g_menu_pid = -1;
    g_bridge_addr = 0;
    g_last_pad_seq = 0;
    g_last_toggle_seq = 0;
    g_heartbeat_seq = 0;
    g_last_heartbeat_ms = 0;
    g_prev_buttons = 0;
    g_repeat_at = 0;
    g_text_active = 0;
    g_text[0] = 0;
    g_kb_row = 1;
    g_kb_col = 0;
    g_kb_shift = 0;
    g_retry_after_ms = 0;
    g_install_failed_pid = -1;
    memset(&g_last_published, 0, sizeof(g_last_published));
    g_have_published = 0;
#endif
}

int ps5_menu_install(int pid, const gta6_offsets *off) {
#ifdef NGM_PS5
    if (pid <= 0 || !off) return NGM_ERR_STATE;
    if (g_menu_pid == pid && g_bridge_addr) return NGM_OK;

    const uint8_t *elf = ngm_menu_elf_start;
    size_t elf_size = (size_t)(ngm_menu_elf_end - ngm_menu_elf_start);
    menu_symbols sym = {0};
    uint8_t *probe = NULL;
    uint64_t probe_size = 0;
    uint64_t bridge_addr = 0;
    uint64_t fingerprint = menu_elf_fingerprint(elf, elf_size);

    if (elf_prepare(elf, elf_size, 0, &probe, &probe_size, &sym) != 0)
        return NGM_ERR_IO;
    free(probe);

    if (remote_read(pid, off->ped.mailbox + MENU_BRIDGE_SLOT_OFFSET, &bridge_addr, sizeof(bridge_addr)) == 0 &&
        bridge_addr) {
        if (install_existing(pid, off, &sym, fingerprint) == 0) return NGM_OK;
        printf("[NextGenM] in-game menu: stale or foreign hook state; restart GTA VI before retrying\n");
        g_install_failed_pid = pid;
        return NGM_ERR_STATE;
    }
    int rc = menu_install_fresh(pid, off, fingerprint);
    if (rc != NGM_OK && rc != NGM_ERR_STATE) g_install_failed_pid = pid;
    return rc;
#else
    (void)pid; (void)off;
    return NGM_ERR_UNIMPLEMENTED;
#endif
}

#ifdef NGM_PS5
static void copy_string(char *dst, size_t cap, const char *src) {
    if (!cap) return;
    if (!src) src = "";
    size_t i = 0;
    while (i + 1 < cap && src[i]) { dst[i] = src[i]; ++i; }
    dst[i] = 0;
}

static const char *const k_keys[2][4] = {
    {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm.:_"},
    {"!@#$%&*()/", "QWERTYUIOP", "ASDFGHJKL+", "ZXCVBNM,;?"}
};

static void text_backspace(void) {
    size_t n = strlen(g_text);
    if (n) g_text[n - 1] = 0;
}

static void text_append(char c) {
    size_t n = strlen(g_text);
    if (n + 1 < sizeof(g_text)) { g_text[n] = c; g_text[n + 1] = 0; }
}

static void keyboard_move(int dx, int dy) {
    int old_cols = g_kb_row < 4 ? 10 : 4;
    if (dx) {
        int cols = old_cols;
        g_kb_col = (g_kb_col + dx + cols) % cols;
    }
    if (dy) {
        g_kb_row = (g_kb_row + (dy > 0 ? 1 : 4)) % 5;
        int new_cols = g_kb_row < 4 ? 10 : 4;
        g_kb_col = g_kb_col * new_cols / old_cols;
        if (g_kb_col >= new_cols) g_kb_col = new_cols - 1;
    }
}

static void keyboard_accept(ngm_menu *menu, uint64_t now_ms) {
    if (g_kb_row < 4) {
        text_append(k_keys[g_kb_shift ? 1 : 0][g_kb_row][g_kb_col]);
        return;
    }
    switch (g_kb_col) {
    case 0: g_kb_shift = !g_kb_shift; break;
    case 1: text_append(' '); break;
    case 2: text_backspace(); break;
    case 3:
        ngm_menu_text(menu, g_text, now_ms);
        g_text_active = 0;
        g_text[0] = 0;
        break;
    }
}

static void keyboard_input(ngm_menu *menu, uint32_t buttons, uint32_t pressed, uint64_t now_ms) {
    if (pressed & 0x0010u) keyboard_move(0, -1);
    if (pressed & 0x0040u) keyboard_move(0, 1);
    if (pressed & 0x0080u) keyboard_move(-1, 0);
    if (pressed & 0x0020u) keyboard_move(1, 0);
    if (pressed & 0x4000u) keyboard_accept(menu, now_ms);
    if (pressed & 0x8000u) text_backspace();
    if (pressed & 0x2000u) {
        ngm_menu_text(menu, NULL, now_ms);
        g_text_active = 0;
        g_text[0] = 0;
    }
    if (pressed & 0x1000u) text_append(' ');
    (void)buttons;
}

static void menu_input(ngm_menu *menu, uint32_t buttons, uint32_t pressed, uint64_t now_ms) {
    ngm_menu_view view;
    ngm_menu_view_get(menu, &view);
    if (view.wants_text) {
        if (!g_text_active) {
            g_text_active = 1;
            g_text[0] = 0;
            g_kb_row = 1;
            g_kb_col = 0;
            g_kb_shift = 0;
        }
        keyboard_input(menu, buttons, pressed, now_ms);
        return;
    }
    if (g_text_active) {
        g_text_active = 0;
        g_text[0] = 0;
    }
    if (pressed & 0x0010u) ngm_menu_input(menu, NGM_IN_UP, now_ms);
    if (pressed & 0x0040u) ngm_menu_input(menu, NGM_IN_DOWN, now_ms);
    if (pressed & 0x4000u) ngm_menu_input(menu, NGM_IN_ACCEPT, now_ms);
    if (pressed & 0x2000u) ngm_menu_input(menu, NGM_IN_BACK, now_ms);
    if (pressed & 0x8000u) ngm_menu_input(menu, NGM_IN_SECONDARY, now_ms);
    if (pressed & 0x1000u) ngm_menu_input(menu, NGM_IN_REFRESH, now_ms);

    /* Repeat vertical navigation while a direction is held. */
    uint32_t vertical = buttons & (0x0010u | 0x0040u);
    if (vertical && !(pressed & vertical) && now_ms >= g_repeat_at) {
        ngm_menu_input(menu, (vertical & 0x0010u) ? NGM_IN_UP : NGM_IN_DOWN, now_ms);
        g_repeat_at = now_ms + 120;
    } else if (pressed & vertical) {
        g_repeat_at = now_ms + 350;
    }
}

static int publish_view(int pid, ngm_menu *menu) {
    ngm_menu_view view;
    ngm_menu_bridge b;
    if (!menu || !g_bridge_addr) return -1;
    memset(&b, 0, sizeof(b));
    ngm_menu_view_get(menu, &view);
    b.view_visible = view.visible != 0;
    b.count = view.count;
    if (b.count < 0) b.count = 0;
    if (b.count > NGM_MENU_BRIDGE_MAX_LINES) b.count = NGM_MENU_BRIDGE_MAX_LINES;
    b.selected = view.selected;
    b.wants_text = view.wants_text != 0;
    b.text_secret = view.text_secret != 0;
    b.keyboard_row = g_kb_row;
    b.keyboard_col = g_kb_col;
    b.keyboard_shift = g_kb_shift;
    copy_string(b.title, sizeof(b.title), view.title);
    for (int i = 0; i < b.count; ++i)
        copy_string(b.lines[i], sizeof(b.lines[i]), view.lines[i]);
    copy_string(b.status, sizeof(b.status), view.status);
    copy_string(b.detail, sizeof(b.detail), view.detail);
    copy_string(b.text_prompt, sizeof(b.text_prompt), view.text_prompt);
    copy_string(b.text_value, sizeof(b.text_value), g_text);

    /* Publish the view first and its revision last. The script-thread reader
       uses the revision as an acquire barrier and redraws only on change. */
    size_t off = offsetof(ngm_menu_bridge, view_visible);
    if (!g_have_published ||
        memcmp((const uint8_t *)&g_last_published + off,
               (const uint8_t *)&b + off, sizeof(b) - off) != 0) {
        if (remote_write(pid, g_bridge_addr + off, (const uint8_t *)&b + off, sizeof(b) - off) != 0)
            return -1;
        uint32_t revision = 0;
        if (remote_read(pid, g_bridge_addr + offsetof(ngm_menu_bridge, view_revision), &revision, sizeof(revision)) != 0)
            return -1;
        ++revision;
        __atomic_thread_fence(__ATOMIC_RELEASE);
        if (remote_write(pid, g_bridge_addr + offsetof(ngm_menu_bridge, view_revision), &revision, sizeof(revision)) != 0)
            return -1;
        g_last_published = b;
        g_have_published = 1;
    }
    uint32_t open = b.view_visible;
    return remote_write(pid, g_bridge_addr + offsetof(ngm_menu_bridge, menu_open), &open, sizeof(open));
}

void ps5_menu_poll(int pid, const gta6_offsets *off, ngm_menu *menu, uint64_t now_ms) {
#ifdef NGM_PS5
    if (!menu || pid <= 0 || !off) return;
    if (g_menu_pid != pid || !g_bridge_addr) {
        if (g_install_failed_pid == pid || now_ms < g_retry_after_ms) return;
        int rc = ps5_menu_install(pid, off);
        if (rc == NGM_OK) {
            printf("[NextGenM] in-game menu ready; open with L3 + Square\n");
            g_retry_after_ms = 0;
        } else {
            g_retry_after_ms = now_ms + (rc == NGM_ERR_STATE ? 1000 : 5000);
        }
        return;
    }

    if (!g_last_heartbeat_ms || now_ms - g_last_heartbeat_ms >= 100) {
        ++g_heartbeat_seq;
        if (remote_write(pid, g_bridge_addr + offsetof(ngm_menu_bridge, heartbeat_seq),
                         &g_heartbeat_seq, sizeof(g_heartbeat_seq)) != 0)
            return;
        g_last_heartbeat_ms = now_ms;
    }

    uint32_t pad_seq = 0, buttons = 0, toggle_seq = 0;
    if (remote_read(pid, g_bridge_addr + offsetof(ngm_menu_bridge, pad_seq), &pad_seq, sizeof(pad_seq)) != 0 ||
        remote_read(pid, g_bridge_addr + offsetof(ngm_menu_bridge, pad_buttons), &buttons, sizeof(buttons)) != 0 ||
        remote_read(pid, g_bridge_addr + offsetof(ngm_menu_bridge, toggle_seq), &toggle_seq, sizeof(toggle_seq)) != 0)
        return;

    if (toggle_seq != (uint32_t)g_last_toggle_seq) {
        g_last_toggle_seq = toggle_seq;
        if (ngm_menu_screen_get(menu) == NGM_SCREEN_CLOSED)
            ngm_menu_open(menu, now_ms);
        else
            ngm_menu_close(menu);
        g_prev_buttons = buttons;
    }
    if (pad_seq != (uint32_t)g_last_pad_seq) {
        g_last_pad_seq = pad_seq;
        uint32_t pressed = buttons & ~g_prev_buttons;
        if (ngm_menu_screen_get(menu) != NGM_SCREEN_CLOSED)
            menu_input(menu, buttons, pressed, now_ms);
        g_prev_buttons = buttons;
    }
    (void)publish_view(pid, menu);
#else
    (void)pid; (void)off; (void)menu; (void)now_ms;
#endif
}
#endif
