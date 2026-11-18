/*
 * main.c — PROYECTO 1: ADC POR POLLING (hal_simple_adc)
 * Autor: Sara
 *
 * PUNTO DE PARTIDA (IGUAL QUE EN LA GUIA):
 *   - gpio_Init():   PH1 COMO SALIDA (LED DE "LATIDO")
 *   - tim11_Init():  TIM11 CONMUTA EL LED CADA 250 ms DESDE SU INTERRUPCION
 *   - usart2_Init(): USART2 A 115200 8N1 (PA2 = TX, PA3 = RX)
 *   - RELOJ: HSI A 16 MHz, TODOS LOS BUSES A 16 MHz
 *
 * NUEVO EN EL PROYECTO 1:
 *   - adc1_Init():         ADC1, CANAL 8 (PB0 = A3), INICIO POR SOFTWARE
 *   - adc1_ReadAndPrint(): START -> ESPERAR EOC -> LEER -> IMPRIMIR
 *   - EL LAZO PRINCIPAL LEE EL ADC CADA 500 ms CON HAL_GetTick()
 */

#include "stm32f4xx_hal.h"
#include <stdio.h>                    /* snprintf */
#include <string.h>                   /* strlen   */

/* ============================ CONSTANTES ============================ */
#define ADC_TIMEOUT_MS   10U          /* MUCHO MAS QUE UNA CONVERSION (3.4 us) */
#define ADC_FULL_SCALE   4095U        /* MAYOR RESULTADO DE 12 BITS */
#define VREF_MV          3300U        /* VREF+ = 3.3 V EN LA NUCLEO */
#define ADC_PERIOD_MS    500U         /* UNA LECTURA CADA 500 ms */

/* ======================== VARIABLES GLOBALES ======================== */
/* LOS HANDLES SON GLOBALES PARA QUE stm32f4xx_it.c PUEDA USARLOS */
TIM_HandleTypeDef  htim11;            /* LATIDO DEL SISTEMA */
UART_HandleTypeDef huart2;            /* TERMINAL SERIAL */
ADC_HandleTypeDef  hadc1;             /* ADC1 — GLOBAL, COMO htim11 */

/* ==================== PROTOTIPOS DE FUNCIONES ==================== */
static void SystemClock_Config(void);
static void gpio_Init(void);
static void tim11_Init(void);
static void usart2_Init(void);
static void adc1_Init(void);
static void adc1_ReadAndPrint(void);
static void Error_Handler(void);

/* ============================== MAIN ============================== */
int main(void)
{
    HAL_Init();                       /* SYSTICK A 1 ms, CACHE, PRIORIDADES */
    SystemClock_Config();             /* HSI A 16 MHz */
    gpio_Init();                      /* PH1 COMO SALIDA */
    tim11_Init();                     /* LATIDO: LED CADA 250 ms */
    usart2_Init();                    /* 115200 8N1 */
    adc1_Init();                      /* CONFIGURA ADC1: CANAL 8 (PB0), INICIO POR SOFTWARE */

    char hello[] = "Hello from STM32\r\n";
    HAL_UART_Transmit(&huart2, (uint8_t *)hello, sizeof(hello) - 1U, 100U);

    uint32_t lastReadMs = 0;          /* INSTANTE DE LA ULTIMA LECTURA */

    while (1)
    {
        /* SOLO PREGUNTA SI YA PASARON 500 ms: EL LAZO QUEDA LIBRE PARA OTRAS TAREAS.
           LA RESTA SIGUE SIENDO CORRECTA CUANDO EL CONTADOR SE DESBORDA (49 DIAS) */
        if ((HAL_GetTick() - lastReadMs) >= ADC_PERIOD_MS)
        {
            lastReadMs = HAL_GetTick();
            adc1_ReadAndPrint();
        }
    }
}

/* ======================= CONFIGURACION DEL RELOJ ======================= */
/* HSI A 16 MHz, SIN PLL: SYSCLK = HCLK = APB1 = APB2 = 16 MHz */
static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

    RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_HSI;
    RCC_OscInitStruct.HSIState            = RCC_HSI_ON;
    RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_NONE;        /* SIN PLL */
    HAL_RCC_OscConfig(&RCC_OscInitStruct);

    RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                                       RCC_CLOCKTYPE_PCLK1  | RCC_CLOCKTYPE_PCLK2;
    RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_HSI;
    RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;           /* HCLK = 16 MHz */
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;             /* APB1 = 16 MHz */
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;             /* APB2 = 16 MHz */
    HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0);    /* 0 ESTADOS DE ESPERA */
}

/* ========================= CONFIGURACION GPIO ========================= */
/* PH1 COMO SALIDA PUSH-PULL: LED DE LATIDO */
static void gpio_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    __HAL_RCC_GPIOH_CLK_ENABLE();                                 /* RELOJ DEL PUERTO H */

    GPIO_InitStruct.Pin   = GPIO_PIN_1;
    GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;                  /* SALIDA PUSH-PULL */
    GPIO_InitStruct.Pull  = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOH, &GPIO_InitStruct);
}

/* ========================= CONFIGURACION TIM11 ========================= */
/*
 * TIM11 ESTA EN APB2 (16 MHz)
 * PSC = 15999 -> 1 kHz (1 ms POR TICK) ; ARR = 249 -> 250 ms
 * NO SE LE ASIGNA PRIORIDAD: QUEDA EN 0, LA MAS URGENTE
 */
static void tim11_Init(void)
{
    __HAL_RCC_TIM11_CLK_ENABLE();                                 /* RELOJ DE TIM11 EN APB2 */

    htim11.Instance               = TIM11;
    htim11.Init.Prescaler         = 15999;                        /* PSC */
    htim11.Init.CounterMode       = TIM_COUNTERMODE_UP;
    htim11.Init.Period            = 249;                          /* ARR */
    htim11.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    htim11.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    HAL_TIM_Base_Init(&htim11);

    HAL_TIM_Base_Start_IT(&htim11);                               /* ARRANCA CON INTERRUPCION DE UPDATE */
    HAL_NVIC_EnableIRQ(TIM1_TRG_COM_TIM11_IRQn);                  /* LINEA DE TIM11 EN EL NVIC */
}

/* ========================= CONFIGURACION USART2 ========================= */
/* USART2: PA2 = TX, PA3 = RX (AF7), 115200 8N1 — PUERTO COM VIRTUAL DEL ST-LINK */
static void usart2_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    /* PASO 1: RELOJES */
    __HAL_RCC_USART2_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    /* PASO 2: PINES EN FUNCION ALTERNA AF7 */
    GPIO_InitStruct.Pin       = GPIO_PIN_2 | GPIO_PIN_3;
    GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull      = GPIO_NOPULL;
    GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_LOW;
    GPIO_InitStruct.Alternate = GPIO_AF7_USART2;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

    /* PASO 3: PERIFERICO */
    huart2.Instance          = USART2;
    huart2.Init.BaudRate     = 115200;
    huart2.Init.WordLength   = UART_WORDLENGTH_8B;
    huart2.Init.StopBits     = UART_STOPBITS_1;
    huart2.Init.Parity       = UART_PARITY_NONE;
    huart2.Init.Mode         = UART_MODE_TX_RX;
    huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    huart2.Init.OverSampling = UART_OVERSAMPLING_16;
    HAL_UART_Init(&huart2);
}

/* ========================== CONFIGURACION ADC1 ========================== */
/*
 * CINCO PASOS, EN EL MISMO ORDEN DE SIEMPRE: RELOJES, PIN, PERIFERICO, CANAL, NVIC.
 * NO SE USA HAL_ADC_MspInit(): LOS RELOJES Y EL PIN SE CONFIGURAN AQUI,
 * ANTES DE HAL_ADC_Init(), PORQUE CON EL RELOJ APAGADO EL ADC IGNORA LAS ESCRITURAS.
 */
static void adc1_Init(void)
{
    GPIO_InitTypeDef       GPIO_InitStruct = {0};
    ADC_ChannelConfTypeDef sConfig         = {0};

    /* ---------- PARTE 1: RELOJES Y PIN ---------- */
    /* PASO 1: RELOJES — ADC1 (APB2) Y PUERTO B (AHB1) */
    __HAL_RCC_ADC1_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    /* PASO 2: PB0 EN MODO ANALOGICO (DESCONECTA LA ENTRADA DIGITAL DEL PIN) */
    GPIO_InitStruct.Pin  = GPIO_PIN_0;
    GPIO_InitStruct.Mode = GPIO_MODE_ANALOG;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

    /* ---------- PARTE 2: EL ADC COMPLETO ---------- */
    /* PASO 3: UNA CONVERSION, INICIADA POR SOFTWARE, 12 BITS, ALINEADA A LA DERECHA */
    hadc1.Instance                   = ADC1;
    hadc1.Init.ClockPrescaler        = ADC_CLOCK_SYNC_PCLK_DIV2;  /* 16 MHz / 2 = 8 MHz (MAX 36 MHz) */
    hadc1.Init.Resolution            = ADC_RESOLUTION_12B;        /* 0 ... 4095 */
    hadc1.Init.ScanConvMode          = DISABLE;                   /* UN SOLO CANAL */
    hadc1.Init.ContinuousConvMode    = DISABLE;                   /* UNA CONVERSION POR START */
    hadc1.Init.DiscontinuousConvMode = DISABLE;
    hadc1.Init.ExternalTrigConvEdge  = ADC_EXTERNALTRIGCONVEDGE_NONE;
    hadc1.Init.ExternalTrigConv      = ADC_SOFTWARE_START;        /* LA INICIA EL PROGRAMA */
    hadc1.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
    hadc1.Init.NbrOfConversion       = 1;                         /* SECUENCIA DE 1 CONVERSION */
    hadc1.Init.DMAContinuousRequests = DISABLE;
    hadc1.Init.EOCSelection          = ADC_EOC_SINGLE_CONV;       /* EOC AL FINAL DE CADA CONVERSION */
    if (HAL_ADC_Init(&hadc1) != HAL_OK)
    {
        Error_Handler();
    }

    /* ---------- PARTE 3: EL CANAL ---------- */
    /* PASO 4: CANAL 8 = PB0, PRIMERO (RANK 1) EN LA SECUENCIA, MUESTREO DE 15 CICLOS
       TCONV = (15 + 12) CICLOS / 8 MHz = 3.375 us */
    sConfig.Channel      = ADC_CHANNEL_8;
    sConfig.Rank         = 1;
    sConfig.SamplingTime = ADC_SAMPLETIME_15CYCLES;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
    {
        Error_Handler();
    }

    /* PASO 5: NVIC — NO SE USA: EN POLLING EL ADC NO GENERA INTERRUPCIONES */
}

/* ===================== LEER E IMPRIMIR UNA MUESTRA ===================== */
/* START -> ESPERAR EOC (CON TIMEOUT) -> LEER DR -> CONVERTIR A mV -> ENVIAR */
static void adc1_ReadAndPrint(void)
{
    char msg[48];

    HAL_ADC_Start(&hadc1);                                        /* ENCIENDE EL ADC E INICIA LA CONVERSION */

    if (HAL_ADC_PollForConversion(&hadc1, ADC_TIMEOUT_MS) == HAL_OK)
    {
        uint32_t raw = HAL_ADC_GetValue(&hadc1);                  /* LEER DR TAMBIEN BORRA EOC */
        uint32_t mv  = (raw * VREF_MV) / ADC_FULL_SCALE;          /* Vin = code x 3.3 V / 4095 */

        snprintf(msg, sizeof(msg), "adc = %lu (%lu mV)\r\n",
                 (unsigned long)raw, (unsigned long)mv);
    }
    else
    {
        snprintf(msg, sizeof(msg), "error: ADC timeout\r\n");     /* EOC NUNCA LLEGO */
    }

    HAL_UART_Transmit(&huart2, (uint8_t *)msg, strlen(msg), 100U);
}

/* ============================ CALLBACKS ============================ */
/* LATIDO: TIM11 CONMUTA EL LED DE PH1 CADA 250 ms */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM11)
    {
        HAL_GPIO_TogglePin(GPIOH, GPIO_PIN_1);
    }
}

/* ========================== MANEJO DE ERRORES ========================== */
/* SI UNA LLAMADA HAL FALLA, LA CPU SE DETIENE AQUI: EL LED DEJA DE PARPADEAR */
static void Error_Handler(void)
{
    __disable_irq();                                              /* APAGA INTERRUPCIONES (TAMBIEN EL LATIDO) */
    while (1)
    {
    }
}
