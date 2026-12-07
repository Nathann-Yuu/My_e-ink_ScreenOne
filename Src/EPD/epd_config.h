#ifndef EPD_CONFIG_H
#define EPD_CONFIG_H

/* Hanshow 2.13" price tag / GDEH0213B73 compatible, SSD1680 controller. */
#define EPD_PANEL_WIDTH 122U
#define EPD_PANEL_HEIGHT 250U
#define EPD_BUFFER_WIDTH ((EPD_PANEL_WIDTH + 7U) / 8U)
#define EPD_BUFFER_SIZE (EPD_BUFFER_WIDTH * EPD_PANEL_HEIGHT)
/* A full update holds BUSY high for ~8 s on this panel.  Returning early lets
 * the next RAM write land mid-waveform and corrupt the image. */
#define EPD_BUSY_TIMEOUT_MS 15000U

#endif /* EPD_CONFIG_H */