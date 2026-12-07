#include "epd.h"

#include "bsp_epd_port.h"
#include "bsp_system.h"

/* Hanshow/HINK 2.13" 250x122 B&W panel (HINK-E0213A04), equivalent to
 * Good Display GDEH0213B73 and driven by an SSD1680.  Sequence and LUTs
 * follow Waveshare's EPD_2in13_V2 reference driver.  BUSY is HIGH while
 * the panel is busy. */

/* GxEPD2 GDEH0213B73 (SSD1675B) full-update waveform.
 * 90 bytes: 4 LUT groups x 10 bytes, then 10 timing groups x 5 bytes. */
static const uint8_t s_lut_b73[90] = {
    0xA0, 0x90, 0x50, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x50, 0x90, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xA0, 0x90, 0x50, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x50, 0x90, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0F, 0x0F, 0x00, 0x00, 0x00,
    0x0F, 0x0F, 0x00, 0x00, 0x03,
    0x0F, 0x0F, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
};

/* HS matches this driver's row-major framebuffer (0x11=0x03, X increment).
 * HC uses 0x11=0x06 (X decrement, AM=Y) for column-major data and scrambles
 * the image, so it is kept only as a diagnostic profile. */
static epd_panel_t s_panel = EPD_PANEL_HS;

/* Panel polarity, see EPD_DATA_INVERT_DEFAULT in epd_config.h. */
static uint8_t s_data_invert = EPD_DATA_INVERT_DEFAULT;

/* 2017-era 2.13" SSD1675 full-update waveform (30 bytes). */
static const uint8_t s_lut_v1_full[30] = {
    0x22, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x11,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
};

/* Hanshow Stellar-M factory waveform for HINK-E0213A04-G01, taken from the
 * working MSP430 reference driver (gitee.com/xmprocat/EINK_MSP430G2553). */
static const uint8_t s_lut_hs[30] = {
    0x66, 0x66, 0x26, 0x04, 0x55, 0xAA, 0x08, 0x91, 0x11,
    0x88, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x19, 0x19,
    0x0A, 0x0A, 0x5E, 0x1E, 0x1E, 0x0A, 0x39, 0x14, 0x00,
    0x00, 0x00, 0x02,
};

/* HanshowClock (reiyawea) waveform for this panel: 29 bytes. */
static const uint8_t s_lut_hc[29] = {
    0x66, 0x66, 0x26, 0x04, 0x55, 0xAA, 0x08, 0x91, 0x11, 0x88,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x19, 0x19, 0x0A, 0x0A, 0x5E, 0x1E, 0x1E, 0x0A, 0x39, 0x14,
    0x00, 0x00, 0x00,
};

/* Waveshare 2.13" V3 (UC8151) waveform: 153 LUT bytes + gate/source/VCOM. */
static const uint8_t s_wf_v3[159] = {
    0x80, 0x4A, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x40, 0x4A, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x80, 0x4A, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x40, 0x4A, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x00, 0x0F, 0x00,
    0x00, 0x02, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00, 0x22, 0x17, 0x41,
    0x00, 0x32, 0x36,
};

static const uint8_t s_lut_full[76] = {
    0x80, 0x60, 0x40, 0x00, 0x00, 0x00, 0x00,
    0x10, 0x60, 0x20, 0x00, 0x00, 0x00, 0x00,
    0x80, 0x60, 0x40, 0x00, 0x00, 0x00, 0x00,
    0x10, 0x60, 0x20, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x03, 0x03, 0x00, 0x00, 0x02,
    0x09, 0x09, 0x00, 0x00, 0x02,
    0x03, 0x03, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x15, 0x41, 0xA8, 0x32, 0x30, 0x0A,
};

static const uint8_t s_lut_partial[76] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x15, 0x41, 0xA8, 0x32, 0x30, 0x0A,
};

static void epd_write_cmd(uint8_t cmd)
{
    bsp_epd_port_write_cmd(cmd);
}

static void epd_write_byte(uint8_t data)
{
    bsp_epd_port_write_data(&data, 1U);
}

static void epd_write_data(const uint8_t *data, uint32_t length)
{
    bsp_epd_port_write_data(data, length);
}

/* Image bytes go out complemented: the panel shows RAM 1 as black while the
 * graphics layer uses 1 = white.  Chunked to avoid a 4 KB scratch buffer. */
static void epd_write_image(const uint8_t *image, uint32_t length)
{
    uint8_t chunk[64];

    if (s_data_invert == 0U) {
        epd_write_data(image, length);
        return;
    }

    while (length > 0U) {
        uint32_t n = (length > sizeof(chunk)) ? (uint32_t)sizeof(chunk) : length;

        for (uint32_t i = 0U; i < n; i++) {
            chunk[i] = (uint8_t)~image[i];
        }
        epd_write_data(chunk, n);
        image += n;
        length -= n;
    }
}

static void epd_wait_busy(void)
{
    uint32_t start;

    bsp_delay_ms(10U); /* BUSY asserts a short time after the trigger */
    start = bsp_millis();

    while (bsp_epd_port_busy() != 0U) { /* BUSY high = busy */
        if ((bsp_millis() - start) >= EPD_BUSY_TIMEOUT_MS) {
            return;
        }
        bsp_delay_ms(1U);
    }
}

static void epd_set_update_sequence(uint8_t sequence)
{
    epd_write_cmd(0x22);
    epd_write_byte(sequence);
    epd_write_cmd(0x20);
    epd_wait_busy();
}

void epd_set_panel(epd_panel_t panel)
{
    s_panel = panel;
}

epd_panel_t epd_panel(void)
{
    return s_panel;
}

void epd_set_data_invert(uint8_t enable)
{
    s_data_invert = (enable != 0U) ? 1U : 0U;
}

uint8_t epd_data_invert(void)
{
    return s_data_invert;
}

static void epd_v4_set_window(void)
{
    epd_write_cmd(0x44); /* RAM X: 0..15 (128 pixels) */
    epd_write_byte(0x00);
    epd_write_byte(0x0F);
    epd_write_cmd(0x45); /* RAM Y: 0..249, count up from 0 */
    epd_write_byte(0x00);
    epd_write_byte(0x00);
    epd_write_byte(0xF9);
    epd_write_byte(0x00);
    epd_write_cmd(0x4E);
    epd_write_byte(0x00);
    epd_write_cmd(0x4F);
    epd_write_byte(0x00);
    epd_write_byte(0x00);
}

static void epd_init_v4_full(void)
{
    epd_wait_busy();

    epd_write_cmd(0x12); /* soft reset */
    epd_wait_busy();

    epd_write_cmd(0x01); /* driver output: 250 gate lines */
    epd_write_byte(0xF9);
    epd_write_byte(0x00);
    epd_write_byte(0x00);

    epd_write_cmd(0x11); /* data entry: X increment, Y increment */
    epd_write_byte(0x03);

    epd_v4_set_window();

    epd_write_cmd(0x3C); /* border waveform */
    epd_write_byte(0x05);

    epd_write_cmd(0x21); /* display update control: enable clock/source */
    epd_write_byte(0x00);
    epd_write_byte(0x80);

    epd_write_cmd(0x18); /* read built-in temperature sensor */
    epd_write_byte(0x80);

    epd_wait_busy();
}

static void epd_init_v4_partial(void)
{
    epd_write_cmd(0x3C);
    epd_write_byte(0x80);

    epd_write_cmd(0x01);
    epd_write_byte(0xF9);
    epd_write_byte(0x00);
    epd_write_byte(0x00);

    epd_write_cmd(0x11);
    epd_write_byte(0x03);

    epd_v4_set_window();
    epd_wait_busy();
}

static void epd_init_v1_full(void)
{
    epd_write_cmd(0x01);
    epd_write_byte(0xF9);
    epd_write_byte(0x00);
    epd_write_byte(0x00);

    epd_write_cmd(0x0C); /* booster soft start */
    epd_write_byte(0xD7);
    epd_write_byte(0xD6);
    epd_write_byte(0x9D);

    epd_write_cmd(0x2C); /* VCOM */
    epd_write_byte(0xA8);

    epd_write_cmd(0x3A); /* dummy line period */
    epd_write_byte(0x1A);

    epd_write_cmd(0x3B); /* gate time */
    epd_write_byte(0x08);

    epd_write_cmd(0x11); /* data entry: X increment, Y increment */
    epd_write_byte(0x03);

    epd_write_cmd(0x32);
    epd_write_data(s_lut_v1_full, sizeof(s_lut_v1_full));
    epd_wait_busy();
}

static void epd_init_hs(void)
{
    epd_write_cmd(0x01); /* driver output: 250 gate lines */
    epd_write_byte(0xF9);
    epd_write_byte(0x00);
    epd_write_byte(0x00);

    epd_write_cmd(0x0C); /* booster soft start */
    epd_write_byte(0xD7);
    epd_write_byte(0xD6);
    epd_write_byte(0x9D);

    epd_write_cmd(0x2C); /* VCOM */
    epd_write_byte(0xA8);

    epd_write_cmd(0x3A); /* dummy line period */
    epd_write_byte(0x1A);
    epd_write_cmd(0x3B); /* gate time */
    epd_write_byte(0x08);

    epd_write_cmd(0x3C); /* border waveform */
    epd_write_byte(0x03);

    epd_write_cmd(0x11); /* data entry: X inc, Y inc */
    epd_write_byte(0x03);

    epd_write_cmd(0x32);
    epd_write_data(s_lut_hs, sizeof(s_lut_hs));
}

static void epd_init_hc(void)
{
    epd_write_cmd(0x01); /* driver output control */
    epd_write_byte(0xF9);
    epd_write_byte(0x00);

    epd_write_cmd(0x3A); /* dummy line period */
    epd_write_byte(0x06);
    epd_write_cmd(0x3B); /* gate line width */
    epd_write_byte(0x0B);

    epd_write_cmd(0x11); /* data entry: AM=Y, Y inc, X dec */
    epd_write_byte(0x06);

    epd_write_cmd(0x44);
    epd_write_byte(0x00);
    epd_write_byte(0x0F);
    epd_write_cmd(0x45);
    epd_write_byte(0x00);
    epd_write_byte(0xF9);

    epd_write_cmd(0x2C); /* VCOM */
    epd_write_byte(0xA0);

    epd_write_cmd(0x3C); /* border waveform */
    epd_write_byte(0x33);

    epd_write_cmd(0x21); /* display update control 1 */
    epd_write_byte(0x0D);
}

static void epd_init_v3_full(void)
{
    epd_wait_busy();

    epd_write_cmd(0x12); /* soft reset */
    epd_wait_busy();

    epd_write_cmd(0x01);
    epd_write_byte(0xF9);
    epd_write_byte(0x00);
    epd_write_byte(0x00);

    epd_write_cmd(0x11);
    epd_write_byte(0x03);

    epd_v4_set_window();

    epd_write_cmd(0x3C);
    epd_write_byte(0x05);

    epd_write_cmd(0x21);
    epd_write_byte(0x00);
    epd_write_byte(0x80);

    epd_write_cmd(0x18);
    epd_write_byte(0x80);

    epd_wait_busy();

    epd_write_cmd(0x32);
    epd_write_data(s_wf_v3, 153U);
    epd_wait_busy();

    epd_write_cmd(0x3F);
    epd_write_byte(s_wf_v3[153]);
    epd_write_cmd(0x03); /* gate voltage */
    epd_write_byte(s_wf_v3[154]);
    epd_write_cmd(0x04); /* source voltage: VSH, VSH2, VSL */
    epd_write_byte(s_wf_v3[155]);
    epd_write_byte(s_wf_v3[156]);
    epd_write_byte(s_wf_v3[157]);
    epd_write_cmd(0x2C); /* VCOM */
    epd_write_byte(s_wf_v3[158]);
}

static void epd_v1_set_window(void)
{
    epd_write_cmd(0x44); /* RAM X: 0..15 */
    epd_write_byte(0x00);
    epd_write_byte(0x0F);
    epd_write_cmd(0x45); /* RAM Y: 0..249 */
    epd_write_byte(0x00);
    epd_write_byte(0x00);
    epd_write_byte(0xF9);
    epd_write_byte(0x00);
    epd_write_cmd(0x4E);
    epd_write_byte(0x00);
    epd_write_cmd(0x4F);
    epd_write_byte(0x00);
    epd_write_byte(0x00);
}

static void epd_v1_write_ram(const uint8_t *image)
{
    epd_v1_set_window();
    epd_write_cmd(0x24);
    epd_write_image(image, EPD_BUFFER_SIZE);
}

static void epd_v1_refresh(void)
{
    epd_write_cmd(0x22);
    epd_write_byte(0xC4);
    epd_write_cmd(0x20);
    epd_write_cmd(0xFF);
    epd_wait_busy();
}

static void epd_hs_window(void)
{
    epd_write_cmd(0x44); /* RAM X: bytes 0..15 */
    epd_write_byte(0x00);
    epd_write_byte(0x0F);
    epd_write_cmd(0x45); /* RAM Y: 0..250 */
    epd_write_byte(0x00);
    epd_write_byte(0x00);
    epd_write_byte(0xFA);
    epd_write_byte(0x00);
}

/* Write one full frame into a RAM bank (0x24 = new image, 0x26 = reference).
 * The reference driver re-points the cursor before every row, so mirror it. */
static void epd_hs_write_bank(uint8_t bank_cmd, const uint8_t *image)
{
    epd_hs_window();
    for (uint32_t y = 0U; y < EPD_PANEL_HEIGHT; y++) {
        epd_write_cmd(0x4E);
        epd_write_byte(0x00);
        epd_write_cmd(0x4F);
        epd_write_byte((uint8_t)(y & 0xFFU));
        epd_write_byte((uint8_t)(y >> 8));
        epd_write_cmd(bank_cmd);
        epd_write_image(&image[y * EPD_BUFFER_WIDTH], EPD_BUFFER_WIDTH);
    }
}

static void epd_hs_write_ram(const uint8_t *image)
{
    epd_hs_write_bank(0x24U, image);
}

/* Set after a partial update.  The controller stays in partial mode and
 * ignores 0x22=0xC7 until it is reset and re-initialised, so a full refresh
 * must leave partial mode first. */
static uint8_t s_hs_partial_active;

static void epd_hs_enter_full(void)
{
    if (s_hs_partial_active == 0U) {
        return;
    }

    bsp_epd_port_init();
    bsp_epd_port_reset();
    epd_init_hs();
    s_hs_partial_active = 0U;
}

static void epd_hs_refresh(void)
{
    epd_write_cmd(0x22);
    epd_write_byte(0xC7); /* Waveshare uses 0xC4; Hanshow needs 0xC7 */
    epd_write_cmd(0x20);
    epd_write_cmd(0xFF);
    epd_wait_busy();
    bsp_delay_ms(100U);
}

/* Partial update: 0x24 carries the new frame, 0x26 the reference written by
 * epd_display_partial_base().  The controller drives only the pixels that
 * differ, which is what makes a seconds display possible. */
static void epd_hs_partial_refresh(void)
{
    epd_write_cmd(0x22);
    epd_write_byte(0xFF);
    epd_write_cmd(0x20);
    epd_wait_busy();
    s_hs_partial_active = 1U;
    bsp_delay_ms(50U);
}

/* HanshowClock: window, cursor at the window end (X counts down), one burst. */
static void epd_hc_begin_ram(void)
{
    epd_write_cmd(0x44);
    epd_write_byte(0x00);
    epd_write_byte(0x0F);
    epd_write_cmd(0x45);
    epd_write_byte(0x00);
    epd_write_byte(0xF9);
    epd_write_cmd(0x4E);
    epd_write_byte(0x0F);
    epd_write_cmd(0x4F);
    epd_write_byte(0x00);
}

static void epd_hc_draw(const uint8_t *image)
{
    epd_hc_begin_ram();
    epd_write_cmd(0x24);
    epd_write_image(image, EPD_BUFFER_SIZE);
}

static void epd_hc_update(void)
{
    epd_write_cmd(0x32);
    epd_write_data(s_lut_hc, sizeof(s_lut_hc));
    epd_write_cmd(0x22);
    epd_write_byte(0xC7);
    epd_write_cmd(0x20);
    epd_wait_busy();
}

static void epd_init_b73(void)
{
    epd_write_cmd(0x74); /* analog block control */
    epd_write_byte(0x54);
    epd_write_cmd(0x7E); /* digital block control */
    epd_write_byte(0x3B);

    epd_write_cmd(0x01); /* driver output: 250 gate lines */
    epd_write_byte(0xF9);
    epd_write_byte(0x00);
    epd_write_byte(0x00);

    epd_write_cmd(0x3C); /* border waveform */
    epd_write_byte(0x03);

    epd_write_cmd(0x2C); /* VCOM */
    epd_write_byte(0x50);

    epd_write_cmd(0x03); /* gate voltage: 19V */
    epd_write_byte(0x15);
    epd_write_cmd(0x04); /* source voltage: VSH1 15V, VSH2 5V, VSL -15V */
    epd_write_byte(0x41);
    epd_write_byte(0xA8);
    epd_write_byte(0x32);

    epd_write_cmd(0x3A); /* dummy line */
    epd_write_byte(0x2C);
    epd_write_cmd(0x3B); /* gate time */
    epd_write_byte(0x0B);

    epd_write_cmd(0x11); /* data entry: X increment, Y increment */
    epd_write_byte(0x03);
    epd_v1_set_window();

    epd_write_cmd(0x32);
    epd_write_data(s_lut_b73, sizeof(s_lut_b73));

    epd_write_cmd(0x22); /* power on */
    epd_write_byte(0xC0);
    epd_write_cmd(0x20);
    epd_wait_busy();
}

static void epd_init_full(void)
{
    epd_wait_busy();

    epd_write_cmd(0x12); /* soft reset */
    epd_wait_busy();

    epd_write_cmd(0x74); /* analog block control */
    epd_write_byte(0x54);
    epd_write_cmd(0x7E); /* digital block control */
    epd_write_byte(0x3B);

    epd_write_cmd(0x01); /* driver output: 250 gate lines */
    epd_write_byte(0xF9);
    epd_write_byte(0x00);
    epd_write_byte(0x00);

    epd_write_cmd(0x11); /* data entry mode: X increment, Y decrement */
    epd_write_byte(0x01);

    epd_write_cmd(0x44); /* RAM X window: 16 bytes = 128 pixels */
    epd_write_byte(0x00);
    epd_write_byte(0x0F);

    epd_write_cmd(0x45); /* RAM Y window: 250 lines */
    epd_write_byte(0xF9);
    epd_write_byte(0x00);
    epd_write_byte(0x00);
    epd_write_byte(0x00);

    epd_write_cmd(0x3C); /* border waveform */
    epd_write_byte(0x03);

    epd_write_cmd(0x2C); /* VCOM voltage */
    epd_write_byte(0x55);

    epd_write_cmd(0x03);
    epd_write_byte(s_lut_full[70]);
    epd_write_cmd(0x04);
    epd_write_byte(s_lut_full[71]);
    epd_write_byte(s_lut_full[72]);
    epd_write_byte(s_lut_full[73]);
    epd_write_cmd(0x3A); /* dummy line */
    epd_write_byte(s_lut_full[74]);
    epd_write_cmd(0x3B); /* gate time */
    epd_write_byte(s_lut_full[75]);

    epd_write_cmd(0x32); /* LUT */
    epd_write_data(s_lut_full, 70U);

    epd_write_cmd(0x4E); /* RAM X counter */
    epd_write_byte(0x00);
    epd_write_cmd(0x4F); /* RAM Y counter */
    epd_write_byte(0xF9);
    epd_write_byte(0x00);

    epd_wait_busy();
}

static void epd_init_partial(void)
{
    epd_write_cmd(0x2C);
    epd_write_byte(0x26);
    epd_wait_busy();

    epd_write_cmd(0x32);
    epd_write_data(s_lut_partial, 70U);

    epd_write_cmd(0x37);
    epd_write_byte(0x00);
    epd_write_byte(0x00);
    epd_write_byte(0x00);
    epd_write_byte(0x00);
    epd_write_byte(0x40);
    epd_write_byte(0x00);
    epd_write_byte(0x00);

    epd_set_update_sequence(0xC0);

    epd_write_cmd(0x3C);
    epd_write_byte(0x01);
}

void epd_init(epd_refresh_mode_t mode)
{
    bsp_epd_port_init();
    bsp_epd_port_reset();
    s_hs_partial_active = 0U;

    switch (s_panel) {
    case EPD_PANEL_V4:
        if (mode == EPD_REFRESH_PARTIAL) {
            epd_init_v4_partial();
        } else {
            epd_init_v4_full();
        }
        break;
    case EPD_PANEL_V1:
        epd_init_v1_full();
        break;
    case EPD_PANEL_V3:
        epd_init_v3_full();
        break;
    case EPD_PANEL_B73:
        epd_init_b73();
        break;
    case EPD_PANEL_HS:
        epd_init_hs();
        break;
    case EPD_PANEL_HC:
        epd_init_hc();
        break;
    case EPD_PANEL_V2:
    default:
        if (mode == EPD_REFRESH_PARTIAL) {
            epd_init_partial();
        } else {
            epd_init_full();
        }
        break;
    }
}

void epd_clear(uint8_t color)
{
    uint8_t row[EPD_BUFFER_WIDTH];
    uint8_t value = (color == EPD_COLOR_BLACK) ? 0x00U : 0xFFU;

    for (uint32_t i = 0U; i < EPD_BUFFER_WIDTH; i++) {
        row[i] = value;
    }

    if (s_panel == EPD_PANEL_V1) {
        epd_v1_set_window();
        epd_write_cmd(0x24);
        for (uint32_t y = 0U; y < EPD_PANEL_HEIGHT; y++) {
            epd_write_image(row, EPD_BUFFER_WIDTH);
        }
        epd_v1_refresh();
        return;
    }

    if (s_panel == EPD_PANEL_HS) {
        epd_hs_enter_full();
        epd_hs_window();
        for (uint32_t y = 0U; y < EPD_PANEL_HEIGHT; y++) {
            epd_write_cmd(0x4E);
            epd_write_byte(0x00);
            epd_write_cmd(0x4F);
            epd_write_byte((uint8_t)(y & 0xFFU));
            epd_write_byte((uint8_t)(y >> 8));
            epd_write_cmd(0x24);
            epd_write_image(row, EPD_BUFFER_WIDTH);
        }
        epd_hs_refresh();
        return;
    }

    if (s_panel == EPD_PANEL_HC) {
        epd_hc_begin_ram();
        epd_write_cmd(0x24);
        for (uint32_t y = 0U; y < EPD_PANEL_HEIGHT; y++) {
            epd_write_image(row, EPD_BUFFER_WIDTH);
        }
        epd_hc_update();
        return;
    }

    epd_write_cmd(0x24);
    for (uint32_t y = 0U; y < EPD_PANEL_HEIGHT; y++) {
        epd_write_image(row, EPD_BUFFER_WIDTH);
    }
    epd_set_update_sequence(s_panel == EPD_PANEL_V4 ? 0xF7U : 0xC7U);
}

void epd_display(const uint8_t *image)
{
    if (s_panel == EPD_PANEL_HC) {
        epd_hc_draw(image);
        epd_hc_update();
        return;
    }

    if (s_panel == EPD_PANEL_HS) {
        epd_hs_enter_full();
        epd_hs_write_ram(image);
        epd_hs_refresh();
        return;
    }

    if (s_panel == EPD_PANEL_V1) {
        epd_v1_write_ram(image);
        epd_v1_refresh();
        return;
    }

    epd_write_cmd(0x24);
    epd_write_image(image, EPD_BUFFER_SIZE);
    epd_set_update_sequence(s_panel == EPD_PANEL_V4 ? 0xF7U : 0xC7U);
}

void epd_display_dual(const uint8_t *image, uint8_t update_sequence)
{
    epd_v1_set_window();
    epd_write_cmd(0x24);
    epd_write_image(image, EPD_BUFFER_SIZE);

    epd_write_cmd(0x4E);
    epd_write_byte(0x00);
    epd_write_cmd(0x4F);
    epd_write_byte(0x00);
    epd_write_byte(0x00);

    epd_write_cmd(0x26);
    epd_write_image(image, EPD_BUFFER_SIZE);

    epd_write_cmd(0x22);
    epd_write_byte(update_sequence);
    epd_write_cmd(0x20);
    epd_wait_busy();
}

void epd_display_partial(const uint8_t *image)
{
    if (s_panel == EPD_PANEL_HS) {
        epd_hs_write_ram(image);
        epd_hs_partial_refresh();
        return;
    }

    if (s_panel == EPD_PANEL_V1 || s_panel == EPD_PANEL_B73 ||
        s_panel == EPD_PANEL_HC) {
        epd_display(image);
        return;
    }
    if (s_panel != EPD_PANEL_V4 && s_panel != EPD_PANEL_V3) {
        epd_write_cmd(0x24);
        epd_write_image(image, EPD_BUFFER_SIZE);
        epd_set_update_sequence(0x0CU);
        return;
    }

    epd_write_cmd(0x24);
    epd_write_image(image, EPD_BUFFER_SIZE);
    epd_set_update_sequence(s_panel == EPD_PANEL_V4 ? 0xFFU : 0x0FU);
}

void epd_display_partial_pair(const uint8_t *image, const uint8_t *previous)
{
    if (s_panel == EPD_PANEL_HS) {
        /* 0x24 = new frame, 0x26 = what the panel shows now.  Writing both
         * makes the comparison deterministic instead of relying on the
         * controller copying 0x24 into 0x26 after each update. */
        epd_hs_write_bank(0x24U, image);
        epd_hs_write_bank(0x26U, previous);
        epd_hs_partial_refresh();
        return;
    }

    epd_display_partial(image);
}

void epd_display_partial_base(const uint8_t *image)
{
    if (s_panel == EPD_PANEL_HS) {
        /* Both banks must hold the same frame: 0x26 is the reference the
         * partial waveform compares against. */
        epd_hs_enter_full();
        epd_hs_write_bank(0x24U, image);
        epd_hs_write_bank(0x26U, image);
        epd_hs_refresh();
        return;
    }

    if (s_panel != EPD_PANEL_V2) {
        epd_display(image);
        return;
    }

    epd_write_cmd(0x24);
    epd_write_image(image, EPD_BUFFER_SIZE);
    epd_write_cmd(0x26);
    epd_write_image(image, EPD_BUFFER_SIZE);
    epd_set_update_sequence(0xC7U);
}

void epd_sleep(void)
{
    if (s_panel == EPD_PANEL_V2) {
        epd_write_cmd(0x22);
        epd_write_byte(0xC3);
        epd_write_cmd(0x20);
    }

    epd_write_cmd(0x10);
    epd_write_byte(0x01);
    bsp_delay_ms(100U);
}

void epd_probe_begin(uint8_t value)
{
    uint8_t row[EPD_BUFFER_WIDTH];

    for (uint32_t i = 0U; i < EPD_BUFFER_WIDTH; i++) {
        row[i] = value;
    }

    epd_write_cmd(0x24);
    for (uint32_t y = 0U; y < EPD_PANEL_HEIGHT; y++) {
        epd_write_image(row, EPD_BUFFER_WIDTH);
    }

    bsp_delay_ms(2U);
}

void epd_probe_refresh(void)
{
    epd_write_cmd(0x22);
    if (s_panel == EPD_PANEL_V1) {
        epd_write_byte(0xC4);
        epd_write_cmd(0x20);
        epd_write_cmd(0xFF);
        return;
    }
    epd_write_byte(s_panel == EPD_PANEL_V4 ? 0xF7U : 0xC7U);
    epd_write_cmd(0x20);
}

void epd_raw_write(uint8_t cmd, const uint8_t *data, uint32_t length)
{
    epd_write_cmd(cmd);
    if (length > 0U) {
        epd_write_data(data, length);
    }
}

void epd_raw_read(uint8_t cmd, uint8_t *buffer, uint32_t length)
{
    bsp_epd_port_write_cmd(cmd);
    bsp_delay_ms(1U);

    for (uint32_t i = 0U; i < length; i++) {
        buffer[i] = bsp_epd_port_read_data();
    }
}

uint16_t epd_width(void)
{
    return EPD_PANEL_WIDTH;
}

uint16_t epd_height(void)
{
    return EPD_PANEL_HEIGHT;
}

uint32_t epd_buffer_size(void)
{
    return EPD_BUFFER_SIZE;
}