/*
 * main.c — PROYECTO 2: INTERRUPCIONES (hal_adc_interrupt)
 * Autor: Sara
 *
 * PUNTO DE PARTIDA (IGUAL QUE EN LA GUIA):
 *   - gpio_Init():   PH1 COMO SALIDA (LED DE "LATIDO")
 *   - tim11_Init():  TIM11 CONMUTA EL LED CADA 250 ms DESDE SU INTERRUPCION
 *   - usart2_Init(): USART2 A 115200 8N1 (PA2 = TX, PA3 = RX)
 *   - RELOJ: HSI A 16 MHz, TODOS LOS BUSES A 16 MHz
 *
 * PROYECTO 1: adc1_Init() CONFIGURA ADC1, CANAL 8 (PB0 = A3), INICIO POR SOFTWARE
 *
 * NUEVO EN EL PROYECTO 2:
 *   - USART2 RECIBE UN CARACTER A LA VEZ POR INTERRUPCION
 *       'm' -> IMPRIME EL SALUDO      'c' -> LEE EL ADC
 *   - 'c' INICIA LA CONVERSION CON HAL_ADC_Start_IT() Y VUELVE DE INMEDIATO;
 *     EL RESULTADO LLEGA EN HAL_ADC_ConvCpltCallback()
 *   - LAS INTERRUPCIONES SOLO DEJAN DATOS Y BANDERAS; EL LAZO HACE EL TRABAJO LENTO
 */

#include "stm32f4xx_hal.h"
#include <stdio.h>                    /* snprintf */
#include <string.h>                   /* strlen   */

/* ============================ CONSTANTES ============================ */
#define ADC_FULL_SCALE   4095U        /* MAYOR RESULTADO DE 12 BITS */
#define VREF_MV          3300U        /* VREF+ = 3.3 V EN LA NUCLEO */

/* ======================== VARIABLES GLOBALES ======================== */
/* LOS HANDLES SON GLOBALES PARA QUE stm32f4xx_it.c PUEDA USARLOS */
TIM_HandleTypeDef  htim11;            /* LATIDO DEL SISTEMA */
UART_HandleTypeDef huart2;            /* TERMINAL SERIAL */
ADC_HandleTypeDef  hadc1;             /* ADC1 — GLOBAL, COMO htim11 */

/* ULTIMO CARACTER RECIBIDO POR USART2 — SE ESCRIBE EN LA INTERRUPCION, SE LEE EN EL LAZO */
volatile uint8_t dataReceive = 0;

/* RESULTADO DEL ADC — SE ESCRIBE EN LA INTERRUPCION, SE LEE EN EL LAZO */
volatile uint32_t adcRawData = 0;
volatile uint8_t  adcDone    = 0;

/* ==================== PROTOTIPOS DE FUNCIONES ==================== */
static void SystemClock_Config(void);
static void gpio_Init(void);
static void tim11_Init(void);
static void usart2_Init(void);
static void adc1_Init(void);
static void adc1_PrintValue(uint32_t raw);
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

    while (1)
    {
        /* ---------- PARTE 1: LLEGO UN CARACTER: EJECUTAR EL COMANDO Y OLVIDARLO ---------- */
        if (dataReceive != 0)
        {
            if (dataReceive == 'm')
            {
                HAL_UART_Transmit(&huart2, (uint8_t *)hello, sizeof(hello) - 1U, 100U);
            }

            /* && SE EVALUA DE IZQUIERDA A DERECHA: HAL_ADC_Start_IT() SOLO SE LLAMA SI
               EL COMANDO ES 'c', Y EL ERROR SOLO SE IMPRIME SI ESA LLAMADA FALLA.
               HAL_ADC_Start_IT() VUELVE DE INMEDIATO: NO ESPERA EL RESULTADO */
            if ((dataReceive == 'c') && (HAL_ADC_Start_IT(&hadc1) != HAL_OK))
            {
                HAL_UART_Transmit(&huart2, (uint8_t *)"ADC error\r\n", 11, 100U);
            }

            dataReceive = 0;                                      /* LISTO PARA EL SIGUIENTE COMANDO */
        }

        /* ---------- PARTE 2: RESULTADO QUE DEJO LA INTERRUPCION DEL ADC ---------- */
        if (adcDone)
        {
            adcDone = 0;
            adc1_PrintValue(adcRawData);                          /* FORMATEAR Y ENVIAR: TRABAJO LENTO, AQUI */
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

    /* PASO 4: NVIC — USART2 CON PRIORIDAD 1 (EL LATIDO, CON 0, PUEDE INTERRUMPIRLO) */
    HAL_NVIC_SetPriority(USART2_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(USART2_IRQn);

    /* PASO 5: PEDIR EL PRIMER CARACTER. EL CAST QUITA volatile A PROPOSITO:
       EL HAL ESCRIBE EL BYTE DENTRO DE LA INTERRUPCION */
    HAL_UART_Receive_IT(&huart2, (uint8_t *)&dataReceive, 1);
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

    /* PASO 5: NVIC — ADC CON PRIORIDAD 1. ESTE ES EL SEGUNDO "INTERRUPTOR";
       EL PRIMERO LO ENCIENDE HAL_ADC_Start_IT() EN CADA LECTURA */
    HAL_NVIC_SetPriority(ADC_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(ADC_IRQn);
}

/* ========================= IMPRIMIR UNA MUESTRA ========================= */
/* CONVIERTE UN VALOR CRUDO A mV Y LO ENVIA. SE LLAMA DESDE EL LAZO, NUNCA DESDE UN CALLBACK */
static void adc1_PrintValue(uint32_t raw)
{
    char     msg[48];
    uint32_t mv = (raw * VREF_MV) / ADC_FULL_SCALE;               /* Vin = code x 3.3 V / 4095 */

    snprintf(msg, sizeof(msg), "adc = %lu (%lu mV)\r\n",
             (unsigned long)raw, (unsigned long)mv);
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

/* LLEGO UN CARACTER POR USART2: dataReceive YA LO CONTIENE */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2)
    {
        /* CADA LLAMADA RECIBE UN SOLO CARACTER Y APAGA LA INTERRUPCION DE RX:
           HAY QUE PEDIR EL SIGUIENTE, O LA SEGUNDA TECLA NUNCA LLEGA */
        HAL_UART_Receive_IT(&huart2, (uint8_t *)&dataReceive, 1);
    }
}

/* TERMINO UNA CONVERSION: GUARDAR EL VALOR, LEVANTAR LA BANDERA Y SALIR */
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC1)
    {
        adcRawData = HAL_ADC_GetValue(hadc);                      /* LEER DR BORRA EOC */
        adcDone    = 1;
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
