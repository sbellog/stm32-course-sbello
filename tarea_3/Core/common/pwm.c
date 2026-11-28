/*
 * pwm.c
 * SALIDA PWM CON EL TIM3 CANAL 1 EN PA6 (D12), A 1 kHz.
 * CON EL PORCENTAJE (0 A 100 %) CAMBIO CUANTO TIEMPO DE CADA PERIODO
 * ESTA PRENDIDO EL PIN, Y ASI CAMBIA EL BRILLO DEL LED.
 */
#include "stm32f4xx_hal.h"
#include "pwm.h"
#include "system.h"

#define PWM_TICK_HZ         1000000U    /* EL TIMER CUENTA A 1 MHz: CADA CUENTA ES 1 us */
#define PWM_PERIOD_TICKS    1000U       /* 1000 CUENTAS = 1 ms, O SEA 1 kHz */

static TIM_HandleTypeDef htim_pwm;      /* ESTRUCTURA DEL TIM3; static PARA QUE SOLO ESTE ARCHIVO LA USE */
static bool pwm_started = false;        /* ME DICE SI YA SE LLAMO pwm_init() */
static uint32_t pwm_duty = 0U;          /* ULTIMO PORCENTAJE QUE PUSE */

static uint32_t pwm_timer_clock_hz(void);

/* ================= CONFIGURACION DEL PWM ================= */
/* EL MISMO ORDEN DE SIEMPRE: RELOJES, PIN, TIMER, CANAL Y ARRANQUE */
void pwm_init(void)
{
    GPIO_InitTypeDef gpio = {0};            /* ESTRUCTURA DEL PIN, EN CERO */
    TIM_OC_InitTypeDef channel = {0};       /* ESTRUCTURA DEL CANAL DEL TIMER, EN CERO */

    /* 1. PRENDO LOS RELOJES: PUERTO A (PIN) Y TIM3 */
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_TIM3_CLK_ENABLE();

    /* 2. EL PIN PA6 SE LO ENTREGO AL TIM3 (FUNCION ALTERNA AF2) */
    gpio.Pin       = GPIO_PIN_6;            /* PIN PA6 = D12 */
    gpio.Mode      = GPIO_MODE_AF_PP;       /* FUNCION ALTERNA: LO MANEJA EL TIMER, NO YO */
    gpio.Pull      = GPIO_NOPULL;           /* SIN RESISTENCIAS INTERNAS */
    gpio.Speed     = GPIO_SPEED_FREQ_LOW;   /* VELOCIDAD BAJA, 1 kHz ES LENTO */
    gpio.Alternate = GPIO_AF2_TIM3;         /* AF2 = CANAL 1 DEL TIM3 */
    HAL_GPIO_Init(GPIOA, &gpio);            /* APLICO LA CONFIGURACION */

    /* 3. EL TIMER CUENTA A 1 MHz DESDE 0 HASTA 999: CADA VUELTA DURA 1 ms */
    htim_pwm.Instance               = TIM3;                                         /* USO EL TIM3 */
    htim_pwm.Init.Prescaler         = (pwm_timer_clock_hz() / PWM_TICK_HZ) - 1U;    /* DIVIDO EL RELOJ PARA CONTAR A 1 MHz */
    htim_pwm.Init.CounterMode       = TIM_COUNTERMODE_UP;                           /* CUENTA HACIA ARRIBA */
    htim_pwm.Init.Period            = PWM_PERIOD_TICKS - 1U;                        /* CUENTA HASTA 999 */
    htim_pwm.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;                       /* SIN DIVISION EXTRA */
    htim_pwm.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;                /* LOS CAMBIOS ENTRAN AL FINAL DE CADA VUELTA */
    if (HAL_TIM_PWM_Init(&htim_pwm) != HAL_OK) {
        Error_Handler();                                                            /* SI FALLA, ME DETENGO */
    }

    /* 4. EL CANAL 1 DEJA EL PIN EN ALTO MIENTRAS LA CUENTA ESTE POR DEBAJO DEL VALOR QUE LE PONGO */
    channel.OCMode     = TIM_OCMODE_PWM1;       /* MODO PWM 1 */
    channel.Pulse      = 0U;                    /* EMPIEZA EN 0 %: LED APAGADO */
    channel.OCPolarity = TIM_OCPOLARITY_HIGH;   /* "PRENDIDO" ES NIVEL ALTO */
    channel.OCFastMode = TIM_OCFAST_DISABLE;    /* SIN MODO RAPIDO */
    if (HAL_TIM_PWM_ConfigChannel(&htim_pwm, &channel, TIM_CHANNEL_1) != HAL_OK) {
        Error_Handler();
    }

    /* 5. ARRANCO EL PWM. NO NECESITO INTERRUPCION: EL TIMER MUEVE EL PIN SOLO */
    if (HAL_TIM_PWM_Start(&htim_pwm, TIM_CHANNEL_1) != HAL_OK) {
        Error_Handler();
    }
    pwm_started = true;                         /* YA SE PUEDE CAMBIAR EL BRILLO */
}

/* ================= CAMBIAR EL BRILLO ================= */
/* DEVUELVE false SI EL PORCENTAJE ES MAYOR A 100 O SI EL PWM NO SE ARRANCO
   (POR EJEMPLO EN LA ETAPA 2, QUE NUNCA LLAMA pwm_init()) */
bool pwm_set_duty(uint32_t percent)
{
    if ((!pwm_started) || (percent > 100U)) {
        return false;                           /* NO SE PUEDE: NO CAMBIO NADA */
    }
    pwm_duty = percent;                         /* GUARDO EL PORCENTAJE */
    __HAL_TIM_SET_COMPARE(&htim_pwm, TIM_CHANNEL_1, percent * (PWM_PERIOD_TICKS / 100U));  /* EJ: 25 % -> 250 CUENTAS PRENDIDO */
    return true;
}

/* ================= LEER EL BRILLO ================= */
uint32_t pwm_get_duty(void)
{
    return pwm_duty;                            /* DEVUELVO EL ULTIMO PORCENTAJE */
}

/* ================= RELOJ DEL TIMER ================= */
/* IGUAL QUE EN EL HEARTBEAT: EL TIM3 ESTA EN APB1; SI APB1 ESTA DIVIDIDO,
   EL TIMER RECIBE EL DOBLE */
static uint32_t pwm_timer_clock_hz(void)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();    /* CUANTO VALE APB1 */

    if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) {
        return pclk1;                           /* SIN DIVIDIR: MISMO RELOJ */
    }
    return 2U * pclk1;                          /* DIVIDIDO: EL DOBLE */
}
