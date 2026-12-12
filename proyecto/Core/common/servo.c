/*
 ==============================================================================
 servo.c - LOS 4 SERVOS (PUERTAS Y VENTANA) CON PWM DEL TIM3
 ==============================================================================
 COMO SE MUEVE UN SERVO
   El servo SG92R recibe un pulso cada 20 ms (50 Hz). No importa la frecuencia
   exacta, lo que importa es CUANTO DURA el pulso en alto:
       ~1000 us -> un extremo        ~1500 us -> el medio       ~2000 us -> el otro extremo
   Adentro tiene un motor, engranajes y un potenciometro: compara el pulso con
   su posicion y se mueve hasta que coinciden. Mientras le siga llegando el
   pulso, se queda quieto en esa posicion y la sostiene.

 PWM CON EL TIM3
   El TIM3 esta en el bus APB1 (50 MHz), pero como APB1 esta dividido, sus
   timers reciben el doble: 100 MHz.
     TIM3_PSC = 99    -> el contador avanza a 100 MHz / 100 = 1 MHz (1 cuenta = 1 us)
     TIM3_ARR = 19999 -> cuenta de 0 a 19999 = 20000 us = 20 ms (50 Hz)
     TIM3_CCRx        -> en modo PWM 1 la salida esta en ALTO mientras el
                         contador < CCRx. Como 1 cuenta = 1 us, CCRx = ancho
                         del pulso en microsegundos (por ejemplo 1500).
   Los 4 canales comparten el mismo contador (los mismos 20 ms), pero cada uno
   tiene su propio CCR, asi que cada servo puede estar en un angulo distinto.
   Todo lo hace el hardware: la CPU solo cambia el CCR cuando quiere mover un
   servo, sin interrupciones.

 CALIBRACION
   Cada servo queda montado distinto (unas puertas abren hacia un lado y otras
   hacia el otro), asi que cada uno tiene su pulso de "cerrado" y de "abierto"
   en las tablas closed_us[] y open_us[]. Con la etapa app_8_servo se mueve
   cada servo de a 100 us para encontrar los valores buenos y escribirlos aqui.

 CONEXION (CADA SERVO TIENE 3 CABLES)
   Cafe/negro = GND (unido al GND de la Nucleo)
   Rojo       = +5 V de una FUENTE EXTERNA (nunca del 5 V de la Nucleo: un
                servo al arrancar puede pedir mas de 500 mA)
   Naranja    = senal, con una resistencia de 220 ohm hasta el pin
   Condensador de 1000 uF entre +5 V y GND de la fuente, cerca de los servos
   (la franja - a GND): aguanta los picos de corriente al arrancar.

 PERIFERICOS Y REGISTROS
   RCC_AHB1ENR : GPIOAEN, GPIOBEN, GPIOCEN.   RCC_APB1ENR : TIM3EN.
   GPIOx_MODER = 10 (funcion alterna), GPIOx_AFRL / AFRH = AF2 (TIM3):
   PA6 = CH1, PA7 = CH2, PB0 = CH3, PC9 = CH4.
   TIM3_PSC, TIM3_ARR, TIM3_CCMR1/CCMR2 (OCxM = 110: PWM modo 1, OCxPE = 1),
   TIM3_CCER (CCxE = 1: salida habilitada), TIM3_CCR1..4, TIM3_CR1 (CEN).
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "servo.h"             /* MIS FUNCIONES PUBLICAS DE LOS SERVOS */
#include "system.h"            /* PARA USAR Error_Handler() */

#define SERVO_TICK_HZ       1000000U                         /* EL CONTADOR DEL TIM3 AVANZA A 1 MHz: 1 CUENTA = 1 us */
#define SERVO_PERIOD_US     20000U                           /* PERIODO DEL PWM: 20 ms (50 Hz) */

TIM_HandleTypeDef htim3;                                     /* HANDLE DEL TIM3 */

/* CANAL DEL TIM3 DE CADA SERVO (EN EL ORDEN DE servo_t) */
static const uint32_t servo_channel[NUM_SERVOS] = {TIM_CHANNEL_1, TIM_CHANNEL_2, TIM_CHANNEL_3, TIM_CHANNEL_4};

/* CALIBRACION: PULSO DE CERRADO Y DE ABIERTO DE CADA SERVO (us). SE AJUSTAN CON app_8_servo */
static const uint16_t closed_us[NUM_SERVOS] = {1000U, 1000U, 1000U, 1000U}; /* PUERTA PRINC, HAB 1, HAB 2, VENTANA */
static const uint16_t open_us[NUM_SERVOS]   = {2000U, 2000U, 2000U, 2000U}; /* (SI UNO ABRE AL REVES, SE INTERCAMBIAN SUS DOS VALORES) */

static uint16_t current_us[NUM_SERVOS];                      /* PULSO QUE TIENE CADA SERVO AHORA */

static uint32_t servo_timer_clock_hz(void);                  /* PRIVADA: RELOJ QUE LE LLEGA AL TIM3 */

/* ================= CONFIGURACION ================= */
/* ---------------------------------------------------------------------------
 * servo_init()
 * QUE HACE : Deja los 4 servos recibiendo su pulso de "cerrado" a 50 Hz.
 * COMO     : Pines en funcion alterna AF2 (TIM3); TIM3 con PSC = 99 y
 *            ARR = 19999; cada canal en PWM modo 1 con su pulso inicial, y
 *            arranca el PWM de los 4 canales. No usa interrupciones.
 * LA LLAMA : app_init(), una sola vez.
 * --------------------------------------------------------------------------- */
void servo_init(void)                                       /* CONFIGURA LOS SERVOS */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA CONFIGURAR PINES, TODO EN CERO */
    TIM_OC_InitTypeDef oc = {0};                             /* ESTRUCTURA PARA CONFIGURAR UN CANAL DE SALIDA (PWM) */

    /* 1. RELOJES */
    __HAL_RCC_GPIOA_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOAEN = 1: PA6 Y PA7 */
    __HAL_RCC_GPIOB_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOBEN = 1: PB0 */
    __HAL_RCC_GPIOC_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOCEN = 1: PC9 */
    __HAL_RCC_TIM3_CLK_ENABLE();                             /* RCC_APB1ENR, BIT TIM3EN = 1: TIM3 */

    /* 2. PINES EN FUNCION ALTERNA: LOS MANEJA EL TIM3, NO EL GPIO */
    gpio.Mode      = GPIO_MODE_AF_PP;                        /* GPIOx_MODER = 10 (FUNCION ALTERNA) Y OTYPER = 0 (PUSH-PULL) */
    gpio.Pull      = GPIO_NOPULL;                            /* GPIOx_PUPDR = 00 */
    gpio.Speed     = GPIO_SPEED_FREQ_LOW;                    /* GPIOx_OSPEEDR = 00: 50 Hz NO NECESITA VELOCIDAD */
    gpio.Alternate = GPIO_AF2_TIM3;                          /* GPIOx_AFRL / AFRH = 0010: AF2 = TIM3 */
    gpio.Pin = GPIO_PIN_6 | GPIO_PIN_7;                      /* PA6 = TIM3_CH1 (PUERTA PRINC), PA7 = TIM3_CH2 (HAB 1) */
    HAL_GPIO_Init(GPIOA, &gpio);                             /* LA HAL ESCRIBE LOS REGISTROS DEL PUERTO A */
    gpio.Pin = GPIO_PIN_0;                                   /* PB0 = TIM3_CH3 (HAB 2) */
    HAL_GPIO_Init(GPIOB, &gpio);                             /* PUERTO B */
    gpio.Pin = GPIO_PIN_9;                                   /* PC9 = TIM3_CH4 (VENTANA) */
    HAL_GPIO_Init(GPIOC, &gpio);                             /* PUERTO C */

    /* 3. TIM3: 1 CUENTA = 1 us, PERIODO = 20 ms */
    htim3.Instance               = TIM3;                     /* EL HANDLE APUNTA A LOS REGISTROS DEL TIM3 */
    htim3.Init.Prescaler         = (servo_timer_clock_hz() / SERVO_TICK_HZ) - 1U; /* TIM3_PSC = 100 MHz / 1 MHz - 1 = 99 */
    htim3.Init.CounterMode       = TIM_COUNTERMODE_UP;       /* CUENTA HACIA ARRIBA */
    htim3.Init.Period            = SERVO_PERIOD_US - 1U;     /* TIM3_ARR = 19999: CUENTA 20000 us */
    htim3.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;   /* SIN DIVISION EXTRA */
    htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE; /* TIM3_CR1, BIT ARPE = 1 */
    if (HAL_TIM_PWM_Init(&htim3) != HAL_OK) {                /* LA HAL ESCRIBE PSC, ARR Y CR1 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }

    /* 4. LOS 4 CANALES EN PWM MODO 1, CADA UNO CON SU PULSO DE "CERRADO" */
    oc.OCMode     = TIM_OCMODE_PWM1;                         /* TIM3_CCMRx, BITS OCxM = 110: ALTO MIENTRAS CONTADOR < CCRx */
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;                     /* TIM3_CCER, BIT CCxP = 0: EL PULSO ES EN ALTO */
    oc.OCFastMode = TIM_OCFAST_DISABLE;                      /* SIN MODO RAPIDO */
    for (uint8_t i = 0U; i < (uint8_t)NUM_SERVOS; i++) {     /* LOS 4 SERVOS, UNO POR UNO */
        current_us[i] = closed_us[i];                        /* ARRANCA EN "CERRADO" */
        oc.Pulse = current_us[i];                            /* TIM3_CCRx = PULSO EN us */
        if (HAL_TIM_PWM_ConfigChannel(&htim3, &oc, servo_channel[i]) != HAL_OK) { /* ESCRIBE CCMRx, CCER Y CCRx */
            Error_Handler();
        }
        if (HAL_TIM_PWM_Start(&htim3, servo_channel[i]) != HAL_OK) {  /* TIM3_CCER, BIT CCxE = 1 Y CR1, BIT CEN = 1: SALE EL PWM */
            Error_Handler();
        }
    }
}

/* ================= MOVER ================= */
/* ---------------------------------------------------------------------------
 * servo_set_us()
 * QUE HACE : Pone el pulso de un servo (lo mueve a ese angulo).
 * COMO     : Limita el valor entre 500 y 2500 us, lo guarda y lo escribe en
 *            el CCR de su canal. El cambio se aplica en el siguiente periodo
 *            de 20 ms (OCxPE = 1), asi nunca sale un pulso cortado.
 * LA LLAMA : servo_open(), servo_close() y app.c (calibracion).
 * --------------------------------------------------------------------------- */
void servo_set_us(servo_t servo, uint16_t us)               /* PULSO DE UN SERVO */
{
    if (servo >= NUM_SERVOS) {                               /* NUMERO DE SERVO INVALIDO? */
        return;                                              /* NO HAGO NADA */
    }
    if (us < SERVO_MIN_US) {                                 /* MUY CORTO? */
        us = SERVO_MIN_US;                                   /* LO DEJO EN EL MINIMO (NO FUERZO EL SERVO CONTRA SU TOPE) */
    }
    if (us > SERVO_MAX_US) {                                 /* MUY LARGO? */
        us = SERVO_MAX_US;                                   /* LO DEJO EN EL MAXIMO */
    }
    current_us[servo] = us;                                  /* LO GUARDO */
    __HAL_TIM_SET_COMPARE(&htim3, servo_channel[servo], us); /* TIM3_CCRx = us: EL SERVO SE MUEVE */
}

/* ---------------------------------------------------------------------------
 * servo_get_us()
 * QUE HACE : Dice que pulso tiene un servo.
 * COMO     : Devuelve el valor guardado en current_us[].
 * LA LLAMA : app.c (para mostrarlo en la LCD).
 * --------------------------------------------------------------------------- */
uint16_t servo_get_us(servo_t servo)                        /* PULSO ACTUAL */
{
    if (servo >= NUM_SERVOS) {                               /* NUMERO INVALIDO? */
        return 0U;
    }
    return current_us[servo];
}

/* ---------------------------------------------------------------------------
 * servo_open() / servo_close()
 * QUE HACE : Llevan el servo a su posicion de abierto / cerrado.
 * COMO     : Llaman servo_set_us() con el valor de su tabla de calibracion.
 * LA LLAMA : app.c (puertas y ventana).
 * --------------------------------------------------------------------------- */
void servo_open(servo_t servo)                              /* ABRIR */
{
    if (servo < NUM_SERVOS) {                                /* NUMERO VALIDO? */
        servo_set_us(servo, open_us[servo]);                 /* SU PULSO DE "ABIERTO" */
    }
}

void servo_close(servo_t servo)                             /* CERRAR */
{
    if (servo < NUM_SERVOS) {                                /* NUMERO VALIDO? */
        servo_set_us(servo, closed_us[servo]);               /* SU PULSO DE "CERRADO" */
    }
}

/* ================= FUNCIONES PRIVADAS ================= */
/* ---------------------------------------------------------------------------
 * servo_timer_clock_hz()
 * QUE HACE : Calcula cuantos Hz le llegan al TIM3.
 * COMO     : Lee PCLK1; si APB1 no esta dividido el timer recibe lo mismo, si
 *            esta dividido (como aqui, /2) recibe el doble: 2 x 50 = 100 MHz.
 * LA LLAMA : servo_init(), para calcular el prescaler.
 * --------------------------------------------------------------------------- */
static uint32_t servo_timer_clock_hz(void)                  /* RELOJ DEL TIM3 */
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();                 /* FRECUENCIA DEL BUS APB1 (50 MHz) */

    if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) {  /* BITS PPRE1 DE RCC_CFGR: APB1 SIN DIVIDIR? */
        return pclk1;                                        /* EL TIMER RECIBE LO MISMO */
    }
    return 2U * pclk1;                                       /* APB1 DIVIDIDO: LOS TIMERS RECIBEN EL DOBLE (100 MHz) */
}
