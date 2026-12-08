/**
 * @file  bsp_epd_port.c
 * @brief 面板硬件接口（ESP32）：SPI2、CS/DC/RST 与 BUSY。
 *
 * 与 STM32 版保持相同的时序约定：
 * - 4 线 SPI，mode 0，只写；
 * - 默认 CS 每字节抬一次（实测最稳定）；
 * - 复位产生完整的 高→低→高 跳变。
 *
 * ESP-IDF 的 spi_master 允许把 CS 交给硬件，但这里需要精确控制
 * “命令字节单独一个 CS 帧、每个数据字节一个 CS 帧”，因此 CS 用普通
 * GPIO，SPI 设备配置为 spics_io_num = -1。
 */
#include "bsp_epd_port.h"

#include "bsp_system.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"

/* 面板接线：见 bsp_epd_port.h。 */
#define EPD_PIN_SCK  18
#define EPD_PIN_MOSI 23
#define EPD_PIN_CS   4
#define EPD_PIN_DC   32
#define EPD_PIN_RST  33
#define EPD_PIN_BUSY 25

#define EPD_SPI_HOST SPI2_HOST
/* STM32 版在长杜邦线下用约 1.3 MHz；ESP32 取 1 MHz 留余量。 */
#define EPD_SPI_HZ   (1000 * 1000)

static spi_device_handle_t s_spi;
static bool s_bus_ready;

static void epd_tx(const uint8_t *data, size_t length)
{
    spi_transaction_t t = {
        .length = length * 8,
        .tx_buffer = data,
    };
    ESP_ERROR_CHECK(spi_device_polling_transmit(s_spi, &t));
}

void bsp_epd_port_init(void)
{
    gpio_config_t out_cfg = {
        .pin_bit_mask = (1ULL << EPD_PIN_CS) |
                        (1ULL << EPD_PIN_DC) |
                        (1ULL << EPD_PIN_RST),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&out_cfg));

    /* Idle levels before the panel is addressed. */
    gpio_set_level(EPD_PIN_CS, 1);
    gpio_set_level(EPD_PIN_DC, 0);
    gpio_set_level(EPD_PIN_RST, 1);

    /* Pull-down keeps a disconnected panel from looking permanently busy. */
    gpio_config_t busy_cfg = {
        .pin_bit_mask = 1ULL << EPD_PIN_BUSY,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&busy_cfg));

    if (s_bus_ready) {
        return;
    }

    spi_bus_config_t bus_cfg = {
        .mosi_io_num = EPD_PIN_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = EPD_PIN_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(EPD_SPI_HOST, &bus_cfg,
                                       SPI_DMA_CH_AUTO));

    spi_device_interface_config_t dev_cfg = {
        .clock_speed_hz = EPD_SPI_HZ,
        .mode = 0,
        .spics_io_num = -1,
        .queue_size = 1, /* 只用 polling 传输 */
    };
    ESP_ERROR_CHECK(spi_bus_add_device(EPD_SPI_HOST, &dev_cfg, &s_spi));
    s_bus_ready = true;
}

void bsp_epd_port_reset(void)
{
    /* 先拉高，保证即使 RST 原本为低也能产生完整下降沿。 */
    gpio_set_level(EPD_PIN_RST, 1);
    bsp_delay_ms(200U);
    gpio_set_level(EPD_PIN_RST, 0);
    bsp_delay_ms(2U);
    gpio_set_level(EPD_PIN_RST, 1);
    bsp_delay_ms(200U);
}

void bsp_epd_port_write_cmd(uint8_t cmd)
{
    gpio_set_level(EPD_PIN_DC, 0);
    gpio_set_level(EPD_PIN_CS, 0);
    epd_tx(&cmd, 1);
    gpio_set_level(EPD_PIN_CS, 1);
}

void bsp_epd_port_write_data(const uint8_t *data, uint32_t length)
{
    gpio_set_level(EPD_PIN_DC, 1);

    for (uint32_t i = 0; i < length; i++) {
        gpio_set_level(EPD_PIN_CS, 0);
        epd_tx(&data[i], 1);
        gpio_set_level(EPD_PIN_CS, 1);
    }
}

uint8_t bsp_epd_port_busy(void)
{
    return gpio_get_level(EPD_PIN_BUSY) ? 1U : 0U;
}

uint8_t bsp_epd_port_read_data(void)
{
    return 0xFFU;
}