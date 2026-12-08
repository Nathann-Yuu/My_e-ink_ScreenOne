/**
 * @file  epd.c
 * @brief 面板驱动：各 profile 的初始化、RAM 写入与刷新。
 *
 * 面板：汉朔 2.13" HINK-E0213A04（250x122 单色），按 SSD1680 兼容方式驱动。
 * BUSY 高电平 = 忙。默认 profile 是 HS（0x11=0x03，行优先寻址），与本工程
 * 的 framebuffer 布局一致；HC/V1/V2/V3/V4/B73 仅作诊断或换屏备用。
 *
 * 刷新分两类：
 * - 全刷：写 0x24 后 0x22=0xC7 + 0x20，HS 档约 6.2 s；
 * - 局刷：不能用 0x22=0xFF（出厂 LUT 没有局部相位，只驱动边框）。
 *   正确做法来自 HanshowClock：把 29 字节局部表 s_lut_hs_partial 写进 0x32，
 *   仍然用 0xC7/0x20 触发；2026-12-07 在本机目视验证，约 0.52 s/帧
 *   （详见开发调测记录 §10.7）。
 *
 * 图像数据写入前按 s_data_invert 取反（面板 RAM 的 1 = 黑，图形层 1 = 白）；
 * LUT 与命令参数不取反。
 */
#include "epd.h"

#include "bsp_epd_port.h"
#include "bsp_system.h"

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

/* HanshowClock 的局部波形（reiyawea/HanshowClock，lut.h 里的 LUT_partial）。
 *
 * 关键点：这块屏的局刷不是用 0x22=0xFF 选的。参考驱动把这张 29 字节表
 * 写进 0x32，然后仍然用和全刷相同的 0xC7/0x20 触发；两张表布局相同，
 * 但局部表只保留一段很短的驱动相位，所以整页更新时间降到秒级。
 * 该序列在本机上仍处于验证阶段（见开发调测记录 §10.7）。 */
static const uint8_t s_lut_hs_partial[29] = {
    0x18, 0x81, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0F, 0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00,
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

/**
 * @brief 发送一个命令字节（D/C = 0）。
 */
static void epd_write_cmd(uint8_t cmd)
{
    bsp_epd_port_write_cmd(cmd);
}

/**
 * @brief 发送一个数据字节（D/C = 1）。
 */
static void epd_write_byte(uint8_t data)
{
    bsp_epd_port_write_data(&data, 1U);
}

/**
 * @brief 发送一段数据（参数或 LUT，不取反）。D/C 由调用方事先设置。
 */
static void epd_write_data(const uint8_t *data, uint32_t length)
{
    bsp_epd_port_write_data(data, length);
}

/**
 * @brief 发送图像数据；s_data_invert=1 时按 64 字节分块取反后发送。
 *
 * 分块是为了避免额外申请 4 KB 临时缓冲。只有图像数据取反，
 * LUT/命令参数仍走 epd_write_data()，两者不要混用。
 */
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

/**
 * @brief 等待 BUSY 变低，超时 EPD_BUSY_TIMEOUT_MS 后返回。
 *
 * 先等 50 ms 是因为控制器在 0x20 之后才会拉高 BUSY，立即采样可能读到低；
 * 超时返回只是防止死等，调用方仍应结合耗时判断刷新是否真的发生。
 */
static void epd_wait_busy(void)
{
    uint32_t start;

    bsp_delay_ms(50U); /* BUSY asserts a short time after the trigger */
    start = bsp_millis();

    while (bsp_epd_port_busy() != 0U) { /* BUSY high = busy */
        if ((bsp_millis() - start) >= EPD_BUSY_TIMEOUT_MS) {
            return;
        }
        bsp_delay_ms(1U);
    }
}

/**
 * @brief 通用刷新触发：0x22=sequence，0x20 启动，等待 BUSY。
 *
 * @param sequence 显示更新控制 2 的值（0xC7 全刷、0x0C 局部等）
 */
static void epd_set_update_sequence(uint8_t sequence)
{
    epd_write_cmd(0x22);
    epd_write_byte(sequence);
    epd_write_cmd(0x20);
    epd_wait_busy();
}

/**
 * @brief 选择面板 profile（只改变量，不重新初始化；切换后需 epd_init）。
 */
void epd_set_panel(epd_panel_t panel)
{
    s_panel = panel;
}

/**
 * @brief 当前 profile。
 */
epd_panel_t epd_panel(void)
{
    return s_panel;
}

/**
 * @brief 设置图像取反（面板极性随插拔状态变化，见 epd_config.h）。
 */
void epd_set_data_invert(uint8_t enable)
{
    s_data_invert = (enable != 0U) ? 1U : 0U;
}

/**
 * @brief 当前图像取反设置。
 */
uint8_t epd_data_invert(void)
{
    return s_data_invert;
}

/**
 * @brief V4（SSD1680 OTP 波形）RAM 窗口与计数器设置。
 */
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

/**
 * @brief V4 全刷初始化：软复位、窗口、读内部温度传感器，使用 OTP 波形。
 */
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

/**
 * @brief V4 局部模式初始化（诊断用）。
 */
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

/**
 * @brief V1（2017 款 SSD1675）初始化：30 字节 LUT，刷新码 0xC4。
 */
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

/**
 * @brief HS 初始化（本机默认）：行优先寻址 + 升压 + VCOM + 出厂 30 字节 LUT。
 *
 * 关键寄存器：0x01=250 行；0x0C 升压软启动；0x2C VCOM=0xA8；
 * 0x11=0x03（X/Y 递增，AM=X，与行优先 framebuffer 匹配）；
 * 0x21=0x0D；0x32 出厂全刷 LUT。
 */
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

    /* Display Update Control 1，照 HanshowClock 设置：打开 bypass 选项，
     * 让 0x20 直接把 RAM 内容驱到面板（pattern display）。局部波形需要它。 */
    epd_write_cmd(0x21);
    epd_write_byte(0x0D);

    epd_write_cmd(0x32);
    epd_write_data(s_lut_hs, sizeof(s_lut_hs));
}

/**
 * @brief HC 初始化（照抄 HanshowClock）：列优先寻址，仅作诊断。
 *
 * 0x11=0x06（AM=Y、Y 递增、X 递减）配合其列优先字库；本工程 framebuffer
 * 是行优先，直接用 HC 会得到镜像/错位画面。保留它是为了复现参考驱动的
 * 时序（尤其是 0x21=0x0D）。
 */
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

/**
 * @brief V3（UC8151）初始化：153 字节波形 + gate/source/VCOM，刷新码 0xC7。
 */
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

/**
 * @brief V1/V2 风格 RAM 窗口：X 0..15，Y 0..249，计数器归零。
 */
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

/**
 * @brief V1：设窗口后整帧写入 0x24。
 */
static void epd_v1_write_ram(const uint8_t *image)
{
    epd_v1_set_window();
    epd_write_cmd(0x24);
    epd_write_image(image, EPD_BUFFER_SIZE);
}

/**
 * @brief V1 刷新：0x22=0xC4 + 0x20（该 profile 的刷新码与 HS 不同）。
 */
static void epd_v1_refresh(void)
{
    epd_write_cmd(0x22);
    epd_write_byte(0xC4);
    epd_write_cmd(0x20);
    epd_write_cmd(0xFF);
    epd_wait_busy();
}

/**
 * @brief HS RAM 窗口：X 字节 0..15，Y 0..250。
 */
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
/**
 * @brief HS：写一帧到 RAM（0x24 = 新帧，0x26 = 参照帧）。
 *
 * 参考驱动在每行前重新设置光标，这里保持一致；图像按行取反发送。
 */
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

/**
 * @brief HS：整帧写入 0x24。
 */
static void epd_hs_write_ram(const uint8_t *image)
{
    epd_hs_write_bank(0x24U, image);
}

/**
 * @brief HS：只重写一个原生坐标窗口的 RAM，缩短 SPI 写入；局刷波形仍扫全屏。
 *
 * 窗口按 8 像素对齐到字节；调用前窗口外的 0x24 内容保持不变。
 */
static void epd_hs_write_bank_window(uint8_t bank_cmd, const uint8_t *image,
                                     uint16_t xs, uint16_t xe,
                                     uint16_t ys, uint16_t ye)
{
    uint8_t xb0 = (uint8_t)(xs / 8U);
    uint8_t xb1 = (uint8_t)(xe / 8U);

    epd_write_cmd(0x44);
    epd_write_byte(xb0);
    epd_write_byte(xb1);
    epd_write_cmd(0x45);
    epd_write_byte((uint8_t)(ys & 0xFFU));
    epd_write_byte((uint8_t)(ys >> 8));
    epd_write_byte((uint8_t)(ye & 0xFFU));
    epd_write_byte((uint8_t)(ye >> 8));

    for (uint16_t y = ys; y <= ye; y++) {
        epd_write_cmd(0x4E);
        epd_write_byte(xb0);
        epd_write_cmd(0x4F);
        epd_write_byte((uint8_t)(y & 0xFFU));
        epd_write_byte((uint8_t)(y >> 8));
        epd_write_cmd(bank_cmd);
        epd_write_image(&image[(uint32_t)y * EPD_BUFFER_WIDTH + xb0],
                        (uint32_t)(xb1 - xb0 + 1U));
    }
}

/* Set after a partial update.  The controller stays in partial mode and
 * ignores 0x22=0xC7 until it is reset and re-initialised, so a full refresh
 * must leave partial mode first. */
static uint8_t s_hs_partial_active;

/**
 * @brief 从局刷模式回到可全刷状态。
 *
 * 0x22=0xFF 之后控制器可能停在局部模式，直接发 0xC7 不会启动波形。
 * 这里复位并重新初始化。注意新的局刷实验（局部 LUT + 0xC7）不需要这条
 * 路径，但在其验证通过前保留，保证整屏刷新始终可靠。
 */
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

/**
 * @brief 把一个波形表写进 0x32。
 *
 * 本屏靠表内容区分全刷/局刷，而不是靠 0x22 的取值；局刷会覆盖 0x32，
 * 所以每次刷新前都要重新指向正确的表。
 */
static void epd_hs_load_lut(const uint8_t *lut, uint32_t length)
{
    epd_write_cmd(0x32);
    epd_write_data(lut, length);
}

/**
 * @brief HS 整屏刷新：先恢复全刷 LUT，再 0x22=0xC7 + 0x20 + 0xFF，
 *        等待 BUSY（约 6.2 s）。
 */
static void epd_hs_refresh(void)
{
    epd_hs_load_lut(s_lut_hs, sizeof(s_lut_hs)); /* 局刷后恢复全刷表 */
    epd_write_cmd(0x22);
    epd_write_byte(0xC7); /* Waveshare uses 0xC4; Hanshow needs 0xC7 */
    epd_write_cmd(0x20);
    epd_write_cmd(0xFF);
    epd_wait_busy();
    bsp_delay_ms(100U);
}

/**
 * @brief HS 局部刷新（HanshowClock 方案，已在本机验证）。
 *
 * 写入 29 字节局部 LUT，然后仍用 0xC7/0x20 触发。不要用 0xFF——
 * 那是“局部显示模式”，本屏出厂 LUT 里没有对应的波形。
 * 实测约 0.52 s/帧；连续使用有残影，上层用偏移与周期全刷缓解。
 */
static void epd_hs_partial_refresh(void)
{
    epd_hs_load_lut(s_lut_hs_partial, sizeof(s_lut_hs_partial));
    epd_write_cmd(0x22);
    epd_write_byte(0xC7);
    epd_write_cmd(0x20);
    epd_wait_busy();
    s_hs_partial_active = 1U;
    bsp_delay_ms(50U);
}

/**
 * @brief HC：设置窗口与光标（X 从右端递减），配合 0x11=0x06。
 */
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

/**
 * @brief HC：整帧写入 0x24（列优先寻址，画面相对行优先数据是反的）。
 */
static void epd_hc_draw(const uint8_t *image)
{
    epd_hc_begin_ram();
    epd_write_cmd(0x24);
    epd_write_image(image, EPD_BUFFER_SIZE);
}

/**
 * @brief HC 刷新：写 29 字节 LUT 后 0xC7 + 0x20（HanshowClock 的原样时序）。
 */
static void epd_hc_update(void)
{
    epd_write_cmd(0x32);
    epd_write_data(s_lut_hc, sizeof(s_lut_hc));
    epd_write_cmd(0x22);
    epd_write_byte(0xC7);
    epd_write_cmd(0x20);
    epd_wait_busy();
}

/**
 * @brief B73（GxEPD2 GDEH0213B73）初始化：90 字节 LUT，诊断用。
 */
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

/**
 * @brief V2 全刷初始化：Waveshare 2.13 V2 的 70 字节 LUT 与电压配置。
 *
 * 注意 V2 使用 0x11=0x01（Y 递减），其整帧写入顺序与本工程的行优先
 * framebuffer 不一致；默认 profile 不用它。
 */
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

/**
 * @brief V2 局部初始化：Waveshare 的 70 字节局部 LUT + 0x37 + 0x22=0xC0。
 *
 * 这是 SSD1680 常见的局部波形做法；本屏未验证，仅保留作为对照。
 */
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

/**
 * @brief 面板初始化入口：复位后按当前 profile 下发初始化序列。
 *
 * @param mode EPD_REFRESH_PARTIAL 时 V2/V4 会走局部初始化；其余 profile
 *             的局部/全刷初始化相同（HS 的局刷需要换 LUT，见文件头）。
 */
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

/**
 * @brief 整屏填色并刷新。
 *
 * @param color EPD_COLOR_BLACK 或 EPD_COLOR_WHITE
 */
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

/**
 * @brief 整屏刷新一帧图像（各 profile 按各自初始化的寻址方式写入）。
 *
 * @param image 4000 字节 framebuffer（行优先，每行 16 字节，1 = 白）
 */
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

/**
 * @brief 同一帧写入 0x24 和 0x26 后刷新（诊断：验证控制器显示哪个 bank）。
 *
 * @param update_sequence 0x22 的值，由调用方指定
 */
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

/**
 * @brief 局部刷新一帧（不带参照帧）。
 *
 * 不同 profile 用不同方式触发；HS 换局部 LUT 后用 0xC7，实测有效。
 */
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

void epd_display_partial_window(const uint8_t *image, uint16_t x, uint16_t y,
                                uint16_t w, uint16_t h)
{
    if (w == 0U || h == 0U || x >= EPD_PANEL_WIDTH || y >= EPD_PANEL_HEIGHT) {
        return;
    }
    if ((uint32_t)x + w > EPD_PANEL_WIDTH) {
        w = (uint16_t)(EPD_PANEL_WIDTH - x);
    }
    if ((uint32_t)y + h > EPD_PANEL_HEIGHT) {
        h = (uint16_t)(EPD_PANEL_HEIGHT - y);
    }
    if (s_panel != EPD_PANEL_HS) {
        epd_display_partial(image);
        return;
    }

    epd_hs_write_bank_window(0x24U, image, x, (uint16_t)(x + w - 1U),
                             y, (uint16_t)(y + h - 1U));
    epd_hs_partial_refresh();
}

/**
 * @brief 带显式参照帧的局部刷新。
 *
 * `previous` 是面板当前显示的内容，`image` 是目标内容。HS 档按
 * HanshowClock 的做法只写新帧（0x24），`previous` 不使用；
 * 其它 profile 转发给 epd_display_partial()。
 */
void epd_display_partial_pair(const uint8_t *image, const uint8_t *previous)
{
    if (s_panel == EPD_PANEL_HS) {
        /* HanshowClock 只写新帧（0x24），不写 0x26 参照 bank；局刷波形
         * 由 LUT 内容决定。`previous` 因此在本 profile 上不使用。 */
        (void)previous;
        epd_hs_write_ram(image);
        epd_hs_partial_refresh();
        return;
    }

    epd_display_partial(image);
}

/**
 * @brief 建立局部刷新基准：同一帧写入两个 bank 后整屏刷新一次。
 *
 * 之后的局刷以这一帧为参照；时钟启动和每 10 分钟的全刷都走这里。
 */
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

/**
 * @brief 面板进入深睡眠（0x10=0x01）；V2 先走 0xC3 断电流程。
 *
 * 唤醒需要重新复位并 epd_init()。
 */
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

/**
 * @brief 诊断：载入纯色画面但不等待刷新结束。
 *
 * 配合 epd_probe_refresh() 可在外部采样 BUSY，测量真实波形时长。
 */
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

/**
 * @brief 诊断：触发刷新但不等待 BUSY，返回时波形可能仍在进行。
 */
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

/**
 * @brief 原始命令写入（诊断）：直接发 cmd + 数据，不经过任何 profile 逻辑。
 */
void epd_raw_write(uint8_t cmd, const uint8_t *data, uint32_t length)
{
    epd_write_cmd(cmd);
    if (length > 0U) {
        epd_write_data(data, length);
    }
}

/**
 * @brief 原始回读（诊断）。本屏 SDA 无回读通路，结果恒为 0xFF。
 */
void epd_raw_read(uint8_t cmd, uint8_t *buffer, uint32_t length)
{
    bsp_epd_port_write_cmd(cmd);
    bsp_delay_ms(1U);

    for (uint32_t i = 0U; i < length; i++) {
        buffer[i] = bsp_epd_port_read_data();
    }
}

/**
 * @brief 面板原生宽度（122）。
 */
uint16_t epd_width(void)
{
    return EPD_PANEL_WIDTH;
}

/**
 * @brief 面板原生高度（250）。
 */
uint16_t epd_height(void)
{
    return EPD_PANEL_HEIGHT;
}

/**
 * @brief framebuffer 字节数（4000）。
 */
uint32_t epd_buffer_size(void)
{
    return EPD_BUFFER_SIZE;
}