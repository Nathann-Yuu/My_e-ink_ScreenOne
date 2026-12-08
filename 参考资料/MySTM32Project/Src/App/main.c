/* USER CODE BEGIN Header */
/*---------------------------------------
- WeAct Studio Official Link
- taobao: weactstudio.taobao.com
- aliexpress: weactstudio.aliexpress.com
- github: github.com/WeActStudio
- gitee: gitee.com/WeAct-TC
- blog: www.weact-tc.cn
---------------------------------------*/
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : 主程序 — WS2812VibeCode
  *                   集成 WS2812B 矩阵灯光、PC6 心跳灯、USB CDC 命令控制
  ******************************************************************************
  */

/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "ws2812.h"
#include "led_mode.h"
#include "heartbeat.h"
#include "usb_cmd.h"
#include "usbd_conf.h"
#include "usb_device.h"
#include "usbd_cdc_if.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);

/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{
  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  HAL_Delay(200);

  /* Initialize WS2812B matrix driver (PA7) */
  ws2812_init();

  /* Initialize lighting mode engine (default: rainbow) */
  led_mode_init();

  /* Initialize heartbeat LED on PC6 (TIM3_CH1 PWM) */
  heartbeat_init();

  /* Initialize board button PC13 as input with pull-down */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  GPIO_InitTypeDef btn = {0};
  btn.Pin = GPIO_PIN_13;
  btn.Mode = GPIO_MODE_INPUT;
  btn.Pull = GPIO_PULLDOWN;
  HAL_GPIO_Init(GPIOC, &btn);

  /* --- CRITICAL: Initialize USB BEFORE any ws2812_show() calls ---
   *  ws2812_show() disables interrupts for ~2.4ms per frame.
   *  If USB enumeration starts during this time, the USB RESET interrupt
   *  will be missed, causing enumeration failure.
   *
   *  Solution: Start USB first, wait for host to finish enumeration,
   *  then display startup greeting.
   */
  
  /* Initialize USB device (pulls D+ high via DPPU, triggers enumeration) */
  MX_USB_Device_Init();

  /* Initialize USB command handler (depends on USB) */
  usb_cmd_init();

  /* Wait for USB enumeration to complete (host needs ~100-500ms) */
  /* During this time, USB interrupts are enabled and will be handled */
  HAL_Delay(500);

  /* --- Startup greeting AFTER USB enumeration ---
   *  Now it's safe to disable interrupts briefly for LED timing.
   *  The greeting provides visual confirmation that system is ready.
   */
  ws2812_set_all(WS2812_RED);
  ws2812_show();
  HAL_Delay(300);
  ws2812_set_all(WS2812_GREEN);
  ws2812_show();
  HAL_Delay(300);
  ws2812_set_all(WS2812_BLUE);
  ws2812_show();
  HAL_Delay(300);
  ws2812_clear();
  ws2812_show();

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */

    /* --- Process USB CDC received data (command dispatching) --- */
    CDC_Process();

    /* --- Advance WS2812 lighting mode animation frame --- */
    led_mode_tick();

    /* --- Update heartbeat LED PWM duty --- */
    heartbeat_tick();

    /* --- Button: cycle lighting modes --- */
    if (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_13) == GPIO_PIN_SET) {
        /* Wait for release (simple debounce) */
        HAL_Delay(50);
        while (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_13) == GPIO_PIN_SET);
        HAL_Delay(50);

        led_mode_t next = led_mode_get() + 1;
        if (next >= LED_MODE_COUNT) next = (led_mode_t)1;
        led_mode_set(next);
    }
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  *        HSE(8MHz) → PLL(x85 /2 /2) → SYSCLK = 170MHz
  *        HSI48 → USB (48MHz via CRS)
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1_BOOST);

  /** Configure LSE Drive Capability
  */
  HAL_PWR_EnableBkUpAccess();
  __HAL_RCC_LSEDRIVE_CONFIG(RCC_LSEDRIVE_LOW);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI48 | RCC_OSCILLATORTYPE_HSE
                              | RCC_OSCILLATORTYPE_LSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.LSEState = RCC_LSE_ON;
  RCC_OscInitStruct.HSI48State = RCC_HSI48_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = RCC_PLLM_DIV2;
  RCC_OscInitStruct.PLL.PLLN = 85;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = RCC_PLLQ_DIV2;
  RCC_OscInitStruct.PLL.PLLR = RCC_PLLR_DIV2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /* Wait for HSI48 to stabilize before configuring USB clock */
  HAL_Delay(2);

  /** Select HSI48 as USB clock source (must be done after OscConfig)
  */
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};
  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_USB;
  PeriphClkInit.UsbClockSelection = RCC_USBCLKSOURCE_HSI48;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
                              | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
