/* Regressão do achado F2: setor XA entre dois setores de dados. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../cdrom.c"
void ps2_irq_raise(unsigned bit) { (void)bit; }
int main(void)
{
    unsigned char s[2352] = {0};
    disco = tmpfile();
    fwrite(s, 1, sizeof s, disco); s[18] = 0x44;
    fwrite(s, 1, sizeof s, disco); s[18] = 0;
    fwrite(s, 1, sizeof s, disco); fflush(disco);
    ps2_cdrom_reset(); modo = 0x40; lendo = 1; prox_setor = 0; agora = 0;
    ps2_cdrom_update(0); preparar_fifo(); fifo_pos = fifo_n; iflag = 0;
    ps2_cdrom_update(CICLOS_SETOR_1X);           /* setor XA */
    ps2_cdrom_update(CICLOS_SETOR_1X * 2u);      /* deve seguir para o 3º */
    assert(atual_lba == 3u);
    fclose(disco);

    /* V48 (revisão): recuperando atraso, um setor XA não abre caminho para
     * o próximo setor sair na mesma conferência (mínimo de meio período) */
    disco = tmpfile();
    s[18] = 0; fwrite(s, 1, sizeof s, disco);
    s[18] = 0x44; fwrite(s, 1, sizeof s, disco);
    s[18] = 0; fwrite(s, 1, sizeof s, disco);
    fwrite(s, 1, sizeof s, disco); fflush(disco);
    agora = 0; ps2_cdrom_reset(); modo = 0x40; lendo = 1; prox_setor = 0;
    ps2_cdrom_update(0); preparar_fifo(); fifo_pos = fifo_n; iflag = 0;
    assert(atual_lba == 1u);
    ps2_cdrom_update(CICLOS_SETOR_1X * 4u);      /* atrasado: lê o XA */
    assert(atual_lba == 2u);
    ps2_cdrom_update(CICLOS_SETOR_1X * 4u);      /* mesmo instante: espera */
    assert(atual_lba == 2u);
    ps2_cdrom_update(CICLOS_SETOR_1X * 4u + CICLOS_SETOR_1X / 2u);
    assert(atual_lba == 3u);
    fclose(disco);
    /* 0.70.0 (K15): o que é som, o que é dado. s[18] = submodo; modo = Setmode; volta quantos setores leu e se o
     * último ficou para o jogo */
    {
        static const struct { unsigned char sub, modo, entrega; } caso[] = {
            { 0x44, 0x40, 0 }, { 0x44, 0x08, 0 }, { 0x44, 0x00, 1 },    /* som: XA ligado, só o filtro, nada */
            { 0x04, 0x40, 1 }, { 0x04, 0x48, 1 }, { 0x08, 0x48, 1 }     /* sem tempo real e dado comum: chegam */
        };
        unsigned i;
        for (i = 0; i < sizeof caso / sizeof caso[0]; i++) {
            disco = tmpfile();
            s[18] = caso[i].sub; fwrite(s, 1, sizeof s, disco); fflush(disco);
            agora = 0; ps2_cdrom_reset(); modo = caso[i].modo; lendo = 1; prox_setor = 0; iflag = 0;
            ps2_cdrom_update(0);
            assert(atual_lba == 1u);
            assert((iflag == 1u) == caso[i].entrega);
            fclose(disco);
        }
    }

    /* 0.70.0: DMA do CD em bloco = FIFO byte a byte, com zeros depois do fim */
    {
        unsigned i;
        ps2_cdrom_reset();
        for (i = 0; i < 16u; i++) fifo[i] = (unsigned char)(i + 1u);
        fifo_n = 16u; fifo_pos = 4u; fifo_adiantado = 0; bfrd_ligado = 1;
        memset(g_ps1_ram, 0xEE, 64);
        ps2_cdrom_dma(0x80000008u, 4u);
        for (i = 0; i < 12u; i++) assert(g_ps1_ram[8u + i] == i + 5u);
        for (i = 12u; i < 16u; i++) assert(g_ps1_ram[8u + i] == 0u);
        assert(g_ps1_ram[7] == 0xEEu && g_ps1_ram[24] == 0xEEu && !bfrd_ligado && fifo_pos == 16u);
        fifo_n = 8u; fifo_pos = 0;                           /* dá a volta no fim dos 2 MB */
        ps2_cdrom_dma(0x001FFFFCu, 2u);
        assert(g_ps1_ram[0x1FFFFC] == 1u && g_ps1_ram[0] == 5u && g_ps1_ram[3] == 8u);
    }

    /* 0.70.0 (C34): Getparam devolve o arquivo e o canal do Setfilter */
    {
        uint32_t t;
        agora = 0; ps2_cdrom_reset(); lendo = 0;
        param[0] = 2u; param[1] = 5u; n_param = 2; comando(0x0D);
        for (t = 1; t < 20u; t++) ps2_cdrom_update(CICLOS_1A_RESP * t);
        iflag = 0; n_param = 0; comando(0x0F);
        for (; t < 40u; t++) ps2_cdrom_update(CICLOS_1A_RESP * t);
        assert(n_resp == 5u && resp[3] == 2u && resp[4] == 5u);
    }
    puts("Revisao (F2, V48 XA na recuperacao de atraso): OK");
    return 0;
}
