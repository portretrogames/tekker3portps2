/* kit 0.59.0 (testes do nugget): resposta lida depois do ack, comando durante uma busca, leitura no meio dela, motor
 * depois do Stop, BFRD ligado desde antes da leitura, Pause/Stop/nova busca com a leitura andando e disco maior que o
 * do Tekken 3. */
#define _DEFAULT_SOURCE
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include "../cdrom.c"
void ps2_irq_raise(unsigned bit) { (void)bit; }

static void cmd(uint8_t c, unsigned n, const uint8_t *p)
{
    ps2_cdrom_write(0, 0);
    while (n--) ps2_cdrom_write(2, *p++);
    ps2_cdrom_write(1, c);
}
/* anda o tempo até a próxima interrupção, reconhece e devolve o tipo; a resposta fica para ler depois */
static unsigned espera(uint32_t limite)
{
    uint32_t fim = agora + limite;
    unsigned t;
    while (!iflag && (int32_t)(fim - agora) > 0) ps2_cdrom_update(agora + 1000u);
    t = iflag;
    ps2_cdrom_write(0, 1); ps2_cdrom_write(3, 0x1F); ps2_cdrom_write(0, 0);
    return t;
}
static void por_setor(uint32_t lba, uint8_t marca)
{
    uint8_t s[SETOR] = {0};
    s[15] = 2; s[24] = marca;
    assert(fseek(disco, (long)lba * (long)SETOR, SEEK_SET) == 0 && fwrite(s, 1, SETOR, disco) == SETOR);
}
static const uint8_t msf0[3] = {0x00, 0x02, 0x00}, msf5[3] = {0x00, 0x02, 0x05};

int main(void)
{
    unsigned i;
    disco = tmpfile();
    assert(disco);
    for (i = 0; i < 10u; i++) por_setor(i, (uint8_t)(0x50 + i));
    ps2_cdrom_reset(); fflush(disco);

    cmd(0x01, 0, NULL);
    assert(espera(200000u) == 3u);
    assert((ps2_cdrom_read(0) & 0x20u) && ps2_cdrom_read(1) == 0x02u && !(ps2_cdrom_read(0) & 0x20u));

    cmd(0x08, 0, NULL);                                      /* Stop, e ler: o motor volta */
    assert(espera(1000000u) == 3u && espera(1000000u) == 2u);
    cmd(0x02, 3, msf0); assert(espera(200000u) == 3u);
    cmd(0x06, 0, NULL); assert(espera(200000u) == 3u);
    assert(espera(2000000u) == 1u && ps2_cdrom_read(1) == 0x22u);
    ps2_cdrom_write(3, 0x80); assert(ps2_cdrom_read(2) == 0x50u); ps2_cdrom_write(3, 0);
    cmd(0x09, 0, NULL); assert(espera(200000u) == 3u && espera(2000000u) == 2u);

    cmd(0x02, 3, msf5); assert(espera(200000u) == 3u);       /* SeekL, Setloc no meio, ReadN: INT3, INT3, INT3, INT1 */
    cmd(0x15, 0, NULL); assert(espera(200000u) == 3u);
    cmd(0x02, 3, msf5); assert(espera(200000u) == 3u);
    cmd(0x06, 0, NULL); assert(espera(200000u) == 3u);
    assert(espera(2000000u) == 1u && setor_lba == 5u);
    cmd(0x09, 0, NULL); assert(espera(200000u) == 3u && espera(2000000u) == 2u);
    cmd(0x02, 3, msf0); assert(espera(200000u) == 3u);       /* sem nada no meio a busca avisa o fim, como sempre */
    cmd(0x15, 0, NULL); assert(espera(200000u) == 3u && espera(1000000u) == 2u);

    ps2_cdrom_write(3, 0x80);                                /* BFRD antes da leitura */
    cmd(0x06, 0, NULL); assert(espera(200000u) == 3u);
    assert(espera(2000000u) == 1u && (ps2_cdrom_read(0) & 0x40u) && !setor_pedido);
    ps2_cdrom_write(3, 0); ps2_cdrom_write(3, 0x80);         /* a libcd pede de novo: o mesmo setor */
    assert(setor_pedido && ps2_cdrom_read(2) == 0x50u);
    ps2_cdrom_write(3, 0);

    cmd(0x02, 3, msf0); assert(espera(200000u) == 3u);       /* Pause no meio da busca: um INT2 só, o dele */
    cmd(0x15, 0, NULL); assert(espera(200000u) == 3u);
    cmd(0x09, 0, NULL); assert(espera(200000u) == 3u && espera(2000000u) == 2u && espera(3000000u) == 0u);
    ps2_cdrom_reset(); ps2_cdrom_write(0, 0);
    ps2_cdrom_write(3, 0x80);                                /* BFRD ligado e setor não lido: a leitura nova não o mostra */
    cmd(0x02, 3, msf0); assert(espera(200000u) == 3u);
    cmd(0x06, 0, NULL); assert(espera(200000u) == 3u && espera(2000000u) == 1u);
    cmd(0x02, 3, msf5); assert(espera(200000u) == 3u);
    cmd(0x06, 0, NULL); assert(!(ps2_cdrom_read(0) & 0x40u));
    assert(espera(200000u) == 3u && espera(2000000u) == 1u);
    assert((ps2_cdrom_read(0) & 0x40u) && ps2_cdrom_read(2) == 0x55u);

    /* Pause, Stop e nova busca com a leitura andando: vêm as respostas do comando, nenhum setor da leitura velha depois
     * delas, e a leitura seguinte traz o setor certo. sem_ack = 1: o comando chega com o INT1 ainda sem ack. */
    for (i = 0; i < 8u; i++) {
        static const uint8_t cmds[4] = {0x09, 0x08, 0x15, 0x06};
        const uint8_t c = cmds[i & 3u];
        const int sem_ack = i >= 4u;
        ps2_cdrom_reset();
        cmd(0x02, 3, msf0); assert(espera(200000u) == 3u);
        cmd(0x06, 0, NULL); assert(espera(200000u) == 3u);
        assert(espera(2000000u) == 1u && setor_lba == 0u);
        ps2_cdrom_write(3, 0x80); assert(ps2_cdrom_read(2) == 0x50u); ps2_cdrom_write(3, 0);
        if (c == 0x15u || c == 0x06u) { cmd(0x02, 3, msf5); assert(espera(200000u) == 3u); }
        if (sem_ack) {
            uint32_t fim = agora + 2000000u;
            while (iflag != 1u && (int32_t)(fim - agora) > 0) ps2_cdrom_update(agora + 1000u);
            assert(iflag == 1u && lendo);
        }
        cmd(c, 0, NULL);
        if (sem_ack) assert(espera(1000u) == 1u);            /* o INT1 que já estava na linha */
        assert(espera(200000u) == 3u);
        if (c != 0x06u) {
            assert(espera(2000000u) == 2u && ps2_cdrom_read(1) == (c == 0x08u ? 0x00u : 0x02u));
            assert(espera(3000000u) == 0u && !lendo);        /* nada da leitura velha */
            cmd(0x02, 3, msf5); assert(espera(200000u) == 3u);
            cmd(0x06, 0, NULL); assert(espera(200000u) == 3u);
        }
        assert(espera(2000000u) == 1u && setor_lba == 5u);
        ps2_cdrom_write(3, 0x80); assert(ps2_cdrom_read(2) == 0x55u); ps2_cdrom_write(3, 0);
    }
    fclose(disco); disco = NULL;

    {   /* disco de 300 mil setores (arquivo esparso) */
        uint8_t d[2048];
        char dir[300], arq[400];
        static const char *nomes[] = { JOGO_DISCO_NOMES };
        const uint8_t zero = 0;
        assert(fim_dados == T1_SETORES);
        snprintf(dir, sizeof dir, "%s/cd_testeXXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
        assert(mkdtemp(dir));
        snprintf(arq, sizeof arq, "%s/%s", dir, nomes[0]);
        disco = fopen(arq, "wb");
        assert(disco);
        por_setor(299999u, 0x77u);
        fclose(disco); disco = NULL;
        strcat(strcpy(arq, dir), "/");
        assert(ps2_cdrom_abrir(arq) && fim_dados == 300000u);
        assert(ps2_cdrom_ler_dados(299999u, d) && d[0] == 0x77u);
        ps2_cdrom_reset();
        cmd(0x13, 0, NULL); assert(espera(200000u) == 3u);
        (void)ps2_cdrom_read(1); assert(ps2_cdrom_read(1) == 1u && ps2_cdrom_read(1) == 1u);   /* 1 faixa */
        cmd(0x14, 1, &zero); assert(espera(200000u) == 3u);
        (void)ps2_cdrom_read(1); assert(ps2_cdrom_read(1) == 0x66u && ps2_cdrom_read(1) == 0x42u);   /* 300150/75 = 66:42 */
        fclose(disco); disco = NULL;
        snprintf(arq, sizeof arq, "%s/%s", dir, nomes[0]);
        remove(arq); rmdir(dir);
    }
    puts("CD (resposta depois do ack, busca, motor, BFRD, Pause/Stop/busca durante a leitura, disco grande): OK");
    return 0;
}
