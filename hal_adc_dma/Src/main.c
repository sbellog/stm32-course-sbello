/*
 * main.c — PROYECTO 3: DISPARO POR TIMER Y DMA (hal_adc_dma)
 * Autor: Sara
 *
 * PUNTO DE PARTIDA: LATIDO EN PH1 (TIM11), USART2 115200 8N1, HSI A 16 MHz
 * PROYECTO 2: COMANDOS POR INTERRUPCION DE USART2 ('m' SALUDO)
 *
 * NUEVO EN EL PROYECTO 3:
 *   - TIM3 A 40 kHz: CADA UPDATE ENVIA TRGO AL ADC Y SACA UN PWM POR PC9
 *     (CADA FLANCO DE SUBIDA EN PC9 = UNA MUESTRA)
 *   - 'c': CAPTURA 1024 MUESTRAS CON DMA2 STREAM0 (25.6 ms); PA11 EN ALTO DURANTE LA CAPTURA
 *   - AL TERMINAR: MIN, MAX, MEDIA, Vpp Y FRECUENCIA (SOLO MATEMATICA ENTERA)
 *   - 's': ENVIA LA CAPTURA, UN VALOR EN mV POR LINEA, PARA GRAFICAR EN COOLTERM
 *
 *   TIM3 --TRGO 40 kHz--> ADC1 (IN8 = PB0) --DR--> DMA2 STREAM0 --1024 COPIAS--> adcBuffer
 *   LA CPU NO HACE NADA POR MUESTRA: SOLO UNA INTERRUPCION AL FINAL DE LA CAPTURA
 */

#include "stm32f4xx_hal.h"
#include <stdio.h>                    /* snprintf */
#include <string.h>                   /* strlen   */

/* ============================ CONSTANTES ============================ */
#define ADC_FULL_SCALE       4095U    /* MAYOR RESULTADO DE 12 BITS */
#define VREF_MV              3300U    /* VREF+ = 3.3 V EN LA NUCLEO */

#define SAMPLE_RATE_HZ       40000U   /* TASA DE UPDATE DE TIM3 = TASA DE DISPARO DEL ADC */
#define SAMPLE_PERIOD_TICKS  400U     /* 16 MHz / 40 kHz */

#define ADC_BUFFER_SIZE      1024U    /* 1024 MUESTRAS = 25.6 ms A 40 kHz */
#define MARK_PORT            GPIOA    /* PA11: EN ALTO MIENTRAS CORRE UNA CAPTURA */
#define MARK_PIN             GPIO_PIN_11

#define MIN_SWING_COUNTS     100U     /* MENOS DE ~80 mV PICO A PICO: NO HAY SENAL */

/* ======================== VARIABLES GLOBALES ======================== */
/* LOS HANDLES SON GLOBALES: stm32f4xx_it.c LOS NECESITA, Y EL DE DMA DEBE
   SEGUIR EXISTIENDO MIENTRAS EL DMA LO USA (NO PUEDE SER LOCAL A UNA FUNCION) */
TIM_HandleTypeDef  htim11;            /* LATIDO DEL SISTEMA */
TIM_HandleTypeDef  htim3;             /* RELOJ DE MUESTREO */
UART_HandleTypeDef huart2;            /* TERMINAL SERIAL */
ADC_HandleTypeDef  hadc1;             /* ADC1 */
DMA_HandleTypeDef  hdma_adc1;         /* DMA2 STREAM0 — GLOBAL: stm32f4xx_it.c LO NECESITA */

static uint16_t adcBuffer[ADC_BUFFER_SIZE];   /* LO LLENA EL DMA */

/* COMPARTIDAS ENTRE INTERRUPCIONES Y EL LAZO: volatile */
volatile uint8_t dataReceive    = 0;  /* ULTIMO CARACTER RECIBIDO POR USART2 */
volatile uint8_t adcDone        = 0;  /* 1 = TERMINO UNA CAPTURA */
volatile uint8_t captureRunning = 0;  /* 1 = HAY UNA CAPTURA EN CURSO */

/* ESTADISTICAS DE UNA CAPTURA, EN CUENTAS CRUDAS */
typedef struct
{
    uint32_t min;
    uint32_t max;
    uint32_t mean;
} AdcStats;

/* ==================== PROTOTIPOS DE FUNCIONES ==================== */
static void SystemClock_Config(void);
static void gpio_Init(void);
static void tim11_Init(void);
static void tim3_Init(void);
static void usart2_Init(void);
static void adc1_Init(void);
static void adc1_StartCapture(void);
static uint32_t adc1_ToMillivolts(uint32_t raw);
static AdcStats adc1_ComputeStats(void);
static uint32_t adc1_MeasureFrequency(AdcStats st);
static void adc1_PrintMeasurements(void);
static void adc1_SendSamples(void);
static void uart_Print(const char *text);
static void Error_Handler(void);

/* ============================== MAIN ============================== */
int main(void)
{
    HAL_Init();                       /* SYSTICK A 1 ms, CACHE, PRIORIDADES */
    SystemClock_Config();             /* HSI A 16 MHz */
    gpio_Init();                      /* PH1 LATIDO, PA11 MARCA DE CAPTURA */
    tim11_Init();                     /* LATIDO: LED CADA 250 ms */
    usart2_Init();                    /* 115200 8N1, RX POR INTERRUPCION */
    adc1_Init();                      /* ADC1 + DMA2 STREAM0, DISPARADO POR TIM3 */
    tim3_Init();                      /* RELOJ DE MUESTREO: 40 kHz EN PC9, TRGO PARA EL ADC */

    uart_Print("Hello from STM32\r\n");

    while (1)
    {
        /* ---------- PARTE 1: COMANDOS QUE DEJO LA INTERRUPCION DE USART2 ---------- */
        if (dataReceive == 'm')
        {
            dataReceive = 0;
            uart_Print("Hello from STM32\r\n");
        }

        if (dataReceive == 'c')
        {
            dataReceive = 0;
            adc1_StartCapture();                                  /* ARRANCA Y VUELVE: EL DMA HACE EL RESTO */
        }

        if (dataReceive == 's')
        {
            dataReceive = 0;
            adc1_SendSamples();                                   /* LA ULTIMA CAPTURA, PARA LA GRAFICA */
        }

        /* ---------- PARTE 2: CAPTURA TERMINADA (BANDERA DEL CALLBACK) ---------- */
        if (adcDone)
        {
            adcDone = 0;
            adc1_PrintMeasurements();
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
/* PH1: LED DE LATIDO. PA11: MARCA DE CAPTURA PARA EL OSCILOSCOPIO */
static void gpio_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    __HAL_RCC_GPIOH_CLK_ENABLE();                                 /* RELOJ DEL PUERTO H */

    GPIO_InitStruct.Pin   = GPIO_PIN_1;
    GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;                  /* SALIDA PUSH-PULL */
    GPIO_InitStruct.Pull  = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOH, &GPIO_InitStruct);

    /* NUEVO: PA11 COMO SALIDA, EMPIEZA EN BAJO */
    __HAL_RCC_GPIOA_CLK_ENABLE();
    HAL_GPIO_WritePin(MARK_PORT, MARK_PIN, GPIO_PIN_RESET);

    GPIO_InitStruct.Pin   = MARK_PIN;
    GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull  = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;            /* FLANCOS LIMPIOS EN EL OSCILOSCOPIO */
    HAL_GPIO_Init(MARK_PORT, &GPIO_InitStruct);
}

/* ========================= CONFIGURACION TIM11 ========================= */
/* TIM11 (APB2, 16 MHz): PSC 15999, ARR 249 -> 250 ms. PRIORIDAD 0 (LA DE RESET) */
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

/* ========================== CONFIGURACION TIM3 ========================== */
/*
 * RELOJ DE MUESTREO. TIM3 CUENTA A 16 MHz (APB1):
 *   fs = 16 MHz / ((PSC + 1) x (ARR + 1)) = 16 MHz / (1 x 400) = 40 kHz   Ts = 25 us
 * EN CADA UPDATE ENVIA TRGO AL ADC. EL CANAL 4 SACA UN PWM POR PC9:
 * ALTO MIENTRAS CNT < 200, BAJO DE 200 A 399 -> EL FLANCO DE SUBIDA COINCIDE CON EL TRGO.
 * NO USA INTERRUPCIONES: TODO LO HACE EL HARDWARE.
 */
static void tim3_Init(void)
{
    GPIO_InitTypeDef        GPIO_InitStruct = {0};
    TIM_OC_InitTypeDef      sConfigOC       = {0};
    TIM_MasterConfigTypeDef sMasterConfig   = {0};

    /* ---------- PARTE 1: RELOJES Y PIN ---------- */
    __HAL_RCC_TIM3_CLK_ENABLE();                                  /* TIM3 EN APB1 */
    __HAL_RCC_GPIOC_CLK_ENABLE();

    /* PC9 = TIM3_CH4, FUNCION ALTERNA AF2 */
    GPIO_InitStruct.Pin       = GPIO_PIN_9;
    GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull      = GPIO_NOPULL;
    GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF2_TIM3;
    HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

    /* ---------- PARTE 2: BASE DE TIEMPO Y CANAL ---------- */
    htim3.Instance               = TIM3;
    htim3.Init.Prescaler         = 0;                             /* 16 MHz SIN DIVIDIR */
    htim3.Init.CounterMode       = TIM_COUNTERMODE_UP;
    htim3.Init.Period            = SAMPLE_PERIOD_TICKS - 1U;      /* ARR = 399 */
    htim3.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    if (HAL_TIM_PWM_Init(&htim3) != HAL_OK)
    {
        Error_Handler();
    }

    sConfigOC.OCMode     = TIM_OCMODE_PWM1;                       /* ALTO MIENTRAS CNT < CCR4 */
    sConfigOC.Pulse      = SAMPLE_PERIOD_TICKS / 2U;              /* CCR4 = 200 -> 50 % */
    sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
    sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
    if (HAL_TIM_PWM_ConfigChannel(&htim3, &sConfigOC, TIM_CHANNEL_4) != HAL_OK)
    {
        Error_Handler();
    }

    /* ---------- PARTE 3: DISPARO Y ARRANQUE ---------- */
    sMasterConfig.MasterOutputTrigger = TIM_TRGO_UPDATE;          /* TRGO EN CADA UPDATE */
    sMasterConfig.MasterSlaveMode     = TIM_MASTERSLAVEMODE_DISABLE;
    if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
    {
        Error_Handler();
    }

    HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_4);                     /* ENCIENDE LA SALIDA Y EL CONTADOR */
}

/* ========================= CONFIGURACION USART2 ========================= */
/* PA2 = TX, PA3 = RX (AF7), 115200 8N1, RECEPCION DE UN CARACTER POR INTERRUPCION */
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
 * ADC1 CANAL 8 (PB0), DISPARADO POR EL FLANCO DE SUBIDA DEL TRGO DE TIM3.
 * CADA RESULTADO LO COPIA DMA2 STREAM0 (CANAL 0) A adcBuffer.
 * EN MODO NORMAL EL STREAM SE DETIENE DESPUES DE LA ULTIMA COPIA: UNA CAPTURA POR START.
 */
static void adc1_Init(void)
{
    GPIO_InitTypeDef       GPIO_InitStruct = {0};
    ADC_ChannelConfTypeDef sConfig         = {0};

    /* ---------- PARTE 1: RELOJES Y PIN ---------- */
    __HAL_RCC_ADC1_CLK_ENABLE();                                  /* ADC1 EN APB2 */
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_DMA2_CLK_ENABLE();                                  /* NUEVO: DMA2 EN AHB1 */

    GPIO_InitStruct.Pin  = GPIO_PIN_0;                            /* PB0 = ADC1_IN8 */
    GPIO_InitStruct.Mode = GPIO_MODE_ANALOG;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

    /* ---------- PARTE 2: EL STREAM DE DMA ---------- */
    hdma_adc1.Instance                 = DMA2_Stream0;            /* ADC1 = DMA2, STREAM 0 ... */
    hdma_adc1.Init.Channel             = DMA_CHANNEL_0;           /* ... CANAL 0 (RM0383, TABLA DE PETICIONES) */
    hdma_adc1.Init.Direction           = DMA_PERIPH_TO_MEMORY;    /* DEL ADC A LA RAM */
    hdma_adc1.Init.PeriphInc           = DMA_PINC_DISABLE;        /* SIEMPRE EL MISMO REGISTRO DR */
    hdma_adc1.Init.MemInc              = DMA_MINC_ENABLE;         /* SIGUIENTE POSICION DEL BUFFER */
    hdma_adc1.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD; /* 12 BITS CABEN EN 16 */
    hdma_adc1.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD; /* uint16_t */
    hdma_adc1.Init.Mode                = DMA_NORMAL;              /* SE DETIENE AL TERMINAR */
    hdma_adc1.Init.Priority            = DMA_PRIORITY_HIGH;
    hdma_adc1.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;    /* MODO DIRECTO */
    if (HAL_DMA_Init(&hdma_adc1) != HAL_OK)
    {
        Error_Handler();
    }

    /* GUARDA LA DIRECCION DE hdma_adc1 DENTRO DE hadc1:
       ASI HAL_ADC_Start_DMA() ENCUENTRA EL STREAM */
    __HAL_LINKDMA(&hadc1, DMA_Handle, hdma_adc1);

    /* ---------- PARTE 3: EL ADC COMPLETO ---------- */
    hadc1.Instance                   = ADC1;
    hadc1.Init.ClockPrescaler        = ADC_CLOCK_SYNC_PCLK_DIV2;  /* 8 MHz -> 3.375 us POR CONVERSION */
    hadc1.Init.Resolution            = ADC_RESOLUTION_12B;
    hadc1.Init.ScanConvMode          = DISABLE;
    hadc1.Init.ContinuousConvMode    = DISABLE;                   /* UNA CONVERSION POR DISPARO */
    hadc1.Init.DiscontinuousConvMode = DISABLE;
    hadc1.Init.ExternalTrigConvEdge  = ADC_EXTERNALTRIGCONVEDGE_RISING; /* FLANCO DE SUBIDA ... */
    hadc1.Init.ExternalTrigConv      = ADC_EXTERNALTRIGCONV_T3_TRGO;    /* ... DEL TRGO DE TIM3 */
    hadc1.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
    hadc1.Init.NbrOfConversion       = 1;
    hadc1.Init.DMAContinuousRequests = DISABLE;                   /* SIN PETICIONES DESPUES DE LA ULTIMA COPIA */
    hadc1.Init.EOCSelection          = ADC_EOC_SINGLE_CONV;
    if (HAL_ADC_Init(&hadc1) != HAL_OK)
    {
        Error_Handler();
    }

    /* ---------- PARTE 4: CANAL Y NVIC ---------- */
    sConfig.Channel      = ADC_CHANNEL_8;
    sConfig.Rank         = 1;
    sConfig.SamplingTime = ADC_SAMPLETIME_15CYCLES;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
    {
        Error_Handler();
    }

    /* NVIC: EL DMA AVISA UNA VEZ POR CAPTURA (TRANSFERENCIA COMPLETA);
       EL ADC SOLO INTERRUMPE POR ERRORES (OVERRUN), NO POR CADA MUESTRA */
    HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(DMA2_Stream0_IRQn);
    HAL_NVIC_SetPriority(ADC_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(ADC_IRQn);
}

/* ========================= INICIAR UNA CAPTURA ========================= */
/* SUBE PA11 Y ARRANCA EL ADC CON DMA. LAS CONVERSIONES EMPIEZAN CON EL SIGUIENTE TRGO */
static void adc1_StartCapture(void)
{
    if (captureRunning)
    {
        uart_Print("busy: capture running\r\n");
        return;
    }

    captureRunning = 1;
    HAL_GPIO_WritePin(MARK_PORT, MARK_PIN, GPIO_PIN_SET);         /* MARCA: EMPIEZA LA CAPTURA */

    /* EL CAST SOLO SATISFACE AL COMPILADOR: EL DMA ESCRIBE MEDIAS PALABRAS
       PORQUE ASI LO DICE MemDataAlignment; EL BUFFER SIGUE SIENDO uint16_t */
    if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adcBuffer, ADC_BUFFER_SIZE) != HAL_OK)
    {
        HAL_GPIO_WritePin(MARK_PORT, MARK_PIN, GPIO_PIN_RESET);
        captureRunning = 0;
        uart_Print("error: ADC start\r\n");
    }
}

/* ========================== MEDICIONES ========================== */
/* CUENTAS -> mV:  Vin = code x 3300 mV / 4095 */
static uint32_t adc1_ToMillivolts(uint32_t raw)
{
    return (raw * VREF_MV) / ADC_FULL_SCALE;
}

/* MINIMO, MAXIMO Y MEDIA DE LA CAPTURA, EN CUENTAS.
   LA SUMA CABE EN 32 BITS: PEOR CASO 1024 x 4095 = 4 193 280 */
static AdcStats adc1_ComputeStats(void)
{
    AdcStats st;
    uint32_t sum = 0;

    st.min = ADC_FULL_SCALE;
    st.max = 0;

    for (uint32_t i = 0; i < ADC_BUFFER_SIZE; i++)
    {
        uint32_t x = adcBuffer[i];

        if (x < st.min) { st.min = x; }
        if (x > st.max) { st.max = x; }
        sum += x;
    }

    st.mean = sum / ADC_BUFFER_SIZE;
    return st;
}

/*
 * FRECUENCIA POR CRUCES ASCENDENTES CON HISTERESIS.
 * NIVEL MEDIO = (min + max) / 2; BANDA = 1/8 DE LA EXCURSION.
 * UN CRUCE CUENTA CUANDO LA SENAL SUBE POR ENCIMA DE (MEDIO + BANDA), Y EL SIGUIENTE
 * SOLO DESPUES DE BAJAR POR DEBAJO DE (MEDIO - BANDA): EL RUIDO NO GENERA CRUCES FALSOS.
 * f = fs x (CRUCES - 1) / (MUESTRAS ENTRE EL PRIMER Y EL ULTIMO CRUCE)  -> ERROR ~0.1 %
 * DEVUELVE 0 SI NO HAY SENAL O NO HAY AL MENOS DOS CRUCES.
 */
static uint32_t adc1_MeasureFrequency(AdcStats st)
{
    uint32_t swing = st.max - st.min;

    if (swing < MIN_SWING_COUNTS)
    {
        return 0;                                                 /* DC O SOLO RUIDO */
    }

    uint32_t mid   = (st.min + st.max) / 2U;
    uint32_t hyst  = swing / 8U;
    uint32_t high  = mid + hyst;                                  /* UMBRAL DE SUBIDA */
    uint32_t low   = mid - hyst;                                  /* UMBRAL DE REARME (mid >= hyst SIEMPRE) */

    uint8_t  armed = 0;                                           /* 1 = YA ESTUVO POR DEBAJO DE low */
    uint32_t count = 0;
    uint32_t first = 0;
    uint32_t last  = 0;

    for (uint32_t i = 0; i < ADC_BUFFER_SIZE; i++)
    {
        uint32_t x = adcBuffer[i];

        if (!armed && (x < low))
        {
            armed = 1;
        }
        else if (armed && (x > high))
        {
            armed = 0;                                            /* CRUCE ASCENDENTE */
            if (count == 0U) { first = i; }
            last = i;
            count++;
        }
    }

    if ((count < 2U) || (last == first))
    {
        return 0;
    }

    /* ENTERO REDONDEADO: (fs x PERIODOS + MITAD) / MUESTRAS */
    uint32_t samples = last - first;
    return ((SAMPLE_RATE_HZ * (count - 1U)) + (samples / 2U)) / samples;
}

/* IMPRIME LAS ESTADISTICAS EN mV Y LA FRECUENCIA (TODO EN ENTEROS) */
static void adc1_PrintMeasurements(void)
{
    char     msg[80];
    AdcStats st   = adc1_ComputeStats();
    uint32_t minV = adc1_ToMillivolts(st.min);
    uint32_t maxV = adc1_ToMillivolts(st.max);

    snprintf(msg, sizeof(msg), "min %lu max %lu mean %lu Vpp %lu (mV)\r\n",
             (unsigned long)minV, (unsigned long)maxV,
             (unsigned long)adc1_ToMillivolts(st.mean),
             (unsigned long)(maxV - minV));
    uart_Print(msg);

    /* FRECUENCIA */
    uint32_t f = adc1_MeasureFrequency(st);
    if (f != 0U)
    {
        snprintf(msg, sizeof(msg), "f = %lu Hz (%lu samples per period)\r\n",
                 (unsigned long)f, (unsigned long)(SAMPLE_RATE_HZ / f));
        uart_Print(msg);
    }
    else
    {
        uart_Print("f: no period found\r\n");
    }
}

/* ENVIA LA ULTIMA CAPTURA: UN VALOR EN mV POR LINEA (PESTANA DE GRAFICA DE COOLTERM) */
static void adc1_SendSamples(void)
{
    char msg[12];

    if (captureRunning)
    {
        uart_Print("busy: capture running\r\n");
        return;
    }

    for (uint32_t i = 0; i < ADC_BUFFER_SIZE; i++)
    {
        snprintf(msg, sizeof(msg), "%lu\r\n", (unsigned long)adc1_ToMillivolts(adcBuffer[i]));
        uart_Print(msg);
    }
}

/* ENVIA UN TEXTO TERMINADO EN '\0' POR USART2 (BLOQUEANTE, SOLO DESDE EL LAZO) */
static void uart_Print(const char *text)
{
    HAL_UART_Transmit(&huart2, (const uint8_t *)text, strlen(text), 100U);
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

/* LLEGO UN CARACTER POR USART2: PEDIR EL SIGUIENTE */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2)
    {
        HAL_UART_Receive_IT(&huart2, (uint8_t *)&dataReceive, 1);
    }
}

/*
 * AHORA SIGNIFICA "EL BUFFER ESTA LLENO" (1024 COPIAS), NO "TERMINO UNA CONVERSION".
 * CADENA: DMA2_Stream0_IRQHandler -> HAL_DMA_IRQHandler -> (FUNCION INTERNA DEL HAL) -> AQUI
 * SE DETIENE EL ADC: TIM3 SIGUE DISPARANDO Y, SIN NADIE QUE LEA DR, HABRIA OVERRUN.
 */
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC1)
    {
        HAL_ADC_Stop_DMA(hadc);                                   /* APAGA EL ADC HASTA LA PROXIMA 'c' */
        HAL_GPIO_WritePin(MARK_PORT, MARK_PIN, GPIO_PIN_RESET);   /* MARCA: TERMINO LA CAPTURA */
        captureRunning = 0;
        adcDone        = 1;
    }
}

/* ========================== MANEJO DE ERRORES ========================== */
/* SI UNA LLAMADA HAL FALLA, LA CPU SE DETIENE AQUI: EL LED DEJA DE PARPADEAR */
static void Error_Handler(void)
{
    __disable_irq();
    while (1)
    {
    }
}
