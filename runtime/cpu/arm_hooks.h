/* Funktions-Hooks (Modding Stufe C, docs/MODDING.md).
 *
 * Generisch: keine Spieladressen. Der Recompiler (tools/recomp/cli.py)
 * erzeugt je Gastfunktion fn_XXXXXXXX am Anfang genau eine Pruefung
 *
 *     if (arm_hook_flags[idx] && arm_hook_enter(c, idx)) return;
 *
 * idx ist der Index der Funktion in der Eintragstabelle des generierten
 * Codes (aufsteigend nach Adresse). Ohne registrierte Hooks sind alle
 * Flags 0: ein Byte-Load und ein nicht genommener Sprung je Aufruf, kein
 * Gast-Block, keine virtuelle Zeit.
 *
 * arm_hook_enter (arm_hooks.c):
 *   1. before-Hooks (Register lesen/schreiben, z. B. Argumente aendern),
 *   2. nur before: 0 zurueck, der Funktionsrumpf laeuft normal weiter;
 *      sonst Register sichern (entry) und entweder den replace-Hook statt
 *      des Rumpfs ausfuehren oder den Rumpf selbst aufrufen
 *      (arm_hook_call; der erneute Eintritt in arm_hook_enter erkennt das an
 *      einer thread-lokalen Markierung und laesst den Rumpf durch),
 *   3. after-Hooks (r0/r1 = Ergebnis, entry = Register beim Eintritt),
 *      1 zurueck: die aeussere fn_XXXXXXXX kehrt sofort zurueck.
 * Damit braucht der generierte Code keine Pruefung vor jedem return.
 *
 * Ein replace-Hook endet wie `bx lr` (c->t/c->r[15] aus LR); SP bleibt, wie
 * er beim Eintritt war (der Aufrufer stellt ihn nach dem Aufruf ohnehin per
 * arm_restore_sp wieder her).
 *
 * Hooks laufen auf dem Host-Thread des aufrufenden Gast-Threads, also auf
 * dem Stabhalter; nie parallel. */
#ifndef ARM_HOOKS_H
#define ARM_HOOKS_H

#include <stdint.h>

struct ArmCpu;

enum { ARM_HOOK_BEFORE = 1u, ARM_HOOK_AFTER = 2u, ARM_HOOK_REPLACE = 4u };

typedef struct {
    void (*before)(struct ArmCpu *c, uint32_t idx, uint32_t addr);
    /* 1 = ersetzt (Rumpf entfaellt), 0 = Rumpf ausfuehren (z. B. Fehler) */
    int (*replace)(struct ArmCpu *c, uint32_t idx, uint32_t addr);
    void (*after)(struct ArmCpu *c, uint32_t idx, uint32_t addr, const uint32_t entry[16]);
    /* Optional: welche Hook-Arten wollen diesen Eintritt (Bedingungen auf
     * den Registern)? 0 = Rumpf laeuft inline wie ohne Hook. NULL = alle. */
    uint32_t (*wants)(struct ArmCpu *c, uint32_t idx);
} ArmHookOps;

/* Vom generierten Code bereitgestellt. */
extern uint8_t arm_hook_flags[];
extern const uint32_t arm_hook_count;
/* Adresse (Bit 0 = Thumb) des Eintrags idx; 1 = uebersetzte Funktion mit
 * Hook-Pruefung, 0 = nur Stub (fehlend/leer) bzw. idx ungueltig. */
int arm_hook_info(uint32_t idx, uint32_t *addr);
/* Rumpf des Eintrags idx aufrufen (wie ein direkter Aufruf). */
void arm_hook_call(struct ArmCpu *c, uint32_t idx);

/* Vom generierten Code aufgerufen (nur wenn arm_hook_flags[idx] != 0). */
int arm_hook_enter(struct ArmCpu *c, uint32_t idx);

void arm_hooks_set_ops(const ArmHookOps *ops);
/* Funktionsanfang suchen (mit oder ohne Thumb-Bit).
 *   1: *idx gesetzt, Funktion hookbar
 *   0: kein Funktionsanfang; *prev = naechster Funktionsanfang davor (0 = keiner)
 *  -1: Funktionsanfang, aber nicht uebersetzt (Stub, z. B. fehlende Funktion) */
int arm_hook_lookup(uint32_t addr, uint32_t *idx, uint32_t *prev);
void arm_hook_set_flags(uint32_t idx, uint32_t flags);

#endif
