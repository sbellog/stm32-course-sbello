/*
 * heartbeat.c
 * EL LED LD2 (PA5) PARPADEA CON LA INTERRUPCION DEL TIM2.
 * ESTE ARCHIVO LO COMPARTEN TODAS LAS ETAPAS, ASI EL LED SIEMPRE ME DICE
 * SI EL MICRO SIGUE FUNCIONANDO.
 */
#include "stm32f4xx_hal.h"
#include "heartbeat.h"
#include "system.h"

#define HB_TIM          TIM2            /* TIMER QUE USO PARA EL PARPADEO */
#define HB_TICK_HZ      10000U          /* EL TIMER CUENTA A 10 kHz: CADA CUENTA ES 0.1 ms */
#define HB_LED_PORT     GPIOA           /* EL LED ESTA EN EL PUERTO A */
#define HB_LED_PIN      GPIO_PIN_5      /* PIN 5: ES EL LED VERDE LD2 DE LA PLACA */

static TIM_HandleTypeDef htim_hb;       /* ESTRUCTURA DEL TIM2; ES static PARA QUE SOLO ESTE ARCHIVO LA USE */
static volatile uint32_t hb_period_ms;  /* CADA CUANTOS ms CAMBIA EL LED */

/* ================= RELOJ DEL TIMER ================= */
/* EL TIM2 ESTA EN EL BUS APB1. SI EL BUS NO ESTA DIVIDIDO, EL TIMER RECIBE
   EL MISMO RELOJ DEL BUS; SI ESTA DIVIDIDO, RECIBE EL DOBLE */
static uint32_t hb_timer_clock_hz(void)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();                    /* LE PREGUNTO A LA HAL CUANTO VALE APB1 */
    if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) {  /* REVISO SI APB1 NO ESTA DIVIDIDO */
        return pclk1;                                           /* NO ESTA DIVIDIDO: MISMO RELOJ */
    }
    return 2U * pclk1;                                          /* ESTA DIVIDIDO: EL TIMER VA AL DOBLE */
}

/* ================= CONFIGURACION DEL PARPADEO ================= */
void heartbeat_init(uint32_t toggle_ms)
{
    GPIO_InitTypeDef gpio = {0};        /* ESTRUCTURA PARA CONFIGURAR EL PIN, EN CERO */

    /* 1. PRENDO LOS RELOJES: EL DEL PUERTO A (LED) Y EL DEL TIM2 */
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_TIM2_CLK_ENABLE();

    /* 2. CONFIGURO EL PIN DEL LED COMO SALIDA */
    gpio.Pin   = HB_LED_PIN;            /* PIN PA5 */
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;   /* SALIDA NORMAL (PUSH-PULL) */
    gpio.Pull  = GPIO_NOPULL;           /* SIN RESISTENCIAS INTERNAS */
    gpio.Speed = GPIO_SPEED_FREQ_LOW;   /* VELOCIDAD BAJA, PARA UN LED SOBRA */
    HAL_GPIO_Init(HB_LED_PORT, &gpio);  /* APLICO LA CONFIGURACION */

    /* 3. CONFIGURO EL TIMER */
    hb_period_ms = toggle_ms;                                                   /* GUARDO EL TIEMPO PEDIDO */
    htim_hb.Instance               = HB_TIM;                                    /* USO EL TIM2 */
    htim_hb.Init.Prescaler         = (hb_timer_clock_hz() / HB_TICK_HZ) - 1U;   /* DIVIDO EL RELOJ PARA CONTAR A 10 kHz */
    htim_hb.Init.CounterMode       = TIM_COUNTERMODE_UP;                        /* CUENTA HACIA ARRIBA */
    htim_hb.Init.Period            = (toggle_ms * (HB_TICK_HZ / 1000U)) - 1U;   /* HASTA DONDE CUENTA: PASO ms A CUENTAS */
    htim_hb.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;                    /* SIN DIVISION EXTRA */
    htim_hb.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;             /* LOS CAMBIOS DE VELOCIDAD ENTRAN AL TERMINAR LA CUENTA */
    if (HAL_TIM_Base_Init(&htim_hb) != HAL_OK) {
        Error_Handler();                                                        /* SI FALLA, ME DETENGO */
    }

    /* 4. PRIMERO HABILITO LA INTERRUPCION EN EL NVIC Y DESPUES ARRANCO EL TIMER */
    HAL_NVIC_SetPriority(TIM2_IRQn, 3, 0);                  /* PRIORIDAD 3: LA MAS BAJA DE LAS QUE USO */
    HAL_NVIC_EnableIRQ(TIM2_IRQn);                          /* EL NVIC YA ACEPTA LA INTERRUPCION DEL TIM2 */
    if (HAL_TIM_Base_Start_IT(&htim_hb) != HAL_OK) {        /* ARRANCO EL TIMER CON SU INTERRUPCION */
        Error_Handler();
    }
}

/* ================= CAMBIAR LA VELOCIDAD ================= */
/* LA USA EL COMANDO "blink". SI EL VALOR ESTA FUERA DEL RANGO DEVUELVE false,
   PARA QUE EL LED NUNCA QUEDE TAN RAPIDO O TAN LENTO QUE NO SE VEA */
bool heartbeat_set_period(uint32_t toggle_ms)
{
    if ((toggle_ms < HEARTBEAT_MIN_MS) || (toggle_ms > HEARTBEAT_MAX_MS)) {
        return false;                   /* VALOR NO PERMITIDO: NO CAMBIO NADA */
    }
    hb_period_ms = toggle_ms;           /* GUARDO EL NUEVO TIEMPO */
    __HAL_TIM_SET_AUTORELOAD(&htim_hb, (toggle_ms * (HB_TICK_HZ / 1000U)) - 1U);   /* CAMBIO HASTA DONDE CUENTA EL TIMER */
    return true;                        /* CAMBIO HECHO */
}

/* ================= LEER LA VELOCIDAD ================= */
uint32_t heartbeat_get_period(void)
{
    return hb_period_ms;                /* DEVUELVO CADA CUANTOS ms CAMBIA EL LED */
}

/* ================= INTERRUPCION DEL TIM2 ================= */
/* EL NOMBRE TIENE QUE SER EXACTO PORQUE ASI APARECE EN LA TABLA DE VECTORES */
void TIM2_IRQHandler(void)
{
    HAL_TIM_IRQHandler(&htim_hb);       /* LA HAL REVISA QUE PASO Y LLAMA AL CALLBACK DE ABAJO */
}

/* LA HAL LLAMA ESTA FUNCION CADA VEZ QUE EL TIMER TERMINA DE CONTAR */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == HB_TIM) {                     /* REVISO QUE SEA EL TIM2 */
        HAL_GPIO_TogglePin(HB_LED_PORT, HB_LED_PIN);    /* CAMBIO EL LED: SI ESTABA PRENDIDO LO APAGO Y AL REVES */
    }
}
