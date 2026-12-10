/*
 ==============================================================================
 alarm.c - BUZZER ACTIVO CON TRANSISTOR Y RITMO DE PARPADEO CON EL TIM11
 ==============================================================================
 EL CIRCUITO DEL BUZZER
   El buzzer es de 5 V y gasta unos 30 mA; un pin del STM32 da 3.3 V y no
   deberia entregar tanta corriente. Por eso el pin no lo alimenta: solo
   prende un transistor 2N2222 que funciona como interruptor.

        +5V ----+-----------+
                |           |
             [BUZZER]     --+-- DIODO (RAYA HACIA +5V)
                |           |
                +-----------+
                |
                C
     PA8 --[1k]-B   2N2222
                E
                |
               GND

   PA8 = 1 -> entra corriente por la base -> el transistor conduce entre
              colector y emisor -> el buzzer queda entre 5 V y GND y suena.
   PA8 = 0 -> el transistor no conduce -> el buzzer no suena.
   El diodo protege al transistor del pico de voltaje que hace el buzzer al
   apagarse (tiene una bobina adentro).

 EL RITMO: TIM11
   El TIM11 (16 bits, bus APB2 a 100 MHz) desborda cada 250 ms y su
   interrupcion solo levanta alarm_tick_flag. Si hay incendio, la FSM usa ese
   aviso para cambiar el buzzer y el LED rojo: 250 ms prendido, 250 ms apagado.

 PERIFERICOS Y REGISTROS
   RCC_AHB1ENR : GPIOAEN.   RCC_APB2ENR : TIM11EN.
   GPIOA_MODER (PA8 = 01 salida), GPIOA_OTYPER (0 = push-pull), GPIOA_BSRR.
   TIM11_PSC = 9999 (cuenta a 10 kHz), TIM11_ARR = 2499 (desborda cada 250 ms),
   TIM11_DIER (UIE), TIM11_SR (UIF). NVIC: linea TIM1_TRG_COM_TIM11_IRQn.
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "alarm.h"             /* MIS FUNCIONES PUBLICAS DE LA ALARMA */
#include "system.h"            /* PARA USAR Error_Handler() */

#define BUZZER_PORT         GPIOA                            /* EL BUZZER ESTA EN EL PUERTO A */
#define BUZZER_PIN          GPIO_PIN_8                       /* PA8 (D7): BASE DEL 2N2222 (CON 1 kOHM) */
#define ALARM_TICK_HZ       10000U                           /* EL CONTADOR DEL TIM11 AVANZA A 10 kHz */
#define ALARM_PERIOD_MS     250U                             /* CADA CUANTO CAMBIA EL BUZZER (PRENDIDO / APAGADO) */

TIM_HandleTypeDef htim11;                                    /* HANDLE DEL TIM11 (GLOBAL: LO USA EL VECTOR EN stm32f4xx_it.c) */
static volatile bool alarm_tick_flag = false;                /* LA LEVANTA LA INTERRUPCION DEL TIM11 */

static uint32_t alarm_timer_clock_hz(void);                  /* PRIVADA: RELOJ QUE LE LLEGA AL TIM11 */

/* ================= CONFIGURACION ================= */
/* ---------------------------------------------------------------------------
 * alarm_init()
 * QUE HACE : Deja el buzzer apagado y el TIM11 avisando cada 250 ms.
 * COMO     : PA8 como salida en 0; TIM11 con PSC = 9999 y ARR = 2499; interrupcion
 *            en el NVIC y arranca el timer.
 * LA LLAMA : app_init(), una sola vez.
 * --------------------------------------------------------------------------- */
void alarm_init(void)                                       /* CONFIGURA BUZZER Y TIM11 */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA CONFIGURAR PINES, TODO EN CERO */

    /* 1. RELOJES */
    __HAL_RCC_GPIOA_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOAEN = 1: PUERTO A */
    __HAL_RCC_TIM11_CLK_ENABLE();                            /* RCC_APB2ENR, BIT TIM11EN = 1: TIM11 */

    /* 2. PA8 SALIDA, EMPEZANDO APAGADO */
    HAL_GPIO_WritePin(BUZZER_PORT, BUZZER_PIN, GPIO_PIN_RESET);  /* GPIOA_BSRR: PA8 EN 0 ANTES DE VOLVERLO SALIDA (QUE NO PITE AL ARRANCAR) */
    gpio.Pin   = BUZZER_PIN;                                 /* PA8 */
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;                        /* GPIOA_MODER = 01 (SALIDA) Y OTYPER = 0 (PUSH-PULL) */
    gpio.Pull  = GPIO_NOPULL;                                /* GPIOA_PUPDR = 00 */
    gpio.Speed = GPIO_SPEED_FREQ_LOW;                        /* GPIOA_OSPEEDR = 00: VELOCIDAD BAJA */
    HAL_GPIO_Init(BUZZER_PORT, &gpio);                       /* LA HAL ESCRIBE LOS REGISTROS DEL PUERTO A */

    /* 3. TIM11: DESBORDA CADA 250 ms */
    htim11.Instance               = TIM11;                   /* EL HANDLE APUNTA A LOS REGISTROS DEL TIM11 */
    htim11.Init.Prescaler         = (alarm_timer_clock_hz() / ALARM_TICK_HZ) - 1U;  /* TIM11_PSC = 100 MHz / 10 kHz - 1 = 9999 */
    htim11.Init.CounterMode       = TIM_COUNTERMODE_UP;      /* CUENTA HACIA ARRIBA */
    htim11.Init.Period            = (ALARM_PERIOD_MS * (ALARM_TICK_HZ / 1000U)) - 1U;  /* TIM11_ARR = 250 x 10 - 1 = 2499 */
    htim11.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;  /* SIN DIVISION EXTRA */
    htim11.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;  /* TIM11_CR1, BIT ARPE = 1 */
    if (HAL_TIM_Base_Init(&htim11) != HAL_OK) {              /* LA HAL ESCRIBE PSC, ARR Y CR1 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }

    /* 4. PRIMERO EL NVIC Y DESPUES ARRANCO EL TIMER */
    HAL_NVIC_SetPriority(TIM1_TRG_COM_TIM11_IRQn, 3, 0);     /* NVIC: PRIORIDAD 3 (EL RITMO NO ES URGENTE) */
    HAL_NVIC_EnableIRQ(TIM1_TRG_COM_TIM11_IRQn);             /* NVIC_ISER: HABILITO LA LINEA TIM1_TRG_COM_TIM11 */
    if (HAL_TIM_Base_Start_IT(&htim11) != HAL_OK) {          /* TIM11_DIER, BIT UIE = 1 Y TIM11_CR1, BIT CEN = 1: ARRANCA */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
}

/* ================= LO QUE HACE LA INTERRUPCION ================= */
/* ---------------------------------------------------------------------------
 * alarm_tick_elapsed()
 * QUE HACE : Avisa que pasaron 250 ms.
 * COMO     : Solo levanta alarm_tick_flag.
 * LA LLAMA : HAL_TIM_PeriodElapsedCallback (main.c) cuando desborda el TIM11.
 * --------------------------------------------------------------------------- */
void alarm_tick_elapsed(void)                               /* SE EJECUTA DENTRO DE LA INTERRUPCION */
{
    alarm_tick_flag = true;                                  /* LEVANTO LA BANDERA Y ME VOY */
}

/* ---------------------------------------------------------------------------
 * alarm_take_tick()
 * QUE HACE : Dice si el TIM11 aviso y baja la bandera.
 * COMO     : Lee alarm_tick_flag; si esta arriba la pone en false y devuelve true.
 * LA LLAMA : get_next_event() (app.c): si devuelve true es el evento
 *            EV_BLINK_TICK.
 * --------------------------------------------------------------------------- */
bool alarm_take_tick(void)                                  /* LEE Y BAJA LA BANDERA */
{
    if (!alarm_tick_flag) {                                  /* NO HA PASADO NADA? */
        return false;                                        /* NO HAY EVENTO */
    }
    alarm_tick_flag = false;                                 /* BAJO LA BANDERA */
    return true;                                             /* SI HAY EVENTO */
}

/* ================= BUZZER ================= */
/* ---------------------------------------------------------------------------
 * alarm_buzzer_set()
 * QUE HACE : Prende o apaga el buzzer.
 * COMO     : Escribe PA8 con HAL_GPIO_WritePin (GPIOA_BSRR).
 * LA LLAMA : app.c (parpadeo del incendio y al apagar la alarma).
 * --------------------------------------------------------------------------- */
void alarm_buzzer_set(bool on)                              /* PRENDE O APAGA EL BUZZER */
{
    HAL_GPIO_WritePin(BUZZER_PORT, BUZZER_PIN, on ? GPIO_PIN_SET : GPIO_PIN_RESET);  /* PA8 = 1 SUENA, PA8 = 0 CALLA */
}

/* ================= FUNCIONES PRIVADAS ================= */
/* ---------------------------------------------------------------------------
 * alarm_timer_clock_hz()
 * QUE HACE : Calcula cuantos Hz le llegan al TIM11.
 * COMO     : Lee PCLK2; si APB2 no esta dividido el timer recibe lo mismo, si
 *            esta dividido recibe el doble.
 * LA LLAMA : alarm_init(), para calcular el prescaler.
 * --------------------------------------------------------------------------- */
static uint32_t alarm_timer_clock_hz(void)                  /* RELOJ DEL TIM11 */
{
    uint32_t pclk2 = HAL_RCC_GetPCLK2Freq();                 /* FRECUENCIA DEL BUS APB2 (100 MHz) */

    if ((RCC->CFGR & RCC_CFGR_PPRE2) == RCC_CFGR_PPRE2_DIV1) {  /* BITS PPRE2 DE RCC_CFGR: APB2 SIN DIVIDIR? */
        return pclk2;                                        /* EL TIMER RECIBE LO MISMO: 100 MHz */
    }
    return 2U * pclk2;                                       /* SI ESTUVIERA DIVIDIDO, LOS TIMERS RECIBEN EL DOBLE */
}
