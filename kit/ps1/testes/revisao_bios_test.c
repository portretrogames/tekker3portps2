/* Regressão do achado F3 (callback entregue fora de exceção não se perde) e
 * da auditoria V19 1.1 (func1 chama DeliverEvent: callback roda, func2 roda
 * uma vez com o v0 de func1, func1 não roda de novo). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define KIT_BIOS_AVISO 1
#include "../bios_hle.c"
void ps2_video_vblank(void) {}
int main(void)
{
    static CPUState c;
    unsigned h;
    memset(&c, 0, sizeof c);
    h = ev_abrir(0xF0000009u, 0x20u, EVMD_INTR, 0x80012340u);
    ev_de(h)->estado = EV_ATIVO;
    ev_entregar(0xF0000009u, 0x20u);
    if (setjmp(g_ps2_volta_ao_laco) == 0)
        entrar_na_excecao(&c, 0x80010000u);
    assert(c.pc == 0x80012340u);
    puts("Revisao (F3): OK");

    {   /* V19 1.1 */
        const uint32_t no = 0x80020000u, func1 = 0x80031000u, func2 = 0x80030000u;
        const uint32_t cb = 0x80012340u;
        memset(&c, 0, sizeof c);
        em_excecao = 0; cb_n = 0; so_callbacks = 0;
        ps2_ram_set32(no + 0, 0);            /* próximo */
        ps2_ram_set32(no + 4, func2);
        ps2_ram_set32(no + 8, func1);
        lista_irq[0] = no;
        if (setjmp(g_ps2_volta_ao_laco) == 0)
            entrar_na_excecao(&c, 0x80010000u);
        assert(c.pc == func1);
        /* func1 chama DeliverEvent (evento com callback, modo INTR) */
        ev_de(h)->estado = EV_ATIVO;
        c.gpr[9] = 0x07; c.gpr[4] = 0xF0000009u; c.gpr[5] = 0x20u; c.gpr[31] = func1 + 0x40u;
        ps2_bios_call(&c, 0xB0u);
        /* func1 devolve v0 = 5 */
        c.gpr[2] = 5;
        ps2_bios_call(&c, RET_MAGICO);
        assert(c.pc == cb);                  /* callback roda primeiro */
        c.gpr[2] = 0;                        /* o callback estraga v0 */
        ps2_bios_call(&c, RET_MAGICO);
        assert(c.pc == func2);               /* func2 roda com o v0 de func1 */
        assert(c.gpr[4] == 5u);
        ps2_bios_call(&c, RET_MAGICO);
        assert(c.pc == 0x80010000u);         /* volta ao jogo (func1 não repete) */
        assert(!em_excecao);
        puts("Revisao (V19 1.1, DeliverEvent dentro de func1): OK");
    }
    {   /* kit 0.49.0: aviso de função da BIOS sem tratamento */
        static const struct { uint32_t end; uint8_t num; int avisa; } t[] = {
            { 0xA0u, 0x72u, 1 }, { 0xB0u, 0x5Bu, 1 }, { 0xC0u, 0x1Cu, 1 },
            { 0xA0u, 0x4Cu, 0 }, { 0xA0u, 0x15u, 0 }, { 0xA0u, 0xABu, 0 }, { 0xB0u, 0x0Bu, 0 }, { 0xB0u, 0x18u, 0 }, { 0xC0u, 0x0Au, 0 },
        };
        unsigned i, tab;
        memset(&c, 0, sizeof c);
        memset(bios_avisada, 0, sizeof bios_avisada);
        for (i = 0; i < sizeof t / sizeof t[0]; i++) {
            tab = (t[i].end >> 4) - 0xAu;
            c.gpr[4] = 0x80040000u; c.gpr[5] = 0x80040100u;
            c.gpr[9] = t[i].num; c.gpr[31] = 0x80010000u + 4u * i; c.gpr[2] = 7u;
            ps2_bios_call(&c, t[i].end);
            assert(c.pc == 0x80010000u + 4u * i);          /* sempre volta para quem chamou */
            assert(((bios_avisada[tab][t[i].num >> 5] >> (t[i].num & 31u)) & 1u) == (unsigned)t[i].avisa);
            if (t[i].avisa) assert(c.gpr[2] == 0u);
        }
        puts("Aviso de BIOS sem tratamento: OK");
    }
    return 0;
}
