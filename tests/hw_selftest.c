/* Hardware-Renderer-Selbsttest (M9-Grundgeruest).
 *
 * Rendert dieselben synthetischen PICA-Kommandolisten einmal mit dem
 * Software-Rasterizer (runtime/gpu/gpu.c) und einmal mit dem D3D11-Pfad
 * (runtime/gpu/hw_d3d11.c, WARP oder Hardware) und vergleicht die
 * geschriebenen Gast-Framebuffer pixelweise.
 *
 * Toleranz: pro Farbkanal maximal 1 LSB (Rundung Float->UNORM8 gegen die
 * Byte-Rundung des Software-Pfads). Pixel mit groesserer Abweichung gelten
 * als Kanten-/Deckungspixel (Top-Left-Regel und Subpixel-Genauigkeit von
 * D3D gegen den 12.4-Fixed-Point-Rasterizer) und werden gezaehlt; je Szene
 * ist nur ein kleines Budget erlaubt.
 *
 * Aufruf ueber tests/hw_test.py (baut und startet diese Datei).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <windows.h>

#include "arm_cpu.h"
#include "gpu.h"
#include "hw_d3d11.h"

uint32_t arm_last_block = 0;
void arm_trace_svc(uint32_t imm) { (void)imm; }

#define LIST   0x00001000u
#define VTX    0x00020000u
#define FB     0x00030000u
#define DEPTH  0x00038000u
#define RTTDST 0x00040000u
#define TEX0   0x00050000u
#define TEX1   0x00051000u

static int fails = 0;
static void check(int cond, const char *whatprints) {
    printf("%s %s\n", cond ? "OK  " : "FEHL", whatprints);
    if (!cond) fails++;
}

static void wr32(ArmCpu *c, uint32_t a, uint32_t v) {
    memcpy(c->mem + (a & 0x1FFFFFFFu), &v, 4);
}

static uint32_t *emit_h(uint32_t *p, uint32_t val, uint32_t id, uint32_t mask) {
    p[0] = val;
    p[1] = (id & 0xFFFFu) | ((mask & 0xFu) << 16);
    return p + 2;
}
static uint32_t *emit(uint32_t *p, uint32_t id, uint32_t val) {
    return emit_h(p, val, id, 0xFu);
}

static uint32_t f24raw(float f) {
    uint32_t u, sign, exp, mant;
    memcpy(&u, &f, 4);
    sign = (u >> 31) & 1u;
    exp = (u >> 23) & 0xFFu;
    mant = u & 0x7FFFFFu;
    if ((u & 0x7FFFFFFFu) == 0u) return 0u;
    if (exp == 0u || exp >= 255u) return 0u;
    exp = exp - 127u + 63u;
    if (exp >= 128u) return 0u;
    return (sign << 23) | ((exp & 0x7Fu) << 16) | (mant >> 7);
}

static uint32_t ins_common(uint32_t op, uint32_t desc, uint32_t src1,
                           uint32_t src2, uint32_t dest, uint32_t ari) {
    return (op << 26) | (desc & 0x7Fu) | ((src2 & 0x1Fu) << 7) |
           ((src1 & 0x7Fu) << 12) | ((ari & 3u) << 19) | ((dest & 0x1Fu) << 21);
}
static uint32_t swz_xyzw(void) {
    return 0xFu | (1u << 9) | (2u << 7) | (3u << 5) |
           (1u << 18) | (2u << 16) | (3u << 14);
}
static uint32_t *emit_program(uint32_t *p, const uint32_t *words, int n) {
    int i;
    p = emit(p, 0x2CB, 0);
    for (i = 0; i < n; i++) p = emit(p, 0x2CC, words[i]);
    return p;
}

/* Vertex-Shader: o0 = v0 (Position), o1 = v1 (Farbe). */
static uint32_t *emit_vs_real(uint32_t *q) {
    uint32_t w[3];
    q = emit(q, 0x2B9, 1u);
    q = emit(q, 0x2BB, 0x10u);             /* attr0->v0, attr1->v1 */
    q = emit(q, 0x4F, 2u);
    q = emit(q, 0x50, 0x03020100u);        /* o0 -> POSITION */
    q = emit(q, 0x51, 0x0B0A0908u);        /* o1 -> COLOR r,g,b,a */
    q = emit(q, 0x2BD, 3u);
    w[0] = ins_common(0x13u, 0u, 0x00u, 0u, 0u, 0u);  /* mov o0,v0 */
    w[1] = ins_common(0x13u, 0u, 0x01u, 0u, 1u, 0u);  /* mov o1,v1 */
    w[2] = 0x22u << 26;                                 /* end */
    q = emit_program(q, w, 3);
    q = emit(q, 0x2D5, 0);
    return emit(q, 0x2D6, swz_xyzw());
}

static uint32_t *emit_viewport(uint32_t *q, int w, int h) {
    q = emit(q, 0x41, f24raw((float)w * 0.5f));
    q = emit(q, 0x43, f24raw((float)h * 0.5f));
    return emit(q, 0x68, 0u);
}

static uint32_t *emit_tev0(uint32_t *q, uint32_t src, uint32_t cst) {
    int s;
    q = emit(q, 0xC0, (src & 0xFu) | ((src & 0xFu) << 16));
    q = emit(q, 0xC1, 0u);
    q = emit(q, 0xC2, 0u);
    q = emit(q, 0xC3, cst);
    q = emit(q, 0xC4, 0u);
    for (s = 1; s < 6; s++) {
        uint32_t base = (s < 4) ? (0xC0u + (uint32_t)s * 8u)
                                : (0xF0u + (uint32_t)(s - 4) * 8u);
        q = emit(q, base + 0u, 0x000F000Fu);
        q = emit(q, base + 1u, 0u);
        q = emit(q, base + 2u, 0u);
        q = emit(q, base + 3u, 0u);
        q = emit(q, base + 4u, 0u);
    }
    return q;
}

typedef struct {
    float pos[3];
    float col[4];
} Vtx;

static void put_vertices(ArmCpu *c, const Vtx *v, int n) {
    int i;
    for (i = 0; i < n; i++) {
        memcpy(c->mem + ((VTX + (uint32_t)i * 28u) & 0x1FFFFFFFu), v[i].pos, 12);
        memcpy(c->mem + ((VTX + (uint32_t)i * 28u + 12u) & 0x1FFFFFFFu), v[i].col, 16);
    }
}

static void put_vertices_at(ArmCpu *c, uint32_t base, const Vtx *v, int n) {
    int i;
    for (i = 0; i < n; i++) {
        memcpy(c->mem + ((base + (uint32_t)i * 28u) & 0x1FFFFFFFu), v[i].pos, 12);
        memcpy(c->mem + ((base + (uint32_t)i * 28u + 12u) & 0x1FFFFFFFu), v[i].col, 16);
    }
}

typedef struct {
    float pos[3];
    float col[4];
    float uv[2];
} Vtx3;

static void put_vertices3(ArmCpu *c, const Vtx3 *v, int n) {
    int i;
    for (i = 0; i < n; i++) {
        uint32_t a = VTX + (uint32_t)i * 36u;
        memcpy(c->mem + (a & 0x1FFFFFFFu), v[i].pos, 12);
        memcpy(c->mem + ((a + 12u) & 0x1FFFFFFFu), v[i].col, 16);
        memcpy(c->mem + ((a + 28u) & 0x1FFFFFFFu), v[i].uv, 8);
    }
}

static void put_vertices3_at(ArmCpu *c, uint32_t base, const Vtx3 *v, int n) {
    int i;
    for (i = 0; i < n; i++) {
        uint32_t a = base + (uint32_t)i * 36u;
        memcpy(c->mem + (a & 0x1FFFFFFFu), v[i].pos, 12);
        memcpy(c->mem + ((a + 12u) & 0x1FFFFFFFu), v[i].col, 16);
        memcpy(c->mem + ((a + 28u) & 0x1FFFFFFFu), v[i].uv, 8);
    }
}

/* Vertex-Shader mit Position/Farbe/UV; two_uv = zusaetzlich TEXCOORD1. */
static uint32_t *emit_vs_tex(uint32_t *q, int two_uv) {
    uint32_t w[5];
    /* Drei Eingaben (v0..v2 <- attr0..2). Unbenutzte Ausgabekomponenten
       muessen die Semantik 0x1F tragen; 0x00 waere POSITION_X und
       ueberschriebe die Position (p_out_vertex). */
    q = emit(q, 0x2B9, 2u);
    q = emit(q, 0x2BB, 0x210u);
    q = emit(q, 0x4F, two_uv ? 4u : 3u);
    q = emit(q, 0x50, 0x03020100u);
    q = emit(q, 0x51, 0x0B0A0908u);
    q = emit(q, 0x52, 0x1F1F0D0Cu);
    q = emit(q, 0x2BD, two_uv ? 0xFu : 0x7u);
    w[0] = ins_common(0x13u, 0u, 0x00u, 0u, 0u, 0u);  /* mov o0,v0 */
    w[1] = ins_common(0x13u, 0u, 0x01u, 0u, 1u, 0u);  /* mov o1,v1 */
    w[2] = ins_common(0x13u, 0u, 0x02u, 0u, 2u, 0u);  /* mov o2,v2 */
    if (two_uv) {
        q = emit(q, 0x53, 0x1F1F0F0Eu);                    /* TEXCOORD1 */
        w[3] = ins_common(0x13u, 0u, 0x02u, 0u, 3u, 0u);
        w[4] = 0x22u << 26;
        q = emit_program(q, w, 5);
    } else {
        w[3] = 0x22u << 26;
        q = emit_program(q, w, 4);
    }
    q = emit(q, 0x2D5, 0);
    return emit(q, 0x2D6, swz_xyzw());
}

static uint32_t *emit_attrs(uint32_t *q, int nv) {
    q = emit(q, 0x200, VTX >> 3);
    q = emit(q, 0x201, 0xFB);              /* attr0 float3, attr1 float4 */
    q = emit(q, 0x202, 1u << 28);          /* 2 Attribute */
    q = emit(q, 0x203, 0u);
    q = emit(q, 0x204, 0x210u);
    q = emit(q, 0x205, (3u << 28) | (28u << 16));
    q = emit(q, 0x206, 12u);
    q = emit(q, 0x207, 1u);
    q = emit(q, 0x208, (1u << 28) | (28u << 16));
    return emit(q, 0x228, (uint32_t)nv);
}

/* Drei Attribute: float3 Position, float4 Farbe, float2 UV (Stride 36). */
static uint32_t *emit_attrs3_at(uint32_t *q, uint32_t base, int nv) {
    q = emit(q, 0x200, base >> 3);
    q = emit(q, 0x201, 0xB | (0xFu << 4) | (0x7u << 8));
    q = emit(q, 0x202, 2u << 28);          /* 3 Attribute */
    q = emit(q, 0x203, 0u);
    q = emit(q, 0x204, 0x210u);            /* attr0, attr1, attr2 */
    q = emit(q, 0x205, (3u << 28) | (36u << 16));
    return emit(q, 0x228, (uint32_t)nv);
}

static uint32_t *emit_attrs3(uint32_t *q, int nv) {
    return emit_attrs3_at(q, VTX, nv);
}

/* Textur-Einheit 0..2 konfigurieren (8x8-Kacheln, Format wie 0x8E). */
static uint32_t *emit_tex(uint32_t *q, int unit, uint32_t addr, int w, int h,
                          uint32_t fmt, uint32_t wrap_s, uint32_t wrap_t,
                          uint32_t border, uint32_t mag_linear) {
    uint32_t base = (unit == 0) ? 0x81u : ((unit == 1) ? 0x91u : 0x99u);
    uint32_t fmtreg = (unit == 0) ? 0x8Eu : ((unit == 1) ? 0x96u : 0x9Eu);
    q = emit(q, base + 0u, border);
    q = emit(q, base + 1u, ((uint32_t)w << 16) | (uint32_t)h);
    q = emit(q, base + 2u, (wrap_t << 8) | (wrap_s << 12) | (mag_linear << 1));
    q = emit(q, base + 3u, 0u);
    q = emit(q, base + 4u, addr >> 3);
    return emit(q, fmtreg, fmt);
}

/* TEV-Stufe setzen; base 0xC0/0xC8/0xD0/0xD8/0xF0/0xF8. */
static uint32_t *emit_tev_stage(uint32_t *q, int s, uint32_t src, uint32_t mod,
                                uint32_t op, uint32_t cst, uint32_t scl) {
    uint32_t base = (s < 4) ? (0xC0u + (uint32_t)s * 8u)
                            : (0xF0u + (uint32_t)(s - 4) * 8u);
    q = emit(q, base + 0u, src);
    q = emit(q, base + 1u, mod);
    q = emit(q, base + 2u, op);
    q = emit(q, base + 3u, cst);
    return emit(q, base + 4u, scl);
}

/* Alle sechs Stufen auf Durchreichen von Previous setzen. */
static uint32_t *emit_tev_passthrough(uint32_t *q, int from) {
    int s;
    for (s = from; s < 6; s++) {
        q = emit_tev_stage(q, s, 0x000F000Fu, 0u, 0u, 0u, 0u);
    }
    return q;
}

/* RGBA8-Textur 8x8 (eine Kachel) im PICA-Morton-Layout fuellen.
 * r/g/b/a werden aus (x,y,seed) berechnet; Speicherreihenfolge a,b,g,r. */
static void fill_tex_rgba8(ArmCpu *c, uint32_t base, int seed) {
    static const int mx[8] = {0, 1, 4, 5, 16, 17, 20, 21};
    static const int my[8] = {0, 2, 8, 10, 32, 34, 40, 42};
    int x, y;
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 8; x++) {
            unsigned char *p = c->mem + ((base + (uint32_t)(mx[x] + my[y]) * 4u)
                                         & 0x1FFFFFFFu);
            int rr = (x * 32 + seed * 8) & 0xFF;
            int gg = (y * 32 + seed * 16) & 0xFF;
            int bb = (x * 16 + y * 16 + seed * 32) & 0xFF;
            int aa = (seed == 3) ? ((x < 4) ? 40 : 240) : 255;
            p[0] = (unsigned char)aa;
            p[1] = (unsigned char)bb;
            p[2] = (unsigned char)gg;
            p[3] = (unsigned char)rr;
        }
    }
}

static uint32_t *emit_target(uint32_t *q, uint32_t addr, int w, int h,
                             uint32_t fmt, uint32_t depth_fmt, int depth,
                             uint32_t depth_func) {
    uint32_t dm = 0x00000F00u;             /* volle Kanalmaske */
    q = emit(q, 0x117, (fmt & 7u) << 16);
    q = emit(q, 0x11D, addr >> 3);
    q = emit(q, 0x11E, (uint32_t)w | ((uint32_t)(h - 1) << 12));
    q = emit(q, 0x6D, 1u);                 /* kein W-Buffer */
    q = emit(q, 0x4D, f24raw(-1.0f));      /* depth = -z/w */
    q = emit(q, 0x4E, 0u);
    if (depth) {
        dm |= 1u | (depth_func << 4) | (1u << 12);
        q = emit(q, 0x115, 1u);            /* allow_depth_stencil_write */
        q = emit(q, 0x11C, DEPTH >> 3);
        q = emit(q, 0x116, depth_fmt & 3u);
    }
    q = emit(q, 0x107, dm);
    q = emit(q, 0x102, 3u);                /* LogicOp Copy */
    q = emit(q, 0x113, 1u);
    q = emit(q, 0x100, 0u);                /* kein Blending */
    return emit(q, 0x1C6, 1u);             /* Fragment-Lighting aus */
}

static uint32_t scene_a(ArmCpu *c) {
    static const Vtx v[3] = {
        {{-0.8f, -0.8f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.8f, -0.8f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.0f,  0.8f, 0.0f}, {1, 1, 1, 1}},
    };
    uint32_t *q;
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tev0(q, 0xEu, 0xFF0000FFu);   /* konstantes Rot */
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

static uint32_t scene_b(ArmCpu *c) {
    static const Vtx v[3] = {
        {{-0.85f, -0.85f, 0.0f}, {1, 0, 0, 1}},
        {{ 0.85f, -0.85f, 0.0f}, {0, 1, 0, 1}},
        {{ 0.0f,   0.85f, 0.0f}, {0, 0, 1, 1}},
    };
    uint32_t *q;
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tev0(q, 0u, 0u);              /* PrimaryColor */
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

static uint32_t scene_c(ArmCpu *c) {
    static const Vtx v[6] = {
        /* fern: blau, z = -0.8 */
        {{-0.8f, -0.8f, -0.8f}, {0, 0, 1, 1}},
        {{ 0.8f, -0.8f, -0.8f}, {0, 0, 1, 1}},
        {{ 0.0f,  0.8f, -0.8f}, {0, 0, 1, 1}},
        /* nah: rot, z = -0.2 */
        {{-0.8f, -0.8f, -0.2f}, {1, 0, 0, 1}},
        {{ 0.8f, -0.8f, -0.2f}, {1, 0, 0, 1}},
        {{ 0.0f,  0.8f, -0.2f}, {1, 0, 0, 1}},
    };
    uint32_t *q;
    put_vertices(c, v, 6);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 6);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tev0(q, 0u, 0u);
    /* PICA-Vergleich 4 = LessThan, Schreiben an. */
    q = emit_target(q, FB, 16, 16, 0u, 0u, 1, 4u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

static uint32_t scene_d(ArmCpu *c) {
    static const Vtx v[3] = {
        {{-0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.0f,  0.9f, 0.0f}, {1, 1, 1, 1}},
    };
    uint32_t *q;
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tev0(q, 0xEu, 0xFF20E020u);   /* konstantes Gruen (b=0x20,g=0xE0,r=0x20) */
    q = emit_target(q, FB, 16, 16, 3u, 0u, 0, 0u);  /* RGB565 */
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

static uint32_t scene_e(ArmCpu *c) {
    static const Vtx v[3] = {
        {{-1.0f, -1.0f, 0.0f}, {1, 0, 1, 1}},
        {{ 1.0f, -1.0f, 0.0f}, {1, 0, 1, 1}},
        {{ 0.0f,  1.0f, 0.0f}, {1, 0, 1, 1}},
    };
    uint32_t *q;
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tev0(q, 0xEu, 0xFFFF00FFu);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x65, 3u);                 /* Include */
    q = emit(q, 0x66, (0u << 16) | 8u);    /* x1=8, y1=0 */
    q = emit(q, 0x67, (15u << 16) | 15u);  /* x2=16, y2=16 */
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene F: RGBA8-Textur, Repeat, Nearest; TEV Stufe 0 Replace(Tex0),
 * Stufe 1 Modulate(Previous, PrimaryColor). scene_tex_cmd emittiert nur die
 * Kommandoliste, damit ein Test die Gasttextur zwischen zwei Listen aendern
 * kann. */
static uint32_t scene_tex_cmd(ArmCpu *c) {
    static const Vtx3 v[3] = {
        {{-0.9f, -0.9f, 0.0f}, {0.5f, 0.5f, 0.5f, 1.0f}, {0.0f, 0.0f}},
        {{ 0.9f, -0.9f, 0.0f}, {0.5f, 0.5f, 0.5f, 1.0f}, {1.0f, 0.0f}},
        {{ 0.0f,  0.9f, 0.0f}, {0.5f, 0.5f, 0.5f, 1.0f}, {0.5f, 1.0f}},
    };
    uint32_t *q;
    put_vertices3(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs3(q, 3);
    q = emit_vs_tex(q, 0);
    q = emit_viewport(q, 16, 16);
    q = emit(q, 0x80, 1u);                 /* nur Einheit 0 */
    q = emit_tex(q, 0, TEX0, 8, 8, 0u, 2u, 2u, 0u, 0u);
    q = emit_tev_stage(q, 0, 0x00000003u, 0u, 0u, 0u, 0u);
    q = emit_tev_stage(q, 1, 0x0F0F0F0Fu, 0u, 0x00010001u, 0u, 0u);
    q = emit_tev_passthrough(q, 2);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x22E, 0);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Wie scene_tex_cmd, aber eine 8x32-Textur (vier Kachelzeilen) auf einem
   bildfuellenden Rechteck, Ziel 8x32: ein Texel je Pixel, Abtastung in
   der Texelmitte (Teil-Upload-Test). */
static uint32_t scene_tex_tall(ArmCpu *c) {
    static const Vtx3 v[6] = {
        {{-1.0f, -1.0f, 0.0f}, {0.5f, 0.5f, 0.5f, 1.0f}, {0.0f, 0.0f}},
        {{ 1.0f, -1.0f, 0.0f}, {0.5f, 0.5f, 0.5f, 1.0f}, {1.0f, 0.0f}},
        {{ 1.0f,  1.0f, 0.0f}, {0.5f, 0.5f, 0.5f, 1.0f}, {1.0f, 1.0f}},
        {{-1.0f, -1.0f, 0.0f}, {0.5f, 0.5f, 0.5f, 1.0f}, {0.0f, 0.0f}},
        {{ 1.0f,  1.0f, 0.0f}, {0.5f, 0.5f, 0.5f, 1.0f}, {1.0f, 1.0f}},
        {{-1.0f,  1.0f, 0.0f}, {0.5f, 0.5f, 0.5f, 1.0f}, {0.0f, 1.0f}},
    };
    uint32_t *q;
    put_vertices3(c, v, 6);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs3(q, 6);
    q = emit_vs_tex(q, 0);
    q = emit_viewport(q, 8, 32);
    q = emit(q, 0x80, 1u);                 /* nur Einheit 0 */
    q = emit_tex(q, 0, TEX0, 8, 32, 0u, 2u, 2u, 0u, 0u);
    q = emit_tev_stage(q, 0, 0x00000003u, 0u, 0u, 0u, 0u);
    q = emit_tev_stage(q, 1, 0x0F0F0F0Fu, 0u, 0x00010001u, 0u, 0u);
    q = emit_tev_passthrough(q, 2);
    q = emit_target(q, FB, 8, 32, 0u, 0u, 0, 0u);
    q = emit(q, 0x22E, 0);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

static uint32_t scene_f(ArmCpu *c) {
    fill_tex_rgba8(c, TEX0, 1);
    return scene_tex_cmd(c);
}

/* Szene G: zwei Texturen mit Dot3_RGBA (Stufe 0), Alpha = Rot. */
static uint32_t scene_g(ArmCpu *c) {
    static const Vtx3 v[3] = {
        {{-0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}, {0.0f, 0.0f}},
        {{ 0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}, {1.0f, 0.0f}},
        {{ 0.0f,  0.9f, 0.0f}, {1, 1, 1, 1}, {0.5f, 1.0f}},
    };
    uint32_t *q;
    fill_tex_rgba8(c, TEX0, 1);
    fill_tex_rgba8(c, TEX1, 2);
    put_vertices3(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs3(q, 3);
    q = emit_vs_tex(q, 1);
    q = emit_viewport(q, 16, 16);
    q = emit(q, 0x80, 3u);                 /* Einheit 0 und 1 */
    q = emit_tex(q, 0, TEX0, 8, 8, 0u, 2u, 2u, 0u, 0u);
    q = emit_tex(q, 1, TEX1, 8, 8, 0u, 2u, 2u, 0u, 0u);
    q = emit_tev_stage(q, 0, 0x0F0FF43u, 0u, 0x00000007u, 0u, 0u);
    q = emit_tev_passthrough(q, 1);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x22E, 0);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene H: ClampToBorder + Alpha-Test (Greater 128). */
static uint32_t scene_h(ArmCpu *c) {
    static const Vtx3 v[3] = {
        {{-0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}, {-0.25f, -0.25f}},
        {{ 0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}, {1.25f, -0.25f}},
        {{ 0.0f,  0.9f, 0.0f}, {1, 1, 1, 1}, {0.5f, 1.25f}},
    };
    uint32_t *q;
    fill_tex_rgba8(c, TEX0, 3);
    put_vertices3(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs3(q, 3);
    q = emit_vs_tex(q, 0);
    q = emit_viewport(q, 16, 16);
    q = emit(q, 0x80, 1u);
    q = emit_tex(q, 0, TEX0, 8, 8, 0u, 1u, 1u, 0x8020E010u, 0u);
    q = emit_tev_stage(q, 0, 0x00000003u, 0u, 0u, 0u, 0u);
    q = emit_tev_passthrough(q, 1);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x104, 1u | (6u << 4) | (128u << 8));  /* Greater 128 */
    q = emit(q, 0x22E, 0);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene I: I8-Textur (8 Bit), eigener Dekodierpfad im Upload. */
static uint32_t scene_i(ArmCpu *c) {
    static const Vtx3 v[3] = {
        {{-0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}, {0.0f, 0.0f}},
        {{ 0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}, {1.0f, 0.0f}},
        {{ 0.0f,  0.9f, 0.0f}, {1, 1, 1, 1}, {0.0f, 1.0f}},
    };
    static const int mx[8] = {0, 1, 4, 5, 16, 17, 20, 21};
    static const int my[8] = {0, 2, 8, 10, 32, 34, 40, 42};
    uint32_t *q;
    int x, y;
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++)
            c->mem[(TEX0 + (uint32_t)(mx[x] + my[y])) & 0x1FFFFFFFu] =
                (unsigned char)((x * 20 + y * 7) & 0xFF);
    put_vertices3(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs3(q, 3);
    q = emit_vs_tex(q, 0);
    q = emit_viewport(q, 16, 16);
    q = emit(q, 0x80, 1u);
    q = emit_tex(q, 0, TEX0, 8, 8, 7u, 2u, 2u, 0u, 0u);
    q = emit_tev_stage(q, 0, 0x00000003u, 0u, 0u, 0u, 0u);
    q = emit_tev_passthrough(q, 1);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x22E, 0);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* --- Szenen J..O: Output-Merger, Stencil, Fog ------------------------- */

static uint32_t morton_off(int x, int y, uint32_t bpp) {
    static const uint32_t xlut[8] = {0x00, 0x01, 0x04, 0x05, 0x10, 0x11, 0x14, 0x15};
    static const uint32_t ylut[8] = {0x00, 0x02, 0x08, 0x0A, 0x20, 0x22, 0x28, 0x2A};
    uint32_t i = xlut[x & 7] + ylut[y & 7];
    return (i + (uint32_t)(x & ~7) * 8u) * bpp;
}

/* Gast-Farbziel (RGBA8, PICA-Kachelung) mit einem Muster vorbelegen. */
static void fill_fb_rgba8(ArmCpu *c, uint32_t base, int w, int h) {
    int x, y;
    for (y = 0; y < h; y++) {
        int yp = h - 1 - y;
        for (x = 0; x < w; x++) {
            uint32_t off = morton_off(x, yp, 4u) + (uint32_t)(yp & ~7) * (uint32_t)w * 4u;
            unsigned char *p = c->mem + ((base + off) & 0x1FFFFFFFu);
            p[0] = (unsigned char)(40 + x * 10);       /* a */
            p[1] = (unsigned char)(200 - y * 8);       /* b */
            p[2] = (unsigned char)(x * 12 + y * 4);    /* g */
            p[3] = (unsigned char)(255 - x * 9);       /* r */
        }
    }
}

static uint32_t *emit_blend(uint32_t *q, uint32_t enable, uint32_t eq_rgb,
                            uint32_t eq_a, uint32_t src_rgb, uint32_t dst_rgb,
                            uint32_t src_a, uint32_t dst_a, uint32_t cst) {
    q = emit(q, 0x100, enable ? (1u << 8) : 0u);
    q = emit(q, 0x101, (eq_rgb & 7u) | ((eq_a & 7u) << 8) |
                        ((src_rgb & 0xFu) << 16) | ((dst_rgb & 0xFu) << 20) |
                        ((src_a & 0xFu) << 24) | ((dst_a & 0xFu) << 28));
    return emit(q, 0x103, cst);
}

/* Ein Dreieck, konstante TEV-Farbe. z je Vertex fuer Fog/Depth. */
static uint32_t *emit_tri_color(uint32_t *q, uint32_t cst, float z) {
    Vtx v[3];
    v[0].pos[0] = -0.9f; v[0].pos[1] = -0.9f; v[0].pos[2] = z;
    v[1].pos[0] = 0.9f;  v[1].pos[1] = -0.9f; v[1].pos[2] = z;
    v[2].pos[0] = 0.0f;  v[2].pos[1] = 0.9f;  v[2].pos[2] = z;
    q = emit_tev0(q, 0xEu, cst);
    return q;
}

/* Szene J: Alpha-Blending SrcAlpha/OneMinusSrcAlpha (nativ). */
static uint32_t scene_j(ArmCpu *c) {
    static const Vtx v[3] = {
        {{-0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.0f,  0.9f, 0.0f}, {1, 1, 1, 1}},
    };
    uint32_t *q;
    fill_fb_rgba8(c, FB, 16, 16);
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tri_color(q, 0x60C08040u, 0.0f);   /* a=0x60 b=0xC0 g=0x80 r=0x40 */
    q = emit_blend(q, 1u, 0u, 0u, 6u, 7u, 6u, 7u, 0u);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene K: LogicOp Xor im Pixelshader. */
static uint32_t scene_k(ArmCpu *c) {
    static const Vtx v[3] = {
        {{-0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.0f,  0.9f, 0.0f}, {1, 1, 1, 1}},
    };
    uint32_t *q;
    fill_fb_rgba8(c, FB, 16, 16);
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tri_color(q, 0x80706050u, 0.0f);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x102, 11u);                    /* Xor */
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene L: Farb-Schreibmaske nur Rot+Alpha. */
static uint32_t scene_l(ArmCpu *c) {
    static const Vtx v[3] = {
        {{-0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.0f,  0.9f, 0.0f}, {1, 1, 1, 1}},
    };
    uint32_t *q;
    fill_fb_rgba8(c, FB, 16, 16);
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tri_color(q, 0xFF20E010u, 0.0f);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x107, (1u << 8) | (1u << 11));  /* nur R + A */
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene M: Stencil Equal 0x0F in D24S8, nur linke Haelfte passend. */
static uint32_t scene_m(ArmCpu *c) {
    static const Vtx v[3] = {
        {{-0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.0f,  0.9f, 0.0f}, {1, 1, 1, 1}},
    };
    uint32_t *q;
    int x, y;
    for (y = 0; y < 16; y++) {
        int yp = 15 - y;
        for (x = 0; x < 16; x++) {
            uint32_t off = morton_off(x, yp, 4u) + (uint32_t)(yp & ~7) * 16u * 4u;
            c->mem[((DEPTH + off + 3u) & 0x1FFFFFFFu)] =
                (unsigned char)(x < 8 ? 0x0F : 0x00);
        }
    }
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tri_color(q, 0xFF20E010u, 0.0f);
    q = emit_target(q, FB, 16, 16, 0u, 3u, 0, 0u);
    q = emit(q, 0x116, 3u);                     /* D24S8 */
    q = emit(q, 0x11C, DEPTH >> 3);
    q = emit(q, 0x115, 3u);                     /* Schreiben erlaubt */
    q = emit(q, 0x105, 1u | (2u << 4) | (0xFFu << 8) | (0x0Fu << 16) | (0xFFu << 24));
    q = emit(q, 0x106, 2u << 8);                /* Pass -> Replace */
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene N: Fog (Mode 5) mit 128 LUT-Eintraegen (value 0..0x7FF Rampe). */
static uint32_t scene_n(ArmCpu *c) {
    static const Vtx v[3] = {
        {{-0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.9f, -0.9f, -1.0f}, {1, 1, 1, 1}},
        {{ 0.0f,  0.9f, -0.5f}, {1, 1, 1, 1}},
    };
    uint32_t *q;
    int i;
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tri_color(q, 0xFF20E010u, 0.0f);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0xE0, 5u);                      /* Fog, kein Flip */
    q = emit(q, 0xE1, 0x00204080u);             /* b,g,r */
    for (i = 0; i < 128; i++)
        q = emit(q, 0xE8, ((((uint32_t)i * 8u) & 0x7FFu) << 13) | 8u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene O: Min-Blending (Shader-Pfad) und Konstantfarbe+Konstantalpha. */
static uint32_t scene_o(ArmCpu *c) {
    static const Vtx v[3] = {
        {{-0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.0f,  0.9f, 0.0f}, {1, 1, 1, 1}},
    };
    uint32_t *q;
    fill_fb_rgba8(c, FB, 16, 16);
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tri_color(q, 0x60C08040u, 0.0f);
    q = emit_blend(q, 1u, 3u, 3u, 10u, 12u, 10u, 12u, 0x20304050u);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene S: Batching mit Shader-Blending bei tiefer Ueberlappung. 42
   bildfuellende Dreiecke (jedes ueberdeckt alle Pixel und muss das Ergebnis
   aller vorherigen lesen), dazwischen kleine Dreiecke in den vier
   Quadranten (ohne gemeinsame Pixel untereinander). Blend wie die Figuren im Dialog: RGB Add SrcA/1-SrcA,
   Alpha Max SrcA/DstA; das Ergebnis haengt je Pixel von Anzahl und
   Reihenfolge der Dreiecke ab. Je Dreieck eine Farbe (keine Interpolation),
   Kanten nur an den kleinen Dreiecken. */
/* Szene Y: Schichten (Arbeitspaket 12). 48 kleine Rechtecke (je zwei
   Dreiecke) mit Alpha-Blending SrcA/1-SrcA auf RGB und Alpha, zufaellig
   verteilt und vielfach ueberlappend: der HW-Pfad zeichnet sie in Schichten
   (je Pixel in Originalreihenfolge). Kanten liegen auf Pixelgrenzen (keine
   Gleichstaende der Abtastung), daher Toleranz 0. */
#define SCENE_Y_QUADS 48
static uint32_t scene_y(ArmCpu *c) {
    static Vtx v[SCENE_Y_QUADS * 6];
    static const int corner[6] = {0, 1, 2, 0, 2, 3};
    uint32_t *q, r = 12345u;
    int t, k, n = 0;
    for (t = 0; t < SCENE_Y_QUADS; t++) {
        int x0, y0, w, h;
        float px[4], py[4], cr, cg, cb, ca;
        r = r * 1103515245u + 12345u; x0 = (int)((r >> 16) % 26u);
        r = r * 1103515245u + 12345u; y0 = (int)((r >> 16) % 26u);
        r = r * 1103515245u + 12345u; w = 2 + (int)((r >> 16) % 9u);
        r = r * 1103515245u + 12345u; h = 2 + (int)((r >> 16) % 9u);
        if (x0 + w > 32) w = 32 - x0;
        if (y0 + h > 32) h = 32 - y0;
        cr = (float)((t * 37) % 256) / 255.0f;
        cg = (float)((t * 91 + 40) % 256) / 255.0f;
        cb = (float)((t * 53 + 100) % 256) / 255.0f;
        ca = (float)((t * 29 + 60) % 200 + 30) / 255.0f;
        px[0] = (float)x0 / 16.0f - 1.0f;       py[0] = (float)y0 / 16.0f - 1.0f;
        px[1] = (float)(x0 + w) / 16.0f - 1.0f; py[1] = py[0];
        px[2] = px[1];                          py[2] = (float)(y0 + h) / 16.0f - 1.0f;
        px[3] = px[0];                          py[3] = py[2];
        for (k = 0; k < 6; k++, n++) {
            v[n].pos[0] = px[corner[k]]; v[n].pos[1] = py[corner[k]]; v[n].pos[2] = 0.0f;
            v[n].col[0] = cr; v[n].col[1] = cg; v[n].col[2] = cb; v[n].col[3] = ca;
        }
    }
    fill_fb_rgba8(c, FB, 32, 32);
    put_vertices(c, v, n);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, n);
    q = emit_vs_real(q);
    q = emit_viewport(q, 32, 32);
    q = emit_tev0(q, 0u, 0u);                /* PrimaryColor */
    q = emit_target(q, FB, 32, 32, 0u, 0u, 0, 0u);
    q = emit_blend(q, 1u, 0u, 0u, 6u, 7u, 6u, 7u, 0u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene Z: Ziel gleichfoermig gefuellt (wie nach MemoryFill), Laden per
   Clear (Arbeitspaket 12): Farbe 0x5A3C2D1E, D24S8 mit z=0x7FFFFF und
   Stencil 0x0F. Zwei Dreiecke (fern/nah wie Szene C) mit Tiefentest Less
   und Stencil Equal 0x0F: nur das nahe besteht den Tiefentest gegen den
   geladenen Wert, Alpha-Blending gegen die geladene Farbe. */
static uint32_t scene_z(ArmCpu *c) {
    static const Vtx v[6] = {
        {{-0.8f, -0.8f, -0.8f}, {0, 0, 1, 0.5f}},
        {{ 0.8f, -0.8f, -0.8f}, {0, 0, 1, 0.5f}},
        {{ 0.0f,  0.8f, -0.8f}, {0, 0, 1, 0.5f}},
        {{-0.8f, -0.8f, -0.2f}, {1, 0, 0, 0.5f}},
        {{ 0.8f, -0.8f, -0.2f}, {1, 0, 0, 0.5f}},
        {{ 0.0f,  0.8f, -0.2f}, {1, 0, 0, 0.5f}},
    };
    uint32_t *q;
    int i;
    for (i = 0; i < 16 * 16; i++) {
        unsigned char *p = c->mem + ((FB + (uint32_t)i * 4u) & 0x1FFFFFFFu);
        unsigned char *d = c->mem + ((DEPTH + (uint32_t)i * 4u) & 0x1FFFFFFFu);
        p[0] = 0x1E; p[1] = 0x2D; p[2] = 0x3C; p[3] = 0x5A;
        d[0] = 0xFF; d[1] = 0xFF; d[2] = 0x7F; d[3] = 0x0F;
    }
    put_vertices(c, v, 6);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 6);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tev0(q, 0u, 0u);
    q = emit_target(q, FB, 16, 16, 0u, 3u, 1, 4u);
    q = emit_blend(q, 1u, 0u, 0u, 6u, 7u, 6u, 7u, 0u);
    q = emit(q, 0x105, 1u | (2u << 4) | (0xFFu << 8) | (0x0Fu << 16) | (0xFFu << 24));
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

#define SCENE_S_TRIS 56
static uint32_t scene_s(ArmCpu *c) {
    static Vtx v[SCENE_S_TRIS * 3];
    static const float quad[4][2] = {{-0.8f, -0.8f}, {0.2f, -0.8f},
                                     {-0.8f, 0.2f}, {0.2f, 0.2f}};
    uint32_t *q;
    int t, k, n = 0, sm = 0;
    for (t = 0; t < SCENE_S_TRIS; t++) {
        float r = (float)((t * 37) % 256) / 255.0f;
        float g = (float)((t * 91 + 40) % 256) / 255.0f;
        float b = (float)((t * 53 + 100) % 256) / 255.0f;
        float a = (float)((t * 29 + 60) % 200 + 30) / 255.0f;
        float px[3], py[3];
        if (t % 4 == 3) {                    /* kleines Dreieck im Quadranten */
            const float *o = quad[sm++ & 3];
            px[0] = o[0]; py[0] = o[1];
            px[1] = o[0] + 0.55f; py[1] = o[1] + 0.05f;
            px[2] = o[0] + 0.2f; py[2] = o[1] + 0.5f;
        } else {                             /* bildfuellend */
            px[0] = -3.0f; py[0] = -3.0f;
            px[1] = 3.0f;  py[1] = -3.0f;
            px[2] = 0.0f;  py[2] = 3.0f;
        }
        for (k = 0; k < 3; k++, n++) {
            v[n].pos[0] = px[k]; v[n].pos[1] = py[k]; v[n].pos[2] = 0.0f;
            v[n].col[0] = r; v[n].col[1] = g; v[n].col[2] = b; v[n].col[3] = a;
        }
    }
    fill_fb_rgba8(c, FB, 32, 32);
    put_vertices(c, v, n);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, n);
    q = emit_vs_real(q);
    q = emit_viewport(q, 32, 32);
    q = emit_tev0(q, 0u, 0u);                /* PrimaryColor */
    q = emit_target(q, FB, 32, 32, 0u, 0u, 0, 0u);
    /* nach emit_target: das setzt 0x100 (Blending) zurueck */
    q = emit_blend(q, 1u, 0u, 4u, 6u, 7u, 6u, 8u, 0u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene P: zwei Draws in derselben Liste, Texturadresse wechselt. */
static uint32_t scene_p(ArmCpu *c) {
    static const Vtx3 v[6] = {
        {{-0.95f, -0.9f, 0.0f}, {1, 1, 1, 1}, {0.0f, 0.0f}},
        {{-0.05f, -0.9f, 0.0f}, {1, 1, 1, 1}, {1.0f, 0.0f}},
        {{-0.50f,  0.9f, 0.0f}, {1, 1, 1, 1}, {0.5f, 1.0f}},
        {{ 0.05f, -0.9f, 0.0f}, {1, 1, 1, 1}, {0.0f, 0.0f}},
        {{ 0.95f, -0.9f, 0.0f}, {1, 1, 1, 1}, {1.0f, 0.0f}},
        {{ 0.50f,  0.9f, 0.0f}, {1, 1, 1, 1}, {0.5f, 1.0f}},
    };
    uint32_t *q;
    fill_tex_rgba8(c, TEX0, 1);
    fill_tex_rgba8(c, TEX1, 2);
    put_vertices3(c, v, 6);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs3(q, 3);
    q = emit_vs_tex(q, 0);
    q = emit_viewport(q, 16, 16);
    q = emit(q, 0x80, 1u);
    q = emit_tex(q, 0, TEX0, 8, 8, 0u, 2u, 2u, 0u, 0u);
    q = emit_tev_stage(q, 0, 0x00030003u, 0u, 0u, 0u, 0u);
    q = emit_tev_passthrough(q, 1);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x22E, 0u);
    q = emit(q, 0x25E, 0u);
    q = emit_tex(q, 0, TEX1, 8, 8, 0u, 2u, 2u, 0u, 0u);
    q = emit(q, 0x200, (VTX + 3u * 36u) >> 3);
    q = emit(q, 0x228, 3u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene Q: D16-Tiefenziel im Gast vorbelegt (links nah, rechts fern). */
static uint32_t scene_q(ArmCpu *c) {
    static const Vtx v[3] = {
        {{-0.95f, -0.95f, -0.5f}, {1, 1, 1, 1}},
        {{ 0.95f, -0.95f, -0.5f}, {1, 1, 1, 1}},
        {{ 0.00f,  0.95f, -0.5f}, {1, 1, 1, 1}},
    };
    uint32_t *q;
    int x, y;
    for (y = 0; y < 16; y++) {
        int yp = 15 - y;
        for (x = 0; x < 16; x++) {
            uint32_t off = morton_off(x, yp, 2u) + (uint32_t)(yp & ~7) * 16u * 2u;
            uint16_t z = (x < 8) ? 0x0000u : 0xFFFFu;
            memcpy(c->mem + ((DEPTH + off) & 0x1FFFFFFFu), &z, 2);
        }
    }
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tri_color(q, 0xFF0000FFu, -0.5f);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 1, 4u);
    q = emit(q, 0x116, 0u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene R: D24-Ziel gebunden, aber ohne Tiefen-/Stencil-Schreiben. */
static uint32_t scene_r(ArmCpu *c) {
    static const Vtx v[3] = {
        {{-0.95f, -0.95f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.95f, -0.95f, 0.0f}, {1, 1, 1, 1}},
        {{ 0.00f,  0.95f, 0.0f}, {1, 1, 1, 1}},
    };
    uint32_t *q;
    int x, y;
    for (y = 0; y < 16; y++) {
        int yp = 15 - y;
        for (x = 0; x < 16; x++) {
            uint32_t off = morton_off(x, yp, 3u) + (uint32_t)(yp & ~7) * 16u * 3u;
            unsigned char *p = c->mem + ((DEPTH + off) & 0x1FFFFFFFu);
            p[0] = (unsigned char)(x * 13 + y);
            p[1] = (unsigned char)(x * 5 + y * 11);
            p[2] = (unsigned char)(x * 3 + y * 7);
        }
    }
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tri_color(q, 0xFF20E010u, 0.0f);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x11C, DEPTH >> 3);
    q = emit(q, 0x116, 2u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene T: eine Haelfte (links/rechts) mit konstanter Farbe. Wird fuer den
 * Test "CPU-Schreibzugriff zwischen zwei Listen" zweimal aufgerufen. */
static uint32_t scene_half(ArmCpu *c, int right) {
    Vtx v[3];
    uint32_t *q;
    if (right) {
        v[0].pos[0] = 0.1f;  v[0].pos[1] = -0.9f;
        v[1].pos[0] = 0.9f;  v[1].pos[1] = -0.9f;
        v[2].pos[0] = 0.5f;  v[2].pos[1] =  0.9f;
    } else {
        v[0].pos[0] = -0.9f; v[0].pos[1] = -0.9f;
        v[1].pos[0] =  0.0f; v[1].pos[1] = -0.9f;
        v[2].pos[0] = -0.45f; v[2].pos[1] = 0.9f;
    }
    v[0].pos[2] = v[1].pos[2] = v[2].pos[2] = 0.0f;
    v[0].col[0] = v[0].col[1] = v[0].col[2] = v[0].col[3] = 1.0f;
    v[1].col[0] = v[1].col[1] = v[1].col[2] = v[1].col[3] = 1.0f;
    v[2].col[0] = v[2].col[1] = v[2].col[2] = v[2].col[3] = 1.0f;
    put_vertices(c, v, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_tri_color(q, 0xFF20E010u, 0.0f);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene U: vier Draws in einer Liste, HW/SW/HW/SW. Der Software-Fallback
 * wird ueber den W-Buffer (0x6D Bit0 = 0) erzwungen (Fragment-Lighting
 * laeuft inzwischen auf der GPU). */
static uint32_t scene_u(ArmCpu *c) {
    Vtx v[12];
    uint32_t *q;
    int i, k;
    for (i = 0; i < 4; i++) {
        float cx = -0.6f + 0.4f * (float)i;
        k = i * 3;
        v[k + 0].pos[0] = cx - 0.15f; v[k + 0].pos[1] = -0.9f;
        v[k + 1].pos[0] = cx + 0.15f; v[k + 1].pos[1] = -0.9f;
        v[k + 2].pos[0] = cx;         v[k + 2].pos[1] = -0.3f;
        v[k + 0].pos[2] = v[k + 1].pos[2] = v[k + 2].pos[2] = 0.0f;
        v[k + 0].col[0] = v[k + 0].col[3] = 1.0f;
        v[k + 1].col[1] = v[k + 1].col[3] = 1.0f;
        v[k + 2].col[2] = v[k + 2].col[3] = 1.0f;
    }
    for (i = 0; i < 4; i++) put_vertices_at(c, VTX + (uint32_t)i * 0x100u,
                                            v + i * 3, 3);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs(q, 3);
    q = emit_vs_real(q);
    q = emit_viewport(q, 16, 16);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    for (i = 0; i < 4; i++) {
        q = emit(q, 0x6D, (i & 1) ? 0u : 1u);    /* 0 = W-Buffer -> SW */
        q = emit_tri_color(q, 0xFFu - (uint32_t)i * 0x30u, 0.0f);
        /* Eigener 16-Byte-Slot je Dreieck (0x200 = addr>>3, Bit0 ignoriert). */
        q = emit(q, 0x200, (VTX + (uint32_t)i * 0x100u) >> 3);
        q = emit(q, 0x228, 3u);
        q = emit(q, 0x22E, 0u);
    }
    q = emit(q, 0x6D, 1u);                 /* Zustand fuer Folgetests */
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

#define FILL   0x00060000u
#define CPSRC  0x00068000u
#define CPDST  0x00070000u

/* Szene V (Review 8): Software-Fallback-Draw schreibt im HW-Modus eine
 * Textur, die ein spaeterer HW-Draw derselben Liste sampelt. Ablauf:
 *   1 HW  Ziel FB, sampelt A (RTTDST, 8x8)       -> Cache-Eintrag A
 *   2 SW  Ziel A, Farbe 1 (Lighting -> Fallback)  -> Flush FB, Generation+1
 *   3 HW  Ziel FB, bindet A, Dreieck weggecullt   -> A prueft Generation+1
 *   4 SW  Ziel A, Farbe 2 (kein HW-Stand offen, also kein Flush)
 *   5 HW  Ziel FB, sampelt A                      -> muss Farbe 2 zeigen
 * Ohne Generationserhoehung durch Schritt 4 sampelt Schritt 5 Farbe 1. */
static uint32_t scene_v(ArmCpu *c) {
    static const Vtx3 tri[3] = {
        {{-0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}, {0.0f, 0.0f}},
        {{ 0.9f, -0.9f, 0.0f}, {1, 1, 1, 1}, {1.0f, 0.0f}},
        {{ 0.0f,  0.9f, 0.0f}, {1, 1, 1, 1}, {0.5f, 1.0f}},
    };
    static const Vtx3 quad[6] = {
        {{-1.2f, -1.2f, 0.0f}, {1, 1, 1, 1}, {0.0f, 0.0f}},
        {{ 1.2f, -1.2f, 0.0f}, {1, 1, 1, 1}, {1.0f, 0.0f}},
        {{ 1.2f,  1.2f, 0.0f}, {1, 1, 1, 1}, {1.0f, 1.0f}},
        {{-1.2f, -1.2f, 0.0f}, {1, 1, 1, 1}, {0.0f, 0.0f}},
        {{ 1.2f,  1.2f, 0.0f}, {1, 1, 1, 1}, {1.0f, 1.0f}},
        {{-1.2f,  1.2f, 0.0f}, {1, 1, 1, 1}, {0.0f, 1.0f}},
    };
    static const uint32_t col[2] = { 0xFF3060C0u, 0xFFC04020u };
    uint32_t *q;
    int pass;
    memset(c->mem + RTTDST, 0, 8 * 8 * 4);
    put_vertices3_at(c, VTX, tri, 3);
    put_vertices3_at(c, VTX + 0x200u, quad, 6);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs3_at(q, VTX, 3);
    q = emit_vs_tex(q, 0);
    q = emit(q, 0x80, 1u);
    q = emit_tex(q, 0, RTTDST, 8, 8, 0u, 2u, 2u, 0u, 0u);
    q = emit_tev_passthrough(q, 1);
    /* 1: HW-Draw sampelt A. */
    q = emit_viewport(q, 16, 16);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit_tev_stage(q, 0, 0x00030003u, 0u, 0u, 0u, 0u);
    q = emit_attrs3_at(q, VTX, 3);
    q = emit(q, 0x25E, 0u);
    q = emit(q, 0x22E, 0u);
    for (pass = 0; pass < 2; pass++) {
        /* 2/4: Software-Fallback (W-Buffer) rendert in A. */
        q = emit_viewport(q, 8, 8);
        q = emit_target(q, RTTDST, 8, 8, 0u, 0u, 0, 0u);
        q = emit(q, 0x6D, 0u);
        q = emit(q, 0x40, 0u);
        q = emit_tev_stage(q, 0, 0x000E000Eu, 0u, 0u, col[pass], 0u);
        q = emit_attrs3_at(q, VTX + 0x200u, 6);
        q = emit(q, 0x25E, 0u);
        q = emit(q, 0x22E, 0u);
        /* 3: HW-Draw bindet A, das Dreieck wird gecullt (Flaeche > 0,
           KeepClockWise): kein Rendern, kein offener HW-Stand.
           5: derselbe Draw ohne Culling sampelt A. */
        q = emit_viewport(q, 16, 16);
        q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
        q = emit_tev_stage(q, 0, 0x00030003u, 0u, 0u, 0u, 0u);
        q = emit(q, 0x40, pass == 0 ? 1u : 0u);
        q = emit_attrs3_at(q, VTX, 3);
        q = emit(q, 0x25E, 0u);
        q = emit(q, 0x22E, 0u);
    }
    q = emit(q, 0x40, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Minimaler HwDrawState fuer direkte API-Tests (TEV konstant, kein Tiefen-
 * ziel, volle Farbmaske, LogicOp Copy). */
static void hw_test_state(HwDrawState *st, ArmCpu *c, uint32_t fb, uint32_t cst) {
    int i;
    memset(st, 0, sizeof(*st));
    st->color_mem = c->mem + fb;
    st->color_size = (uint32_t)c->mem_size - fb;
    st->color_width = 16;
    st->color_height = 16;
    st->color_format = 0u;
    st->viewport_half_w = 8.0f;
    st->viewport_half_h = 8.0f;
    st->depth_range = -1.0f;
    st->logic_op = 3u;
    st->color_write_enable = 1;
    st->color_write_mask = 0xFu;
    for (i = 0; i < 6; i++) st->tev_src[i] = 0x000F000Fu;
    st->tev_src[0] = 0x000E000Eu;
    st->tev_cst[0] = cst;
    st->guest_mem = c->mem;
    st->guest_size = (uint32_t)c->mem_size;
    st->tex_generation = gpu_pica_tex_generation();
}

static const HwVertex g_hw_tri[3] = {
    {{-0.9f, -0.9f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0, 0}, {0, 0}, {0, 0}}},
    {{ 0.9f, -0.9f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0, 0}, {0, 0}, {0, 0}}},
    {{ 0.0f,  0.9f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0, 0}, {0, 0}, {0, 0}}},
};

/* Voellig ausserhalb des Clip-Volumens: setzt depth_dirty, ohne Pixel. */
static const HwVertex g_hw_off[3] = {
    {{2.0f, 2.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0, 0}, {0, 0}, {0, 0}}},
    {{3.0f, 2.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0, 0}, {0, 0}, {0, 0}}},
    {{2.5f, 3.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0, 0}, {0, 0}, {0, 0}}},
};

/* --- Szenen mit Fragment-Lighting (0x140..0x1D9) --------------------------
 * Ein 6x6-Gitter (72 Dreiecke, w 1..1.6 fuer perspektivische Interpolation)
 * mit Halbkugel-Normalen als Quaternionen, VIEW und TEXCOORD0/1 je Vertex.
 * Der Vertex-Shader reicht die Attribute durch:
 *   o0 POSITION, o1 (u, v, tc0_w), o2 QUATERNION, o3 VIEW, o4 TEXCOORD1=uv0.
 * TEV Stufe 0: 0x03210321 (PrimaryFragment, SecondaryFragment, Texture0),
 * Kombinierer AddMultiply: (Diffus + Spekular) * Textur. */

#define TEX2    0x00052000u
#define LITVTX  0x00020000u
#define LITVTX2 0x00028000u
#define LIT_N   6

static uint32_t lit_f16(float v) {
    int e;
    float m;
    uint32_t sign = 0;
    if (v == 0.0f) return 0;
    if (v < 0.0f) { sign = 0x8000u; v = -v; }
    m = frexpf(v, &e);
    return sign | ((uint32_t)(e - 1 + 15) << 10) |
           ((uint32_t)((m * 2.0f - 1.0f) * 1024.0f + 0.5f) & 0x3FFu);
}

static uint32_t lit_f20(float v) {
    int e;
    float m;
    uint32_t sign = 0;
    if (v == 0.0f) return 0;
    if (v < 0.0f) { sign = 0x80000u; v = -v; }
    m = frexpf(v, &e);
    return sign | ((uint32_t)(e - 1 + 63) << 12) |
           ((uint32_t)((m * 2.0f - 1.0f) * 4096.0f + 0.5f) & 0xFFFu);
}

/* LightColor: 10-Bit-Felder, 255 = 1.0 */
static uint32_t lit_col(uint32_t r, uint32_t g, uint32_t b) {
    return (r << 20) | (g << 10) | b;
}

/* fix1.1.11 (13 Bit) */
static uint32_t lit_s13(float v) {
    return (uint32_t)((int)(v * 2047.0f)) & 0x1FFFu;
}

/* Gitter schreiben: 6x6 Zellen, je zwei Dreiecke, Stride 64 Byte. */
static int lit_mesh(ArmCpu *c, uint32_t base, float ox, float oy, float zz,
                    float bend) {
    int gx, gy, k, n = 0;
    for (gy = 0; gy < LIT_N; gy++) {
        for (gx = 0; gx < LIT_N; gx++) {
            static const int cx[6] = {0, 1, 1, 0, 1, 0};
            static const int cy[6] = {0, 0, 1, 0, 1, 1};
            for (k = 0; k < 6; k++) {
                float f[16];
                float u = (float)(gx + cx[k]) / (float)LIT_N;
                float v = (float)(gy + cy[k]) / (float)LIT_N;
                float px = u * 2.0f - 1.0f, py = v * 2.0f - 1.0f;
                float w = 1.0f + 0.6f * u;
                float nx = px * bend, ny = py * bend, nz = 1.0f;
                float nl = sqrtf(nx * nx + ny * ny + nz * nz);
                float qx, qy, qz, qw, ql;
                nx /= nl; ny /= nl; nz /= nl;
                /* Drehung (0,0,1) -> n */
                qx = -ny; qy = nx; qz = 0.0f; qw = 1.0f + nz;
                ql = sqrtf(qx * qx + qy * qy + qz * qz + qw * qw);
                f[0] = (px * 0.9f + ox) * w;
                f[1] = (py * 0.9f + oy) * w;
                f[2] = zz * w;
                f[3] = w;
                f[4] = u; f[5] = v; f[6] = 1.0f; f[7] = 0.0f;
                /* unnormierte Quaternion (Laenge 2): Shader normiert */
                f[8] = 2.0f * qx / ql; f[9] = 2.0f * qy / ql;
                f[10] = 2.0f * qz / ql; f[11] = 2.0f * qw / ql;
                f[12] = -px * 2.0f; f[13] = -py * 1.5f; f[14] = 3.0f + u; f[15] = 0.0f;
                memcpy(c->mem + ((base + (uint32_t)n * 64u) & 0x1FFFFFFFu), f, 64);
                n++;
            }
        }
    }
    return n;
}

static uint32_t *lit_vs(uint32_t *q) {
    uint32_t w[6];
    q = emit(q, 0x2B9, 3u);
    q = emit(q, 0x2BB, 0x3210u);
    q = emit(q, 0x4F, 5u);
    q = emit(q, 0x50, 0x03020100u);        /* POSITION */
    q = emit(q, 0x51, 0x1F100D0Cu);        /* TEXCOORD0 u,v, TEXCOORD0_W */
    q = emit(q, 0x52, 0x07060504u);        /* QUATERNION */
    q = emit(q, 0x53, 0x1F141312u);        /* VIEW */
    q = emit(q, 0x54, 0x1F1F0F0Eu);        /* TEXCOORD1 */
    q = emit(q, 0x2BD, 0x1Fu);
    w[0] = ins_common(0x13u, 0u, 0x00u, 0u, 0u, 0u);
    w[1] = ins_common(0x13u, 0u, 0x01u, 0u, 1u, 0u);
    w[2] = ins_common(0x13u, 0u, 0x02u, 0u, 2u, 0u);
    w[3] = ins_common(0x13u, 0u, 0x03u, 0u, 3u, 0u);
    w[4] = ins_common(0x13u, 0u, 0x01u, 0u, 4u, 0u);
    w[5] = 0x22u << 26;
    q = emit_program(q, w, 6);
    q = emit(q, 0x2D5, 0);
    return emit(q, 0x2D6, swz_xyzw());
}

static uint32_t *lit_draw(uint32_t *q, uint32_t base, int nv) {
    q = emit(q, 0x200, base >> 3);
    q = emit(q, 0x201, 0xFFFFu);           /* 4 x float4 */
    q = emit(q, 0x202, 3u << 28);
    q = emit(q, 0x203, 0u);
    q = emit(q, 0x204, 0x3210u);
    q = emit(q, 0x205, (4u << 28) | (64u << 16));
    q = emit(q, 0x228, (uint32_t)nv);
    return emit(q, 0x22E, 0u);
}

/* Glatte LUT: Eintrag k steht fuer r = k/256 (abs) bzw. int8(k)/128,
 * Differenz = f(naechster Eintrag) - f(Eintrag) wie die Spiel-LUTs. */
static float lit_lut_fn(int kind, float r) {
    float v;
    switch (kind) {
    case 0: v = r > 0.0f ? r * r * r * r : 0.0f; break;   /* Glanz */
    case 1: v = 0.5f + 0.5f * r; break;
    case 2: v = 1.0f - 0.5f * r; break;
    case 3: v = r < 0.0f ? -r : r; break;
    case 4: v = 0.8f; break;
    case 5: v = 1.0f - r; break;                          /* Distanz */
    case 6: v = r * 1.2f; break;                          /* Spot */
    case 7: v = 1.0f - 0.7f * r; break;                   /* Fresnel */
    default: v = r; break;
    }
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    return v;
}

static uint32_t *lit_lut(uint32_t *q, uint32_t lut, int kind, int absmode) {
    int k;
    q = emit(q, 0x1C5, lut << 8);
    for (k = 0; k < 256; k++) {
        float r0, r1, v0, d;
        uint32_t val, dif, e;
        if (absmode) { r0 = (float)k / 256.0f; r1 = (float)(k + 1) / 256.0f; }
        else { r0 = (float)(int8_t)k / 128.0f; r1 = r0 + 1.0f / 128.0f; }
        v0 = lit_lut_fn(kind, r0);
        d = lit_lut_fn(kind, r1) - v0;
        val = (uint32_t)(v0 * 4095.0f + 0.5f) & 0xFFFu;
        dif = (uint32_t)((d < 0.0f ? -d : d) * 2047.0f + 0.5f) & 0x7FFu;
        e = val | (dif << 12) | (d < 0.0f ? (1u << 23) : 0u);
        q = emit(q, 0x1C8, e);
    }
    return q;
}

static uint32_t *lit_light(uint32_t *q, uint32_t n, uint32_t spec0, uint32_t spec1,
                           uint32_t diff, uint32_t amb, float x, float y, float z,
                           float sx, float sy, float sz, uint32_t lcfg,
                           float dscale, float dbias) {
    uint32_t b = 0x140u + n * 0x10u;
    q = emit(q, b + 0u, spec0);
    q = emit(q, b + 1u, spec1);
    q = emit(q, b + 2u, diff);
    q = emit(q, b + 3u, amb);
    q = emit(q, b + 4u, lit_f16(x) | (lit_f16(y) << 16));
    q = emit(q, b + 5u, lit_f16(z));
    q = emit(q, b + 6u, lit_s13(sx) | (lit_s13(sy) << 16));
    q = emit(q, b + 7u, lit_s13(sz));
    q = emit(q, b + 9u, lcfg);
    q = emit(q, b + 0xAu, lit_f20(dbias));
    return emit(q, b + 0xBu, lit_f20(dscale));
}

static int g_lit_cfg;

static uint32_t scene_lit(ArmCpu *c) {
    uint32_t *q;
    int nv, nv2 = 0;
    const int cfg = g_lit_cfg;
    fill_tex_rgba8(c, TEX0, cfg == 5 ? 3 : 1);
    fill_tex_rgba8(c, TEX1, 2);
    fill_tex_rgba8(c, TEX2, 4);
    nv = lit_mesh(c, LITVTX, 0.0f, 0.0f, -0.5f, 0.8f);
    /* zweites Gitter: D16-Tiefentest (0) bzw. Ueberlappung beim Blending (5) */
    if (cfg == 0 || cfg == 5)
        nv2 = lit_mesh(c, LITVTX2, 0.25f, 0.2f, -0.7f, -0.6f);

    q = (uint32_t *)(c->mem + LIST);
    q = lit_vs(q);
    q = emit_viewport(q, 32, 32);
    if (cfg == 0)
        q = emit_target(q, FB, 32, 32, 0u, 0u, 1, 5u);   /* D16, LessEqual */
    else
        q = emit_target(q, FB, 32, 32, 0u, 0u, 0, 0u);
    if (cfg == 5)   /* wie die Figuren: RGB Add SrcA/1-SrcA, Alpha Max SrcA/DstA */
        q = emit_blend(q, 1u, 0u, 4u, 6u, 7u, 6u, 8u, 0u);
    q = emit(q, 0x80, (cfg == 3) ? (7u | (1u << 13)) : (cfg == 4 ? 3u : 1u));
    q = emit_tex(q, 0, TEX0, 8, 8, 0u, 2u, 2u, 0u, 0u);
    q = emit_tex(q, 1, TEX1, 8, 8, 0u, 2u, 2u, 0u, 0u);
    q = emit_tex(q, 2, TEX2, 8, 8, 0u, 2u, 2u, 0u, 0u);
    q = emit_tev_stage(q, 0, 0x03210321u, 0u, 0x00090009u, 0u, 0u);
    q = emit_tev_passthrough(q, 1);

    q = emit(q, 0x1C6, 0u);                /* Lighting an */
    q = emit(q, 0x1C0, lit_col(20, 22, 30));
    switch (cfg) {
    case 0:   /* Figur: nur Diffus + Ambient, config1 0xFF7FFFFF */
    case 5:
        q = emit(q, 0x1C2, 0u);
        q = emit(q, 0x1D9, 0u);
        q = emit(q, 0x1C3, 0u);
        q = emit(q, 0x1C4, 0xFF7FFFFFu);
        q = emit(q, 0x1D0, 0u);
        q = emit(q, 0x1D1, 0u);
        q = emit(q, 0x1D2, 0u);
        q = lit_light(q, 0, 0, 0, lit_col(200, 190, 170), lit_col(60, 50, 50),
                      0.3f, 0.5f, 1.0f, 0, 0, 0, 1u, 0, 0);
        break;
    case 1:   /* D0/D1/RR/RG/RB, zwei Lichter, Distanz, Geometriefaktoren */
        q = emit(q, 0x1C2, 1u);
        q = emit(q, 0x1D9, 0x10u);
        q = emit(q, 0x1C3, (4u << 4) | (1u << 27));
        q = emit(q, 0x1C4, 0xFD08FFFFu);
        q = emit(q, 0x1D0, 0x20u);          /* D1 ohne Abs */
        q = emit(q, 0x1D1, 0x00320010u);    /* D0 NH, D1 VH, RB NV, RG LN, RR NH */
        q = emit(q, 0x1D2, 0x00600070u);    /* D1 x0.5, RG x0.25 */
        q = lit_light(q, 0, lit_col(255, 240, 200), lit_col(120, 160, 255),
                      lit_col(150, 150, 150), lit_col(30, 30, 30),
                      0.2f, 0.4f, 1.0f, 0, 0, 0, 1u | 4u, 0, 0);
        q = lit_light(q, 1, lit_col(80, 255, 80), lit_col(255, 80, 80),
                      lit_col(90, 60, 200), lit_col(10, 10, 20),
                      1.0f, 1.0f, 2.0f, 0, 0, 0, 8u, 0.1f, 0.05f);
        q = lit_lut(q, 0, 0, 1);
        q = lit_lut(q, 1, 1, 0);
        q = lit_lut(q, 6, 2, 1);
        q = lit_lut(q, 5, 3, 1);
        q = lit_lut(q, 4, 4, 1);
        q = lit_lut(q, 17, 5, 1);
        break;
    case 2:   /* Spot + Fresnel (Alpha), config 5, Two-Sided */
        q = emit(q, 0x1C2, 0u);
        q = emit(q, 0x1D9, 0u);
        q = emit(q, 0x1C3, (5u << 4) | 4u | 8u);
        q = emit(q, 0x1C4, 0xFF02FEFFu);
        q = emit(q, 0x1D0, 0x200u);         /* Spot ohne Abs */
        q = emit(q, 0x1D1, 0x00142403u);    /* D0 LN, Spot SP, Fresnel NV, RB SP, RG VH, RR NH */
        q = emit(q, 0x1D2, 0x100u);         /* Spot x2 */
        q = lit_light(q, 0, lit_col(200, 200, 255), lit_col(255, 200, 100),
                      lit_col(220, 180, 140), lit_col(40, 40, 40),
                      0.0f, 0.0f, 3.0f, 0.0f, 0.3f, -1.0f, 2u, 0, 0);
        q = lit_lut(q, 0, 0, 1);
        q = lit_lut(q, 8, 6, 0);
        q = lit_lut(q, 3, 7, 1);
        q = lit_lut(q, 6, 1, 1);
        q = lit_lut(q, 5, 2, 1);
        q = lit_lut(q, 4, 3, 1);
        break;
    case 3:   /* NormalMap (Einheit 2) + Schatten (Einheit 1) */
        q = emit(q, 0x1C2, 0u);
        q = emit(q, 0x1D9, 0u);
        q = emit(q, 0x1C3, 1u | (1u << 16) | (1u << 17) | (1u << 19) |
                           (2u << 22) | (1u << 24) | (1u << 28) | 4u);
        q = emit(q, 0x1C4, 0xFF7AFFFEu);
        q = emit(q, 0x1D0, 0u);
        q = emit(q, 0x1D1, 0u);
        q = emit(q, 0x1D2, 0u);
        q = lit_light(q, 0, lit_col(255, 255, 255), 0,
                      lit_col(200, 200, 200), lit_col(50, 40, 40),
                      -0.3f, 0.2f, 1.0f, 0, 0, 0, 1u, 0, 0);
        q = lit_lut(q, 0, 0, 1);
        break;
    default:  /* TangentMap + CP (config 8), Lichter 2 und 5 */
        q = emit(q, 0x1C2, 1u);
        q = emit(q, 0x1D9, 0x52u);
        q = emit(q, 0x1C3, (8u << 4) | (2u << 28) | (1u << 22) | (1u << 27));
        q = emit(q, 0x1C4, 0xFF68FFFFu);
        q = emit(q, 0x1D0, 0x2u);           /* D0 ohne Abs */
        q = emit(q, 0x1D1, 0x03000005u);    /* D0 CP, D1 NH, RR LN */
        q = emit(q, 0x1D2, 0u);
        q = lit_light(q, 2, lit_col(255, 128, 64), lit_col(64, 128, 255),
                      lit_col(180, 180, 180), lit_col(20, 30, 20),
                      0.5f, -0.2f, 1.0f, 0, 0, 0, 1u | 4u | 8u, 0, 0);
        q = lit_light(q, 5, lit_col(100, 255, 100), lit_col(255, 255, 0),
                      lit_col(60, 90, 160), lit_col(0, 0, 0),
                      -0.6f, 0.4f, 0.8f, 0, 0, 0, 1u | 2u, 0, 0);
        q = lit_lut(q, 0, 1, 0);
        q = lit_lut(q, 1, 0, 1);
        q = lit_lut(q, 6, 2, 1);
        break;
    }
    q = lit_draw(q, LITVTX, nv);
    if (nv2) q = lit_draw(q, LITVTX2, nv2);
    q = emit(q, 0x1C6, 1u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

static uint32_t scene_lit0(ArmCpu *c) { g_lit_cfg = 0; return scene_lit(c); }
static uint32_t scene_lit1(ArmCpu *c) { g_lit_cfg = 1; return scene_lit(c); }
static uint32_t scene_lit2(ArmCpu *c) { g_lit_cfg = 2; return scene_lit(c); }
static uint32_t scene_lit3(ArmCpu *c) { g_lit_cfg = 3; return scene_lit(c); }
static uint32_t scene_lit4(ArmCpu *c) { g_lit_cfg = 4; return scene_lit(c); }
static uint32_t scene_lit5(ArmCpu *c) { g_lit_cfg = 5; return scene_lit(c); }

static int any_nonzero(const unsigned char *p, int n) {
    int i;
    for (i = 0; i < n; i++) if (p[i]) return 1;
    return 0;
}

static int bpp_of(uint32_t fmt) {
    switch (fmt) {
    case 1: return 3;
    case 2: case 3: case 4: return 2;
    default: return 4;
    }
}

typedef uint32_t (*SceneFn)(ArmCpu *c);

/* Rendert eine Szene mit dem gewaehlten Pfad und kopiert das Farbziel. */
static void render(ArmCpu *c, SceneFn fn, int hw, unsigned char *out,
                   int bytes, uint32_t fmt, int depth_fmt, int w, int h) {
    uint32_t size;
    gpu_pica_reset();
    gpu_pica_set_render_hw(hw);
    memset(c->mem + FB, 0, (size_t)w * h * (size_t)bpp_of(fmt));
    memset(c->mem + DEPTH, 0xFF, (size_t)w * h * 4u);
    size = fn(c);
    gpu_run_pica_list(c, LIST, size);
    memcpy(out, c->mem + FB, (size_t)bytes);
}

/* Kanaltoleranz in LSB: 1 fuer alle Szenen ohne Fragment-Lighting, 2 fuer
 * die Lighting-Szenen. Begruendung: die GPU rechnet Normierung, Division und
 * Wurzel nicht IEEE-exakt (D3D11 erlaubt bei Division/sqrt einige ULP); die
 * Primaer-/Sekundaerfarbe wird wie im Software-Pfad abgeschnitten
 * ((u8)(x*255)), ein Unterschied an der Schwelle ergibt dort 1 LSB. Die
 * TEV-Stufe AddMultiply addiert Primaer- und Sekundaerfarbe; liefert der
 * Fresnel-Term beiden Alphas denselben Wert (config0 Bit 2+3), werden aus
 * 1 LSB im Fresnel-Wert 2 LSB im Ergebnis (gemessen: Szene L2, Alpha). */
static int g_tol = 1;

/* Vergleicht zwei Farbziele. Rueckgabe: Pixel mit Kanalabweichung > g_tol. */
static int compare_pixels(const unsigned char *a, const unsigned char *b,
                          int nbytes, int bpp, int *one_lsb, int *edge,
                          int *first_bad) {
    int i, bad = 0;
    *one_lsb = 0;
    *edge = 0;
    *first_bad = -1;
    for (i = 0; i + bpp <= nbytes; i += bpp) {
        int k, maxdiff = 0, anydiff = 0;
        for (k = 0; k < bpp; k++) {
            int d = (int)a[i + k] - (int)b[i + k];
            if (d < 0) d = -d;
            if (d > maxdiff) maxdiff = d;
            if (d != 0) anydiff = 1;
        }
        if (maxdiff > g_tol) {
            bad++;
            if (*first_bad < 0) *first_bad = i / bpp;
        }
        if (maxdiff >= 1 && maxdiff <= g_tol) (*one_lsb)++;
        if (anydiff && maxdiff > g_tol) (*edge)++;
    }
    return bad;
}

static void scene_case(ArmCpu *c, const char *name, SceneFn fn, uint32_t fmt,
                       int depth_fmt, int w, int h, int max_edge) {
    static unsigned char sw[64 * 64 * 4], hw[64 * 64 * 4];
    int bytes = w * h * bpp_of(fmt);
    int one_lsb, edge, first_bad, bad;
    char msg[160];

    render(c, fn, 0, sw, bytes, fmt, depth_fmt, w, h);
    render(c, fn, 1, hw, bytes, fmt, depth_fmt, w, h);
    /* Leere Referenz waere ein Fehler der Testszene (alles Null passt). */
    snprintf(msg, sizeof(msg), "%s: Software-Referenz zeichnet", name);
    check(any_nonzero(sw, bytes), msg);
    bad = compare_pixels(sw, hw, bytes, bpp_of(fmt), &one_lsb, &edge, &first_bad);
    if (bad > 0)
        printf("     %s: %d Pixel >%d LSB (erster bei %d), %d Pixel 1..%d LSB, %d Kantenpixel\n",
               name, bad, g_tol, first_bad, one_lsb, g_tol, edge);
    else
        printf("     %s: identisch/<=%d LSB (%d Pixel 1..%d LSB, %d Kantenpixel)\n",
               name, g_tol, one_lsb, g_tol, edge);
    snprintf(msg, sizeof(msg), "%s: Software vs. D3D11 (%s), hoechstens %d Kantenpixel",
             name, hw_driver_name(), max_edge);
    check(bad <= max_edge, msg);
    if (bad > 0) {
        int idx, shown = 0;
        for (idx = 0; idx + bpp_of(fmt) <= bytes && shown < 6; idx += bpp_of(fmt)) {
            int k, maxdiff = 0;
            for (k = 0; k < bpp_of(fmt); k++) {
                int d = (int)sw[idx + k] - (int)hw[idx + k];
                if (d < 0) d = -d;
                if (d > maxdiff) maxdiff = d;
            }
            if (maxdiff > g_tol) {
                printf("       px#%d sw=%02X%02X%02X%02X hw=%02X%02X%02X%02X\n",
                       idx / bpp_of(fmt),
                       sw[idx], sw[idx + 1], sw[idx + 2], sw[idx + 3],
                       hw[idx], hw[idx + 1], hw[idx + 2], hw[idx + 3]);
                shown++;
            }
        }
    }
}

/* --- Szenen X0..X2: Befunde des M9-Bildvergleichs (tools/rendercmp.py) ---
 * Laufen mit Toleranz 0 und ohne Kantenbudget: jede Abweichung ist ein
 * Fehler. */

/* Bildschirmfuellendes Quad aus zwei Dreiecken (Pixel 0..w-1 voll). */
static const Vtx3 g_full_quad[6] = {
    {{-1.0f, -1.0f, 0.0f}, {1, 1, 1, 1}, {0.0f, 0.0f}},
    {{ 1.0f, -1.0f, 0.0f}, {1, 1, 1, 1}, {1.0f, 0.0f}},
    {{ 1.0f,  1.0f, 0.0f}, {1, 1, 1, 1}, {1.0f, 1.0f}},
    {{-1.0f, -1.0f, 0.0f}, {1, 1, 1, 1}, {0.0f, 0.0f}},
    {{ 1.0f,  1.0f, 0.0f}, {1, 1, 1, 1}, {1.0f, 1.0f}},
    {{-1.0f,  1.0f, 0.0f}, {1, 1, 1, 1}, {0.0f, 1.0f}},
};

/* Szene X0: drei gestapelte Alpha-Blend-Ebenen (SrcAlpha/OneMinusSrcAlpha)
 * ueber einem Muster. Die PICA rechnet (s*a + d*(255-a)) / 255 ganzzahlig
 * und schneidet ab; D3D-Festfunktions-Blending rundet (vor dem Fix: Titel
 * im Spiel bis +5 LSB, hier je Ebene bis +1). */
static uint32_t scene_x0(ArmCpu *c) {
    static const uint32_t layer[3] = {0x60C08041u, 0x3317A9F3u, 0xA5402B7Du};
    uint32_t *q;
    int i;
    fill_fb_rgba8(c, FB, 16, 16);
    put_vertices3(c, g_full_quad, 6);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs3(q, 6);
    q = emit_vs_tex(q, 0);
    q = emit_viewport(q, 16, 16);
    q = emit(q, 0x80, 0u);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit_blend(q, 1u, 0u, 0u, 6u, 7u, 6u, 7u, 0u);
    for (i = 0; i < 3; i++) {
        q = emit_tev0(q, 0xEu, layer[i]);
        q = emit(q, 0x22E, 0u);
    }
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene X1: Quad mit Kanten knapp neben halben Pixeln (x = n + 0.5 +- 1/64).
 * Die PICA rastet auf 1/16 Pixel ein, die Kanten liegen dann genau auf den
 * Pixelmitten (Top-Left-Regel); ohne Einrasten deckt D3D (1/256) eine
 * Spalte/Zeile weniger bzw. mehr ab (Sprite um ein Pixel versetzt). */
static uint32_t scene_x1(ArmCpu *c) {
    const float e = 1.0f / 64.0f;
    const float x0 = (3.5f + e) / 8.0f - 1.0f, x1 = (12.5f - e) / 8.0f - 1.0f;
    const float y0 = (2.5f - e) / 8.0f - 1.0f, y1 = (10.5f + e) / 8.0f - 1.0f;
    Vtx3 v[6];
    uint32_t *q;
    int i;
    for (i = 0; i < 6; i++) v[i] = g_full_quad[i];
    for (i = 0; i < 6; i++) {
        v[i].pos[0] = (v[i].pos[0] < 0.0f) ? x0 : x1;
        v[i].pos[1] = (v[i].pos[1] < 0.0f) ? y0 : y1;
    }
    put_vertices3(c, v, 6);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs3(q, 6);
    q = emit_vs_tex(q, 0);
    q = emit_viewport(q, 16, 16);
    q = emit(q, 0x80, 0u);
    q = emit_tev0(q, 0xEu, 0xFF3080E0u);
    q = emit_target(q, FB, 16, 16, 0u, 0u, 0, 0u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Szene X2: 32x32-Textur 2:1 verkleinert auf 16x16 (Nearest). Jede
 * Pixelmitte trifft exakt eine Texelgrenze (u*w = 2x+1); der Software-Pfad
 * nimmt den Texel 2x+1, die D3D-Interpolation lag knapp darunter (2x) -
 * im Spiel die 3D-Zwischenbilder des Dialogs (Mund-/Augenlinien). */
/* I8-Testmuster der Szene X2: Nachbartexel unterscheiden sich in s um 7,
   in t um 13. */
static int x2_texel(int s, int t) { return (s * 7 + t * 13) & 0xFF; }
#define X2_FB  0x00200000u
#define X2_TEX 0x00280000u

static uint32_t scene_x2(ArmCpu *c) {
    /* Nachbau des Dialog-Composites im Spiel (Werte per Probe aus dem
       Froenborg-Dialog): Ziel 240x400, Viewport 120/200, Vollbild-Quad mit
       w = 1, z = -0.5 in derselben Vertex-Reihenfolge, 512x1024-Textur
       (hier I8), u = 0..0.9375, v = 0.21875..1 -> 2:1, jede Pixelmitte
       liegt exakt auf einer Texelgrenze (u*w = 2x + 1, v*h = 224 + 2y + 1). */
    static const float pq[6][4] = {
        { 1, -1, 1, 0}, {-1, -1, 0, 0}, { 1,  1, 1, 1},
        {-1,  1, 0, 1}, { 1,  1, 1, 1}, {-1, -1, 0, 0},
    };
    Vtx3 v[6];
    uint32_t *q;
    int x, y, i;
    for (y = 0; y < 1024; y++)
        for (x = 0; x < 512; x++)
            c->mem[X2_TEX + morton_off(x, y, 1u) + (uint32_t)(y & ~7) * 512u] =
                (unsigned char)x2_texel(x, y);
    for (i = 0; i < 6; i++) {
        v[i] = g_full_quad[0];
        v[i].pos[0] = pq[i][0];
        v[i].pos[1] = pq[i][1];
        v[i].pos[2] = -0.5f;
        v[i].uv[0] = pq[i][2] > 0.5f ? 0.9375f : 0.0f;
        v[i].uv[1] = pq[i][3] > 0.5f ? 1.0f : 0.21875f;
    }
    put_vertices3(c, v, 6);
    q = (uint32_t *)(c->mem + LIST);
    q = emit_attrs3(q, 6);
    q = emit_vs_tex(q, 0);
    q = emit(q, 0x41, f24raw(120.0f));
    q = emit(q, 0x43, f24raw(200.0f));
    q = emit(q, 0x68, 0u);
    q = emit(q, 0x80, 1u);
    q = emit_tex(q, 0, X2_TEX, 512, 1024, 7u, 0u, 0u, 0u, 0u);
    q = emit_tev_stage(q, 0, 0x00000003u, 0u, 0u, 0u, 0u);
    q = emit_tev_passthrough(q, 1);
    q = emit_target(q, X2_FB, 240, 400, 0u, 0u, 0, 0u);
    q = emit(q, 0x22E, 0u);
    return (uint32_t)((unsigned char *)q - (c->mem + LIST));
}

/* Referenz der Ueberlappungspruefung: Pixeltest je Pixel des Ziels nach
   den D3D11-Rasterregeln (16.8-Festkomma, Pixelmitte, Top-Left), wie
   cov_mark vor der Zeilenspannen-Rechnung. */
static int cov_ref_mask(const HwVertex *t, float hw_, float hh, int cx, int cy,
                        int w, int h, unsigned char *mask)
{
    long long x[3], y[3], ex[3], ey[3], area;
    int tl[3], i, px, py, n = 0;
    memset(mask, 0, (size_t)w * h);
    for (i = 0; i < 3; i++) {
        float iw = 1.0f / t[i].pos[3];
        float fx = (t[i].pos[0] * iw + 1.0f) * hw_ + (float)cx;
        float fy = (t[i].pos[1] * iw + 1.0f) * hh + (float)cy;
        x[i] = llrint((double)fx * 256.0);
        y[i] = llrint((double)fy * 256.0);
    }
    area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (area == 0) return 0;
    if (area < 0) {
        long long tx = x[1], ty = y[1];
        x[1] = x[2]; y[1] = y[2]; x[2] = tx; y[2] = ty;
    }
    for (i = 0; i < 3; i++) {
        int j = (i + 1) % 3;
        ex[i] = x[j] - x[i]; ey[i] = y[j] - y[i];
        tl[i] = (ey[i] < 0) || (ey[i] == 0 && ex[i] > 0);
    }
    for (py = 0; py < h; py++) {
        long long sy = (long long)py * 256 + 128;
        for (px = 0; px < w; px++) {
            long long sx = (long long)px * 256 + 128;
            int k, in = 1;
            for (k = 0; k < 3; k++) {
                long long e = ex[k] * (sy - y[k]) - ey[k] * (sx - x[k]);
                if (e < 0 || (e == 0 && !tl[k])) { in = 0; break; }
            }
            if (in) { mask[(size_t)py * w + px] = 1; n++; }
        }
    }
    return n;
}

/* Zeilenspannen der Ueberlappungspruefung (hw_cov_tri_mask) gegen den
   Pixeltest: zufaellige Dreiecke (auch teils ausserhalb, Ecken auf
   Pixelmitten/-kanten, waagrechte/senkrechte Kanten, beide Umlaufsinne,
   w != 1). Ergebnis muss bitgleich sein. */
static void test_cov_spans(void)
{
    enum { W = 48, H = 40 };
    static unsigned char a[W * H], b[W * H];
    unsigned seed = 12345u;
    int it, bad = 0, total = 0, grid = 0;
    for (it = 0; it < 20000; it++) {
        HwVertex t[3];
        int k;
        memset(t, 0, sizeof(t));
        for (k = 0; k < 3; k++) {
            float wv;
            seed = seed * 1103515245u + 12345u;
            wv = (it & 1) ? 1.0f : 0.5f + (float)((seed >> 8) & 255u) / 128.0f;
            seed = seed * 1103515245u + 12345u;
            if (it % 3 == 0) {
                /* Ecke genau auf Pixelmitte bzw. -kante (Gleichheitsfaelle) */
                int gx = (int)((seed >> 4) % (W + 8)) - 4;
                int gy = (int)((seed >> 14) % (H + 8)) - 4;
                float hx = (float)gx + (((seed >> 24) & 1u) ? 0.5f : 0.0f);
                float hy = (float)gy + (((seed >> 25) & 1u) ? 0.5f : 0.0f);
                t[k].pos[0] = (hx / (W / 2.0f) - 1.0f) * wv;
                t[k].pos[1] = (hy / (H / 2.0f) - 1.0f) * wv;
                grid++;
            } else {
                t[k].pos[0] = ((float)((seed >> 4) & 4095u) / 2048.0f - 1.0f) * 1.3f * wv;
                seed = seed * 1103515245u + 12345u;
                t[k].pos[1] = ((float)((seed >> 4) & 4095u) / 2048.0f - 1.0f) * 1.3f * wv;
            }
            t[k].pos[3] = wv;
        }
        if (it % 7 == 0) t[1].pos[1] = t[0].pos[1] * t[1].pos[3] / t[0].pos[3];  /* waagrecht */
        if (it % 11 == 0) t[2].pos[0] = t[0].pos[0] * t[2].pos[3] / t[0].pos[3]; /* senkrecht */
        {
            int na = hw_cov_tri_mask(t, W / 2.0f, H / 2.0f, 0, 0, W, H, a);
            int nb = cov_ref_mask(t, W / 2.0f, H / 2.0f, 0, 0, W, H, b);
            total += nb;
            if (na != nb || memcmp(a, b, sizeof(a)) != 0) bad++;
        }
    }
    {
        char msg[220];
        snprintf(msg, sizeof(msg), "Ueberlappungspruefung: Zeilenspannen == Pixeltest "
                 "(20000 Dreiecke, %d Pixel, %d Rasterecken, %d abweichend)",
                 total, grid, bad);
        check(bad == 0 && total > 100000, msg);
    }
}

/* --- Texturfilter der internen Aufloesung (docs/FRONTEND.md) -------------
 * Synthetischer Atlas 16x16 RGBA8: linke Haelfte (s 0..7) ist eine "Glyphe"
 * mit diagonaler Treppenkante (deckend weiss, wo s + t >= 8; sonst
 * transparent mit Muell-RGB Rot), rechte Haelfte (s 8..15) ein deckend
 * gruener Nachbar direkt an der Glyphe. Ein Quad sampelt nur die linke
 * Haelfte 1:1 in die linke Haelfte eines 16x16-Ziels. Erwartet:
 *   - Gastbild (nativ) bitgleich fuer Skala 1, Skala 4 ohne/mit Filter,
 *   - Skala 4 ohne Filter: 4x4-Bloecke (naechster Texel, wie bisher),
 *   - xbrz: Zwischenwerte an der Kante, Kante naeher an der Geraden
 *     s + t = 8,5 als die Treppe, kein Gruen aus dem Nachbarn, kein roter
 *     Saum aus den transparenten Texeln. */
#define TF_DISP 0x00300000u
static uint32_t g_tf_mag;                /* tex[0].mag_linear */

static void tf_texel(ArmCpu *c, int s, int t, uint32_t rgba)
{
    int y = 15 - t;                         /* Bildzeile im Dekoder */
    uint32_t off = morton_off(s, y, 4u) + (uint32_t)(y & ~7) * 16u * 4u;
    unsigned char *p = c->mem + TEX0 + off;
    p[0] = (unsigned char)rgba;             /* Gastbytes A, B, G, R */
    p[1] = (unsigned char)(rgba >> 8);      /* (rgba = 0xRRGGBBAA) */
    p[2] = (unsigned char)(rgba >> 16);
    p[3] = (unsigned char)(rgba >> 24);
}

static void tf_draw(ArmCpu *c)
{
    static const HwVertex quad[6] = {
        {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 0.0f}, {0, 0}, {0, 0}}},
        {{ 0.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.5f, 0.0f}, {0, 0}, {0, 0}}},
        {{ 0.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.5f, 1.0f}, {0, 0}, {0, 0}}},
        {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 0.0f}, {0, 0}, {0, 0}}},
        {{ 0.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.5f, 1.0f}, {0, 0}, {0, 0}}},
        {{-1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 1.0f}, {0, 0}, {0, 0}}},
    };
    HwDrawState st;
    hw_invalidate_guest();
    memset(c->mem + FB, 0, 16 * 16 * 4);
    hw_test_state(&st, c, FB, 0u);
    st.tex[0].enabled = 1;
    st.tex[0].offset = TEX0;
    st.tex[0].bytes = 16u * 16u * 4u;
    st.tex[0].format = 0u;
    st.tex[0].width = 16u;
    st.tex[0].height = 16u;
    st.tex[0].wrap_s = 0u;                   /* ClampToEdge */
    st.tex[0].wrap_t = 0u;
    st.tex[0].mag_linear = g_tf_mag;
    st.tev_src[0] = 0x00030003u;             /* Replace(Texture0) */
    hw_begin_draw(&st);
    hw_triangles(quad, 6);
    hw_flush_to_guest();
}

/* Rendert die Szene bei Skala scale mit Filter filt: Gastbild nach guest,
 * Oberflaeche in interner Aufloesung nach hd (64x64 bei Skala 4). */
/* Arbeitspaket 10: Veroeffentlichen ohne Warten. Mit Zweitansicht des
 * Gastspeichers schuetzt hw_publish die Seiten des Ziels; der erste Zugriff
 * (hier ein memcpy wie Gastcode) loest eine Zugriffsverletzung aus, der
 * Handler schreibt das Ergebnis zurueck. Ein MemoryFill, der das Ziel ganz
 * ueberschreibt, verwirft es ohne Lesen. Ergebnis jeweils bitgleich zum
 * synchronen Rueckschreiben. */
static void test_async(void)
{
    enum { SZ = 0x400000 };
    static unsigned char ref[16 * 16 * 4], got[16 * 16 * 4];
    HANDLE sec = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE | SEC_COMMIT,
                                    0, SZ, NULL);
    unsigned char *a = NULL, *b = NULL;
    MEMORY_BASIC_INFORMATION mbi;
    ArmCpu c2;
    uint32_t size, fw[8];
    int i, ok;
    if (sec != NULL) {
        a = (unsigned char *)MapViewOfFile(sec, FILE_MAP_ALL_ACCESS, 0, 0, SZ);
        b = (unsigned char *)MapViewOfFile(sec, FILE_MAP_ALL_ACCESS, 0, 0, SZ);
    }
    check(a != NULL && b != NULL, "Asynchron: Gastspeicher mit Zweitansicht");
    if (a == NULL || b == NULL) return;
    memset(&c2, 0, sizeof(c2));
    arm_cpu_init(&c2, a, SZ);
    render(&c2, scene_b, 1, ref, sizeof(ref), 0u, 0, 16, 16);   /* synchron */

    hw_set_guest_alias(a, b, SZ);
    gpu_pica_reset();
    gpu_pica_set_render_hw(1);
    memset(a + FB, 0, sizeof(ref));
    memset(a + DEPTH, 0xFF, 16 * 16 * 4);
    size = scene_b(&c2);
    gpu_run_pica_list(&c2, LIST, size);
    ok = VirtualQuery(a + FB, &mbi, sizeof(mbi)) == sizeof(mbi) && mbi.Protect == PAGE_NOACCESS;
    check(ok, "Asynchron: Listenende veroeffentlicht, Zielseiten geschuetzt");
    memcpy(got, a + FB, sizeof(got));          /* Zugriffsverletzung -> Rueckschreiben */
    check(memcmp(got, ref, sizeof(ref)) == 0, "Asynchron: erster Zugriff liest das Ergebnis bitgleich");
    ok = VirtualQuery(a + FB, &mbi, sizeof(mbi)) == sizeof(mbi) && mbi.Protect == PAGE_READWRITE;
    check(ok, "Asynchron: Schutz nach dem Zugriff aufgehoben");

    /* Ueber hw_guest_access gemeldeter Zugriff (Zweitansicht, kein Fehler). */
    gpu_pica_reset();
    gpu_pica_set_render_hw(1);
    memset(a + FB, 0, sizeof(ref));
    gpu_run_pica_list(&c2, LIST, scene_b(&c2));
    {
        const unsigned char *v = hw_guest_access(a + FB, sizeof(got), 0, "test");
        check(v == b + FB, "Asynchron: hw_guest_access liefert die Zweitansicht");
        check(memcmp(v, ref, sizeof(ref)) == 0, "Asynchron: gemeldeter Zugriff liest das Ergebnis");
    }

    /* MemoryFill ueber das ganze Ziel: verwerfen statt lesen. */
    gpu_pica_reset();
    gpu_pica_set_render_hw(1);
    gpu_run_pica_list(&c2, LIST, scene_b(&c2));
    memset(fw, 0, sizeof(fw));
    fw[1] = FB; fw[2] = 0x11223344u; fw[3] = FB + (uint32_t)sizeof(ref); fw[7] = 0x201u;
    gpu_gsp_memory_fill_cmd(&c2, fw);
    ok = VirtualQuery(a + FB, &mbi, sizeof(mbi)) == sizeof(mbi) && mbi.Protect == PAGE_READWRITE;
    check(ok, "Asynchron: MemoryFill hebt den Schutz auf");
    for (i = 0, ok = 1; i < (int)sizeof(ref); i += 4)
        if (a[FB + i] != 0x44u || a[FB + i + 3] != 0x11u) ok = 0;
    check(ok, "Asynchron: MemoryFill-Bytes bleiben (verworfenes Ergebnis schreibt nicht nach)");
    hw_set_guest_alias(NULL, NULL, 0);
}

/* Folgeschritt Arbeitspaket 10: GPU-DisplayTransfer und Texturen aus
 * ausstehenden Zielen. Jede Folge laeuft zweimal: synchron (ohne
 * Zweitansicht: jedes Ergebnis sofort im Gast, wie master) und asynchron;
 * alle Gastbytes muessen gleich sein, und asynchron darf die Quelle nicht
 * gelesen werden (Seiten bleiben geschuetzt). */
#define AG_OUT  0x00070000u              /* Transferziel (eigene Seite) */
#define AG_FB2  0x00080000u              /* zweites Ziel (sampelt AG_TEX) */
#define AG_TEX  (FB - 512u)              /* RGB8 16x16 = 768 B, letzte 256 B im FB */

static int ag_noaccess(const unsigned char *p)
{
    MEMORY_BASIC_INFORMATION mbi;
    return VirtualQuery(p, &mbi, sizeof(mbi)) == sizeof(mbi) && mbi.Protect == PAGE_NOACCESS;
}

/* Quad ueber das ganze 16x16-Ziel AG_FB2, Textur 0 = AG_TEX (RGB8) ersetzt. */
static void ag_draw_tex(ArmCpu *c)
{
    static const HwVertex quad[6] = {
        {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 0.0f}, {0, 0}, {0, 0}}},
        {{ 1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 0.0f}, {0, 0}, {0, 0}}},
        {{ 1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 1.0f}, {0, 0}, {0, 0}}},
        {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 0.0f}, {0, 0}, {0, 0}}},
        {{ 1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 1.0f}, {0, 0}, {0, 0}}},
        {{-1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 1.0f}, {0, 0}, {0, 0}}},
    };
    HwDrawState st;
    hw_list_begin();
    hw_test_state(&st, c, AG_FB2, 0u);
    st.tex[0].enabled = 1;
    st.tex[0].offset = AG_TEX;
    st.tex[0].bytes = 16u * 16u * 3u;
    st.tex[0].format = 1u;                   /* RGB8 */
    st.tex[0].width = 16u;
    st.tex[0].height = 16u;
    st.tev_src[0] = 0x00030003u;             /* Replace(Texture0) */
    hw_begin_draw(&st);
    hw_triangles(quad, 6);
    hw_publish();
}

/* Eine Folge; async: mit Zweitansicht. out: FB, AG_OUT, AG_FB2 nach jedem
 * Schritt (je 3 KB), prot: Quelle bzw. FB noch geschuetzt (nur async). */
static void ag_run(ArmCpu *c, unsigned char *a, unsigned char *b, int async, uint32_t flags,
                   unsigned char *out, int *prot)
{
    static const uint32_t fl_out = 16u * 16u * 4u + 64u;
    uint32_t w[8], fw[8];
    int k;
    hw_set_guest_alias(async ? a : NULL, async ? b : NULL, async ? 0x400000u : 0u);
    for (k = 0; k < 768; k++) a[AG_TEX + k] = (unsigned char)(k * 37u + 11u);
    for (k = 0; k < 7; k++) prot[k] = 0;
    gpu_pica_reset();
    gpu_pica_set_render_hw(1);
    /* 1: Szene B ins FB, DisplayTransfer FB -> AG_OUT (flags). */
    memset(a + FB, 0, 1024);
    memset(a + DEPTH, 0xFF, 16 * 16 * 4);
    memset(a + AG_OUT, 0xCD, fl_out);
    memset(a + AG_FB2, 0, 1024);
    gpu_run_pica_list(c, LIST, scene_b(c));
    memset(w, 0, sizeof(w));
    w[1] = FB; w[2] = AG_OUT;
    w[3] = (16u << 16) | 16u; w[4] = (16u << 16) | 16u; w[5] = flags;
    gpu_gsp_display_transfer_cmd(c, w);
    prot[0] = ag_noaccess(a + AG_OUT);
    prot[1] = ag_noaccess(a + FB);
    memcpy(out, a + AG_OUT, fl_out);              /* async: Zugriffsverletzung */
    prot[2] = ag_noaccess(a + FB);                /* Quelle weiter ungelesen */
    /* 2: Textur, deren letzte Kachelzeile im (ausstehenden) FB liegt. */
    ag_draw_tex(c);
    prot[3] = ag_noaccess(a + FB);
    memcpy(out + 1024 + 64, a + AG_FB2, 1024);
    /* 3: FB geloescht (MemoryFill 0, verwirft das Ergebnis) und neu
       gezeichnet wie im Spiel je Halbbild, zwei Listen hintereinander (zweiter
       Stand desselben Eintrags), Textur erneut. */
    memset(fw, 0, sizeof(fw));
    fw[1] = FB; fw[2] = 0u; fw[3] = FB + 1024u; fw[7] = 0x201u;
    gpu_gsp_memory_fill_cmd(c, fw);
    gpu_run_pica_list(c, LIST, scene_b(c));
    gpu_run_pica_list(c, LIST, scene_a(c));
    ag_draw_tex(c);
    prot[4] = ag_noaccess(a + FB);
    memcpy(out + 2048 + 64, a + AG_FB2, 1024);
    /* 4: MemoryFill 0 ueber das FB verwirft das Ergebnis; die Textur muss
       danach die Fill-Bytes zeigen. Die alten Gastbytes unter dem Ergebnis
       sind ebenfalls 0 (Schritt 3): Hash und Teil-Upload sehen keine
       Aenderung, nur das Abmelden in pub_post erzwingt das Neudekodieren. */
    gpu_gsp_memory_fill_cmd(c, fw);
    ag_draw_tex(c);
    memcpy(out + 3072 + 64, a + AG_FB2, 1024);
    memcpy(out + 4096 + 64, a + FB, 1024);
    /* 5/6: MemoryFill ueber Anfang bzw. Ende eines ausstehenden Ergebnisses
       (pub_trim): danach Fill-Bytes vorn bzw. hinten, Rest das Ergebnis. */
    gpu_run_pica_list(c, LIST, scene_b(c));
    fw[1] = FB; fw[2] = 0x55667788u; fw[3] = FB + 512u;
    gpu_gsp_memory_fill_cmd(c, fw);
    prot[5] = ag_noaccess(a + FB + 1023);
    memcpy(out + 5120 + 64, a + FB, 1024);
    gpu_run_pica_list(c, LIST, scene_b(c));
    fw[1] = FB + 256u; fw[2] = 0x99AABBCCu; fw[3] = FB + 1024u;
    gpu_gsp_memory_fill_cmd(c, fw);
    memcpy(out + 6144 + 64, a + FB, 1024);
    /* 7 (Review 2a51b98): Textur aus der GPU-Kopie, das Ergebnis gelesen,
       dann MemoryFill zurueck auf genau die alten Gastbytes (0): Hash und
       Teil-Upload sehen keine Aenderung, die Textur darf das Ergebnis nicht
       behalten. */
    fw[1] = FB; fw[2] = 0u; fw[3] = FB + 1024u;
    gpu_gsp_memory_fill_cmd(c, fw);
    gpu_run_pica_list(c, LIST, scene_b(c));
    ag_draw_tex(c);
    hw_guest_access(a + FB, 1024u, 0, "test");
    gpu_gsp_memory_fill_cmd(c, fw);
    ag_draw_tex(c);
    memcpy(out + 7168 + 64, a + AG_FB2, 1024);
    /* 8 (Review 2a51b98): zweimal gestutzt, der zweite Fill schreibt die
       alten Bytes (0): Texturzeilen ausserhalb des neuen Fensters muessen die
       Fill-Bytes zeigen, nicht die GPU-Kopie. */
    gpu_gsp_memory_fill_cmd(c, fw);
    gpu_run_pica_list(c, LIST, scene_b(c));
    ag_draw_tex(c);
    fw[1] = FB; fw[2] = 0u; fw[3] = FB + 128u;
    gpu_gsp_memory_fill_cmd(c, fw);
    ag_draw_tex(c);
    fw[1] = FB + 128u; fw[2] = 0u; fw[3] = FB + 256u;
    gpu_gsp_memory_fill_cmd(c, fw);
    prot[6] = ag_noaccess(a + FB + 1023);
    ag_draw_tex(c);
    memcpy(out + 8192 + 64, a + AG_FB2, 1024);
    hw_guest_access(a, 0x400000u, 2, "test");     /* alles zurueck vor dem Umschalten */
    hw_set_guest_alias(NULL, NULL, 0);
}

static void test_async_gpu(void)
{
    enum { SZ = 0x400000, N = 9 * 1024 + 64 };
    static const struct { uint32_t flags; const char *name; } fv[] = {
        { 0x00001000u, "RGBA8 -> RGB8" },
        { 0x00000000u, "RGBA8 -> RGBA8" },
        { 0x00001001u, "RGB8 + Flip" },
        { 0x01002000u, "RGB565, 2x1-Mittelung" },
        { 0x02004001u, "RGBA4, 2x2-Mittelung + Flip" },
        { 0x00003000u, "RGB5A1" },
    };
    static unsigned char ref[N], got[N];
    HANDLE sec = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE | SEC_COMMIT,
                                    0, SZ, NULL);
    unsigned char *a = NULL, *b = NULL;
    ArmCpu c2;
    int prot[7], dummy[7], i;
    char msg[200];
    if (sec != NULL) {
        a = (unsigned char *)MapViewOfFile(sec, FILE_MAP_ALL_ACCESS, 0, 0, SZ);
        b = (unsigned char *)MapViewOfFile(sec, FILE_MAP_ALL_ACCESS, 0, 0, SZ);
    }
    check(a != NULL && b != NULL, "GPU-Transfer: Gastspeicher mit Zweitansicht");
    if (a == NULL || b == NULL) return;
    memset(&c2, 0, sizeof(c2));
    arm_cpu_init(&c2, a, SZ);
    for (i = 0; i < (int)(sizeof(fv) / sizeof(fv[0])); i++) {
        int t, tex_ok;
        memset(ref, 0, sizeof(ref));
        memset(got, 0, sizeof(got));
        ag_run(&c2, a, b, 0, fv[i].flags, ref, dummy);
        ag_run(&c2, a, b, 1, fv[i].flags, got, prot);
        snprintf(msg, sizeof(msg), "GPU-Transfer %s: Ziel geschuetzt, Quelle ungelesen, "
                 "erster Zugriff bitgleich", fv[i].name);
        check(prot[0] && prot[1] && prot[2] && any_nonzero(ref, 1024) &&
              memcmp(ref, got, 1024 + 64) == 0, msg);
        tex_ok = 1;
        for (t = 1; t <= 4; t++)
            if (memcmp(ref + t * 1024 + 64, got + t * 1024 + 64, 1024) != 0) tex_ok = 0;
        if (i == 0) {
            check(prot[3] && prot[4], "Textur ueber ausstehendem Ziel: Ziel bleibt ungelesen");
            check(tex_ok && any_nonzero(ref + 1024 + 64, 1024) &&
                      memcmp(ref + 1024 + 64, ref + 2048 + 64, 1024) != 0 &&
                      memcmp(ref + 2048 + 64, ref + 3072 + 64, 1024) != 0,
                  "Textur ueber ausstehendem Ziel: bitgleich (Staende, MemoryFill dazwischen)");
        } else if (!tex_ok) {
            check(0, "Textur ueber ausstehendem Ziel: bitgleich");
        }
        if (i == 0)
            check(prot[5] && memcmp(ref + 5120 + 64, got + 5120 + 64, 2048) == 0 &&
                      memcmp(ref + 5120 + 64, ref + 4096 + 64, 1024) != 0,
                  "MemoryFill ueber Anfang/Ende eines ausstehenden Ziels: Rest bleibt "
                  "ausstehend, bitgleich");
        if (i == 0) {
            check(memcmp(ref + 7168 + 64, got + 7168 + 64, 1024) == 0 &&
                      memcmp(ref + 7168 + 64, ref + 1024 + 64, 1024) != 0,
                  "Textur nach Lesen und MemoryFill auf die alten Bytes: bitgleich");
            check(prot[6] && memcmp(ref + 8192 + 64, got + 8192 + 64, 1024) == 0,
                  "Textur nach zweimaligem Stutzen (alte Bytes): bitgleich");
        }
    }
    UnmapViewOfFile(a);
    UnmapViewOfFile(b);
    CloseHandle(sec);
}

/* --- Texturen ueber verzoegerten DisplayTransfers (Arbeitspaket 13) ------
 * Szene B ins FB (ausstehendes RGBA8-Ergebnis), dann ein DisplayTransfer
 * aus dem FB (verzoegert: Eintrag ueber dem Ziel), dann eine Textur ueber
 * dem Transferziel (Fenster B in tex_overlay; im Spiel reicht eine
 * 512x1024-Textur in den Framebuffer eines verzoegerten Transfers). Fall
 * "Ziel + Transfer": DisplayTransfer FB -> FB+1024 (RGBA8), Textur 16x32
 * ueber beiden (Fenster A und B in einem Durchgang). Vergleich mit dem
 * synchronen Ablauf (ohne Zweitansicht: sofort gelesen, CPU-Transfer):
 * Texturergebnis und Transferziel bitgleich, Quelle und Ziel bleiben bis zum
 * ersten Zugriff ungelesen (geschuetzt). */
#define AX_OUT 0x00074000u                 /* Transferziel (eigene Seite) */

static void ax_draw_tex(ArmCpu *c, uint32_t off, uint32_t fmt, uint32_t th)
{
    static const HwVertex quad[6] = {
        {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 0.0f}, {0, 0}, {0, 0}}},
        {{ 1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 0.0f}, {0, 0}, {0, 0}}},
        {{ 1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 1.0f}, {0, 0}, {0, 0}}},
        {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 0.0f}, {0, 0}, {0, 0}}},
        {{ 1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 1.0f}, {0, 0}, {0, 0}}},
        {{-1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 1.0f}, {0, 0}, {0, 0}}},
    };
    HwDrawState st;
    hw_list_begin();
    hw_test_state(&st, c, AG_FB2, 0u);
    st.tex[0].enabled = 1;
    st.tex[0].offset = off;
    st.tex[0].bytes = 16u * th * (fmt == 0u ? 4u : 3u);
    st.tex[0].format = fmt;
    st.tex[0].width = 16u;
    st.tex[0].height = th;
    st.tev_src[0] = 0x00030003u;             /* Replace(Texture0) */
    hw_begin_draw(&st);
    hw_triangles(quad, 6);
    hw_publish();
}

typedef struct {
    uint32_t src, dst;      /* Offsets */
    uint32_t a3, a4, a5;    /* Eingangs-/Ausgangsgroesse, Flags */
    uint32_t tex, tfmt, th; /* Textur ueber dem Ziel */
    const char *name;
} AxCase;

/* out: Texturergebnis (1024 B), Transferziel (2048 B) */
static void ax_run(ArmCpu *c, unsigned char *a, unsigned char *b, int async, const AxCase *k,
                   unsigned char *out, int *prot)
{
    uint32_t w[8];
    int i;
    hw_set_guest_alias(async ? a : NULL, async ? b : NULL, async ? 0x400000u : 0u);
    gpu_pica_reset();
    gpu_pica_set_render_hw(1);
    memset(a + FB, 0, 1024);
    memset(a + FB + 1024, 0x5A, 1024);
    memset(a + DEPTH, 0xFF, 16 * 16 * 4);
    for (i = 0; i < 2048; i++) a[AX_OUT + i] = (unsigned char)(i * 29u + 7u);
    memset(a + AG_FB2, 0, 1024);
    gpu_run_pica_list(c, LIST, scene_b(c));
    memset(w, 0, sizeof(w));
    w[1] = k->src; w[2] = k->dst;
    w[3] = k->a3; w[4] = k->a4; w[5] = k->a5;
    gpu_gsp_display_transfer_cmd(c, w);
    prot[0] = ag_noaccess(a + k->dst);
    ax_draw_tex(c, k->tex, k->tfmt, k->th);
    prot[1] = ag_noaccess(a + k->dst) && ag_noaccess(a + FB);
    memcpy(out, a + AG_FB2, 1024);
    memcpy(out + 1024, a + k->dst, 2048);
    hw_guest_access(a, 0x400000u, 2, "test");     /* alles zurueck vor dem Umschalten */
    hw_set_guest_alias(NULL, NULL, 0);
}

static void test_async_xfer(void)
{
    enum { SZ = 0x400000 };
    static const AxCase cv[] = {
        { FB, AX_OUT, (16u << 16) | 16u, (16u << 16) | 16u, 0x00001001u, AX_OUT, 0u, 16u,
          "DisplayTransfer RGB8 + Flip (wie im Spiel)" },
        { FB, AX_OUT, (16u << 16) | 16u, (16u << 16) | 16u, 0x00000000u, AX_OUT, 1u, 16u,
          "DisplayTransfer RGBA8, Textur RGB8" },
        { FB, AX_OUT, (16u << 16) | 16u, (16u << 16) | 16u, 0x01002000u, AX_OUT, 0u, 16u,
          "DisplayTransfer RGB565, 2x1-Mittelung" },
        { FB, AX_OUT, (16u << 16) | 16u, (16u << 16) | 16u, 0x02004001u, AX_OUT, 0u, 16u,
          "DisplayTransfer RGBA4, 2x2-Mittelung + Flip" },
        { FB, AX_OUT, (16u << 16) | 16u, (16u << 16) | 16u, 0x00003000u, AX_OUT, 0u, 16u,
          "DisplayTransfer RGB5A1" },
        { FB, FB + 1024u, (16u << 16) | 16u, (16u << 16) | 16u, 0x00000000u, FB, 0u, 32u,
          "DisplayTransfer FB -> FB+1024, Textur ueber Ziel und Transfer" },
    };
    static unsigned char ref[3072], got[3072];
    HANDLE sec = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE | SEC_COMMIT,
                                    0, SZ, NULL);
    unsigned char *a = NULL, *b = NULL;
    ArmCpu c2;
    int prot[2], dummy[2], i;
    char msg[220];
    if (sec != NULL) {
        a = (unsigned char *)MapViewOfFile(sec, FILE_MAP_ALL_ACCESS, 0, 0, SZ);
        b = (unsigned char *)MapViewOfFile(sec, FILE_MAP_ALL_ACCESS, 0, 0, SZ);
    }
    check(a != NULL && b != NULL, "Transfer-Textur: Gastspeicher mit Zweitansicht");
    if (a == NULL || b == NULL) return;
    memset(&c2, 0, sizeof(c2));
    arm_cpu_init(&c2, a, SZ);
    for (i = 0; i < (int)(sizeof(cv) / sizeof(cv[0])); i++) {
        memset(ref, 0, sizeof(ref));
        memset(got, 0, sizeof(got));
        ax_run(&c2, a, b, 0, &cv[i], ref, dummy);
        ax_run(&c2, a, b, 1, &cv[i], got, prot);
        snprintf(msg, sizeof(msg), "Transfer-Textur %s: Ziel und Quelle bleiben ungelesen, "
                 "Textur und Transferziel bitgleich", cv[i].name);
        check(prot[0] && prot[1] && any_nonzero(ref, 1024) &&
                  memcmp(ref, got, sizeof(ref)) == 0, msg);
    }
    UnmapViewOfFile(a);
    UnmapViewOfFile(b);
    CloseHandle(sec);
}

static int tf_render(ArmCpu *c, int scale, int filt, unsigned char *guest,
                     unsigned char *hd, int hd_cap, int *w, int *h)
{
    hw_set_scale(scale);
    hw_set_texture_filter(filt);
    gpu_pica_reset();
    gpu_pica_set_render_hw(1);
    tf_draw(c);
    /* Erst ein DisplayTransfer macht das Ziel zum Bildschirminhalt; ab dann
       zeichnet der Renderer es zusaetzlich in interner Aufloesung. */
    hw_display_transfer(c->mem + FB, c->mem + TF_DISP, (16u << 16) | 16u,
                        (16u << 16) | 16u, 0u, 16u * 16u * 4u);
    tf_draw(c);
    memcpy(guest, c->mem + FB, 16 * 16 * 4);
    return hd == NULL || hw_surface_read(c->mem + FB, hd, hd_cap, w, h);
}

/* Mittlere Abweichung des Alphas (0..1) von der idealen Kante s + t = 8,5
 * (Flaechenanteil je Ausgabepixel, 8x8 Unterabtastungen) in den Zeilen
 * t 1..6 der Glyphe; dort laeuft die Treppe, ohne den Rechteckrand. */
static double tf_edge_err(const unsigned char *hd, int w)
{
    double err = 0.0;
    int n = 0, px, py;
    for (py = 4; py < 28; py++) {
        for (px = 0; px < 32; px++) {
            double cov = 0.0, a;
            int i, j;
            for (j = 0; j < 8; j++)
                for (i = 0; i < 8; i++) {
                    double s = (px + (i + 0.5) / 8.0) / 4.0;
                    double t = (py + (j + 0.5) / 8.0) / 4.0;
                    if (s + t >= 8.5) cov += 1.0 / 64.0;
                }
            a = hd[((size_t)py * w + px) * 4 + 3] / 255.0;
            err += fabs(a - cov);
            n++;
        }
    }
    return err / n;
}

static void test_texture_filter(ArmCpu *c)
{
    static unsigned char g1[1024], g4n[1024], g4x[1024], g4l[1024];
    static unsigned char hdn[64 * 64 * 4], hdx[64 * 64 * 4], hdl[64 * 64 * 4];
    int s, t, w = 0, h = 0, wx = 0, hx = 0, wl = 0, hl = 0, x, y;
    int blocky = 1, mid_n = 0, mid_x = 0, mid_l = 0, green = 0, halo = 0;
    double en, ex;

    for (t = 0; t < 16; t++)
        for (s = 0; s < 16; s++)
            tf_texel(c, s, t, s >= 8 ? 0x00FF00FFu
                              : (s + t >= 8 ? 0xFFFFFFFFu : 0xFF000000u));

    hw_texture_filter_sync(1);
    tf_render(c, 1, HW_TEXFILTER_NONE, g1, NULL, 0, NULL, NULL);
    check(tf_render(c, 4, HW_TEXFILTER_NONE, g4n, hdn, (int)sizeof(hdn), &w, &h) &&
              w == 64 && h == 64,
          "Texturfilter: Oberflaeche 64x64 bei Skala 4 lesbar");
    check(tf_render(c, 4, HW_TEXFILTER_XBRZ, g4x, hdx, (int)sizeof(hdx), &wx, &hx) &&
              wx == 64 && hx == 64,
          "Texturfilter: xbrz-Oberflaeche lesbar");
    check(tf_render(c, 4, HW_TEXFILTER_LINEAR, g4l, hdl, (int)sizeof(hdl), &wl, &hl) &&
              wl == 64 && hl == 64,
          "Texturfilter: linear-Oberflaeche lesbar");
    check(any_nonzero(g1, 1024) && memcmp(g1, g4n, 1024) == 0 &&
              memcmp(g1, g4x, 1024) == 0 && memcmp(g1, g4l, 1024) == 0,
          "Texturfilter: Gastbild bitgleich (Skala 1, Skala 4 none/xbrz/linear)");

    for (y = 0; y < 64; y++)
        for (x = 0; x < 32; x++) {
            const unsigned char *pn = hdn + ((size_t)y * 64 + x) * 4;
            const unsigned char *pb = hdn + ((size_t)(y & ~3) * 64 + (x & ~3)) * 4;
            const unsigned char *px = hdx + ((size_t)y * 64 + x) * 4;
            const unsigned char *pl = hdl + ((size_t)y * 64 + x) * 4;
            if (memcmp(pn, pb, 4) != 0) blocky = 0;
            if (pn[3] != 0 && pn[3] != 255) mid_n++;
            if (px[3] != 0 && px[3] != 255) mid_x++;
            if (pl[3] != 0 && pl[3] != 255) mid_l++;
            /* Gruen nur aus dem Nachbarn moeglich (Glyphe weiss/transparent) */
            if ((int)px[1] - (int)px[2] > 8 || (int)pl[1] - (int)pl[2] > 8) green++;
            /* roter Saum: sichtbares Pixel mit Rot deutlich ueber Gruen/Blau */
            if ((px[3] > 0 && (int)px[0] - (int)px[1] > 8) ||
                (pl[3] > 0 && (int)pl[0] - (int)pl[1] > 8)) halo++;
        }
    en = tf_edge_err(hdn, 64);
    ex = tf_edge_err(hdx, 64);
    printf("     Texturfilter: Zwischenalpha none=%d xbrz=%d linear=%d, "
           "Kantenfehler none=%.4f xbrz=%.4f, Gruen=%d Saum=%d\n",
           mid_n, mid_x, mid_l, en, ex, green, halo);
    check(blocky && mid_n == 0, "Texturfilter none: 4x4-Bloecke wie bisher");
    check(mid_x > 0 && mid_l > 0, "Texturfilter: glatte Kante (Zwischenwerte) mit xbrz/linear");
    check(ex < 0.5 * en, "Texturfilter xbrz: Kante naeher an der Geraden als die Treppe");
    check(green == 0, "Texturfilter: kein Bluten aus dem Nachbarn im Atlas");
    check(halo == 0, "Texturfilter: kein Farbsaum aus transparenten Texeln");
    /* Verlangt das Spiel lineare Vergroesserung, die Textur erscheint nativ
       aber 1:1 (Schrift), gilt trotzdem der gewaehlte Filter. */
    {
        static unsigned char gm[1024], hdm[64 * 64 * 4];
        int wm = 0, hm = 0;
        g_tf_mag = 1u;
        tf_render(c, 4, HW_TEXFILTER_XBRZ, gm, hdm, (int)sizeof(hdm), &wm, &hm);
        g_tf_mag = 0u;
        check(memcmp(gm, g1, 1024) == 0 && memcmp(hdm, hdx, sizeof(hdm)) == 0,
              "Texturfilter: Spiel-Linearfilter bei nativ 1:1 -> xbrz wie gewaehlt");
    }
    hw_set_texture_filter(HW_TEXFILTER_NONE);
    hw_set_scale(1);
}

int main(int argc, char **argv) {
    static unsigned char mem[0x400000];   /* Szene X2: 240x400-Ziel ab 0x200000 */
    ArmCpu c;
    int i;

    memset(&c, 0, sizeof(c));
    memset(mem, 0, sizeof(mem));
    arm_cpu_init(&c, mem, sizeof(mem));
    gpu_pica_set_raster_threads(0);

    if (!hw_init(argc > 1 && strcmp(argv[1], "--warp") == 0 ? "warp" : NULL)) {
        printf("FEHL D3D11-Device konnte nicht erzeugt werden\n");
        return 1;
    }
    printf("D3D11-Treiber: %s\n", hw_driver_name());
    test_cov_spans();

    /* Referenzlauf Software, dann Hardware; Szenen decken Viewport,
       konstante/vertexgefaerbte Dreiecke, Tiefentest, RGB565 und Scissor ab. */
    scene_case(&c, "Szene A: konstantes Rot, RGBA8", scene_a, 0u, 0, 16, 16, 8);
    scene_case(&c, "Szene B: Vertexfarben, RGBA8", scene_b, 0u, 0, 16, 16, 12);
    scene_case(&c, "Szene C: Tiefentest, RGBA8", scene_c, 0u, 0, 16, 16, 12);
    scene_case(&c, "Szene D: konstantes Gruen, RGB565", scene_d, 3u, 0, 16, 16, 8);
    scene_case(&c, "Szene E: Scissor Include, RGBA8", scene_e, 0u, 0, 16, 16, 16);
    scene_case(&c, "Szene F: Textur RGBA8 modulate, RGBA8", scene_f, 0u, 0, 16, 16, 32);
    scene_case(&c, "Szene G: zwei Texturen Dot3, RGBA8", scene_g, 0u, 0, 16, 16, 32);
    scene_case(&c, "Szene H: ClampToBorder + Alpha-Test, RGBA8", scene_h, 0u, 0, 16, 16, 48);
    scene_case(&c, "Szene I: I8-Textur, RGBA8", scene_i, 0u, 0, 16, 16, 32);
    scene_case(&c, "Szene J: Alpha-Blending, RGBA8", scene_j, 0u, 0, 16, 16, 16);
    scene_case(&c, "Szene K: LogicOp Xor, RGBA8", scene_k, 0u, 0, 16, 16, 16);
    scene_case(&c, "Szene L: Farbmaske R+A, RGBA8", scene_l, 0u, 0, 16, 16, 16);
    scene_case(&c, "Szene M: Stencil Equal, D24S8", scene_m, 0u, 3, 16, 16, 16);
    scene_case(&c, "Szene N: Fog, RGBA8", scene_n, 0u, 0, 16, 16, 16);
    scene_case(&c, "Szene O: Min + Konstantfarben-Blend", scene_o, 0u, 0, 16, 16, 16);
    scene_case(&c, "Szene P: Texturwechsel in einer Liste", scene_p, 0u, 0, 16, 16, 32);
    scene_case(&c, "Szene Q: Tiefe aus dem Gast geladen", scene_q, 0u, 0, 16, 16, 16);
    scene_case(&c, "Szene R: Tiefenziel ohne Schreiben", scene_r, 0u, 2, 16, 16, 16);
    {
        /* Laden per Clear: unberuehrte Pixel muessen exakt der Fuellwert sein. */
        int keep_tol = g_tol;
        g_tol = 0;
        scene_case(&c, "Szene Z: gefuelltes Ziel (Clear), D24S8 Less + Stencil",
                   scene_z, 0u, 3, 16, 16, 16);
        g_tol = keep_tol;
    }

    /* M9-Bildvergleich (docs/GAME_NOTES.md): exakt, ohne Kantenbudget. */
    g_tol = 0;
    scene_case(&c, "Szene X0: 3 Alpha-Blend-Ebenen, PICA-Ganzzahlrundung",
               scene_x0, 0u, 0, 16, 16, 0);
    scene_case(&c, "Szene X1: Kanten auf halben Pixeln (1/16-Einrasten)",
               scene_x1, 0u, 0, 16, 16, 0);
    g_tol = 1;
    {
        /* Szene X2: exakte Texelgrenzen. Mathematisch trifft jede
           Pixelmitte u*w = 2x+1 bzw. v*h = 2y+1; der Software-Pfad liegt mit
           float32-Baryzentren je nach Dreieck mal auf k, mal auf k - ulp
           (gemessen: in einem der beiden Dreiecke ist die Zeile um eins
           versetzt) und ist hier deshalb keine Referenz. Geprueft wird, dass
           der Hardware-Pfad in beiden Dreiecken dieselbe, exakte Wahl trifft
           (vor dem Fix: Spalten 2x statt 2x+1 = ganze Ebene versetzt). */
        static unsigned char swb[240 * 400 * 4], hwb[240 * 400 * 4];
        int x, y, k, bad_hw = 0, off_sw = 0;
        char msg[200];
        for (k = 0; k < 2; k++) {
            uint32_t size;
            gpu_pica_reset();
            gpu_pica_set_render_hw(k);
            memset(c.mem + X2_FB, 0, sizeof(swb));
            size = scene_x2(&c);
            gpu_run_pica_list(&c, LIST, size);
            memcpy(k ? hwb : swb, c.mem + X2_FB, sizeof(swb));
        }
        for (y = 0; y < 400; y++) {
            for (x = 0; x < 240; x++) {
                uint32_t o = morton_off(x, y, 4u) + (uint32_t)(y & ~7) * 240u * 4u;
                /* Spalte s = u*w = 2x + 1; Texturzeilen liegen von oben
                   im Speicher: Zeile 1023 - (224 + 2y' + 1) mit der von
                   unten gezaehlten Zeile y' = 399 - y ergibt 2y. */
                int want = x2_texel(2 * x + 1, 2 * y);
                if (hwb[o + 3] != want) bad_hw++;
                if (swb[o + 3] != want) off_sw++;
            }
        }
        printf("     Szene X2: HW %d/96000 Pixel abweichend vom exakten Texel, "
               "SW %d/96000 (float-Rauschen an der Grenze)\n", bad_hw, off_sw);
        snprintf(msg, sizeof(msg), "Szene X2: 2:1-Verkleinerung, Pixelmitte auf "
                 "Texelgrenze: D3D11 (%s) waehlt ueberall den exakten Texel", hw_driver_name());
        check(bad_hw == 0, msg);
    }

    /* Fragment-Lighting auf der GPU gegen p_compute_fragments (Software):
       Toleranz 2 LSB je Kanal (Begruendung bei g_tol), Budget fuer
       groessere Abweichungen 8 von 1024 Pixeln. */
    g_tol = 2;
    scene_case(&c, "Szene L0: Lighting Figur (TEV 0x03210321, D16, cfg1 FF7FFFFF)",
               scene_lit0, 0u, 0, 32, 32, 8);
    scene_case(&c, "Szene L1: Lighting D0/D1/RR/RG/RB, 2 Lichter, Distanz",
               scene_lit1, 0u, 0, 32, 32, 8);
    scene_case(&c, "Szene L2: Lighting Spot + Fresnel-Alpha, Two-Sided",
               scene_lit2, 0u, 0, 32, 32, 8);
    scene_case(&c, "Szene L3: Lighting NormalMap + Schatten",
               scene_lit3, 0u, 0, 32, 32, 8);
    scene_case(&c, "Szene L4: Lighting TangentMap + CP (config 8)",
               scene_lit4, 0u, 0, 32, 32, 8);
    /* Shader-Blending (Alpha Max mit DstAlpha) ueber zwei sich
       ueberlappende Gitter: die Dreiecke werden gebuendelt, ein Batch darf
       aber keine Pixel doppelt enthalten (Momentaufnahme je Batch). */
    scene_case(&c, "Szene L5: Lighting + Blend Max/DstAlpha, Ueberlappung",
               scene_lit5, 0u, 0, 32, 32, 8);
    g_tol = 1;
    /* Tiefe Ueberlappung: jedes Vollbild-Dreieck liest das Ergebnis aller
       vorherigen (ein Batch je Ueberschneidung, Momentaufnahme je Batch). */
    {
        /* Viele D3D-Draws in einer Liste: die Befehle gehen alle 32 Draws
           vorzeitig an die GPU (ID3D11DeviceContext::Flush); das Bild muss
           trotzdem dem Software-Pfad entsprechen. */
        unsigned long long b0, s0, b1, s1;
        char msg[160];
        hw_submit_stats(&b0, &s0);
        scene_case(&c, "Szene S: Shader-Blending, 42 Vollbild-Dreiecke + Quadranten",
                   scene_s, 0u, 0, 32, 32, 16);
        hw_submit_stats(&b1, &s1);
        snprintf(msg, sizeof(msg), "Szene S: %llu D3D-Draws, %llu vorzeitige Uebergaben an die GPU",
                 b1 - b0, s1 - s0);
        check(b1 - b0 >= 32u && s1 - s0 >= 1u, msg);
    }
    /* Schichten: Ergebnis wie Einzel-Draws (Toleranz 0), aber deutlich
       weniger D3D-Draws als ueberlappende Dreiecke. */
    {
        unsigned long long b0, s0, b1, s1;
        char msg[160];
        int keep_tol = g_tol;
        g_tol = 0;
        hw_submit_stats(&b0, &s0);
        scene_case(&c, "Szene Y: Schichten, 48 ueberlappende Alpha-Rechtecke",
                   scene_y, 0u, 0, 32, 32, 0);
        hw_submit_stats(&b1, &s1);
        g_tol = keep_tol;
        snprintf(msg, sizeof(msg), "Szene Y: %llu D3D-Draws fuer %d Dreiecke (Schichten)",
                 b1 - b0, SCENE_Y_QUADS * 2);
        check(b1 - b0 >= 2u && b1 - b0 < (unsigned long long)SCENE_Y_QUADS, msg);
    }
    /* D16-Tiefe der Figurenszene: beide Bytes wie p_depth_set. */
    {
        static unsigned char col[32 * 32 * 4], sd[32 * 32 * 2], hd[32 * 32 * 2];
        int k, diff = 0, maxd = 0, written = 0;
        render(&c, scene_lit0, 0, col, sizeof(col), 0u, 0, 32, 32);
        memcpy(sd, c.mem + DEPTH, sizeof(sd));
        render(&c, scene_lit0, 1, col, sizeof(col), 0u, 0, 32, 32);
        memcpy(hd, c.mem + DEPTH, sizeof(hd));
        for (k = 0; k < 32 * 32; k++) {
            int zs = sd[2 * k] | (sd[2 * k + 1] << 8);
            int zh = hd[2 * k] | (hd[2 * k + 1] << 8);
            int d = zs > zh ? zs - zh : zh - zs;
            if (zs != 0xFFFF) written++;
            if (d > 1) diff++;
            if (d > maxd) maxd = d;
        }
        printf("     D16-Tiefe L0: %d Werte geschrieben, %d weichen > 1 ab (max %d)\n",
               written, diff, maxd);
        check(written > 0 && diff <= 24, "D16-Tiefe Hardware wie Software (2 Byte)");
    }

    /* Stencil-Bytes muessen wie im Software-Pfad geschrieben werden. */
    {
        static unsigned char sd[16 * 16 * 4], hd[16 * 16 * 4], col[16 * 16 * 4];
        int diff = 0, k;
        render(&c, scene_m, 0, col, sizeof(col), 0u, 3, 16, 16);
        memcpy(sd, c.mem + DEPTH, sizeof(sd));
        render(&c, scene_m, 1, col, sizeof(col), 0u, 3, 16, 16);
        memcpy(hd, c.mem + DEPTH, sizeof(hd));
        for (k = 0; k < 16 * 16 * 4; k += 4)
            if (sd[k + 3] != hd[k + 3]) diff++;
        printf("     Stencil-Bytes: %d Abweichungen Software/Hardware\n", diff);
        check(diff == 0, "Stencil-Rueckschreiben identisch zum Software-Pfad");
    }

    /* Tiefenpuffer muss nach dem Hardware-Draw geschrieben sein. */
    {
        unsigned char swd[16 * 16 * 4], hwd[16 * 16 * 4];
        int nz_sw = 0, nz_hw = 0, k;
        render(&c, scene_c, 0, swd, 16 * 16 * 4, 0u, 0, 16, 16);
        memcpy(swd, c.mem + DEPTH, sizeof(swd));
        render(&c, scene_c, 1, hwd, 16 * 16 * 4, 0u, 0, 16, 16);
        memcpy(hwd, c.mem + DEPTH, sizeof(hwd));
        for (k = 0; k < 16 * 16 * 4; k++) {
            if (swd[k] != 0xFF) nz_sw++;
            if (hwd[k] != 0xFF) nz_hw++;
        }
        printf("     Tiefenpuffer: Software %d Bytes geschrieben, Hardware %d\n",
               nz_sw, nz_hw);
        check(nz_hw > 0, "Hardware-Pfad schreibt den Tiefenpuffer zurueck");
    }

    /* --- Review-Faelle: Zielerzeugung, Invalidierung, Readback, Cache ---- */
    {
        HwDrawState st, bad;
        unsigned long long d0 = 0, f0 = 0, d1 = 0, f1 = 0;
        unsigned long long u0, u1, g0, g1, dw0, dw1;
        uint32_t fw[8];
        int size;
        static unsigned char before[16 * 16 * 4];

        /* (1) create_targets scheitert (Breite 0): kein Zustand darf
           stehenbleiben, hw_flush_to_guest darf nicht auf NULL zeigen. */
        hw_test_state(&bad, &c, FB, 0xFF0000FFu);
        bad.color_width = 0u;
        check(hw_begin_draw(&bad) == 0, "create_targets-Fehler wird gemeldet");
        check(hw_flush_to_guest() == 0, "Flush nach fehlgeschlagenem Ziel ist sicher");

        /* (2a) Vor einer GX-Operation muessen ausstehende HW-Ergebnisse ins
           Gast-VRAM geschrieben werden. */
        memset(c.mem + FB, 0, 16 * 16 * 4);
        memset(c.mem + FILL, 0, 0x200);
        hw_test_state(&st, &c, FB, 0xFF0000FFu);
        check(hw_begin_draw(&st) != 0, "HW-Ziel fuer direkten Draw");
        hw_triangles(g_hw_tri, 3);
        memset(fw, 0, sizeof(fw));
        fw[1] = FILL; fw[2] = 0x11223344u; fw[3] = FILL + 0x100u; fw[7] = 0x101u;
        gpu_gsp_memory_fill_cmd(&c, fw);
        check(any_nonzero(c.mem + FB, 16 * 16 * 4),
              "GX-MemoryFill sichert vorher ausstehende HW-Ergebnisse");
        check(c.mem[FILL] == 0x44u && c.mem[FILL + 1] == 0x33u,
              "GX-MemoryFill schreibt danach den Gastpuffer");

        /* (2b) Hat der Gast selbst geschrieben, darf der veraltete GPU-Stand
           nicht zurueckgeschrieben werden (CPU-/Y2R-Schreibzugriff). */
        memset(c.mem + FB, 0, 16 * 16 * 4);
        check(hw_begin_draw(&st) != 0, "HW-Ziel erneut gebunden");
        hw_triangles(g_hw_tri, 3);
        memset(c.mem + FB, 0x5A, 16 * 16 * 4);
        hw_invalidate_guest();
        check(hw_flush_to_guest() == 0, "nach Gast-Schreibzugriff kein Readback");
        check(c.mem[FB] == 0x5Au && c.mem[FB + 100] == 0x5Au,
              "Gast-Schreibzugriff bleibt unveraendert");

        /* (5) HW-Rueckschreiben erhoeht die Texturgeneration. */
        g0 = gpu_pica_tex_generation();
        check(hw_begin_draw(&st) != 0, "HW-Ziel fuer Generationstest");
        hw_triangles(g_hw_tri, 3);
        hw_flush_to_guest();
        g1 = gpu_pica_tex_generation();
        check(g1 > g0, "HW-Rueckschreiben erhoeht die Texturgeneration");

        /* (6) Zwei Draws in einer Liste: genau ein Readback am Listenende
           (kein vollstaendiger GPU->CPU-Transfer je Draw). */
        gpu_pica_reset();
        gpu_pica_set_render_hw(1);
        memset(c.mem + FB, 0, 16 * 16 * 4);
        size = (int)scene_p(&c);
        hw_stats(&d0, &f0);
        u0 = hw_texture_uploads();
        gpu_run_pica_list(&c, LIST, (uint32_t)size);
        hw_stats(&d1, &f1);
        u1 = hw_texture_uploads();
        check(d1 - d0 >= 2, "Szene P fuehrt zwei Draws aus");
        check(f1 - f0 <= 1, "hoechstens ein Readback je Kommandoliste");
        check(u1 - u0 <= 2, "Texturcache dekodiert je Draw hoechstens eine neue Textur");
        /* (3b) Ohne Tiefen-/Stencil-Schreiben bleibt das Gast-Tiefenziel
           unangetastet (kein D24-Roundtrip, kein Readback). */
        gpu_pica_reset();
        gpu_pica_set_render_hw(1);
        memset(c.mem + FB, 0, 16 * 16 * 4);
        size = (int)scene_r(&c);
        memcpy(before, c.mem + DEPTH, sizeof(before));
        dw0 = hw_depth_writes();
        gpu_run_pica_list(&c, LIST, (uint32_t)size);
        dw1 = hw_depth_writes();
        check(dw1 == dw0, "kein Tiefen-Readback ohne Tiefen-Schreiben");
        check(memcmp(before, c.mem + DEPTH, sizeof(before)) == 0,
              "D24-Gastpuffer bleibt ohne Tiefen-Schreiben unveraendert");
    }


    /* (E2) CPU-Schreibzugriff der Gast-CPU zwischen zwei Kommandolisten:
       der zweite HW-Draw muss das Ziel aus dem Gast neu laden, sonst
       ueberschreibt der Flush den CPU-Wert mit dem alten D3D-Stand. */
    {
        uint32_t size, offl, offr;
        offl = morton_off(2, 7, 4u);
        offr = morton_off(12, 7, 4u);
        gpu_pica_reset();
        gpu_pica_set_render_hw(1);
        memset(c.mem + FB, 0, 16 * 16 * 4);
        size = scene_half(&c, 0);
        gpu_run_pica_list(&c, LIST, size);
        memset(c.mem + FB, 0x5A, 16 * 16 * 4);
        size = scene_half(&c, 1);
        gpu_run_pica_list(&c, LIST, size);
        check(c.mem[FB + offl] == 0x5A && c.mem[FB + offl + 1] == 0x5A &&
              c.mem[FB + offl + 2] == 0x5A && c.mem[FB + offl + 3] == 0x5A,
              "CPU-Schreibzugriff zwischen zwei Listen bleibt erhalten");
        check(c.mem[FB + offr + 3] == 0x10,
              "zweite Liste zeichnet in das neu geladene Ziel");
    }

    /* (E5) Textur aendert sich zwischen zwei Kommandolisten: der zweite Draw
       muss die neuen Gastbytes sampeln. Der Byte-Hash laeuft einmal pro Liste
       je Textur, ein Warmlauf-Cache darf den Wechsel nicht verschlucken. */
    {
        static unsigned char hwb[16 * 16 * 4], swb[16 * 16 * 4];
        uint32_t sz;
        int bad, one, edge, first;

        /* Hardware: Liste 1 mit Seed 1, dann Gasttextur auf Seed 2 aendern. */
        gpu_pica_reset();
        gpu_pica_set_render_hw(1);
        memset(c.mem + FB, 0, 16 * 16 * 4);
        sz = scene_f(&c);
        gpu_run_pica_list(&c, LIST, sz);
        fill_tex_rgba8(&c, TEX0, 2);
        memset(c.mem + FB, 0, 16 * 16 * 4);
        sz = scene_tex_cmd(&c);
        gpu_run_pica_list(&c, LIST, sz);
        memcpy(hwb, c.mem + FB, sizeof(hwb));

        /* Software-Referenz mit genau diesen Gastbytes. */
        gpu_pica_reset();
        gpu_pica_set_render_hw(0);
        memset(c.mem + FB, 0, 16 * 16 * 4);
        fill_tex_rgba8(&c, TEX0, 2);
        sz = scene_tex_cmd(&c);
        gpu_run_pica_list(&c, LIST, sz);
        memcpy(swb, c.mem + FB, sizeof(swb));

        bad = compare_pixels(swb, hwb, (int)sizeof(swb), 4, &one, &edge, &first);
        if (bad > 0)
            printf("     Texturwechsel: %d Pixel >1 LSB (erster %d), %d Kantenpixel\n",
                   bad, first, edge);
        check(bad <= 32, "Texturinhalt zwischen zwei Listen wird neu gesampelt");
    }

    /* (E6) Teil-Upload: 8x32-Textur (4 Kachelzeilen), zwischen zwei Listen
       aendert sich nur Kachelzeile 2. Der Upload darf nur diese Zeile
       ersetzen; das Bild muss der Software-Referenz mit den neuen Gastbytes
       entsprechen (alte und neue Zeilen). */
    {
        static unsigned char hwb[8 * 32 * 4], swb[8 * 32 * 4];
        unsigned long long p0 = hw_texture_partial_uploads();
        uint32_t sz;
        int bad, one, edge, first, r;

        gpu_pica_reset();
        gpu_pica_set_render_hw(1);
        for (r = 0; r < 4; r++) fill_tex_rgba8(&c, TEX0 + (uint32_t)r * 256u, 4 + r);
        memset(c.mem + FB, 0, 8 * 32 * 4);
        sz = scene_tex_tall(&c);
        gpu_run_pica_list(&c, LIST, sz);
        fill_tex_rgba8(&c, TEX0 + 2u * 256u, 1);
        memset(c.mem + FB, 0, 8 * 32 * 4);
        sz = scene_tex_tall(&c);
        gpu_run_pica_list(&c, LIST, sz);
        memcpy(hwb, c.mem + FB, sizeof(hwb));

        gpu_pica_reset();
        gpu_pica_set_render_hw(0);
        memset(c.mem + FB, 0, 8 * 32 * 4);
        sz = scene_tex_tall(&c);
        gpu_run_pica_list(&c, LIST, sz);
        memcpy(swb, c.mem + FB, sizeof(swb));

        bad = compare_pixels(swb, hwb, (int)sizeof(swb), 4, &one, &edge, &first);
        if (bad > 0)
            printf("     Teil-Upload: %d Pixel >1 LSB (erster %d), %d Kantenpixel\n",
                   bad, first, edge);
        check(any_nonzero(swb, (int)sizeof(swb)) && bad == 0,
              "Teil-Upload: geaenderte Kachelzeile neu, uebrige wie zuvor");
        check(hw_texture_partial_uploads() == p0 + 1u,
              "Teil-Upload: genau ein Box-Upload fuer die eine geaenderte Kachelzeile");
    }

    /* (E7) RGBA8-Direktdekoder und Zeilenbereiche gegen gpu_pica_decode_texel
       fuer alle 14 Formate mit Zufallsbytes. */
    {
        static unsigned char srcb[32 * 32 * 4], ref[32 * 32 * 4], got[32 * 32 * 4];
        unsigned seed = 777u;
        int fmt, i, bad = 0;
        for (i = 0; i < (int)sizeof(srcb); i++) {
            seed = seed * 1103515245u + 12345u;
            srcb[i] = (unsigned char)(seed >> 16);
        }
        for (fmt = 0; fmt < 14; fmt++) {
            uint32_t ts = gpu_pica_tex_tile_size((uint32_t)fmt), tx, ty, k;
            for (ty = 0; ty < 4u; ty++)
                for (tx = 0; tx < 4u; tx++)
                    for (k = 0; k < 64u; k++) {
                        unsigned char px[4];
                        gpu_pica_decode_texel(srcb + (ty * 4u + tx) * ts, (uint32_t)fmt,
                                              k & 7u, k >> 3, px);
                        memcpy(ref + (((ty * 8u + (k >> 3)) * 32u) + tx * 8u + (k & 7u)) * 4u,
                               px, 4);
                    }
            hw_tex_decode_rows(srcb, (uint32_t)fmt, 32u, 0u, 4u, got);
            if (memcmp(ref, got, sizeof(ref)) != 0) bad++;
            /* nur Kachelzeilen 1..2: muss die Zeilen 8..23 der Referenz ergeben */
            memset(got, 0, sizeof(got));
            hw_tex_decode_rows(srcb, (uint32_t)fmt, 32u, 1u, 3u, got);
            if (memcmp(ref + 8u * 32u * 4u, got, 16u * 32u * 4u) != 0) bad++;
        }
        check(bad == 0, "Textur-Dekoder (RGBA8 direkt, Zeilenbereiche) == gpu_pica_decode_texel");
    }

    /* (E3) D24 ueber D32_FLOAT: Laden und Rueckschreiben ohne Draw muss
       bitgleich sein (keine 1-LSB-Drift durch den Float-Umweg). */
    {
        HwDrawState st;
        static unsigned char d0[16 * 16 * 4], d1[16 * 16 * 4];
        int x, y;
        for (y = 0; y < 16; y++) {
            int yp = 15 - y;
            for (x = 0; x < 16; x++) {
                uint32_t off = morton_off(x, yp, 3u) +
                               (uint32_t)(yp & ~7) * 16u * 3u;
                uint32_t z = ((uint32_t)(x * 16 + y) * 2654435761u) & 0xFFFFFFu;
                unsigned char *p = c.mem + ((DEPTH + off) & 0x1FFFFFFFu);
                if (x == 0 && y == 0) z = 0xFFFFFFu;
                if (x == 1 && y == 0) z = 0x000001u;
                p[0] = (unsigned char)(z & 0xFFu);
                p[1] = (unsigned char)((z >> 8) & 0xFFu);
                p[2] = (unsigned char)((z >> 16) & 0xFFu);
            }
        }
        memcpy(d0, c.mem + DEPTH, 16 * 16 * 3);
        hw_test_state(&st, &c, FB, 0xFF0000FFu);
        st.depth_mem = c.mem + DEPTH;
        st.depth_size = (uint32_t)c.mem_size - DEPTH;
        st.depth_format = 2u;              /* D24 */
        st.depth_test = 0;
        st.depth_write = 1;
        check(hw_begin_draw(&st) != 0, "D24-Ziel fuer Bitgenauigkeit");
        hw_triangles(g_hw_off, 3);         /* setzt depth_dirty, kein Pixel */
        hw_flush_to_guest();
        memcpy(d1, c.mem + DEPTH, 16 * 16 * 3);
        check(memcmp(d0, d1, 16 * 16 * 3) == 0,
              "D24 laden+zurueckschreiben bitgleich (ohne Draw)");
    }

    /* (E1) Render-to-Texture: der erste Draw nach einem Zielwechsel muss die
       soeben gerenderte Textur neu hochladen. hw_begin_draw liest die
       Texturgeneration deshalb erst NACH dem Flush des alten Ziels; ohne den
       Fix samplet dieser Draw den alten Cache-Stand (hier: Null statt Farbe). */
    {
        HwDrawState st;
        static const HwVertex quad[6] = {
            {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 0.0f}, {0, 0}, {0, 0}}},
            {{ 1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 0.0f}, {0, 0}, {0, 0}}},
            {{ 1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 1.0f}, {0, 0}, {0, 0}}},
            {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 0.0f}, {0, 0}, {0, 0}}},
            {{ 1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 1.0f}, {0, 0}, {0, 0}}},
            {{-1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 1.0f}, {0, 0}, {0, 0}}},
        };
        HwDrawState stc, stb;
        int i;

        gpu_pica_reset();
        gpu_pica_set_render_hw(1);
        memset(c.mem + FB, 0, 16 * 16 * 4);
        memset(c.mem + RTTDST, 0, 16 * 16 * 4);

        hw_test_state(&st, &c, FB, 0u);
        st.tex[0].enabled = 1;
        st.tex[0].offset = FB;
        st.tex[0].bytes = 16u * 16u * 4u;
        st.tex[0].format = 0u;
        st.tex[0].width = 16u;
        st.tex[0].height = 16u;
        st.tex[0].wrap_s = 2u;
        st.tex[0].wrap_t = 2u;
        st.tex[0].type = 0u;
        st.tev_src[0] = 0x00030003u;         /* Replace(Texture0) */
        st.tev_ops[0] = 0u;
        check(hw_begin_draw(&st) != 0, "RTT: Texturziel gebunden");
        hw_triangles(quad, 6);               /* Cache-Slot mit Nullinhalt */

        stc = st;
        stc.tev_src[0] = 0x000E000Eu;        /* Replace(Constant) */
        stc.tev_cst[0] = 0x80402010u;
        check(hw_begin_draw(&stc) != 0, "RTT: konstante Farbe in das Ziel");
        hw_triangles(quad, 6);

        stb = st;
        stb.color_mem = c.mem + RTTDST;
        stb.color_size = (uint32_t)c.mem_size - RTTDST;
        check(hw_begin_draw(&stb) != 0, "RTT: Zielwechsel nach dem Rendern");
        hw_triangles(quad, 6);
        hw_flush_to_guest();
        i = (int)morton_off(8, 7, 4u);
        {
            const unsigned char *px = c.mem + RTTDST + i;
            printf("     RTT-Pixel: %02X%02X%02X%02X (erwartet 80402010)\n",
                   px[0], px[1], px[2], px[3]);
            check(px[0] == 0x80u && px[1] == 0x40u && px[2] == 0x20u &&
                  px[3] == 0x10u,
                  "Render-to-Texture samplet das gerade gerenderte Ziel");
        }
    }

    /* (R6) Generation je Cache-Eintrag: in einer Kommandoliste sampelt ein
       Draw Textur A, dann wird in A gerendert, nach dem Zielwechsel (Flush,
       Generation+1) bindet ein Draw nur B, danach wieder A. Mit einer
       globalen "Generation gesehen"-Marke hat der B-Draw die neue
       Generation verbraucht und A wird mit altem Inhalt gesampelt. */
    {
        static const HwVertex quad[6] = {
            {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 0.0f}, {0, 0}, {0, 0}}},
            {{ 1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 0.0f}, {0, 0}, {0, 0}}},
            {{ 1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 1.0f}, {0, 0}, {0, 0}}},
            {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 0.0f}, {0, 0}, {0, 0}}},
            {{ 1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 1.0f}, {0, 0}, {0, 0}}},
            {{-1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 1.0f}, {0, 0}, {0, 0}}},
        };
        HwDrawState sa, sr, sb;
        const unsigned char *px;

        gpu_pica_reset();
        gpu_pica_set_render_hw(1);
        memset(c.mem + FB, 0, 16 * 16 * 4);
        memset(c.mem + RTTDST, 0, 16 * 16 * 4);
        fill_tex_rgba8(&c, TEX1, 2);

        hw_test_state(&sa, &c, FB, 0u);
        sa.tex[0].enabled = 1;
        sa.tex[0].offset = RTTDST;           /* A */
        sa.tex[0].bytes = 16u * 16u * 4u;
        sa.tex[0].format = 0u;
        sa.tex[0].width = 16u;
        sa.tex[0].height = 16u;
        sa.tex[0].wrap_s = 2u;
        sa.tex[0].wrap_t = 2u;
        sa.tev_src[0] = 0x00030003u;         /* Replace(Texture0) */
        check(hw_begin_draw(&sa) != 0, "R6: Draw sampelt A");
        hw_triangles(quad, 6);               /* Cache-Eintrag A = Null */

        sr = sa;
        sr.tex[0].enabled = 0;
        sr.color_mem = c.mem + RTTDST;
        sr.color_size = (uint32_t)c.mem_size - RTTDST;
        sr.tev_src[0] = 0x000E000Eu;
        sr.tev_cst[0] = 0x80402010u;
        check(hw_begin_draw(&sr) != 0, "R6: Rendern in A");
        hw_triangles(quad, 6);

        sb = sa;                             /* Ziel FB: Flush von A */
        sb.tex[0].offset = TEX1;             /* B */
        sb.tex[0].bytes = 8u * 8u * 4u;
        sb.tex[0].width = 8u;
        sb.tex[0].height = 8u;
        check(hw_begin_draw(&sb) != 0, "R6: Draw bindet nur B");
        hw_triangles(quad, 6);

        check(hw_begin_draw(&sa) != 0, "R6: Draw bindet wieder A");
        hw_triangles(quad, 6);
        hw_flush_to_guest();
        px = c.mem + FB + morton_off(8, 7, 4u);
        printf("     R6-Pixel: %02X%02X%02X%02X (erwartet 80402010)\n",
               px[0], px[1], px[2], px[3]);
        check(px[0] == 0x80u && px[1] == 0x40u && px[2] == 0x20u &&
              px[3] == 0x10u,
              "R6: A nach Zwischen-Draw mit B neu geprueft (Generation je Eintrag)");
    }

    /* (R7) TextureCopy mit Output-Gap: beschrieben werden [dst, dst+0x80)
       und [dst+0x100, dst+0x180). Eine Textur bei dst+0x100 liegt hinter
       'size' (0x100) und muss trotzdem als veraltet gelten. */
    {
        static const HwVertex quad[6] = {
            {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 0.0f}, {0, 0}, {0, 0}}},
            {{ 1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 0.0f}, {0, 0}, {0, 0}}},
            {{ 1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 1.0f}, {0, 0}, {0, 0}}},
            {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 0.0f}, {0, 0}, {0, 0}}},
            {{ 1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{1.0f, 1.0f}, {0, 0}, {0, 0}}},
            {{-1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {{0.0f, 1.0f}, {0, 0}, {0, 0}}},
        };
        static unsigned char got[16 * 16 * 4], want[16 * 16 * 4];
        HwDrawState st;
        uint32_t w[8];
        int bad, one, edge, first;

        gpu_pica_reset();
        gpu_pica_set_render_hw(1);
        memset(c.mem + FB, 0, 16 * 16 * 4);
        fill_tex_rgba8(&c, CPDST + 0x100u, 1);
        memset(c.mem + CPSRC, 0xC8, 0x100);

        hw_test_state(&st, &c, FB, 0u);
        st.tex[0].enabled = 1;
        st.tex[0].offset = CPDST + 0x100u;
        st.tex[0].bytes = 8u * 8u * 4u;
        st.tex[0].format = 0u;
        st.tex[0].width = 8u;
        st.tex[0].height = 8u;
        st.tex[0].wrap_s = 2u;
        st.tex[0].wrap_t = 2u;
        st.tev_src[0] = 0x00030003u;
        check(hw_begin_draw(&st) != 0, "R7: Draw sampelt Textur hinter dem Gap");
        hw_triangles(quad, 6);
        hw_flush_to_guest();                 /* Generation+1, nichts offen */
        check(hw_begin_draw(&st) != 0, "R7: Textur mit neuer Generation geprueft");

        memset(w, 0, sizeof(w));
        w[1] = CPSRC;
        w[2] = CPDST;
        w[3] = 0x100u;                       /* size */
        w[4] = 0u;                           /* Eingabe zusammenhaengend */
        w[5] = (8u << 16) | 8u;              /* Ausgabe 0x80 Bytes, Gap 0x80 */
        w[6] = 8u;                           /* TextureCopy */
        gpu_gsp_texture_copy_cmd(&c, w);
        check(c.mem[CPDST + 0x100u] == 0xC8u && c.mem[CPDST + 0x180u] != 0xC8u,
              "R7: TextureCopy schreibt hinter das Gap");

        memset(c.mem + FB, 0, 16 * 16 * 4);
        check(hw_begin_draw(&st) != 0, "R7: Draw nach TextureCopy");
        hw_triangles(quad, 6);
        hw_flush_to_guest();
        memcpy(got, c.mem + FB, sizeof(got));

        /* Referenz: dieselbe Textur frisch aus dem Gast hochgeladen. */
        memset(c.mem + FB, 0, 16 * 16 * 4);
        hw_invalidate_textures();
        check(hw_begin_draw(&st) != 0, "R7: Referenz-Draw");
        hw_triangles(quad, 6);
        hw_flush_to_guest();
        memcpy(want, c.mem + FB, sizeof(want));
        bad = compare_pixels(want, got, (int)sizeof(got), 4, &one, &edge, &first);
        printf("     R7: %d Pixel abweichend (erster %d)\n", bad, first);
        check(bad == 0, "R7: TextureCopy invalidiert den Bereich inklusive Gaps");
    }

    /* (R8) Software-Fallback-Draw im HW-Modus schreibt eine Textur; ein
       spaeterer HW-Draw derselben Liste muss den neuen Inhalt sampeln. */
    {
        static unsigned char hwb[16 * 16 * 4], swb[16 * 16 * 4];
        uint32_t sz;
        int bad, one, edge, first;

        gpu_pica_reset();
        gpu_pica_set_render_hw(0);
        memset(c.mem + FB, 0, 16 * 16 * 4);
        sz = scene_v(&c);
        gpu_run_pica_list(&c, LIST, sz);
        memcpy(swb, c.mem + FB, sizeof(swb));

        gpu_pica_reset();
        gpu_pica_set_render_hw(1);
        memset(c.mem + FB, 0, 16 * 16 * 4);
        sz = scene_v(&c);
        gpu_run_pica_list(&c, LIST, sz);
        memcpy(hwb, c.mem + FB, sizeof(hwb));
        bad = compare_pixels(swb, hwb, (int)sizeof(swb), 4, &one, &edge, &first);
        printf("     R8: %d Pixel >1 LSB (erster %d), SW-Mitte %02X%02X%02X%02X "
               "HW-Mitte %02X%02X%02X%02X\n", bad, first,
               swb[morton_off(8, 7, 4u)], swb[morton_off(8, 7, 4u) + 1],
               swb[morton_off(8, 7, 4u) + 2], swb[morton_off(8, 7, 4u) + 3],
               hwb[morton_off(8, 7, 4u)], hwb[morton_off(8, 7, 4u) + 1],
               hwb[morton_off(8, 7, 4u) + 2], hwb[morton_off(8, 7, 4u) + 3]);
        check(any_nonzero(swb, (int)sizeof(swb)), "R8: Software-Referenz zeichnet");
        check(bad <= 32,
              "R8: SW-Fallback erhoeht die Texturgeneration (HW sampelt neuen Inhalt)");
    }

    /* (E4) Abwechselnd Hardware- und Software-Draws in einer Liste: die
       Zahl der vollen Transfers je Wechsel wird gemessen (Bericht). */
    {
        unsigned long long d0, f0, d1, f1, k0, r0, k1, r1, u0, u1, l0, l1;
        clock_t t0, t1;
        uint32_t size;
        gpu_pica_reset();
        gpu_pica_set_render_hw(1);
        memset(c.mem + FB, 0, 16 * 16 * 4);
        size = scene_u(&c);
        hw_stats(&d0, &f0);
        hw_target_sync_stats(&k0, &r0);
        u0 = hw_texture_uploads();
        l0 = hw_target_loads();
        t0 = clock();
        gpu_run_pica_list(&c, LIST, size);
        t1 = clock();
        hw_stats(&d1, &f1);
        hw_target_sync_stats(&k1, &r1);
        u1 = hw_texture_uploads();
        l1 = hw_target_loads();
        printf("     HW/SW-Wechsel: Draws=%llu Flushes=%llu Ladungen=%llu Reloads=%llu "
               "gehalten=%llu Uploads=%llu, %.2f ms\n",
               d1 - d0, f1 - f0, l1 - l0, r1 - r0, k1 - k0, u1 - u0,
               1000.0 * (double)(t1 - t0) / (double)CLOCKS_PER_SEC);
        check(d1 - d0 >= 2u, "zwei Hardware-Draws im HW/SW-Wechsel");
        check(f1 - f0 >= 2u, "je SW-Draw mit ausstehendem HW-Stand ein Readback");
    }

    test_texture_filter(&c);
    test_async();
    test_async_gpu();
    test_async_xfer();

    {
        unsigned long long nd = 0, nf = 0;
        hw_stats(&nd, &nf);
        printf("     Hardware-Draws=%llu Flushes=%llu Textur-Uploads=%llu\n",
               nd, nf, hw_texture_uploads());
        check(nd > 0, "Hardware-Pfad hat Draws ausgefuehrt");
        check(hw_texture_uploads() > 0, "Hardware-Pfad laedt Texturen hoch");
    }
    hw_shutdown();
    printf("%s (%d Fehler)\n", fails == 0 ? "HW-SELFTEST OK" : "HW-SELFTEST FEHLER", fails);
    return fails == 0 ? 0 : 1;
}
