#include "bsp_epd_port.h"

#include "stm32g4xx.h"
#include "stm32g4xx_ll_bus.h"
#include "stm32g4xx_ll_gpio.h"
#include "stm32g4xx_ll_spi.h"

#include "bsp_system.h"

/* Panel wiring (STM32G431CBU6):
 *   SCK  PA5   SPI1_SCK   (AF5)
 *   MOSI PA7   SPI1_MOSI  (AF5)
 *   CS   PA4   GPIO output
 *   DC   PC4   GPIO output
 *   RST  PA6   GPIO output
 *   BUSY PA3   GPIO input, active high (high = busy)
 */
#define EPD_SPI SPI1

#define EPD_SCK_PORT GPIOA
#define EPD_SCK_PIN LL_GPIO_PIN_5

#define EPD_MOSI_PORT GPIOA
#define EPD_MOSI_PIN LL_GPIO_PIN_7

#define EPD_CS_PORT GPIOA
#define EPD_CS_PIN LL_GPIO_PIN_4

#define EPD_DC_PORT GPIOC
#define EPD_DC_PIN LL_GPIO_PIN_4

#define EPD_RST_PORT GPIOA
#define EPD_RST_PIN LL_GPIO_PIN_6

#define EPD_BUSY_PORT GPIOA
#define EPD_BUSY_PIN LL_GPIO_PIN_3

static uint8_t s_cs_burst = 0U;
static uint8_t s_dc_invert = 0U;
static uint8_t s_wire3 = 0U;
static uint8_t s_rst_invert = 0U;
static uint8_t s_spi_mode = 0U;
static uint8_t s_txn = 0U;

static void epd_spi_wait_done(void);

void bsp_epd_port_txn_begin(void)
{
    epd_spi_wait_done();
    LL_GPIO_ResetOutputPin(EPD_CS_PORT, EPD_CS_PIN);
    s_txn = 1U;
}

void bsp_epd_port_txn_end(void)
{
    epd_spi_wait_done();
    LL_GPIO_SetOutputPin(EPD_CS_PORT, EPD_CS_PIN);
    s_txn = 0U;
}

void bsp_epd_port_set_rst_invert(uint8_t enable)
{
    s_rst_invert = enable ? 1U : 0U;
}

uint8_t bsp_epd_port_rst_invert(void)
{
    return s_rst_invert;
}

void bsp_epd_port_set_spi_mode(uint8_t mode)
{
    s_spi_mode = (uint8_t)(mode & 0x03U);
}

uint8_t bsp_epd_port_spi_mode(void)
{
    return s_spi_mode;
}

static void epd_rst_write(uint8_t level)
{
    if ((level ^ s_rst_invert) != 0U) {
        LL_GPIO_SetOutputPin(EPD_RST_PORT, EPD_RST_PIN);
    } else {
        LL_GPIO_ResetOutputPin(EPD_RST_PORT, EPD_RST_PIN);
    }
}

void bsp_epd_port_set_wire3(uint8_t enable)
{
    s_wire3 = enable ? 1U : 0U;
}

uint8_t bsp_epd_port_wire3(void)
{
    return s_wire3;
}

void bsp_epd_port_set_dc_invert(uint8_t enable)
{
    s_dc_invert = enable ? 1U : 0U;
}

uint8_t bsp_epd_port_dc_invert(void)
{
    return s_dc_invert;
}

static void epd_gpio_output(GPIO_TypeDef *port, uint32_t pin)
{
    LL_GPIO_SetPinMode(port, pin, LL_GPIO_MODE_OUTPUT);
    LL_GPIO_SetPinOutputType(port, pin, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(port, pin, LL_GPIO_SPEED_FREQ_HIGH);
    LL_GPIO_SetPinPull(port, pin, LL_GPIO_PULL_NO);
}

static void epd_gpio_af(GPIO_TypeDef *port, uint32_t pin)
{
    LL_GPIO_SetPinMode(port, pin, LL_GPIO_MODE_ALTERNATE);
    LL_GPIO_SetPinOutputType(port, pin, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(port, pin, LL_GPIO_SPEED_FREQ_VERY_HIGH);
    LL_GPIO_SetPinPull(port, pin, LL_GPIO_PULL_NO);
    LL_GPIO_SetAFPin_0_7(port, pin, LL_GPIO_AF_5);
}

static void epd_spi_tx(uint8_t data)
{
    while (!LL_SPI_IsActiveFlag_TXE(EPD_SPI)) {
    }
    LL_SPI_TransmitData8(EPD_SPI, data);
}

static void epd_spi_wait_done(void)
{
    while (!LL_SPI_IsActiveFlag_TXE(EPD_SPI)) {
    }
    while (LL_SPI_IsActiveFlag_BSY(EPD_SPI)) {
    }
}

void bsp_epd_port_init(void)
{
    LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_GPIOA | LL_AHB2_GRP1_PERIPH_GPIOC);
    LL_APB2_GRP1_EnableClock(LL_APB2_GRP1_PERIPH_SPI1);

    /* Idle levels before the pins become outputs. */
    LL_GPIO_SetOutputPin(EPD_CS_PORT, EPD_CS_PIN);
    LL_GPIO_ResetOutputPin(EPD_DC_PORT, EPD_DC_PIN);
    epd_rst_write(1U);

    epd_gpio_output(EPD_CS_PORT, EPD_CS_PIN);
    epd_gpio_output(EPD_DC_PORT, EPD_DC_PIN);
    epd_gpio_output(EPD_RST_PORT, EPD_RST_PIN);

    /* Pull-down keeps a disconnected panel from looking permanently busy. */
    LL_GPIO_SetPinMode(EPD_BUSY_PORT, EPD_BUSY_PIN, LL_GPIO_MODE_INPUT);
    LL_GPIO_SetPinPull(EPD_BUSY_PORT, EPD_BUSY_PIN, LL_GPIO_PULL_DOWN);

    epd_gpio_af(EPD_SCK_PORT, EPD_SCK_PIN);
    epd_gpio_af(EPD_MOSI_PORT, EPD_MOSI_PIN);

    LL_SPI_Disable(EPD_SPI);
    LL_SPI_SetTransferDirection(EPD_SPI, LL_SPI_FULL_DUPLEX);
    LL_SPI_SetMode(EPD_SPI, LL_SPI_MODE_MASTER);
    LL_SPI_SetDataWidth(EPD_SPI, LL_SPI_DATAWIDTH_8BIT);
    LL_SPI_SetClockPolarity(EPD_SPI, (s_spi_mode & 0x02U) != 0U
                                        ? LL_SPI_POLARITY_HIGH : LL_SPI_POLARITY_LOW);
    LL_SPI_SetClockPhase(EPD_SPI, (s_spi_mode & 0x01U) != 0U
                                      ? LL_SPI_PHASE_2EDGE : LL_SPI_PHASE_1EDGE);
    LL_SPI_SetNSSMode(EPD_SPI, LL_SPI_NSS_SOFT);
    /* Software NSS needs the internal SSI level high; with SSI low a master
     * detects NSS asserted and faults (MODF), leaving the bus silent. */
    EPD_SPI->CR1 |= SPI_CR1_SSI;
    /* APB2 runs at 170 MHz, so /128 gives ~1.3 MHz; long jumper wires are
     * unreliable at the previous 5.3 MHz setting. */
    LL_SPI_SetBaudRatePrescaler(EPD_SPI, LL_SPI_BAUDRATEPRESCALER_DIV128);
    LL_SPI_SetTransferBitOrder(EPD_SPI, LL_SPI_MSB_FIRST);
    LL_SPI_Enable(EPD_SPI);
}

void bsp_epd_port_reset(void)
{
    /* Drive high first so a falling edge always exists, even when RST was
     * already low; a missing edge leaves the controller un-reset and its
     * stale register/LUT state corrupts the end of the next waveform. */
    epd_rst_write(1U);
    bsp_delay_ms(200U);
    epd_rst_write(0U);
    bsp_delay_ms(2U);
    epd_rst_write(1U);
    bsp_delay_ms(200U);
}

static void epd_dc_set(uint8_t data_mode)
{
    if ((data_mode ^ s_dc_invert) != 0U) {
        LL_GPIO_SetOutputPin(EPD_DC_PORT, EPD_DC_PIN);
    } else {
        LL_GPIO_ResetOutputPin(EPD_DC_PORT, EPD_DC_PIN);
    }
}

static void epd_bb_begin(void)
{
    LL_SPI_Disable(EPD_SPI);
    LL_GPIO_SetPinMode(EPD_SCK_PORT, EPD_SCK_PIN, LL_GPIO_MODE_OUTPUT);
    LL_GPIO_SetPinOutputType(EPD_SCK_PORT, EPD_SCK_PIN, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinMode(EPD_MOSI_PORT, EPD_MOSI_PIN, LL_GPIO_MODE_OUTPUT);
    LL_GPIO_SetPinOutputType(EPD_MOSI_PORT, EPD_MOSI_PIN, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_ResetOutputPin(EPD_SCK_PORT, EPD_SCK_PIN);
}

static void epd_bb_end(void)
{
    LL_GPIO_ResetOutputPin(EPD_SCK_PORT, EPD_SCK_PIN);
    epd_gpio_af(EPD_SCK_PORT, EPD_SCK_PIN);
    epd_gpio_af(EPD_MOSI_PORT, EPD_MOSI_PIN);
    LL_SPI_Enable(EPD_SPI);
}

/* 3-wire SPI frame: D/C bit first, then the data byte, MSB first. */
static void epd_bb_send9(uint8_t dc, uint8_t value)
{
    uint16_t frame = (uint16_t)(((uint16_t)(dc & 1U) << 8) | value);

    for (int i = 8; i >= 0; --i) {
        if (((frame >> i) & 1U) != 0U) {
            LL_GPIO_SetOutputPin(EPD_MOSI_PORT, EPD_MOSI_PIN);
        } else {
            LL_GPIO_ResetOutputPin(EPD_MOSI_PORT, EPD_MOSI_PIN);
        }
        bsp_delay_us(1U);
        LL_GPIO_SetOutputPin(EPD_SCK_PORT, EPD_SCK_PIN);
        bsp_delay_us(1U);
        LL_GPIO_ResetOutputPin(EPD_SCK_PORT, EPD_SCK_PIN);
    }
}

void bsp_epd_port_write_cmd(uint8_t cmd)
{
    if (s_wire3 != 0U) {
        epd_bb_begin();
        LL_GPIO_ResetOutputPin(EPD_CS_PORT, EPD_CS_PIN);
        epd_bb_send9(0U, cmd);
        epd_bb_end();
        return;
    }

    epd_dc_set(0U);

    /* Inside an explicit transaction CS stays low from begin to end. */
    if (s_txn != 0U) {
        epd_spi_tx(cmd);
        epd_spi_wait_done();
        return;
    }

    /* With CS held across a transaction, close the previous one first so the
     * controller sees a clean frame boundary before this command. */
    if (s_cs_burst != 0U) {
        LL_GPIO_SetOutputPin(EPD_CS_PORT, EPD_CS_PIN);
        bsp_delay_us(1U);
    }

    LL_GPIO_ResetOutputPin(EPD_CS_PORT, EPD_CS_PIN);
    epd_spi_tx(cmd);
    epd_spi_wait_done();

    /* Per the 4-wire write procedure, CS# must stay low across the command
     * byte and its parameter bytes; only D/C# changes between them. */
    if (s_cs_burst == 0U) {
        LL_GPIO_SetOutputPin(EPD_CS_PORT, EPD_CS_PIN);
    }
}

void bsp_epd_port_set_cs_burst(uint8_t enable)
{
    s_cs_burst = enable ? 1U : 0U;
}

uint8_t bsp_epd_port_cs_burst(void)
{
    return s_cs_burst;
}

void bsp_epd_port_write_data(const uint8_t *data, uint32_t length)
{
    if (s_wire3 != 0U) {
        epd_bb_begin();
        LL_GPIO_ResetOutputPin(EPD_CS_PORT, EPD_CS_PIN);
        for (uint32_t i = 0U; i < length; i++) {
            epd_bb_send9(1U, data[i]);
        }
        epd_bb_end();
        return;
    }

    epd_dc_set(1U);

    if (s_txn != 0U) {
        for (uint32_t i = 0U; i < length; i++) {
            epd_spi_tx(data[i]);
        }
        epd_spi_wait_done();
        return;
    }

    if (s_cs_burst != 0U) {
        /* CS stays low across commands, their parameters and whole RAM/LUT
         * bursts, matching the controller's 4-wire write procedure. */
        LL_GPIO_ResetOutputPin(EPD_CS_PORT, EPD_CS_PIN);
        for (uint32_t i = 0U; i < length; i++) {
            epd_spi_tx(data[i]);
        }
        epd_spi_wait_done();
        return;
    }

    for (uint32_t i = 0U; i < length; i++) {
        LL_GPIO_ResetOutputPin(EPD_CS_PORT, EPD_CS_PIN);
        epd_spi_tx(data[i]);
        epd_spi_wait_done();
        LL_GPIO_SetOutputPin(EPD_CS_PORT, EPD_CS_PIN);
    }
}

uint8_t bsp_epd_port_busy(void)
{
    return LL_GPIO_IsInputPinSet(EPD_BUSY_PORT, EPD_BUSY_PIN) ? 1U : 0U;
}

uint8_t bsp_epd_port_read_data(void)
{
    uint8_t value = 0U;

    epd_dc_set(1U);
    LL_GPIO_ResetOutputPin(EPD_CS_PORT, EPD_CS_PIN);

    /* Bit-bang the read: the panel drives SDA back while SCL is clocked. */
    LL_SPI_Disable(EPD_SPI);

    LL_GPIO_SetPinMode(EPD_SCK_PORT, EPD_SCK_PIN, LL_GPIO_MODE_OUTPUT);
    LL_GPIO_SetPinOutputType(EPD_SCK_PORT, EPD_SCK_PIN, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(EPD_SCK_PORT, EPD_SCK_PIN, LL_GPIO_SPEED_FREQ_LOW);
    LL_GPIO_ResetOutputPin(EPD_SCK_PORT, EPD_SCK_PIN);

    LL_GPIO_SetPinMode(EPD_MOSI_PORT, EPD_MOSI_PIN, LL_GPIO_MODE_INPUT);
    LL_GPIO_SetPinPull(EPD_MOSI_PORT, EPD_MOSI_PIN, LL_GPIO_PULL_UP);

    for (uint32_t i = 0U; i < 8U; i++) {
        LL_GPIO_ResetOutputPin(EPD_SCK_PORT, EPD_SCK_PIN);
        bsp_delay_us(2U);
        LL_GPIO_SetOutputPin(EPD_SCK_PORT, EPD_SCK_PIN);
        bsp_delay_us(2U);
        value <<= 1;
        if (LL_GPIO_IsInputPinSet(EPD_MOSI_PORT, EPD_MOSI_PIN)) {
            value |= 1U;
        }
    }

    LL_GPIO_ResetOutputPin(EPD_SCK_PORT, EPD_SCK_PIN);
    LL_GPIO_SetOutputPin(EPD_CS_PORT, EPD_CS_PIN);

    epd_gpio_af(EPD_SCK_PORT, EPD_SCK_PIN);
    epd_gpio_af(EPD_MOSI_PORT, EPD_MOSI_PIN);
    LL_SPI_Enable(EPD_SPI);

    return value;
}

void bsp_epd_port_busy_pullup(uint8_t enable)
{
    LL_GPIO_SetPinPull(EPD_BUSY_PORT, EPD_BUSY_PIN,
                       enable ? LL_GPIO_PULL_UP : LL_GPIO_PULL_DOWN);
}

void bsp_epd_port_debug_pin(uint8_t pin, uint8_t level)
{
    GPIO_TypeDef *port;
    uint32_t mask;

    switch (pin) {
    case 0U: port = EPD_SCK_PORT;  mask = EPD_SCK_PIN;  break;
    case 1U: port = EPD_MOSI_PORT; mask = EPD_MOSI_PIN; break;
    case 2U: port = EPD_DC_PORT;   mask = EPD_DC_PIN;   break;
    case 3U: port = EPD_CS_PORT;   mask = EPD_CS_PIN;   break;
    default: port = EPD_RST_PORT;  mask = EPD_RST_PIN;  break;
    }

    LL_GPIO_SetPinMode(port, mask, LL_GPIO_MODE_OUTPUT);
    LL_GPIO_SetPinOutputType(port, mask, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(port, mask, LL_GPIO_SPEED_FREQ_LOW);

    if (level != 0U) {
        LL_GPIO_SetOutputPin(port, mask);
    } else {
        LL_GPIO_ResetOutputPin(port, mask);
    }
}