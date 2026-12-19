#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
// One instance per application. Call on the game thread only.
// Buttons, low bit first: A B Select Start Up Down Left Right.
void game_init(uint32_t sample_rate);
void game_reset(void);
void game_step(uint8_t one, uint8_t two);
uint32_t game_frame(void);
// Number of controllers required to resume. Title and demo require none.
int game_active(void);
const uint32_t *game_framebuffer(int scanlines);
const float *game_audio_read(void);
uint32_t game_audio_count(void);
uint8_t *game_save(void);
uint32_t game_save_size(void);
int game_load(const uint8_t *data, uint32_t size);
int game_rewind(void);
#ifdef __cplusplus
}
#endif
