/**
 * @file  display.c
 * @brief 应用层显示接口实现。
 *
 * 职责：
 * - 把文字/图形/图像画进 epd_gfx 的 framebuffer；
 * - 流式接收上位机的 1bpp 图像并逐行展开，不申请整幅图像缓冲；
 * - 在合适的时机把 framebuffer 推到面板（整屏刷新或局部刷新）。
 */
#include "display.h"

#include <string.h>

#include "bsp_system.h"
#include "epd_gfx.h"

/* 最宽逻辑图像：250 像素 = 32 字节/行 */
#define DISPLAY_MAX_STRIDE 32U

/* 图像传输状态。字段按“当前行”组织：
 * row_buf 只缓存一行，收满 stride 字节立即展开进 framebuffer。 */
typedef struct {
    uint8_t active;             /* 1 = 正在接收图像 */
    int16_t x;                  /* 左上角逻辑坐标 */
    int16_t y;
    int16_t w;                  /* 图像尺寸（像素） */
    int16_t h;
    uint8_t fg;                 /* 位 1 的颜色 */
    uint8_t bg;                 /* 位 0 的颜色 */
    uint8_t stride;             /* 每行字节数 (w + 7) / 8 */
    uint16_t row;               /* 当前接收到的行号 */
    uint8_t col;                /* 当前行已收到的字节数 */
    uint8_t row_buf[DISPLAY_MAX_STRIDE];
    uint32_t total;             /* 期望总字节数 = stride * h */
    uint32_t received;
    uint32_t crc;               /* 增量 CRC-32，end 时回给上位机比对 */
} display_image_t;

static display_image_t s_img;

/* 上一帧副本：局部刷新的参照帧。HanshowClock 的局刷实际不写 0x26，
 * 这里保留副本用于其它 profile / 换屏实验，以及记录“屏上现在是什么”。 */
static uint8_t s_prev[EPD_BUFFER_SIZE];
static uint8_t s_prev_valid;

/**
 * @brief 把状态码转成可打印的英文短句（串口应答用）。
 */
const char *display_status_str(display_status_t status)
{
    switch (status) {
    case DISPLAY_OK:
        return "ok";
    case DISPLAY_UNCHANGED:
        return "unchanged";
    case DISPLAY_ERR_PARAM:
        return "bad parameter";
    case DISPLAY_ERR_STATE:
        return "no active transfer";
    case DISPLAY_ERR_OVERFLOW:
        return "payload overflow";
    case DISPLAY_ERR_INCOMPLETE:
        return "payload incomplete";
    case DISPLAY_ERR_NO_BASELINE:
        return "no partial baseline, run pbase first";
    default:
        return "error";
    }
}

/**
 * @brief 增量 CRC-32（多项式 0xEDB88320），与 Python zlib.crc32 一致。
 *
 * 每收到一个图像字节更新一次，避免为整幅图像再开一块缓冲。
 */
static uint32_t crc32_byte(uint32_t crc, uint8_t byte)
{
    crc ^= byte;
    for (uint8_t i = 0U; i < 8U; i++) {
        crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
    }
    return crc;
}

/**
 * @brief 初始化显示层：清空图像传输状态，framebuffer 置白。
 */
void display_init(void)
{
    memset(&s_img, 0, sizeof(s_img));
    epd_gfx_init();
}

/**
 * @brief 返回 framebuffer 自上次刷新以来是否被修改过。
 */
uint8_t display_dirty(void)
{
    return epd_gfx_dirty();
}

/**
 * @brief 用单色填满整个 framebuffer（不刷新）。
 *
 * @param color EPD_COLOR_BLACK 或 EPD_COLOR_WHITE
 */
display_status_t display_clear(uint8_t color)
{
    epd_gfx_clear(color);
    return DISPLAY_OK;
}

/**
 * @brief 在 (x, y) 处写一行 UTF-8 文字（汉字/ASCII 混排，背景透明）。
 *
 * @param scale 放大倍数 1..8
 * @param text  UTF-8 字符串
 */
display_status_t display_text(int16_t x, int16_t y, uint8_t scale, const char *text)
{
    if (text == NULL || scale == 0U || scale > 8U) {
        return DISPLAY_ERR_PARAM;
    }

    epd_gfx_utf8_string(x, y, text, EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, scale);
    return DISPLAY_OK;
}

/**
 * @brief 画矩形（黑色描边；fill=1 时实心填充）。
 */
display_status_t display_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t fill)
{
    if (w <= 0 || h <= 0) {
        return DISPLAY_ERR_PARAM;
    }

    if (fill != 0U) {
        epd_gfx_fill_rect(x, y, w, h, EPD_COLOR_BLACK);
    } else {
        epd_gfx_rect(x, y, w, h, EPD_COLOR_BLACK);
    }
    return DISPLAY_OK;
}

/**
 * @brief 画任意直线（颜色由 color 指定）。
 */
display_status_t display_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color)
{
    epd_gfx_line(x0, y0, x1, y1, color);
    return DISPLAY_OK;
}

/**
 * @brief 放弃当前图像传输（'abort' 命令）。
 */
void display_image_abort(void)
{
    s_img.active = 0U;
}

/**
 * @brief 是否有图像传输正在进行。
 */
uint8_t display_image_active(void)
{
    return s_img.active;
}

/**
 * @brief 本次传输期望的载荷总字节数。
 */
uint32_t display_image_total(void)
{
    return s_img.total;
}

/**
 * @brief 已收到的载荷字节数。
 */
uint32_t display_image_received(void)
{
    return s_img.received;
}

/**
 * @brief 到目前为止的 CRC-32（终值取反），供上位机校验。
 */
uint32_t display_image_crc(void)
{
    return s_img.crc ^ 0xFFFFFFFFU;
}

/**
 * @brief 开始一幅 1bpp 图像传输。
 *
 * 载荷格式：行优先、MSB first，每行 stride=(w+7)/8 字节，共 stride*h 字节。
 * 位 1 画 fg，位 0 画 bg。begin 只记录参数，数据通过 display_image_data()
 * 分批送入，收满一行立即展开进 framebuffer。
 *
 * @param x/y 左上角逻辑坐标（允许部分在屏幕外，绘制时自动裁剪）
 * @param w/h 图像尺寸，w 最大 250，单行 stride 最大 32 字节
 * @param fg 位 1 的颜色，bg 位 0 的颜色
 */
display_status_t display_image_begin(int16_t x, int16_t y, int16_t w, int16_t h,
                                     uint8_t fg, uint8_t bg)
{
    uint32_t stride;

    if (s_img.active != 0U) {
        return DISPLAY_ERR_STATE;
    }
    if (w <= 0 || h <= 0 || w > (int16_t)EPD_PANEL_HEIGHT || h > (int16_t)EPD_PANEL_HEIGHT) {
        return DISPLAY_ERR_PARAM;
    }

    stride = ((uint32_t)w + 7U) / 8U;
    if (stride == 0U || stride > DISPLAY_MAX_STRIDE) {
        return DISPLAY_ERR_PARAM;
    }

    memset(&s_img, 0, sizeof(s_img));
    s_img.x = x;
    s_img.y = y;
    s_img.w = w;
    s_img.h = h;
    s_img.fg = (fg != 0U) ? 1U : 0U;
    s_img.bg = (bg != 0U) ? 1U : 0U;
    s_img.stride = (uint8_t)stride;
    s_img.total = stride * (uint32_t)h;
    s_img.received = 0U;
    s_img.crc = 0xFFFFFFFFU;
    s_img.active = 1U;
    return DISPLAY_OK;
}

/**
 * @brief 把一行 1bpp 源数据展开进 framebuffer（调用前 row_buf 已收满一行）。
 */
static void display_blit_row(void)
{
    int16_t py = (int16_t)(s_img.y + (int16_t)s_img.row);

    for (int16_t col = 0; col < s_img.w; col++) {
        uint8_t bit = (uint8_t)(0x80U >> (col & 0x07));

        if ((s_img.row_buf[(uint16_t)col >> 3] & bit) != 0U) {
            epd_gfx_set_pixel((int16_t)(s_img.x + col), py, s_img.fg);
        } else {
            epd_gfx_set_pixel((int16_t)(s_img.x + col), py, s_img.bg);
        }
    }
}

/**
 * @brief 追加一段图像载荷（字节流，可跨行、可多次调用）。
 *
 * 每收满一行就展开进 framebuffer；同时增量计算 CRC-32。
 * 超出 begin 声明的总字节数返回 DISPLAY_ERR_OVERFLOW。
 */
display_status_t display_image_data(const uint8_t *data, uint32_t length)
{
    if (s_img.active == 0U) {
        return DISPLAY_ERR_STATE;
    }
    if (data == NULL && length > 0U) {
        return DISPLAY_ERR_PARAM;
    }
    if ((s_img.received + length) > s_img.total) {
        return DISPLAY_ERR_OVERFLOW;
    }

    for (uint32_t i = 0U; i < length; i++) {
        s_img.row_buf[s_img.col] = data[i];
        s_img.crc = crc32_byte(s_img.crc, data[i]);
        s_img.received++;
        s_img.col++;

        if (s_img.col >= s_img.stride) {
            display_blit_row();
            s_img.row++;
            s_img.col = 0U;
        }
    }
    return DISPLAY_OK;
}

/**
 * @brief 结束图像传输：字节数必须与 begin 声明的一致。
 *
 * 本函数不刷新；由调用方（'end' 命令）再调用 display_flush()。
 */
display_status_t display_image_end(void)
{
    if (s_img.active == 0U) {
        return DISPLAY_ERR_STATE;
    }
    if (s_img.received != s_img.total) {
        return DISPLAY_ERR_INCOMPLETE;
    }

    s_img.active = 0U;
    return DISPLAY_OK;
}

/**
 * @brief 整屏刷新：把 framebuffer 推到面板。
 *
 * 内容与上次刷新一致时直接返回 DISPLAY_UNCHANGED，不付 6.2 s 波形代价。
 * 刷新本身阻塞等待 BUSY 变低。
 *
 * @param elapsed_ms 输出刷新耗时（毫秒），可为 NULL
 */
display_status_t display_flush(uint32_t *elapsed_ms)
{
    uint32_t start;

    if (epd_gfx_dirty() == 0U) {
        if (elapsed_ms != NULL) {
            *elapsed_ms = 0U;
        }
        return DISPLAY_UNCHANGED;
    }

    start = bsp_millis();
    epd_gfx_flush();
    s_prev_valid = 0U; /* 0x26 is not written by a full update */
    if (elapsed_ms != NULL) {
        *elapsed_ms = bsp_millis() - start;
    }
    return DISPLAY_OK;
}

/**
 * @brief 建立局部刷新基准：当前帧写两遍 RAM bank 并整屏刷新一次。
 *
 * 之后 display_flush_partial() 才能比较新旧帧。刷新约 6.2 s。
 */
display_status_t display_baseline(uint32_t *elapsed_ms)
{
    uint32_t start = bsp_millis();

    epd_gfx_flush_base();
    memcpy(s_prev, epd_gfx_framebuffer(), EPD_BUFFER_SIZE);
    s_prev_valid = 1U;
    if (elapsed_ms != NULL) {
        *elapsed_ms = bsp_millis() - start;
    }
    return DISPLAY_OK;
}

/**
 * @brief 局部刷新：只推新帧，让控制器只驱动变化的像素。
 *
 * 前提是已调用 display_baseline()，否则返回 DISPLAY_ERR_NO_BASELINE。
 * HS 档实测约 0.52 s（局部 LUT + 0xC7），时钟的秒刷新走这条路径。
 */
display_status_t display_flush_partial(uint32_t *elapsed_ms)
{
    uint32_t start;

    if (s_prev_valid == 0U) {
        return DISPLAY_ERR_NO_BASELINE;
    }
    if (epd_gfx_dirty() == 0U) {
        if (elapsed_ms != NULL) {
            *elapsed_ms = 0U;
        }
        return DISPLAY_UNCHANGED;
    }

    start = bsp_millis();
    epd_display_partial_pair(epd_gfx_framebuffer(), s_prev);
    memcpy(s_prev, epd_gfx_framebuffer(), EPD_BUFFER_SIZE);
    epd_gfx_mark_flushed();
    if (elapsed_ms != NULL) {
        *elapsed_ms = bsp_millis() - start;
    }
    return DISPLAY_OK;
}