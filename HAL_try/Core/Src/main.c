/*
 * main.c
 * HAL BLINKY — LED EN PA5 CONMUTADO CADA 250 ms POR TIM3
 * Autor: Sara
 *
 * FLUJO:
 *   HAL_Init() -> SystemClock_Config() -> gpio_Init() -> tim3_Init()
 *   TIM3 GENERA UNA INTERRUPCION CADA 250 ms:
 *   TIM3_IRQHandler() -> HAL_TIM_IRQHandler() -> HAL_TIM_PeriodElapsedCallback()
 */

#include "stm32f4xx_hal.h"

/* ======================== VARIABLES GLOBALES ======================== */
/* EL HANDLE DEBE SER GLOBAL PARA QUE stm32f4xx_it.c PUEDA USARLO */
TIM_HandleTypeDef htim3;

/* ==================== PROTOTIPOS DE FUNCIONES ==================== */
static void SystemClock_Config(void);
static void gpio_Init(void);
static void tim3_Init(void);

/* ============================== MAIN ============================== */
int main(void)
{
    HAL_Init();                        /* SYSTICK A 1 ms, CACHE, AGRUPACION DE PRIORIDADES */
    SystemClock_Config();              /* RELOJ: HSI A 16 MHz, SIN PLL */
    gpio_Init();                       /* PA5 COMO SALIDA PUSH-PULL */
    tim3_Init();                       /* TIM3: EVENTO DE ACTUALIZACION CADA 250 ms */

    while (1)
    {
        /* EL LED SE CONMUTA EN EL CALLBACK DEL TIMER, NO AQUI */
    }
}

/* ======================= CONFIGURACION DEL RELOJ ======================= */
/*
 * USA EL OSCILADOR INTERNO HSI A 16 MHz, SIN PLL.
 * SYSCLK = HCLK = APB1 = APB2 = 16 MHz
 */
static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

    /* EL HSI YA ESTA ENCENDIDO DESPUES DEL RESET: SE CONFIRMA Y SE USA */
    RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_HSI;
    RCC_OscInitStruct.HSIState            = RCC_HSI_ON;
    RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_NONE;      /* NO SE TOCA EL PLL */
    HAL_RCC_OscConfig(&RCC_OscInitStruct);

    /* HSI COMO SYSCLK Y TODOS LOS DIVISORES DE BUS EN 1 */
    RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_SYSCLK |
                                       RCC_CLOCKTYPE_HCLK   |
                                       RCC_CLOCKTYPE_PCLK1  |
                                       RCC_CLOCKTYPE_PCLK2;
    RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_HSI;
    RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;         /* HCLK = 16 MHz */
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;           /* APB1 = 16 MHz */
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;           /* APB2 = 16 MHz */

    /* FLASH_LATENCY_0 = CERO ESTADOS DE ESPERA, CORRECTO PARA 16 MHz.
       ESTA FUNCION TAMBIEN ACTUALIZA SystemCoreClock */
    HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0);
}

/* ========================= CONFIGURACION GPIO ========================= */
/* PA5 COMO SALIDA PUSH-PULL — LED DE LA NUCLEO-F411RE */
static void gpio_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    /* RELOJ DE GPIOA EN AHB1. EQUIVALE A: RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN */
    __HAL_RCC_GPIOA_CLK_ENABLE();

    GPIO_InitStruct.Pin   = GPIO_PIN_5;
    GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;               /* SALIDA PUSH-PULL */
    GPIO_InitStruct.Pull  = GPIO_NOPULL;                       /* SIN PULL-UP NI PULL-DOWN */
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;               /* VELOCIDAD BAJA, SUFICIENTE PARA UN LED */
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
}

/* ========================= CONFIGURACION TIM3 ========================= */
/*
 * CADENA DE RELOJ: HSI (16 MHz) -> APB1 (16 MHz) -> TIM3 (16 MHz)
 * PSC = 15999 -> TICK = 16 000 000 / (15999 + 1) = 1000 Hz (1 ms POR TICK)
 * ARR = 249   -> PERIODO = (249 + 1) x 1 ms = 250 ms
 */
static void tim3_Init(void)
{
    /* RELOJ DE TIM3 EN APB1 */
    __HAL_RCC_TIM3_CLK_ENABLE();

    htim3.Instance               = TIM3;
    htim3.Init.Prescaler         = 15999;                      /* PSC */
    htim3.Init.CounterMode       = TIM_COUNTERMODE_UP;         /* CUENTA ASCENDENTE */
    htim3.Init.Period            = 249;                        /* ARR */
    htim3.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    HAL_TIM_Base_Init(&htim3);

    /* ARRANCA EL TIMER Y HABILITA LA INTERRUPCION DE ACTUALIZACION (UIE) */
    HAL_TIM_Base_Start_IT(&htim3);

    /* HABILITA LA LINEA DE TIM3 EN EL NVIC */
    HAL_NVIC_EnableIRQ(TIM3_IRQn);
}

/* ============================ CALLBACKS ============================ */
/*
 * HAL_TIM_IRQHandler() LLAMA A ESTA FUNCION EN CADA EVENTO DE ACTUALIZACION.
 * LA COMPARTEN TODOS LOS TIMERS, POR ESO SE REVISA htim->Instance.
 * EL NOMBRE DEBE SER EXACTO: SI NO, HAL USA SU VERSION VACIA (__weak).
 */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM3)
    {
        HAL_GPIO_TogglePin(GPIOA, GPIO_PIN_5);                 /* CONMUTA EL LED */
    }
}
