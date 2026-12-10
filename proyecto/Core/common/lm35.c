/*
 ==============================================================================
 lm35.c - TEMPERATURA CON EL LM35: ADC1 + DMA2 + TIM2 (MUESTREO)
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   Mide el voltaje que entrega el LM35 en PA0 con el ADC1 de 12 bits y lo
   convierte en grados Celsius. El LM35 da 10 mV por grado:
       10 C -> 0.10 V      25 C -> 0.25 V      100 C -> 1.00 V
   Como esta alimentado a 5 V pero su salida nunca pasa de 1.5 V, se puede
   conectar directo al pin (el ADC aguanta hasta 3.3 V).

 COMO SE MIDE (SIN USAR LA CPU)

   TIM2 (TRGO CADA 10 ms) --> ADC1 CONVIERTE PA0 --> DMA2 STREAM0 --> adc_samples[]

   - El TIM2 desborda 100 veces por segundo y en cada desborde manda un pulso
     por su salida interna TRGO. No tiene pin ni interrupcion.
   - Ese pulso dispara una conversion del ADC1 (EXTSEL = TIM2_TRGO).
   - El DMA2 copia cada resultado de ADC1_DR al arreglo adc_samples[] de 50
     posiciones, en modo circular: al llenarlo vuelve a empezar solo.
   - Cada vez que se llena (50 muestras x 10 ms = 0.5 s) el DMA avisa con su
     interrupcion de "transferencia completa" (TC). El callback solo levanta
     lm35_ready_flag; la FSM ve la bandera (evento EV_TEMP_READY) y calcula.

 POR QUE PROMEDIAR
   El LM35 da muy poco voltaje (0.25 V a 25 C), asi que el ruido pesa: una
   cuenta del ADC es 3.3 V / 4095 = 0.8 mV = 0.08 C. Promediando 50 muestras
   la lectura queda mucho mas quieta.

 LA CUENTA
   mV = promedio x 3300 / 4095          (4095 cuentas = 3.3 V = 3300 mV)
   decimas de grado = mV                 (10 mV por grado = 1 mV por decima)
   Ej: promedio = 310 cuentas -> 310 x 3300 / 4095 = 249 mV -> 24.9 C

 PERIFERICOS Y REGISTROS
   RCC_APB2ENR (ADC1EN), RCC_AHB1ENR (GPIOAEN, DMA2EN), RCC_APB1ENR (TIM2EN).
   GPIOA_MODER (PA0 = 11 analogico).
   ADC_CCR (ADCPRE: 100 MHz / 4 = 25 MHz), ADC_CR1 (RES = 12 bits),
   ADC_CR2 (EXTEN = flanco de subida, EXTSEL = TIM2_TRGO, DMA, DDS, ADON),
   ADC_SQR1 (L = 1 conversion), ADC_SQR3 (SQ1 = canal 0),
   ADC_SMPR2 (SMP0 = 480 ciclos).
   DMA2_S0CR (canal 0, periferico -> memoria, 16 bits, circular),
   DMA2_S0NDTR (50), DMA2_S0PAR (&ADC1_DR), DMA2_S0M0AR (adc_samples).
   TIM2_PSC = 9999 (cuenta a 10 kHz), TIM2_ARR = 99 (desborda cada 10 ms),
   TIM2_CR2 (MMS = 010: TRGO en cada update).
   NVIC: DMA2_Stream0_IRQn (aviso de arreglo lleno) y ADC_IRQn (overrun).
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "lm35.h"              /* MIS FUNCIONES PUBLICAS DEL LM35 */
#include "system.h"            /* PARA USAR Error_Handler() */

#define LM35_SAMPLES        50U                              /* MUESTRAS QUE SE PROMEDIAN (0.5 s A 100 Hz) */
#define LM35_SAMPLE_HZ      100U                             /* MUESTRAS POR SEGUNDO */
#define LM35_TICK_HZ        10000U                           /* EL CONTADOR DEL TIM2 AVANZA A 10 kHz */
#define ADC_FULL_SCALE      4095                             /* 12 BITS: LA CUENTA MAS ALTA */
#define ADC_VREF_MV         3300                             /* 3.3 V = 3300 mV (VOLTAJE DE REFERENCIA DE LA NUCLEO) */

ADC_HandleTypeDef hadc1;                                     /* HANDLE DEL ADC1 (GLOBAL: LO USA EL VECTOR EN stm32f4xx_it.c) */
DMA_HandleTypeDef hdma_adc1;                                 /* HANDLE DEL DMA2 STREAM 0 (GLOBAL: LO USA EL VECTOR) */
static TIM_HandleTypeDef htim2;                              /* HANDLE DEL TIM2 (SOLO LO USA ESTE ARCHIVO: NO TIENE INTERRUPCION) */

static volatile uint16_t adc_samples[LM35_SAMPLES];          /* AQUI ESCRIBE EL DMA (volatile: LO CAMBIA EL HARDWARE, NO EL PROGRAMA) */
static volatile bool lm35_ready_flag = false;                /* LA LEVANTA EL CALLBACK DEL DMA CUANDO EL ARREGLO SE LLENA */

static void     lm35_adc_init(void);                         /* PRIVADA: CONFIGURA EL ADC1 */
static void     lm35_trigger_init(void);                     /* PRIVADA: CONFIGURA EL TIM2 */
static uint32_t lm35_trigger_clock_hz(void);                 /* PRIVADA: RELOJ QUE LE LLEGA AL TIM2 */

/* ================= ARRANQUE ================= */
/* ORDEN: ADC LISTO Y ESPERANDO -> DMA ARMADO -> RECIEN AHI ARRANCO EL TIM2 */
/* ---------------------------------------------------------------------------
 * lm35_init()
 * QUE HACE : Deja midiendo el LM35 solo, 100 veces por segundo.
 * COMO     : Configura el ADC1 y el TIM2, arranca el ADC con DMA (queda esperando
 *            el disparo) y por ultimo arranca el TIM2.
 * LA LLAMA : app_init().
 * --------------------------------------------------------------------------- */
void lm35_init(void)                                        /* CONFIGURA TODO LO DEL LM35 */
{
    lm35_adc_init();                                         /* 1. ADC1 CON EL CANAL 0 (TODAVIA SIN DISPARO) */
    lm35_trigger_init();                                     /* 2. TIM2 COMO RELOJ DE MUESTREO (TODAVIA QUIETO) */
    if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_samples, LM35_SAMPLES) != HAL_OK) {  /* 3. DMA2_S0: PAR = &ADC1_DR, M0AR = adc_samples, NDTR = 50; ADC_CR2: DMA = 1, ADON = 1 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    if (HAL_TIM_Base_Start(&htim2) != HAL_OK) {              /* 4. TIM2_CR1, BIT CEN = 1 (SIN _IT: NO HAY INTERRUPCION, SOLO EL PULSO TRGO) */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
}

/* ================= LECTURAS ================= */
/* ---------------------------------------------------------------------------
 * lm35_take_ready()
 * QUE HACE : Dice si ya se llenaron las 50 muestras y baja la bandera.
 * COMO     : Lee lm35_ready_flag; si esta arriba la pone en false y devuelve true.
 * LA LLAMA : get_next_event() (app.c): si devuelve true es el evento
 *            EV_TEMP_READY.
 * --------------------------------------------------------------------------- */
bool lm35_take_ready(void)                                  /* LEE Y BAJA LA BANDERA */
{
    if (!lm35_ready_flag) {                                  /* TODAVIA NO SE LLENA? */
        return false;                                        /* NO HAY EVENTO */
    }
    lm35_ready_flag = false;                                 /* BAJO LA BANDERA: ESTE AVISO YA SE ATENDIO */
    return true;                                             /* SI HAY EVENTO */
}

/* ---------------------------------------------------------------------------
 * lm35_get_raw()
 * QUE HACE : Devuelve el promedio de las 50 muestras, en cuentas (0..4095).
 * COMO     : Suma el arreglo y divide entre 50. El DMA sigue escribiendo mientras
 *            tanto, pero son muestras casi iguales y no cambia el resultado.
 * LA LLAMA : lm35_get_mv() y app.c (para mostrar las cuentas).
 * --------------------------------------------------------------------------- */
uint16_t lm35_get_raw(void)                                 /* PROMEDIO EN CUENTAS */
{
    uint32_t sum = 0U;                                       /* SUMA DE LAS MUESTRAS (50 x 4095 CABE DE SOBRA EN 32 BITS) */
    uint32_t i = 0U;                                         /* CONTADOR */

    for (i = 0U; i < LM35_SAMPLES; i++) {                    /* RECORRO LAS 50 MUESTRAS */
        sum += adc_samples[i];                               /* LAS VOY SUMANDO */
    }
    return (uint16_t)(sum / LM35_SAMPLES);                   /* PROMEDIO = SUMA / 50 */
}

/* ---------------------------------------------------------------------------
 * lm35_get_mv()
 * QUE HACE : Pasa el promedio a milivoltios.
 * COMO     : mV = cuentas x 3300 / 4095 (con enteros, multiplicando primero).
 * LA LLAMA : lm35_get_celsius_x10() y app.c.
 * --------------------------------------------------------------------------- */
int32_t lm35_get_mv(void)                                   /* PROMEDIO EN mV */
{
    return ((int32_t)lm35_get_raw() * ADC_VREF_MV) / ADC_FULL_SCALE;  /* EJ: 310 x 3300 / 4095 = 249 mV */
}

/* ---------------------------------------------------------------------------
 * lm35_get_celsius_x10()
 * QUE HACE : Devuelve la temperatura en decimas de grado (253 = 25.3 C).
 * COMO     : El LM35 da 10 mV por grado, o sea 1 mV por decima: el numero de mV
 *            ES el numero de decimas. Uso decimas para no usar float.
 * LA LLAMA : app.c.
 * --------------------------------------------------------------------------- */
int32_t lm35_get_celsius_x10(void)                          /* TEMPERATURA x 10 */
{
    return lm35_get_mv();                                    /* 249 mV -> 249 DECIMAS = 24.9 C */
}

/* ================= CALLBACKS DE LA HAL ================= */
/* ---------------------------------------------------------------------------
 * HAL_ADC_ConvCpltCallback()
 * QUE HACE : Avisa que el DMA ya lleno las 50 muestras.
 * COMO     : Solo levanta lm35_ready_flag (nada de calcular aqui).
 * LA LLAMA : La HAL, desde DMA2_Stream0_IRQHandler (bandera TCIF0), cada 0.5 s.
 * --------------------------------------------------------------------------- */
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)      /* LA LLAMA LA HAL AL FINAL DEL ARREGLO */
{
    if (hadc->Instance == ADC1) {                            /* ME ASEGURO DE QUE SEA EL ADC1 */
        lm35_ready_flag = true;                              /* LEVANTO LA BANDERA Y ME VOY */
    }
}

/* SI EL ADC TIENE UN OVERRUN (UN DATO NUEVO LLEGO ANTES DE QUE EL DMA GUARDARA
   EL ANTERIOR) EL ADC DEJA DE PEDIR DMA Y LA LECTURA SE CONGELA. AQUI LO
   DETENGO Y LO VUELVO A ARRANCAR */
/* ---------------------------------------------------------------------------
 * HAL_ADC_ErrorCallback()
 * QUE HACE : Recupera el ADC si hubo overrun o error del DMA.
 * COMO     : Detiene ADC y DMA, limpia el estado de la HAL y vuelve a arrancar.
 * LA LLAMA : La HAL, desde ADC_IRQHandler o DMA2_Stream0_IRQHandler.
 * --------------------------------------------------------------------------- */
void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *hadc)         /* LA LLAMA LA HAL SI EL ADC TIENE UN ERROR */
{
    if (hadc->Instance != ADC1) {                            /* SOLO ATIENDO EL ADC1 */
        return;                                              /* NO ERA EL MIO */
    }
    (void)HAL_ADC_Stop_DMA(hadc);                            /* ADC_CR2: ADON = 0 Y DMA = 0; DMA2_S0CR: EN = 0 */
    hadc->State = HAL_ADC_STATE_READY;                       /* BORRO EL ESTADO DE ERROR QUE GUARDA LA HAL */
    hadc->ErrorCode = HAL_ADC_ERROR_NONE;                    /* BORRO EL CODIGO DE ERROR */
    (void)HAL_ADC_Start_DMA(hadc, (uint32_t *)adc_samples, LM35_SAMPLES);  /* LO VUELVO A ARRANCAR IGUAL QUE AL INICIO */
}

/* HAL_ADC_Init() LLAMA SOLA ESTA FUNCION: RELOJES, PIN, DMA Y NVIC */
/* ---------------------------------------------------------------------------
 * HAL_ADC_MspInit()
 * QUE HACE : Prepara lo que el ADC1 necesita alrededor: relojes, pin, DMA y NVIC.
 * COMO     : Prende ADC1, GPIOA y DMA2; PA0 en modo analogico; DMA2 Stream0 canal
 *            0 circular de 16 bits; habilita DMA2_Stream0_IRQn y ADC_IRQn.
 * LA LLAMA : La HAL, sola, desde HAL_ADC_Init().
 * --------------------------------------------------------------------------- */
void HAL_ADC_MspInit(ADC_HandleTypeDef *hadc)               /* CONFIGURA RELOJES, PIN, DMA Y NVIC DEL ADC */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA LOS PINES, TODO EN CERO */

    if (hadc->Instance != ADC1) {                            /* SOLO CONFIGURO EL ADC1 */
        return;                                              /* NO ERA EL MIO */
    }

    /* 1. RELOJES: ADC1, PUERTO A Y DMA2 */
    __HAL_RCC_ADC1_CLK_ENABLE();                             /* RCC_APB2ENR, BIT ADC1EN = 1: RELOJ DEL ADC1 */
    __HAL_RCC_GPIOA_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOAEN = 1: RELOJ DEL PUERTO A */
    __HAL_RCC_DMA2_CLK_ENABLE();                             /* RCC_AHB1ENR, BIT DMA2EN = 1: RELOJ DEL DMA2 (EL ADC1 SOLO PUEDE USAR EL DMA2) */

    /* 2. PA0 EN MODO ANALOGICO */
    gpio.Pin  = GPIO_PIN_0;                                  /* PA0 = SALIDA DEL LM35 (ADC1_IN0) */
    gpio.Mode = GPIO_MODE_ANALOG;                            /* GPIOA_MODER = 11 (ANALOGICO): DESCONECTA LA PARTE DIGITAL DEL PIN */
    gpio.Pull = GPIO_NOPULL;                                 /* GPIOA_PUPDR = 00: UNA RESISTENCIA INTERNA CAMBIARIA EL VOLTAJE QUE MIDO */
    HAL_GPIO_Init(GPIOA, &gpio);                             /* LA HAL ESCRIBE MODER Y PUPDR */

    /* 3. DMA: EN EL F411 EL ADC1 ESTA EN EL DMA2, STREAM 0, CANAL 0 */
    hdma_adc1.Instance                 = DMA2_Stream0;       /* TABLA DE DMA DEL MANUAL: ADC1 ESTA EN EL DMA2, STREAM 0 */
    hdma_adc1.Init.Channel             = DMA_CHANNEL_0;      /* DMA2_S0CR, BITS CHSEL = 000: CANAL 0 (ADC1) */
    hdma_adc1.Init.Direction           = DMA_PERIPH_TO_MEMORY;  /* DMA2_S0CR, BITS DIR = 00: DEL ADC1_DR A LA MEMORIA */
    hdma_adc1.Init.PeriphInc           = DMA_PINC_DISABLE;   /* DMA2_S0CR, BIT PINC = 0: SIEMPRE LEE DE ADC1_DR */
    hdma_adc1.Init.MemInc              = DMA_MINC_ENABLE;    /* DMA2_S0CR, BIT MINC = 1: EN MEMORIA AVANZA UNA POSICION POR DATO */
    hdma_adc1.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;  /* DMA2_S0CR, BITS PSIZE = 01: LEE 16 BITS DEL ADC */
    hdma_adc1.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;  /* DMA2_S0CR, BITS MSIZE = 01: GUARDA 16 BITS (uint16_t) */
    hdma_adc1.Init.Mode                = DMA_CIRCULAR;       /* DMA2_S0CR, BIT CIRC = 1: AL LLEGAR A 50 VUELVE A EMPEZAR SOLO */
    hdma_adc1.Init.Priority            = DMA_PRIORITY_HIGH;  /* DMA2_S0CR, BITS PL = 10: PRIORIDAD ALTA */
    hdma_adc1.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;  /* DMA2_S0FCR, BIT DMDIS = 0: MODO DIRECTO, SIN FIFO */
    if (HAL_DMA_Init(&hdma_adc1) != HAL_OK) {                /* LA HAL ESCRIBE DMA2_S0CR Y DMA2_S0FCR */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    __HAL_LINKDMA(hadc, DMA_Handle, hdma_adc1);              /* UNO EL ADC CON SU DMA (hadc1.DMA_Handle APUNTA A hdma_adc1) */

    /* 4. NVIC: AVISO DEL DMA Y LA INTERRUPCION DEL ADC PARA EL OVERRUN */
    HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, 2, 0);           /* NVIC: PRIORIDAD 2 PARA EL DMA DEL ADC */
    HAL_NVIC_EnableIRQ(DMA2_Stream0_IRQn);                   /* NVIC_ISER: HABILITO LA LINEA DMA2_Stream0 */
    HAL_NVIC_SetPriority(ADC_IRQn, 2, 0);                    /* NVIC: PRIORIDAD 2 PARA EL ADC (OVERRUN) */
    HAL_NVIC_EnableIRQ(ADC_IRQn);                            /* NVIC_ISER: HABILITO LA LINEA ADC */
}

/* ================= FUNCIONES PRIVADAS ================= */
/* ---------------------------------------------------------------------------
 * lm35_adc_init()
 * QUE HACE : Configura el ADC1: 12 bits, 1 canal (PA0), disparado por el TIM2.
 * COMO     : Escribe ADC_CCR (reloj / 4), CR1 (12 bits), CR2 (EXTEN = subida,
 *            EXTSEL = TIM2_TRGO, DMA, DDS), SQR1 (1 conversion), SQR3 (canal 0)
 *            y SMPR2 (480 ciclos).
 * LA LLAMA : lm35_init().
 * --------------------------------------------------------------------------- */
static void lm35_adc_init(void)                             /* CONFIGURA EL ADC1 */
{
    ADC_ChannelConfTypeDef channel = {0};                    /* ESTRUCTURA PARA EL CANAL (SQR Y SMPR), TODO EN CERO */

    hadc1.Instance                   = ADC1;                 /* EL HANDLE APUNTA A LOS REGISTROS DEL ADC1 */
    hadc1.Init.ClockPrescaler        = ADC_CLOCK_SYNC_PCLK_DIV4;  /* ADC_CCR, BITS ADCPRE = 01: 100 MHz / 4 = 25 MHz (MAXIMO 36 MHz) */
    hadc1.Init.Resolution            = ADC_RESOLUTION_12B;   /* ADC_CR1, BITS RES = 00: 12 BITS -> 0..4095 */
    hadc1.Init.ScanConvMode          = DISABLE;              /* ADC_CR1, BIT SCAN = 0: UN SOLO CANAL */
    hadc1.Init.ContinuousConvMode    = DISABLE;              /* ADC_CR2, BIT CONT = 0: NO CONVIERTE SOLO, ESPERA EL DISPARO DEL TIM2 */
    hadc1.Init.DiscontinuousConvMode = DISABLE;              /* ADC_CR1, BIT DISCEN = 0 */
    hadc1.Init.ExternalTrigConvEdge  = ADC_EXTERNALTRIGCONVEDGE_RISING;  /* ADC_CR2, BITS EXTEN = 01: DISPARO EXTERNO CON FLANCO DE SUBIDA */
    hadc1.Init.ExternalTrigConv      = ADC_EXTERNALTRIGCONV_T2_TRGO;  /* ADC_CR2, BITS EXTSEL = 0110: EL DISPARO ES EL TRGO DEL TIM2 */
    hadc1.Init.DataAlign             = ADC_DATAALIGN_RIGHT;  /* ADC_CR2, BIT ALIGN = 0: RESULTADO EN LOS BITS 11..0 DE ADC_DR */
    hadc1.Init.NbrOfConversion       = 1U;                   /* ADC_SQR1, BITS L = 0000: 1 CONVERSION EN LA SECUENCIA */
    hadc1.Init.DMAContinuousRequests = ENABLE;               /* ADC_CR2, BIT DDS = 1: SIGUE PIDIENDO DMA SIEMPRE (NECESARIO CON DMA CIRCULAR) */
    hadc1.Init.EOCSelection          = ADC_EOC_SINGLE_CONV;  /* ADC_CR2, BIT EOCS = 1: EOC DESPUES DE CADA CONVERSION */
    if (HAL_ADC_Init(&hadc1) != HAL_OK) {                    /* LA HAL ESCRIBE ADC_CCR, CR1, CR2 Y SQR1 (Y LLAMA HAL_ADC_MspInit) */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }

    /* 480 CICLOS DE MUESTREO: (480 + 12) / 25 MHz = 19.7 us. COMO SOLO MIDO 100 VECES
       POR SEGUNDO ME SOBRA TIEMPO, Y UN MUESTREO LARGO DA UNA LECTURA MAS ESTABLE */
    channel.Channel      = ADC_CHANNEL_0;                    /* ADC_SQR3, BITS SQ1 = 0: CANAL 0 (PA0 = LM35) */
    channel.Rank         = 1U;                               /* RANGO 1 = PRIMERO (Y UNICO) EN LA SECUENCIA */
    channel.SamplingTime = ADC_SAMPLETIME_480CYCLES;         /* ADC_SMPR2, BITS SMP0 = 111: 480 CICLOS DE MUESTREO */
    if (HAL_ADC_ConfigChannel(&hadc1, &channel) != HAL_OK) {  /* LA HAL ESCRIBE SQR3 Y SMPR2 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
}

/* TIM2 SOLO COMO "RELOJ DE MUESTREO": EN CADA UPDATE SACA UN PULSO POR TRGO.
   NO TIENE PIN NI INTERRUPCION */
/* ---------------------------------------------------------------------------
 * lm35_trigger_init()
 * QUE HACE : Configura el TIM2 para que dispare el ADC 100 veces por segundo.
 * COMO     : PSC = 9999 (10 kHz), ARR = 99 (10 ms) y MMS = 010 (cada desborde
 *            manda un pulso TRGO).
 * LA LLAMA : lm35_init().
 * --------------------------------------------------------------------------- */
static void lm35_trigger_init(void)                         /* CONFIGURA EL TIM2 */
{
    TIM_MasterConfigTypeDef master = {0};                    /* ESTRUCTURA PARA EL MODO MAESTRO (TIM2_CR2 Y SMCR), TODO EN CERO */

    __HAL_RCC_TIM2_CLK_ENABLE();                             /* RCC_APB1ENR, BIT TIM2EN = 1: RELOJ DEL TIM2 (BUS APB1, LE LLEGAN 100 MHz) */
    htim2.Instance               = TIM2;                     /* EL HANDLE APUNTA AL TIM2 */
    htim2.Init.Prescaler         = (lm35_trigger_clock_hz() / LM35_TICK_HZ) - 1U;  /* TIM2_PSC = 100 MHz / 10 kHz - 1 = 9999 */
    htim2.Init.CounterMode       = TIM_COUNTERMODE_UP;       /* TIM2_CR1, BIT DIR = 0: CUENTA HACIA ARRIBA */
    htim2.Init.Period            = (LM35_TICK_HZ / LM35_SAMPLE_HZ) - 1U;  /* TIM2_ARR = 10 000 / 100 - 1 = 99: UN DESBORDE CADA 10 ms */
    htim2.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;   /* TIM2_CR1, BITS CKD = 00: SIN DIVISION EXTRA */
    htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;  /* TIM2_CR1, BIT ARPE = 1 */
    if (HAL_TIM_Base_Init(&htim2) != HAL_OK) {               /* LA HAL ESCRIBE PSC, ARR Y CR1 (TODAVIA NO ARRANCA) */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    master.MasterOutputTrigger = TIM_TRGO_UPDATE;            /* TIM2_CR2, BITS MMS = 010: CADA UPDATE (DESBORDE) SACA UN PULSO POR TRGO */
    master.MasterSlaveMode     = TIM_MASTERSLAVEMODE_DISABLE;  /* TIM2_SMCR, BIT MSM = 0: NO SINCRONIZA CON OTROS TIMERS */
    if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &master) != HAL_OK) {  /* LA HAL ESCRIBE MMS EN TIM2_CR2 Y MSM EN TIM2_SMCR */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
}

/* ---------------------------------------------------------------------------
 * lm35_trigger_clock_hz()
 * QUE HACE : Calcula cuantos Hz le llegan al TIM2.
 * COMO     : El TIM2 esta en APB1 (50 MHz). Como APB1 esta dividido entre 2, los
 *            timers de ese bus reciben el doble: 100 MHz.
 * LA LLAMA : lm35_trigger_init(), para calcular el prescaler.
 * --------------------------------------------------------------------------- */
static uint32_t lm35_trigger_clock_hz(void)                 /* RELOJ DEL TIM2 */
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();                 /* FRECUENCIA DEL BUS APB1 (50 MHz) */

    if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) {  /* BITS PPRE1 DE RCC_CFGR: APB1 SIN DIVIDIR? */
        return pclk1;                                        /* EL TIMER RECIBE LO MISMO */
    }
    return 2U * pclk1;                                       /* APB1 DIVIDIDO: LOS TIMERS RECIBEN EL DOBLE (100 MHz) */
}
