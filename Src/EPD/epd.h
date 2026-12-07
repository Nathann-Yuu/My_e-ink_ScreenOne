#ifndef EPD_H
#define EPD_H

#include <stdint.h>

#include "epd_config.h"

#define EPD_COLOR_BLACK 0U
#define EPD_COLOR_WHITE 1U

typedef enum {
    EPD_REFRESH_FULL = 0,
    EPD_REFRESH_PARTIAL = 1,
} epd_refresh_mode_t;

typedef enum {
    EPD_PANEL_V2 = 0, /* SSD1680/GDEH0213B73: 70-byte LUT, 0xC7 */
    EPD_PANEL_V4 = 1, /* SSD1680Z8 V4: OTP waveform, 0xF7        */
    EPD_PANEL_V1 = 2, /* 2017 SSD1675-era: 30-byte LUT, 0xC4     */
    EPD_PANEL_V3 = 3, /* UC8151 V3: 153-byte waveform, 0xC7      */
    EPD_PANEL_B73 = 4, /* GxEPD2 GDEH0213B73: 90-byte LUT         */
    EPD_PANEL_HS = 5,  /* HINK-E0213A04-G01 Hanshow: 30-byte LUT, 0xC7 */
    EPD_PANEL_HC = 6,  /* HanshowClock driver: 29-byte LUT, 0x21=0x0D   */
} epd_panel_t;

void epd_set_panel(epd_panel_t panel);
epd_panel_t epd_panel(void);

/* Panel renders RAM 1 as black; graphics uses 1 = white, so image bytes are
 * complemented on the wire.  Independent of the selected panel profile. */
void epd_set_data_invert(uint8_t enable);
uint8_t epd_data_invert(void);

/* Full init must run at least once after power-up. Partial mode reuses the
 * RAM window configured by the full init, so call epd_init(EPD_REFRESH_FULL)
 * first and epd_init(EPD_REFRESH_PARTIAL) before partial updates. */
void epd_init(epd_refresh_mode_t mode);

void epd_clear(uint8_t color);
void epd_display(const uint8_t *image);
/* Write the image to both RAM banks (0x24 + 0x26) and refresh with the given
 * 0x22 update code. Diagnostic for controllers that display the other bank. */
void epd_display_dual(const uint8_t *image, uint8_t update_sequence);
void epd_display_partial(const uint8_t *image);
/* Partial update with an explicit reference frame: `previous` is what the
 * panel currently shows, `image` is what it should show.  Needed because the
 * second RAM bank cannot be read back; see display_flush_partial(). */
void epd_display_partial_pair(const uint8_t *image, const uint8_t *previous);
void epd_display_partial_base(const uint8_t *image);
void epd_sleep(void);

/* Diagnostics: load a solid image and trigger a refresh without waiting, so
 * the caller can sample BUSY while the panel is updating. */
void epd_probe_begin(uint8_t value);
void epd_probe_refresh(void);

/* Raw command access for controller identification and experiments. */
void epd_raw_write(uint8_t cmd, const uint8_t *data, uint32_t length);
void epd_raw_read(uint8_t cmd, uint8_t *buffer, uint32_t length);

uint16_t epd_width(void);
uint16_t epd_height(void);
uint32_t epd_buffer_size(void);

#endif /* EPD_H */