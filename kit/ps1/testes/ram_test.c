#include "../ram.h"

#include <assert.h>
#include <stdint.h>

int main(void)
{
    ps2_ram_clear();

    ps2_ram_set32(0x00001000u, 0x78563412u);            /* espelhos e segmentos dão no mesmo lugar */
    assert(ps2_ram_get32(0x80201000u) == 0x78563412u);
    assert(ps2_ram_get8(0xA0201001u) == 0x34u);
    assert(ps2_ram_get16(0x00601000u) == 0x3412u);

    /* Último half da RAM. No PS1 acesso desalinhado gera exceção; aqui é alinhado para baixo. */
    ps2_ram_set16(0x001FFFFEu, 0xBBAAu);
    assert(ps2_ram_get8(0x001FFFFEu) == 0xAAu && ps2_ram_get8(0x001FFFFFu) == 0xBBu);
    assert(ps2_ram_get16(0x001FFFFFu) == 0xBBAAu);

    assert(ps2_ram_hit(0u) && ps2_ram_hit(0x807FFFFFu) && ps2_ram_hit(0xA0000000u));
    assert(!ps2_ram_hit(0x00800000u) && !ps2_ram_hit(0x20001000u));
    assert(!ps2_ram_hit(0x60001000u) && !ps2_ram_hit(0xC0001000u));

    ps2_ram_clear();
    assert(ps2_ram_get32(0x00001000u) == 0u);
    return 0;
}
