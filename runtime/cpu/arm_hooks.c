/* Funktions-Hooks (Modding Stufe C), siehe arm_hooks.h.
 * Hier steht KEIN spielspezifischer Code (AGENTS.md): welche Funktion einen
 * Hook bekommt, entscheidet allein ein Mod ueber arm_hook_set_flags. */
#include "arm_hooks.h"
#include "arm_cpu.h"

#include <string.h>

static ArmHookOps g_ops;

/* Index der Funktion, deren Rumpf arm_hook_enter gerade selbst aufruft: der
 * naechste Eintritt genau dieser Funktion auf diesem Thread laeuft ohne
 * Hooks durch. Thread-lokal, weil jeder Gast-Thread ein eigener Host-Thread
 * ist (rekursive Aufrufe derselben Funktion im Rumpf werden wieder gehookt,
 * die Markierung ist beim ersten Eintritt schon verbraucht). */
static _Thread_local uint32_t t_bypass = UINT32_MAX;

void arm_hooks_set_ops(const ArmHookOps *ops) {
    if (ops != NULL) g_ops = *ops;
    else memset(&g_ops, 0, sizeof(g_ops));
}

int arm_hook_enter(ArmCpu *c, uint32_t idx) {
    uint32_t addr = 0, f, entry[16];
    if (t_bypass == idx) {
        t_bypass = UINT32_MAX;
        return 0;
    }
    f = arm_hook_flags[idx];
    if (g_ops.wants != NULL) f &= g_ops.wants(c, idx);   /* Bedingungen beim Eintritt */
    if (f == 0) return 0;
    arm_hook_info(idx, &addr);
    if ((f & ARM_HOOK_BEFORE) && g_ops.before != NULL) g_ops.before(c, idx, addr);
    f &= arm_hook_flags[idx];  /* neu lesen: ein Hook-Fehler kann Hooks entfernen */
    if (!(f & (ARM_HOOK_AFTER | ARM_HOOK_REPLACE))) return 0;
    memcpy(entry, c->r, sizeof(entry));
    if ((f & ARM_HOOK_REPLACE) && g_ops.replace != NULL && g_ops.replace(c, idx, addr)) {
        /* wie `bx lr` am Ende des Rumpfs */
        uint32_t lr = c->r[ARM_LR];
        c->t = lr & 1u;
        c->r[ARM_PC] = lr & ~1u;
    } else {
        t_bypass = idx;
        arm_hook_call(c, idx);
        t_bypass = UINT32_MAX;
    }
    if (!c->aborted && (f & ARM_HOOK_AFTER) && (arm_hook_flags[idx] & ARM_HOOK_AFTER) && g_ops.after != NULL)
        g_ops.after(c, idx, addr, entry);
    return 1;
}

int arm_hook_lookup(uint32_t addr, uint32_t *idx, uint32_t *prev) {
    uint32_t lo = 0, hi = arm_hook_count, a = addr & ~1u, ea = 0;
    *prev = 0;
    /* Eintraege sind nach Adresse sortiert (Bit 0 = Thumb). */
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        arm_hook_info(mid, &ea);
        if ((ea & ~1u) <= a) lo = mid + 1;
        else hi = mid;
    }
    if (lo == 0) return 0;
    {
        int ok = arm_hook_info(lo - 1, &ea);
        if ((ea & ~1u) != a) {
            *prev = ea & ~1u;
            return 0;
        }
        *idx = lo - 1;
        return ok ? 1 : -1;
    }
}

void arm_hook_set_flags(uint32_t idx, uint32_t flags) {
    uint32_t a;
    if (idx >= arm_hook_count || !arm_hook_info(idx, &a)) return;
    arm_hook_flags[idx] = (uint8_t)(flags & (ARM_HOOK_BEFORE | ARM_HOOK_AFTER | ARM_HOOK_REPLACE));
}
