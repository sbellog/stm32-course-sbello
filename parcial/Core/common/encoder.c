/*
 ==============================================================================
 encoder.c - ENCODER HALL DEL MOTOR CON EL TIM3 EN MODO ENCODER
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   Mide la velocidad del motor en RPM. El encoder tiene dos sensores Hall que
   dan dos senales cuadradas, A y B, desfasadas 90 grados. Segun cual de las
   dos va adelante se sabe el sentido de giro.
   El TIM3 en modo encoder TI12 cuenta los flancos de subida Y de bajada de A
   y de B (4 cuentas por cada pulso) y sube o baja su contador CNT segun el
   sentido. No necesita interrupciones: cada 500 ms la FSM (STATE_ENCODER en
   app.c) llama encoder_update(), que mira cuanto cambio CNT.

 CALCULO
   RPM = cuentas en la ventana x (60000 / ms de la ventana) / (11 x 4 x 34)
     11 = pulsos por vuelta del eje del motor (antes de la caja)
      4 = flancos por pulso (subida y bajada de A y de B)
     34 = reduccion de la caja (el eje de salida da 1 vuelta cada 34 del motor)
   El contador es de 16 bits (0..65535). Restar en uint16_t y pasar a int16_t
   da bien la diferencia aunque el contador haya dado la vuelta, y el signo
   dice el sentido de giro.

 CABLES DEL ENCODER
   AZUL = 3V3, NEGRO = GND, AMARILLO = A (PA6), VERDE = B (PA7).

 PERIFERICOS Y REGISTROS
   RCC_AHB1ENR (GPIOAEN), RCC_APB1ENR (TIM3EN).
   PA6 y PA7: MODER = 10 (alterna), AFRL = AF2 (TIM3), PUPDR = 01 (pull-up).
   TIM3_SMCR  : SMS = 011 (modo encoder 3: cuenta con TI1 y TI2).
   TIM3_CCMR1 : CC1S = 01 y CC2S = 01 (cada canal lee su pin),
                IC1F = IC2F = 1010 (filtro digital contra el ruido del motor).
   TIM3_CCER  : CC1P = CC2P = 0 (sin invertir), CC1E y CC2E.
   TIM3_ARR = 0xFFFF, TIM3_CR1 (CEN), TIM3_CNT (contador que se lee).
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "encoder.h"           /* MIS FUNCIONES PUBLICAS DEL ENCODER */
#include "system.h"            /* PARA USAR Error_Handler() */

#define ENC_PULSES_PER_REV  11                               /* PULSOS POR CANAL EN UNA VUELTA DEL MOTOR (ANTES DE LA CAJA) */
#define ENC_EDGES           4                                /* x4: SE CUENTAN SUBIDA Y BAJADA DE A Y DE B */
#define ENC_GEAR_RATIO      34                               /* CAJA REDUCTORA APROX. 1:34 */
#define ENC_FILTER          10U                              /* TIM3_CCMR1, BITS ICxF = 1010: FILTRO DIGITAL CONTRA EL RUIDO DEL MOTOR (0..15) */

static TIM_HandleTypeDef htim_enc;                           /* HANDLE DE LA HAL DEL TIM3 */
static uint16_t last_count = 0U;                             /* LECTURA ANTERIOR DE TIM3_CNT */
static int32_t enc_pulses = 0;                               /* CUENTAS EN LA ULTIMA VENTANA (CON SIGNO) */
static int32_t enc_rpm = 0;                                  /* VELOCIDAD CALCULADA EN RPM */

/* ================= CONFIGURACION ================= */
/* ---------------------------------------------------------------------------
 * encoder_init()
 * QUE HACE : Configura el TIM3 en modo encoder para contar los pulsos del motor.
 * COMO     : Prende GPIOA y TIM3, pone PA6/PA7 en AF2 con pull-up, modo encoder
 *            TI12 (x4) con filtro, ARR = 65535, lo arranca y guarda la primera
 *            lectura.
 * LA LLAMA : app_init().
 * --------------------------------------------------------------------------- */
void encoder_init(void)                                     /* CONFIGURA EL TIM3 EN MODO ENCODER */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA LOS PINES, TODO EN CERO */
    TIM_Encoder_InitTypeDef enc = {0};                       /* ESTRUCTURA PARA EL MODO ENCODER (SMCR, CCMR1, CCER), TODO EN CERO */

    /* 1. RELOJES: PUERTO A Y TIM3 */
    __HAL_RCC_GPIOA_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOAEN = 1: RELOJ DEL PUERTO A */
    __HAL_RCC_TIM3_CLK_ENABLE();                             /* RCC_APB1ENR, BIT TIM3EN = 1: RELOJ DEL TIM3 (BUS APB1) */

    /* 2. PA6 (D12) Y PA7 (D11) PARA EL TIM3 (AF2), CON PULL-UP POR SI EL SENSOR NO LA TRAE */
    gpio.Pin       = GPIO_PIN_6 | GPIO_PIN_7;                /* PA6 = CANAL A (TIM3_CH1), PA7 = CANAL B (TIM3_CH2) */
    gpio.Mode      = GPIO_MODE_AF_PP;                        /* GPIOA_MODER = 10: FUNCION ALTERNA, LOS PINES LOS LEE EL TIMER */
    gpio.Pull      = GPIO_PULLUP;                            /* GPIOA_PUPDR = 01: PULL-UP INTERNA POR SI LA SALIDA DEL ENCODER ES DE COLECTOR ABIERTO */
    gpio.Speed     = GPIO_SPEED_FREQ_LOW;                    /* GPIOA_OSPEEDR = 00: LOS PULSOS SON LENTOS */
    gpio.Alternate = GPIO_AF2_TIM3;                          /* GPIOA_AFRL = 0010 (AF2) EN PA6 Y PA7: TIM3 */
    HAL_GPIO_Init(GPIOA, &gpio);                             /* LA HAL ESCRIBE MODER, OSPEEDR, PUPDR Y AFRL */

    /* 3. CONTADOR DE 16 BITS COMPLETO EN MODO ENCODER */
    htim_enc.Instance               = TIM3;                  /* EL HANDLE APUNTA A LOS REGISTROS DEL TIM3 (BASE 0x40000400) */
    htim_enc.Init.Prescaler         = 0U;                    /* TIM3_PSC = 0: CADA FLANCO DEL ENCODER ES UNA CUENTA */
    htim_enc.Init.CounterMode       = TIM_COUNTERMODE_UP;    /* TIM3_CR1, BIT DIR: EN MODO ENCODER LO PONE EL HARDWARE SEGUN EL SENTIDO */
    htim_enc.Init.Period            = 0xFFFFU;               /* TIM3_ARR = 0xFFFF: CUENTA HASTA 65535 Y DA LA VUELTA */
    htim_enc.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;  /* TIM3_CR1, BITS CKD = 00: RELOJ DEL FILTRO SIN DIVIDIR */
    htim_enc.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;  /* TIM3_CR1, BIT ARPE = 0: EL ARR NO CAMBIA, NO NECESITO PRECARGA */
    enc.EncoderMode  = TIM_ENCODERMODE_TI12;                 /* TIM3_SMCR, BITS SMS = 011: MODO ENCODER, CUENTA CON TI1 Y TI2 (x4) */
    enc.IC1Polarity  = TIM_ICPOLARITY_RISING;                /* TIM3_CCER, BIT CC1P = 0: CANAL A SIN INVERTIR */
    enc.IC1Selection = TIM_ICSELECTION_DIRECTTI;             /* TIM3_CCMR1, BITS CC1S = 01: EL CANAL 1 LEE SU PROPIO PIN (TI1 = PA6) */
    enc.IC1Prescaler = TIM_ICPSC_DIV1;                       /* TIM3_CCMR1, BITS IC1PSC = 00: NO SE SALTA NINGUN FLANCO */
    enc.IC1Filter    = ENC_FILTER;                           /* TIM3_CCMR1, BITS IC1F = 1010: FILTRO EN A */
    enc.IC2Polarity  = TIM_ICPOLARITY_RISING;                /* TIM3_CCER, BIT CC2P = 0: CANAL B SIN INVERTIR */
    enc.IC2Selection = TIM_ICSELECTION_DIRECTTI;             /* TIM3_CCMR1, BITS CC2S = 01: EL CANAL 2 LEE SU PROPIO PIN (TI2 = PA7) */
    enc.IC2Prescaler = TIM_ICPSC_DIV1;                       /* TIM3_CCMR1, BITS IC2PSC = 00: NO SE SALTA NINGUN FLANCO */
    enc.IC2Filter    = ENC_FILTER;                           /* TIM3_CCMR1, BITS IC2F = 1010: FILTRO EN B */
    if (HAL_TIM_Encoder_Init(&htim_enc, &enc) != HAL_OK) {   /* LA HAL ESCRIBE PSC, ARR, CR1, SMCR, CCMR1 Y CCER */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }

    /* 4. ARRANCO EL CONTADOR */
    if (HAL_TIM_Encoder_Start(&htim_enc, TIM_CHANNEL_ALL) != HAL_OK) {  /* TIM3_CCER, BITS CC1E Y CC2E = 1 Y TIM3_CR1, BIT CEN = 1: EMPIEZA A CONTAR */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    last_count = (uint16_t)__HAL_TIM_GET_COUNTER(&htim_enc);  /* LEO TIM3_CNT: DESDE AQUI EMPIEZO A CONTAR */
}

/* ================= MEDIR LA VELOCIDAD ================= */
/* LA LLAMA LA FSM CADA 500 ms. EL CAST A int16_t ARREGLA EL PASO DE 65535 A 0 (Y AL REVES) */
/* ---------------------------------------------------------------------------
 * encoder_update()
 * QUE HACE : Calcula las cuentas y las RPM de la ultima ventana de tiempo.
 * COMO     : Lee TIM3_CNT, resta la lectura anterior como int16_t (da el signo y
 *            arregla la vuelta del contador) y calcula RPM = cuentas x (60000 / ms)
 *            / (11 x 4 x 34).
 * LA LLAMA : STATE_ENCODER (app.c) cada 500 ms.
 * --------------------------------------------------------------------------- */
void encoder_update(uint32_t elapsed_ms)                    /* CALCULA PULSOS Y RPM DE LA ULTIMA VENTANA */
{
    uint16_t now = (uint16_t)__HAL_TIM_GET_COUNTER(&htim_enc);  /* LEO TIM3_CNT AHORA */

    if (elapsed_ms == 0U) {                                  /* SI ME PASAN 0 ms... */
        return;                                              /* ...NO PUEDO DIVIDIR POR CERO */
    }
    enc_pulses = (int16_t)(now - last_count);                /* RESTA EN 16 BITS Y CAST A int16_t: DIFERENCIA CON SIGNO AUNQUE CNT HAYA DADO LA VUELTA */
    last_count = now;                                        /* LA LECTURA DE AHORA ES LA REFERENCIA DE LA PROXIMA */
    enc_rpm = (enc_pulses * (int32_t)(60000U / elapsed_ms)) /  /* CUENTAS POR MINUTO (EJ. VENTANA DE 500 ms: x 120)... */
              (ENC_PULSES_PER_REV * ENC_EDGES * ENC_GEAR_RATIO);  /* ...ENTRE 11 x 4 x 34 = 1496 CUENTAS POR VUELTA DEL EJE DE SALIDA = RPM */
}

/* ---------------------------------------------------------------------------
 * encoder_get_pulses()
 * QUE HACE : Devuelve las cuentas de la ultima ventana.
 * COMO     : Devuelve enc_pulses.
 * LA LLAMA : El comando motor estado.
 * --------------------------------------------------------------------------- */
int32_t encoder_get_pulses(void)                            /* DEVUELVE LOS PULSOS */
{
    return enc_pulses;                                       /* CUENTAS DE LA ULTIMA VENTANA (LA USA motor estado) */
}

/* ---------------------------------------------------------------------------
 * encoder_get_rpm()
 * QUE HACE : Devuelve la ultima velocidad calculada en RPM.
 * COMO     : Devuelve enc_rpm.
 * LA LLAMA : La LCD en modo serial, el stream y el comando motor estado.
 * --------------------------------------------------------------------------- */
int32_t encoder_get_rpm(void)                               /* DEVUELVE LAS RPM */
{
    return enc_rpm;                                          /* ULTIMA VELOCIDAD CALCULADA EN RPM */
}
