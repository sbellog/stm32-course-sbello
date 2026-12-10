/*
 ==============================================================================
 heartbeat.c - LED DE ESTADO LD2 (PA5) CON EL TIM10
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   Hace parpadear el LED verde LD2 de la NUCLEO cada 250 ms usando la
   interrupcion de desborde (update) del TIM10. Si el LED deja de parpadear
   es porque el micro se bloqueo o llego a Error_Handler().
   El TIM10 es un timer sencillo de 16 bits que esta en el bus APB2.

 COMO FUNCIONA
   El reloj del TIM10 es 100 MHz. El prescaler lo divide para que el contador
   avance a 10 kHz (cada cuenta = 0.1 ms):
       PSC = 100 000 000 / 10 000 - 1 = 9999
   El contador cuenta de 0 hasta ARR y vuelve a 0 (desborde):
       ARR = 250 ms x 10 cuentas/ms - 1 = 2499
   En cada desborde se pone UIF = 1 en TIM10_SR. Como UIE = 1 en TIM10_DIER,
   el NVIC llama TIM1_UP_TIM10_IRQHandler (stm32f4xx_it.c) -> HAL_TIM_IRQHandler
   limpia UIF -> HAL_TIM_PeriodElapsedCallback (main.c) -> heartbeat_toggle().

 PERIFERICOS Y REGISTROS
   RCC_AHB1ENR : GPIOAEN (reloj del puerto A).   RCC_APB2ENR : TIM10EN.
   GPIOA_MODER (PA5 = 01 salida), GPIOA_OTYPER (0 = push-pull),
   GPIOA_PUPDR (00 = sin pull), GPIOA_OSPEEDR (00 = baja), GPIOA_ODR (LED).
   TIM10_PSC, TIM10_ARR, TIM10_CR1 (CEN arranca, ARPE precarga del ARR),
   TIM10_DIER (UIE), TIM10_SR (UIF).  NVIC: linea TIM1_UP_TIM10_IRQn.
 ==============================================================================
*/
#include "stm32f4xx_hal.h"
#include "heartbeat.h"
#include "system.h"

#define HB_TIM          TIM10                                /* EL TIM10: TIMER DE 16 BITS EN EL BUS APB2, BASE 0x40014400 */
#define HB_TICK_HZ      10000U                               /* FRECUENCIA A LA QUE QUIERO QUE AVANCE EL CONTADOR: 10 kHz (0.1 ms POR CUENTA) */
#define HB_LED_PORT     GPIOA                                /* PUERTO DEL LED: GPIOA */
#define HB_LED_PIN      GPIO_PIN_5                           /* PIN 5 (PA5): LED VERDE LD2 DE LA NUCLEO */

TIM_HandleTypeDef htim10;                                    /* HANDLE DE LA HAL DEL TIM10 (GLOBAL: LO USA EL VECTOR EN stm32f4xx_it.c) */
static volatile uint32_t hb_period_ms;                       /* PERIODO ACTUAL DEL LED EN ms (volatile PORQUE SE PUEDE LEER DESDE OTRAS PARTES) */

/* ================= RELOJ DEL TIMER ================= */
/* EL TIM10 ESTA EN EL BUS APB2. SI EL BUS NO ESTA DIVIDIDO, EL TIMER RECIBE
   EL MISMO RELOJ DEL BUS; SI ESTA DIVIDIDO, RECIBE EL DOBLE */
/* ---------------------------------------------------------------------------
 * hb_timer_clock_hz()
 * QUE HACE : Calcula cuantos Hz le llegan al TIM10.
 * COMO     : Lee PCLK2 con la HAL y mira los bits PPRE2 de RCC_CFGR: si APB2 no
 *            esta dividido, el timer recibe el mismo reloj; si esta dividido, el
 *            doble.
 * LA LLAMA : heartbeat_init(), para calcular el prescaler.
 * --------------------------------------------------------------------------- */
static uint32_t hb_timer_clock_hz(void)                     /* DEVUELVE EL RELOJ QUE LE LLEGA AL TIM10 */
{
    uint32_t pclk2 = HAL_RCC_GetPCLK2Freq();                 /* FRECUENCIA DEL BUS APB2 (PCLK2) SEGUN LO QUE CONFIGURO SystemClock_Config */
    if ((RCC->CFGR & RCC_CFGR_PPRE2) == RCC_CFGR_PPRE2_DIV1) {  /* LEO LOS BITS PPRE2 DE RCC_CFGR: SI EL DIVISOR DE APB2 ES 1... */
        return pclk2;                                        /* ...EL TIMER RECIBE EL MISMO RELOJ DEL BUS (100 MHz) */
    }
    return 2U * pclk2;                                       /* SI EL BUS ESTUVIERA DIVIDIDO, EL RELOJ DE LOS TIMERS ES EL DOBLE */
}

/* ================= CONFIGURACION DEL PARPADEO ================= */
/* ---------------------------------------------------------------------------
 * heartbeat_init()
 * QUE HACE : Configura el LED LD2 (PA5) y el TIM10 para que el LED cambie cada
 *            toggle_ms.
 * COMO     : Prende los relojes de GPIOA y TIM10, pone PA5 como salida, carga PSC =
 *            9999 (10 kHz) y ARR = toggle_ms x 10 - 1, habilita la interrupcion en
 *            el NVIC y arranca el timer con UIE.
 * LA LLAMA : main(), con 250 ms.
 * --------------------------------------------------------------------------- */
void heartbeat_init(uint32_t toggle_ms)                     /* CONFIGURA PA5 Y EL TIM10 */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA CONFIGURAR PINES, TODO EN CERO */

    /* 1. PRENDO LOS RELOJES: EL DEL PUERTO A (LED) Y EL DEL TIM10 */
    __HAL_RCC_GPIOA_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOAEN = 1: PRENDO EL RELOJ DEL PUERTO A */
    __HAL_RCC_TIM10_CLK_ENABLE();                            /* RCC_APB2ENR, BIT TIM10EN = 1: PRENDO EL RELOJ DEL TIM10 */

    /* 2. CONFIGURO EL PIN DEL LED COMO SALIDA */
    gpio.Pin   = HB_LED_PIN;                                 /* VOY A CONFIGURAR EL PIN PA5 */
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;                        /* GPIOA_MODER, PA5 = 01 (SALIDA) Y GPIOA_OTYPER = 0 (PUSH-PULL) */
    gpio.Pull  = GPIO_NOPULL;                                /* GPIOA_PUPDR, PA5 = 00: SIN PULL-UP NI PULL-DOWN */
    gpio.Speed = GPIO_SPEED_FREQ_LOW;                        /* GPIOA_OSPEEDR, PA5 = 00: VELOCIDAD BAJA, PARA UN LED SOBRA */
    HAL_GPIO_Init(HB_LED_PORT, &gpio);                       /* LA HAL ESCRIBE MODER, OTYPER, OSPEEDR Y PUPDR DEL PUERTO A */

    /* 3. CONFIGURO EL TIMER */
    hb_period_ms = toggle_ms;                                /* GUARDO EL PERIODO PEDIDO (250 ms DESDE main.c) */
    htim10.Instance               = HB_TIM;                  /* EL HANDLE APUNTA A LOS REGISTROS DEL TIM10 */
    htim10.Init.Prescaler         = (hb_timer_clock_hz() / HB_TICK_HZ) - 1U;  /* TIM10_PSC = 100 MHz / 10 kHz - 1 = 9999: EL CONTADOR AVANZA CADA 0.1 ms */
    htim10.Init.CounterMode       = TIM_COUNTERMODE_UP;      /* TIM10_CR1, BIT DIR = 0: CUENTA HACIA ARRIBA (0, 1, 2 ... ARR) */
    htim10.Init.Period            = (toggle_ms * (HB_TICK_HZ / 1000U)) - 1U;  /* TIM10_ARR = 250 x 10 - 1 = 2499: DESBORDA CADA 250 ms */
    htim10.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;  /* TIM10_CR1, BITS CKD = 00: SIN DIVISION EXTRA (SOLO AFECTA A LOS FILTROS) */
    htim10.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;  /* TIM10_CR1, BIT ARPE = 1: UN CAMBIO DEL ARR ENTRA AL TERMINAR LA CUENTA ACTUAL */
    if (HAL_TIM_Base_Init(&htim10) != HAL_OK) {              /* LA HAL ESCRIBE PSC, ARR Y CR1 Y GENERA UN UPDATE (EGR = UG) PARA CARGARLOS */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }

    /* 4. PRIMERO HABILITO LA INTERRUPCION EN EL NVIC Y DESPUES ARRANCO EL TIMER */
    HAL_NVIC_SetPriority(TIM1_UP_TIM10_IRQn, 3, 0);          /* NVIC: PRIORIDAD 3 (LA MAS BAJA QUE USO) PARA LA LINEA TIM1_UP_TIM10 */
    HAL_NVIC_EnableIRQ(TIM1_UP_TIM10_IRQn);                  /* NVIC_ISER: HABILITO ESA LINEA DE INTERRUPCION */
    if (HAL_TIM_Base_Start_IT(&htim10) != HAL_OK) {          /* TIM10_DIER, BIT UIE = 1 (INTERRUPCION DE DESBORDE) Y TIM10_CR1, BIT CEN = 1 (ARRANCA A CONTAR) */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
}

/* ================= CAMBIAR LA VELOCIDAD ================= */
/* POR AHORA NINGUN COMANDO LA USA. SI EL VALOR ESTA FUERA DEL RANGO DEVUELVE false,
   PARA QUE EL LED NUNCA QUEDE TAN RAPIDO O TAN LENTO QUE NO SE VEA */
/* ---------------------------------------------------------------------------
 * heartbeat_set_period()
 * QUE HACE : Cambia la velocidad del parpadeo.
 * COMO     : Revisa que el valor este dentro del rango permitido y escribe el nuevo
 *            valor en TIM10_ARR.
 * LA LLAMA : La etapa de prueba de la LCD (parpadeo rapido = error).
 * --------------------------------------------------------------------------- */
bool heartbeat_set_period(uint32_t toggle_ms)               /* CAMBIA EL PERIODO DEL LED */
{
    if ((toggle_ms < HEARTBEAT_MIN_MS) || (toggle_ms > HEARTBEAT_MAX_MS)) {  /* SI EL PERIODO ESTA FUERA DEL RANGO PERMITIDO... */
        return false;                                        /* ...NO CAMBIO NADA */
    }
    hb_period_ms = toggle_ms;                                /* GUARDO EL NUEVO PERIODO */
    __HAL_TIM_SET_AUTORELOAD(&htim10, (toggle_ms * (HB_TICK_HZ / 1000U)) - 1U);  /* ESCRIBO EL NUEVO VALOR EN TIM10_ARR (CON ARPE = 1 ENTRA AL SIGUIENTE DESBORDE) */
    return true;                                             /* CAMBIO HECHO */
}

/* ================= LEER LA VELOCIDAD ================= */
/* ---------------------------------------------------------------------------
 * heartbeat_get_period()
 * QUE HACE : Devuelve cada cuantos ms cambia el LED.
 * COMO     : Devuelve la variable hb_period_ms.
 * LA LLAMA : Nadie por ahora (queda disponible).
 * --------------------------------------------------------------------------- */
uint32_t heartbeat_get_period(void)                         /* DEVUELVE EL PERIODO ACTUAL */
{
    return hb_period_ms;                                     /* DEVUELVO EL PERIODO ACTUAL EN ms */
}

/* ================= CAMBIAR EL LED ================= */
/* LA LLAMA HAL_TIM_PeriodElapsedCallback (main.c) CADA VEZ QUE EL TIM10 TERMINA DE CONTAR.
   EL VECTOR TIM1_UP_TIM10_IRQHandler ESTA EN stm32f4xx_it.c */
/* ---------------------------------------------------------------------------
 * heartbeat_toggle()
 * QUE HACE : Cambia el LED: si estaba prendido lo apaga y al reves.
 * COMO     : Invierte PA5 con HAL_GPIO_TogglePin (escribe en GPIOA_BSRR).
 * LA LLAMA : HAL_TIM_PeriodElapsedCallback (main.c) cada vez que el TIM10 desborda.
 * --------------------------------------------------------------------------- */
void heartbeat_toggle(void)                                 /* CAMBIA EL ESTADO DEL LED */
{
    HAL_GPIO_TogglePin(HB_LED_PORT, HB_LED_PIN);             /* GPIOA_BSRR: SI PA5 ESTA EN 1 LO PONE EN 0 Y SI ESTA EN 0 LO PONE EN 1 */
}
