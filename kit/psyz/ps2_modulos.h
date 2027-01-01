// SPDX-License-Identifier: MIT
// Tabela dos overlays ligados no ELF (gerada por cmake/ps2_modulos.cmake).
#ifndef PS2_MODULOS_H
#define PS2_MODULOS_H

typedef struct {
    const char* nome;          // "sel", "no0", "tt_000", "w0_012"...
    void (*start)(void* param); // psyz_module_start do overlay, renomeado
    void (*stop)(void);
    char* dados_ini;           // seção mdata_<nome> (.data do overlay)
    char* dados_fim;
    char* bss_ini;             // seção mbss_<nome> (.bss do overlay)
    char* bss_fim;
} Ps2Modulo;

extern const Ps2Modulo g_Ps2Modulos[];
extern const int g_Ps2ModulosQtd;

#endif
