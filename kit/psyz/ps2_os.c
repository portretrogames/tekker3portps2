// SPDX-License-Identifier: MIT
// Backend PS2 do PsyZ: relógio, travas e "sinos" (os.h) com o kernel do EE.
//
// Este é o único arquivo do backend que inclui o <kernel.h> do ps2sdk: o PsyZ
// tem um <kernel.h> próprio (o do PS1), e os dois não podem entrar no mesmo .c.
// O CMake põe o include do ps2sdk antes do PsyZ só para este alvo.
//
// Threads: Psyz_OsThreadStart devolve -1 de propósito. Assim o PsyZ usa o modo
// "polled" do kernel do PS1 (kernel.c: Psyz_KernelPoll, chamado pelo jogo), sem
// thread de IRQ. No EE as threads não têm preempção por tempo entre prioridades
// iguais; começar sem elas deixa o comportamento determinístico e fácil de medir.
// Quando o som precisar de uma thread, ela entra aqui.
#include <kernel.h>
#include <timer.h>
#include <stdint.h>
#include <string.h>
#include "psyz/os.h" // psyz/src/psyz/os.h (o CMake inclui psyz/src)

// Relógio do barramento (147,456 MHz) em microssegundos. GetTimerSystemTime
// conta desde o boot em 64 bits; o PsyZ quer 32 bits que dão a volta (~71 min).
uint32_t Psyz_OsNowUs(void) {
    u64 t = GetTimerSystemTime();
    // t * 1000000 / 147456000 = t * 125 / 18432, sem estourar 64 bits por décadas
    return (uint32_t)((t * 125u) / 18432u);
}

uintptr_t Psyz_OsThreadSelf(void) {
    // id 0 é válido no EE: +1 para nunca dar 0 (o os.h pede) nem repetir
    return (uintptr_t)GetThreadId() + 1;
}

static void* NovoSema(int inicial) {
    ee_sema_t s;
    memset(&s, 0, sizeof(s)); // attr e o resto zerados (o kernel lê attr)
    s.init_count = inicial;
    s.max_count = 1;
    s.option = 0;
    s32 id = CreateSema(&s);
    // id 0 é válido no EE: guarda id+1 para "NULL" continuar sendo erro
    return id < 0 ? (void*)0 : (void*)(uintptr_t)(id + 1);
}

static s32 IdSema(void* p) { return (s32)((uintptr_t)p - 1); }

void* Psyz_OsLockCreate(void) { return NovoSema(1); }
void Psyz_OsLock(void* lock) {
    if (lock) {
        WaitSema(IdSema(lock));
    }
}
void Psyz_OsUnlock(void* lock) {
    if (lock) {
        SignalSema(IdSema(lock));
    }
}

void* Psyz_OsBellCreate(void) { return NovoSema(0); }

void Psyz_OsBellRing(void* bell) {
    if (!bell) {
        return;
    }
    // sino auto-reset: o semáforo tem máximo 1; tocar de novo um sino que já
    // está tocando só faz o SignalSema devolver erro, sem efeito
    SignalSema(IdSema(bell));
}

void Psyz_OsBellWait(void* bell, uint32_t timeout_us) {
    if (!bell) {
        return;
    }
    if (timeout_us == PSYZ_OS_FOREVER) {
        WaitSema(IdSema(bell));
        return;
    }
    // o EE não tem WaitSema com prazo: tenta até o prazo acabar. Hoje só roda
    // no modo "polled" (uma thread). Quando houver thread de som, ceder a CPU
    // aqui (RotateThreadReadyQueue): o EE não faz preempção entre iguais.
    uint32_t inicio = Psyz_OsNowUs();
    while (PollSema(IdSema(bell)) < 0) {
        if (Psyz_OsNowUs() - inicio >= timeout_us) {
            return;
        }
    }
}

int Psyz_OsThreadStart(void (*fn)(void), const char* name) {
    (void)fn;
    (void)name;
    return -1; // modo "polled" (ver o comentário no topo)
}

// ---- atômicos ----------------------------------------------------------------
// O R5900 não tem LL/SC, então o gcc chama estas funções (normalmente da
// libatomic, que o toolchain do PS2 não traz). O EE tem um núcleo só: basta
// desligar as interrupções durante a operação. O PsyZ usa só as de 4 bytes.
#include <stdbool.h>

bool __atomic_compare_exchange_4(volatile void* ptr, void* expected,
                                 unsigned int desired, bool weak,
                                 int success, int failure) {
    (void)weak;
    (void)success;
    (void)failure;
    volatile unsigned int* p = (volatile unsigned int*)ptr;
    unsigned int* e = (unsigned int*)expected;
    int ligadas = DIntr();
    bool ok = (*p == *e);
    if (ok) {
        *p = desired;
    } else {
        *e = *p;
    }
    if (ligadas) {
        EIntr();
    }
    return ok;
}

unsigned int __atomic_fetch_add_4(volatile void* ptr, unsigned int val,
                                  int model) {
    (void)model;
    volatile unsigned int* p = (volatile unsigned int*)ptr;
    int ligadas = DIntr();
    unsigned int antes = *p;
    *p = antes + val;
    if (ligadas) {
        EIntr();
    }
    return antes;
}
