/* GPL-3.0-or-later. */
#include "audio.h"

#include "board.h"

#if BOARD_HAS_AUDIO
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "settings.h"
#include "soc/soc_caps.h"
#include "voice_clips.h"

#define CHUNK 256      /* samples per write */
#define WORD_GAP_MS 0  /* silence between words (the clips are trimmed to the speech) */
#define TAIL_MS 20     /* mid-scale after a sentence, before the ramp down */
#define MAX_WORDS 8    /* "nine hundred ninety nine point nine": 7 */
#define RAMP (VOICE_RATE / 20) /* DAC: 0 V to mid-scale and back, 50 ms, no click */

static const char TAG[] = "audio";

extern const uint8_t voice_start[] asm("_binary_voice_bin_start");

#if SOC_DAC_SUPPORTED
/* The ESP32's DAC (CYD): 8-bit samples, 0 = 0 V. */
#include "driver/dac_continuous.h"
typedef uint8_t sample_t;
#define LOW 0
#define MID 128
#define VOICE(s, vol) (128 + (((s) - 128) * (vol)) / 100)
#else
/* No DAC (C5): I2S0 in PDM DAC line mode, the PCM-to-PDM converter's 1-bit
 * stream on AUDIO_GPIO into the board's amplifier, which filters it. 16-bit
 * samples, 0 = mid-scale. Its high-pass filter is off. */
#include "driver/i2s_pdm.h"
typedef int16_t sample_t;
#define MID 0
#define VOICE(s, vol) ((((s) - 128) * 256 * (vol)) / 100)
#define DMA_DESC 2
#define DMA_FRAMES CHUNK
#endif

/* One struct, so that it lands in .bss (PSRAM on the C5, display_extram.lf),
 * not .sbss: the C5's internal static RAM is full.
 * Every write is a whole CHUNK: the DAC driver splits a write over two DMA
 * descriptors, and one of an odd number of samples (a clip's last partial
 * chunk) seems to stop it: only the first word was heard (2026-11-13).
 * Samples carry over from one clip to the next, and a sentence's last chunk
 * is padded. */
static struct {
#if SOC_DAC_SUPPORTED
    dac_continuous_handle_t dac;
#else
    i2s_chan_handle_t tx;
#endif
    QueueHandle_t q;
    int fill;
    sample_t buf[CHUNK];
} A;

static void put(int v) {
    A.buf[A.fill++] = (sample_t)v;
    if (A.fill == CHUNK) {
#if SOC_DAC_SUPPORTED
        dac_continuous_write(A.dac, A.buf, sizeof A.buf, NULL, -1);
#else
        size_t n;
        i2s_channel_write(A.tx, A.buf, sizeof A.buf, &n, portMAX_DELAY);
#endif
        A.fill = 0;
    }
}

static void out(const uint8_t *src, int n, int vol) {
    while (n-- > 0) put(src ? VOICE(*src++, vol) : MID);
}

/* The words of a time in tenths of a second, 0-9999 (999.9 s). */
static int words(uint32_t tenths, uint8_t *w) {
    int n = 0, s = tenths / 10, h = s / 100, r = s % 100;
    if (h) w[n++] = VOICE_ONES(h), w[n++] = VOICE_HUNDRED;
    if (r < 20) {
        if (r || !h) w[n++] = VOICE_ONES(r); /* "one hundred point five", "zero point five" */
    } else {
        w[n++] = VOICE_TENS(r / 10);
        if (r % 10) w[n++] = VOICE_ONES(r % 10);
    }
    w[n++] = VOICE_POINT;
    w[n++] = VOICE_ONES(tenths % 10);
    return n;
}

#if SOC_DAC_SUPPORTED
/* The DAC (CYD) holds 0 V between callouts: at mid-scale the PCB's digital
 * noise was loud in the speaker, at 0 V it is quieter, and with the channel
 * off no quieter (2026-11-13). The DMA stops on the last sample, so each
 * sentence ramps up from 0 V and back down. */
static void start(void) {
    for (int i = 1; i <= RAMP; i++) put(LOW + (MID - LOW) * i / RAMP);
}

static void stop(void) {
    for (int i = 1; i <= RAMP; i++) put(MID - (MID - LOW) * i / RAMP);
    while (A.fill) put(LOW);
}
#else
/* The PDM output is off between callouts (silent, 2026-12-17) and starts
 * and stops at mid-scale, with no ramp. The ring is filled with mid-scale
 * before the disable, so the end of the sentence plays out. */
static void start(void) { i2s_channel_enable(A.tx); }

static void stop(void) {
    while (A.fill) put(MID);
    for (int i = 0; i < DMA_DESC * DMA_FRAMES; i++) put(MID);
    i2s_channel_disable(A.tx);
}
#endif

static void audio_task(void *arg) {
    uint32_t ms;
    for (;;) {
        xQueueReceive(A.q, &ms, portMAX_DELAY);
        int vol = g_set.volume;
        uint32_t tenths = (ms + 50) / 100;
        if (!vol || tenths > 9999) continue;
        start();
        uint8_t w[MAX_WORDS];
        int n = words(tenths, w);
        for (int k = 0; k < n; k++) {
            out(voice_start + voice_clips[w[k]].off, voice_clips[w[k]].len, vol);
            if (k < n - 1) out(NULL, VOICE_RATE * WORD_GAP_MS / 1000, 0);
        }
        out(NULL, VOICE_RATE * TAIL_MS / 1000, 0);
        stop();
    }
}

void audio_init(void) {
#if SOC_DAC_SUPPORTED
    dac_continuous_config_t cfg = {
        .chan_mask = DAC_CHANNEL_MASK_CH1, /* GPIO26 */
        .desc_num = 4,
        .buf_size = 2048,
        .freq_hz = VOICE_RATE,
        .offset = 0,
        .clk_src = DAC_DIGI_CLK_SRC_APLL, /* the default clock goes no lower than 19.6 kHz */
        .chan_mode = DAC_CHANNEL_MODE_SIMUL,
    };
    esp_err_t e = dac_continuous_new_channels(&cfg, &A.dac);
    if (e == ESP_OK) e = dac_continuous_enable(A.dac);
#else
    if (AUDIO_GPIO < 0) return; /* no speaker on this board */
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    cc.dma_desc_num = DMA_DESC;
    cc.dma_frame_num = DMA_FRAMES;
    i2s_pdm_tx_config_t pc = {
        .clk_cfg = I2S_PDM_TX_CLK_DAC_DEFAULT_CONFIG(VOICE_RATE),
        .slot_cfg = I2S_PDM_TX_SLOT_DAC_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {.clk = I2S_GPIO_UNUSED, .dout = AUDIO_GPIO, .dout2 = I2S_GPIO_UNUSED},
    };
    pc.slot_cfg.hp_en = false;
    esp_err_t e = i2s_new_channel(&cc, &A.tx, NULL);
    if (e == ESP_OK) e = i2s_channel_init_pdm_tx_mode(A.tx, &pc);
#endif
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "output: %s", esp_err_to_name(e));
        return;
    }
    A.q = xQueueCreate(1, sizeof(uint32_t));
#if CONFIG_SPIRAM
    /* The stack in PSRAM: the C5's internal heap is what the scanner needs
     * (the task never runs with the cache off: it writes no flash). */
    xTaskCreatePinnedToCoreWithCaps(audio_task, "audio", 3072, NULL, AUDIO_TASK_PRIO, NULL, 0,
                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    xTaskCreatePinnedToCore(audio_task, "audio", 3072, NULL, AUDIO_TASK_PRIO, NULL, 0);
#endif
}

void audio_say_lap(uint32_t lap_ms) {
    if (A.q) xQueueOverwrite(A.q, &lap_ms);
}

#else /* !BOARD_HAS_AUDIO: nothing to do */
void audio_init(void) {}
void audio_say_lap(uint32_t lap_ms) {}
#endif
