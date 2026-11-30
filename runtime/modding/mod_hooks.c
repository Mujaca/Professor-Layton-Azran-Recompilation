/* Verbindung Funktions-Hooks (runtime/cpu/arm_hooks.c) <-> Lua-Mods
 * (lua_host.c), Modding Stufe C, docs/MODDING.md. Generisch: keine
 * Spieladressen. Aufgerufen von hle_init vor mlua_init (hook.* im
 * Hauptchunk braucht die Tabelle) und von den Selbsttests. */
#include "mod_hooks.h"

#include "arm_cpu.h"
#include "arm_hooks.h"
#include "lua_host.h"

static void mh_before(ArmCpu *c, uint32_t idx, uint32_t addr) {
    mlua_hook_before(idx, addr, c->r);
}

static int mh_replace(ArmCpu *c, uint32_t idx, uint32_t addr) {
    return mlua_hook_replace(idx, addr, c->r);
}

static void mh_after(ArmCpu *c, uint32_t idx, uint32_t addr, const uint32_t entry[16]) {
    mlua_hook_after(idx, addr, c->r, entry);
}

static uint32_t mh_wants(ArmCpu *c, uint32_t idx) {
    return mlua_hook_wants(idx, c->r);
}

static int mh_find(uint32_t addr, uint32_t *idx, uint32_t *prev) {
    return arm_hook_lookup(addr, idx, prev);
}

static void mh_set_flags(uint32_t idx, uint32_t flags) {
    arm_hook_set_flags(idx, flags);
}

void mod_hooks_install(void) {
    static const ArmHookOps aops = {mh_before, mh_replace, mh_after, mh_wants};
    static const MluaHookOps lops = {mh_find, mh_set_flags};
    _Static_assert(ARM_HOOK_BEFORE == MLUA_HOOK_BEFORE && ARM_HOOK_AFTER == MLUA_HOOK_AFTER &&
                   ARM_HOOK_REPLACE == MLUA_HOOK_REPLACE, "gleiche Bitwerte auf beiden Seiten");
    arm_hooks_set_ops(&aops);
    mlua_set_hook_ops(&lops);
}
