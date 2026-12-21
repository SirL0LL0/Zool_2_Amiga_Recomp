/* amiga_paula.h - Paula audio (4 DMA channels) for the runner. */
#pragma once
#include <stdint.h>

void amiga_paula_init(uint16_t *intreq);                 /* where to raise the audio interrupts */
void amiga_paula_volume(int percento);
void amiga_paula_avanza(uint64_t cicli_cpu);             /* generates up to this moment */
void amiga_paula_registro(uint32_t offset, uint16_t v);  /* AUDx* ($0A0-$0DA) */
void amiga_paula_dmacon(uint16_t prima, uint16_t dopo);
int  amiga_paula_prendi(int16_t **campioni);             /* the stereo samples ready, then clears them */
/* the game adds audio of its own (music) to the frame's samples: n stereo at 48 kHz, volume in percent */
extern void (*g_amiga_audio_extra)(int16_t *buf, int n, int volume);
