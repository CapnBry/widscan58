/* Lap times said through the board's speaker amplifier: the CYD's DAC
 * (GPIO26, channel 2), or I2S PDM on AUDIO_GPIO on chips without a DAC
 * (NM-CYD-C5). GPL-3.0-or-later. */
#pragma once
#include <stdint.h>

void audio_init(void);
/* Say the lap time to 0.1 s ("twenty three point nine"), at g_set.volume
 * (0: nothing). Replaces one still waiting; one being said finishes.
 * Never blocks: from any task, under model_lock() too. */
void audio_say_lap(uint32_t lap_ms);
