#ifndef EPD_CONFIG_H
#define EPD_CONFIG_H

/* Hanshow 2.13" price tag / GDEH0213B73 compatible, SSD1680 controller. */
#define EPD_PANEL_WIDTH 122U
#define EPD_PANEL_HEIGHT 250U
#define EPD_BUFFER_WIDTH ((EPD_PANEL_WIDTH + 7U) / 8U)
#define EPD_BUFFER_SIZE (EPD_BUFFER_WIDTH * EPD_PANEL_HEIGHT)
/* Panel polarity: 1 complements every image byte before it goes to RAM.
 *
 * This is a property of the panel as connected, not of the controller model.
 * The original HINK-E0213A04 needed 1; after the FPC was re-seated on
 * 2026-12-07 the same firmware showed an inverted image and 0 was correct.
 * Verify with the pure-colour fields ('clear w' must be white, 'clear b'
 * black); the console 'inv' command toggles it at runtime, 'status' shows the
 * live value.  Change this default only after a visual confirmation. */
#define EPD_DATA_INVERT_DEFAULT 0U

/* A full update holds BUSY high for ~8 s on this panel.  Returning early lets
 * the next RAM write land mid-waveform and corrupt the image. */
#define EPD_BUSY_TIMEOUT_MS 15000U

#endif /* EPD_CONFIG_H */