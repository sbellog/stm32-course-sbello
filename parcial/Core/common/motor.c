/*
 ==============================================================================
 motor.c - MOTOR DC JGA25-370 CON EL PUENTE H DRV8833, PWM DEL TIM1
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   Genera dos senales PWM de 20 kHz con el TIM1 (canales 2 y 3) que van a las
   entradas IN2 e IN1 del DRV8833. El DRV8833 es un puente H: segun cual
   entrada lleva el PWM, la corriente pasa por el motor en un sentido o en el
   otro, y el ciclo util (duty) del PWM da la velocidad.

     IN1 (PA10, CH3)   IN2 (PA9, CH2)    MOTOR
          0                 PWM         GIRA ADELANTE (VELOCIDAD = CICLO UTIL)
         PWM                 0          GIRA ATRAS
          0                  0          LIBRE (SE DETIENE POR INERCIA)
   "ADELANTE" es el sentido en el que el encoder da RPM positivas.

 POR QUE EL TIM1
   Es el timer avanzado, pensado para control de motores (salidas
   complementarias, tiempo muerto, freno). Los demas quedan para lo demas:
   TIM10 = LED, TIM2 = disparo del ADC, TIM3 = encoder, TIM9 = boton.
   No se usa el CH1 porque esta en PA8, el unico pin del MCO1.

 CUENTAS DEL PWM
   Reloj del TIM1 = 100 MHz (APB2), PSC = 0 -> el contador avanza cada 10 ns.
   ARR = 100 000 000 / 20 000 - 1 = 4999 -> periodo de 5000 cuentas = 50 us = 20 kHz
   (por encima de lo que se escucha, el motor no chilla).
   Modo PWM1: la salida esta en 1 mientras CNT < CCR.
   duty = CCR / 5000. Ej. motor 50 -> CCR = 2500 -> 50 % del tiempo en 1.

 PERIFERICOS Y REGISTROS
   RCC_AHB1ENR (GPIOAEN), RCC_APB2ENR (TIM1EN).
   PA9 y PA10: MODER = 10 (alterna), AFRH = AF1 (TIM1).
   TIM1_PSC = 0, TIM1_ARR = 4999, TIM1_CR1 (CEN, ARPE), TIM1_RCR = 0.
   TIM1_CCMR1 (OC2M = 110 PWM1, OC2PE), TIM1_CCMR2 (OC3M = 110 PWM1, OC3PE).
   TIM1_CCER (CC2E, CC3E: salidas habilitadas, polaridad activa en alto).
   TIM1_BDTR, bit MOE (main output enable): solo existe en TIM1; sin el,
   ninguna salida del TIM1 llega al pin.
   TIM1_CCR2 (IN2) y TIM1_CCR3 (IN1): ciclo util de cada salida.

 ALIMENTACION (CUIDADO)
   VM del DRV8833 = alimentacion del motor (maximo 10.8 V). EEP a 3.3 V.
   Todas las tierras unidas.
 ==============================================================================
*/
#include <stdlib.h>            /* PARA abs() */
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "motor.h"             /* MIS FUNCIONES PUBLICAS DEL MOTOR */
#include "system.h"            /* PARA USAR Error_Handler() */

#define MOTOR_PWM_HZ        20000U                           /* FRECUENCIA DEL PWM: 20 kHz (FUERA DE LO QUE SE ESCUCHA) */
#define MOTOR_CH_IN1        TIM_CHANNEL_3                    /* CANAL 3 DEL TIM1 = PA10 (D2) -> IN1 DEL DRV8833 (REGISTRO TIM1_CCR3) */
#define MOTOR_CH_IN2        TIM_CHANNEL_2                    /* CANAL 2 DEL TIM1 = PA9 (D8) -> IN2 DEL DRV8833 (REGISTRO TIM1_CCR2) */

static TIM_HandleTypeDef htim_motor;                         /* HANDLE DE LA HAL DEL TIM1 */
static uint32_t motor_period = 0U;                           /* CUENTAS DE UN PERIODO COMPLETO (5000) */
static int32_t motor_speed = 0;                              /* ULTIMA VELOCIDAD PEDIDA (-100..100), LA MUESTRA LA LCD */
static bool motor_started = false;                           /* true CUANDO EL PWM YA ESTA CONFIGURADO */

static uint32_t motor_timer_clock_hz(void);                  /* PRIVADA: RELOJ QUE LE LLEGA AL TIM1 */

/* ================= CONFIGURACION ================= */
/* RELOJES, PINES, TIMER, CANALES Y ARRANQUE */
/* ---------------------------------------------------------------------------
 * motor_init()
 * QUE HACE : Configura el TIM1 para generar los dos PWM de 20 kHz del DRV8833.
 * COMO     : Prende GPIOA y TIM1, pone PA9/PA10 en AF1, PSC = 0 y ARR = 4999,
 *            canales 2 y 3 en PWM1 con CCR = 0, y los arranca (CCxE y MOE).
 * LA LLAMA : app_init().
 * --------------------------------------------------------------------------- */
void motor_init(void)                                       /* CONFIGURA EL TIM1 CON DOS CANALES PWM */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA LOS PINES, TODO EN CERO */
    TIM_OC_InitTypeDef channel = {0};                        /* ESTRUCTURA PARA LOS CANALES DE SALIDA (CCMR, CCER, CCR), TODO EN CERO */

    /* 1. RELOJES: PUERTO A Y TIM1 */
    __HAL_RCC_GPIOA_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOAEN = 1: RELOJ DEL PUERTO A */
    __HAL_RCC_TIM1_CLK_ENABLE();                             /* RCC_APB2ENR, BIT TIM1EN = 1: RELOJ DEL TIM1 (BUS APB2, 100 MHz) */

    /* 2. PA9 (D8) = TIM1_CH2 Y PA10 (D2) = TIM1_CH3, AMBOS EN AF1.
       NO USO EL CH1 PORQUE ESTA EN PA8, QUE ES EL UNICO PIN DEL MCO1 */
    gpio.Pin       = GPIO_PIN_9 | GPIO_PIN_10;               /* PA9 Y PA10 */
    gpio.Mode      = GPIO_MODE_AF_PP;                        /* GPIOA_MODER = 10 (ALTERNA) Y OTYPER = 0 (PUSH-PULL): LOS MANEJA EL TIMER */
    gpio.Pull      = GPIO_NOPULL;                            /* GPIOA_PUPDR = 00: SIN RESISTENCIAS, EL TIMER SIEMPRE PONE 0 O 1 */
    gpio.Speed     = GPIO_SPEED_FREQ_LOW;                    /* GPIOA_OSPEEDR = 00 (BAJA): 20 kHz ES LENTO PARA EL PIN */
    gpio.Alternate = GPIO_AF1_TIM1;                          /* GPIOA_AFRH = 0001 (AF1) EN PA9 Y PA10: LOS MANEJA EL TIM1 */
    HAL_GPIO_Init(GPIOA, &gpio);                             /* LA HAL ESCRIBE MODER, OTYPER, OSPEEDR, PUPDR Y AFRH */

    /* 3. SIN PRESCALER: A 100 MHz, 5000 CUENTAS = 20 kHz */
    motor_period = motor_timer_clock_hz() / MOTOR_PWM_HZ;    /* 100 000 000 / 20 000 = 5000 CUENTAS POR PERIODO */
    htim_motor.Instance               = TIM1;                /* EL HANDLE APUNTA A LOS REGISTROS DEL TIM1 (BASE 0x40010000) */
    htim_motor.Init.Prescaler         = 0U;                  /* TIM1_PSC = 0: EL CONTADOR AVANZA A 100 MHz (CADA 10 ns) */
    htim_motor.Init.CounterMode       = TIM_COUNTERMODE_UP;  /* TIM1_CR1, BITS DIR = 0 Y CMS = 00: CUENTA DE 0 HACIA ARRIBA */
    htim_motor.Init.Period            = motor_period - 1U;   /* TIM1_ARR = 4999: CUENTA 0..4999 = 5000 CUENTAS = 50 us = 20 kHz */
    htim_motor.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;  /* TIM1_CR1, BITS CKD = 00: SIN DIVISION EXTRA */
    htim_motor.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;  /* TIM1_CR1, BIT ARPE = 1: UN CAMBIO DEL ARR ENTRA AL TERMINAR EL PERIODO */
    htim_motor.Init.RepetitionCounter = 0U;                  /* TIM1_RCR = 0: CONTADOR DE REPETICIONES (SOLO EN TIM1), NO SE USA */
    if (HAL_TIM_PWM_Init(&htim_motor) != HAL_OK) {           /* LA HAL ESCRIBE PSC, ARR, RCR Y CR1 (TODAVIA NO ARRANCA) */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }

    /* 4. LOS DOS CANALES EN PWM1, ARRANCANDO EN 0 %.
       EL TIM1 TAMBIEN PIDE LOS DATOS DE LAS SALIDAS COMPLEMENTARIAS (N),
       AUNQUE NO LAS USO */
    channel.OCMode       = TIM_OCMODE_PWM1;                  /* TIM1_CCMRx, BITS OCxM = 110 (PWM1): SALIDA EN 1 MIENTRAS CNT < CCR */
    channel.Pulse        = 0U;                               /* TIM1_CCRx = 0: ARRANCA EN 0 % (MOTOR QUIETO) */
    channel.OCPolarity   = TIM_OCPOLARITY_HIGH;              /* TIM1_CCER, BIT CCxP = 0: ACTIVO EN ALTO */
    channel.OCNPolarity  = TIM_OCNPOLARITY_HIGH;             /* TIM1_CCER, BIT CCxNP: POLARIDAD DE LA SALIDA COMPLEMENTARIA (NO SE USA) */
    channel.OCFastMode   = TIM_OCFAST_DISABLE;               /* TIM1_CCMRx, BIT OCxFE = 0: MODO RAPIDO APAGADO */
    channel.OCIdleState  = TIM_OCIDLESTATE_RESET;            /* TIM1_CR2, BIT OISx = 0: SI SE APAGA MOE LA SALIDA QUEDA EN 0 */
    channel.OCNIdleState = TIM_OCNIDLESTATE_RESET;           /* TIM1_CR2, BIT OISxN = 0: IGUAL PARA LA COMPLEMENTARIA */
    if ((HAL_TIM_PWM_ConfigChannel(&htim_motor, &channel, MOTOR_CH_IN1) != HAL_OK) ||  /* CANAL 3: ESCRIBE OC3M Y OC3PE EN TIM1_CCMR2, CC3P EN CCER Y CCR3 = 0 */
        (HAL_TIM_PWM_ConfigChannel(&htim_motor, &channel, MOTOR_CH_IN2) != HAL_OK)) {  /* CANAL 2: ESCRIBE OC2M Y OC2PE EN TIM1_CCMR1, CC2P EN CCER Y CCR2 = 0 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }

    /* 5. ARRANCO LOS DOS CANALES. EN EL TIM1 HAL_TIM_PWM_Start() TAMBIEN PRENDE
       EL BIT MOE (MAIN OUTPUT ENABLE); SIN ESE BIT LAS SALIDAS NO SALEN */
    if ((HAL_TIM_PWM_Start(&htim_motor, MOTOR_CH_IN1) != HAL_OK) ||  /* TIM1_CCER, BIT CC3E = 1 + TIM1_BDTR, BIT MOE = 1 + TIM1_CR1, BIT CEN = 1 */
        (HAL_TIM_PWM_Start(&htim_motor, MOTOR_CH_IN2) != HAL_OK)) {  /* TIM1_CCER, BIT CC2E = 1: LA SALIDA DEL CANAL 2 LLEGA A PA9 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    motor_started = true;                                    /* YA SE PUEDE CAMBIAR LA VELOCIDAD */
    (void)motor_set_speed(0);                                /* ARRANCO CON EL MOTOR QUIETO (CCR2 = CCR3 = 0) */
}

/* ================= CAMBIAR LA VELOCIDAD ================= */
/* percent VA DE -100 A 100: EL VALOR ES EL CICLO UTIL Y EL SIGNO EL SENTIDO */
/* ---------------------------------------------------------------------------
 * motor_set_speed()
 * QUE HACE : Cambia la velocidad y el sentido del motor (-100 a 100).
 * COMO     : Convierte el % a cuentas (x 5000 / 100). Positivo: CCR3 = 0 (IN1) y
 *            CCR2 = pulso (IN2); negativo al reves; 0: los dos en 0.
 * LA LLAMA : field_change() (joystick), cmd_motor() y motor_init().
 * --------------------------------------------------------------------------- */
bool motor_set_speed(int32_t percent)                       /* CAMBIA LA VELOCIDAD Y EL SENTIDO */
{
    uint32_t pulse;                                          /* VALOR QUE VA AL REGISTRO TIM1_CCRx */

    if ((!motor_started) || (percent > MOTOR_MAX_SPEED) || (percent < -MOTOR_MAX_SPEED)) {  /* SIN CONFIGURAR O FUERA DE -100..100? */
        return false;                                        /* NO CAMBIO NADA */
    }
    motor_speed = percent;                                   /* GUARDO LO QUE SE PIDIO (LO MUESTRAN LA LCD Y motor estado) */
    pulse = ((uint32_t)abs(percent) * motor_period) / (uint32_t)MOTOR_MAX_SPEED;  /* % -> CUENTAS: EJ. 50 % x 5000 / 100 = 2500 */

    if (percent > 0) {                                       /* NUMERO POSITIVO: ADELANTE */
        __HAL_TIM_SET_COMPARE(&htim_motor, MOTOR_CH_IN1, 0U);  /* TIM1_CCR3 = 0: IN1 SIEMPRE EN 0 */
        __HAL_TIM_SET_COMPARE(&htim_motor, MOTOR_CH_IN2, pulse);  /* TIM1_CCR2 = pulse: EL PWM SALE POR IN2 */
    }
    else if (percent < 0) {                                  /* NUMERO NEGATIVO: ATRAS */
        __HAL_TIM_SET_COMPARE(&htim_motor, MOTOR_CH_IN1, pulse);  /* TIM1_CCR3 = pulse: EL PWM SALE POR IN1 */
        __HAL_TIM_SET_COMPARE(&htim_motor, MOTOR_CH_IN2, 0U);  /* TIM1_CCR2 = 0: IN2 SIEMPRE EN 0 */
    }
    else {
        __HAL_TIM_SET_COMPARE(&htim_motor, MOTOR_CH_IN1, 0U);  /* TIM1_CCR3 = 0 */
        __HAL_TIM_SET_COMPARE(&htim_motor, MOTOR_CH_IN2, 0U);  /* TIM1_CCR2 = 0: LAS DOS EN 0, EL MOTOR QUEDA LIBRE Y PARA POR INERCIA */
    }
    return true;                                             /* CAMBIO HECHO (ENTRA AL SIGUIENTE PERIODO POR LA PRECARGA OCxPE) */
}

/* ---------------------------------------------------------------------------
 * motor_get_speed()
 * QUE HACE : Devuelve la ultima velocidad pedida.
 * COMO     : Devuelve motor_speed.
 * LA LLAMA : La LCD, el stream y el comando motor estado.
 * --------------------------------------------------------------------------- */
int32_t motor_get_speed(void)                               /* DEVUELVE LA VELOCIDAD PEDIDA */
{
    return motor_speed;                                      /* ULTIMA VELOCIDAD PEDIDA (-100..100) */
}

/* ================= RELOJ DEL TIMER ================= */
/* EL TIM1 ESTA EN APB2: SI APB2 ESTA DIVIDIDO, EL TIMER RECIBE EL DOBLE */
/* ---------------------------------------------------------------------------
 * motor_timer_clock_hz()
 * QUE HACE : Calcula cuantos Hz le llegan al TIM1.
 * COMO     : Lee PCLK2 y los bits PPRE2 de RCC_CFGR: sin division es el mismo reloj
 *            (100 MHz).
 * LA LLAMA : motor_init(), para calcular el periodo.
 * --------------------------------------------------------------------------- */
static uint32_t motor_timer_clock_hz(void)                  /* DEVUELVE EL RELOJ QUE LE LLEGA AL TIM1 */
{
    uint32_t pclk2 = HAL_RCC_GetPCLK2Freq();                 /* FRECUENCIA DEL BUS APB2 (PCLK2) */

    if ((RCC->CFGR & RCC_CFGR_PPRE2) == RCC_CFGR_PPRE2_DIV1) {  /* LEO LOS BITS PPRE2 DE RCC_CFGR: SI APB2 NO ESTA DIVIDIDO... */
        return pclk2;                                        /* ...EL TIMER RECIBE EL MISMO RELOJ (100 MHz) */
    }
    return 2U * pclk2;                                       /* SI ESTUVIERA DIVIDIDO, LOS TIMERS VAN AL DOBLE */
}
