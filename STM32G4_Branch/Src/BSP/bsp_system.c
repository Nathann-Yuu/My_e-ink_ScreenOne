/**
 * @file  bsp_system.c
 * @brief 系统时基与时钟树配置。
 *
 * 目标配置：HSE 8 MHz -> PLL -> SYSCLK 170 MHz；USB 单独用 HSI48。
 * 板上没有 8 MHz 晶振时自动退回 HSI16，保证固件在别的板子上也能跑。
 * bsp_millis()/bsp_delay_ms() 基于 SysTick（HAL tick），是所有超时与
 * 计时逻辑的时间基准。
 */
#include "bsp_system.h"

#include "stm32g4xx_hal.h"

static void bsp_clock_config(void);

/**
 * @brief 初始化 HAL、时钟树和 DWT 周期计数器。
 *
 * DWT 用于 bsp_delay_us() 的短延时（SPI 时序、复位脉冲等），
 * 精度高于毫秒时基。
 */
void bsp_system_init(void)
{
    HAL_Init();
    bsp_clock_config();

    /* 使能 DWT 周期计数器，供微秒级延时使用 */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

/**
 * @brief 返回上电以来的毫秒数（SysTick 累加，约 49 天回绕）。
 */
uint32_t bsp_millis(void)
{
    return HAL_GetTick();
}

/**
 * @brief 毫秒级阻塞延时，依赖 SysTick 中断，不能在关中断时使用。
 */
void bsp_delay_ms(uint32_t ms)
{
    HAL_Delay(ms);
}

/**
 * @brief 微秒级忙等延时，基于 DWT 周期计数器，可在关中断时使用。
 *
 * @param us 延时微秒数；参数过大时乘法可能溢出，调用方保持在毫秒级以内。
 */
void bsp_delay_us(uint32_t us)
{
    uint32_t cycles = us * (SystemCoreClock / 1000000U);
    uint32_t start = DWT->CYCCNT;

    while ((DWT->CYCCNT - start) < cycles) {
    }
}

/**
 * @brief 配置 HSE + PLL（170 MHz）与 USB 48 MHz 时钟源。
 *
 * PLL 参数：8 MHz / 2 * 85 / 2 = 170 MHz；Flash 4 等待周期。
 * HSE 启动失败时改用 HSI16：16 MHz / 4 * 85 / 2 = 170 MHz。
 * 任一步失败都进入 Error_Handler()，不会带着错误时钟继续跑。
 */
static void bsp_clock_config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};
    RCC_PeriphCLKInitTypeDef periph = {0};

    HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1_BOOST);

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE | RCC_OSCILLATORTYPE_HSI48;
    osc.HSEState = RCC_HSE_ON;
    osc.HSI48State = RCC_HSI48_ON;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM = RCC_PLLM_DIV2;
    osc.PLL.PLLN = 85U;
    osc.PLL.PLLP = RCC_PLLP_DIV2;
    osc.PLL.PLLQ = RCC_PLLQ_DIV2;
    osc.PLL.PLLR = RCC_PLLR_DIV2;

    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        /* 板上没有 8 MHz 晶振：退回 HSI16，PLL 输入改为 4 MHz */
        osc.HSEState = RCC_HSE_OFF;
        osc.OscillatorType = RCC_OSCILLATORTYPE_HSI | RCC_OSCILLATORTYPE_HSI48;
        osc.HSIState = RCC_HSI_ON;
        osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
        osc.PLL.PLLSource = RCC_PLLSOURCE_HSI;
        osc.PLL.PLLM = RCC_PLLM_DIV4;

        if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
            Error_Handler();
        }
    }

    /* USB 时钟固定 48 MHz，与系统时钟无关 */
    periph.PeriphClockSelection = RCC_PERIPHCLK_USB;
    periph.UsbClockSelection = RCC_USBCLKSOURCE_HSI48;
    if (HAL_RCCEx_PeriphCLKConfig(&periph) != HAL_OK) {
        Error_Handler();
    }

    clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV1;
    clk.APB2CLKDivider = RCC_HCLK_DIV1;

    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_4) != HAL_OK) {
        Error_Handler();
    }
}