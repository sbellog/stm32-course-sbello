/*
 ==============================================================================
 sensors.c - SENSORES DE LLAMA Y DE LLUVIA CON INTERRUPCION EXTERNA (EXTI)
 ==============================================================================
 COMO FUNCIONAN LOS MODULOS
   Los dos traen un comparador LM393 que compara la senal del sensor con el
   voltaje de su potenciometro azul, y sacan por DO una senal digital:
   - LLAMA : un fototransistor ve la luz infrarroja del fuego.
             DO = 1 -> no hay fuego      DO = 0 -> hay fuego
   - LLUVIA: la placa FC-37 tiene pistas que se tocan cuando les cae agua
             (el agua conduce y baja la resistencia entre ellas).
             DO = 1 -> placa seca         DO = 0 -> esta lloviendo
   En los dos se prende un LED del modulo cuando DO = 0, y con el
   potenciometro se ajusta la sensibilidad.

 POR QUE EXTI Y NO PREGUNTAR TODO EL TIEMPO
   El fuego o la lluvia pueden empezar en cualquier momento. En vez de leer los
   pines en cada vuelta del while(1), la EXTI avisa sola cuando un pin cambia.
   Se configura en LOS DOS FLANCOS: bajada (empieza) y subida (se acaba).

 ANTIRREBOTE CON TIEMPO
   Cerca del limite el comparador puede cambiar varias veces seguidas (y una
   gota que cae tambien hace saltar la salida). La interrupcion solo anota
   "hubo un cambio" y la hora (HAL_GetTick). La FSM acepta el cambio cuando ya
   pasaron 200 ms sin otro flanco, y entonces lee el pin.

 LINEAS EXTI
   Cada pin va a la linea EXTI de su mismo numero: PB5 -> linea 5, PD2 -> linea 2.
   Dos pines con el mismo numero (por ejemplo PA2 y PD2) no pueden tener EXTI a
   la vez, por eso cada sensor tiene un numero distinto.

 PERIFERICOS Y REGISTROS
   RCC_AHB1ENR : GPIOBEN, GPIODEN.   RCC_APB2ENR : SYSCFGEN (los EXTICR estan en SYSCFG).
   GPIOx_MODER (00 entrada), GPIOx_PUPDR (01 = pull-up), GPIOx_IDR.
   SYSCFG_EXTICR1: EXTI2 = puerto D (lluvia). SYSCFG_EXTICR2: EXTI5 = puerto B (llama).
   EXTI_IMR, EXTI_RTSR y EXTI_FTSR: bits 2 y 5 en 1. EXTI_PR: se limpia escribiendo 1.
   NVIC: EXTI9_5_IRQn (llama, prioridad 1) y EXTI2_IRQn (lluvia, prioridad 2).
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "sensors.h"           /* MIS FUNCIONES PUBLICAS DE LOS SENSORES */

#define FLAME_PORT          GPIOB                            /* EL SENSOR DE LLAMA ESTA EN EL PUERTO B */
#define FLAME_PIN           GPIO_PIN_5                       /* PB5 (D4, CN10 PIN 29): LINEA EXTI 5 */
#define RAIN_PORT           GPIOD                            /* EL SENSOR DE LLUVIA ESTA EN EL PUERTO D */
#define RAIN_PIN            GPIO_PIN_2                       /* PD2 (CN7 PIN 4, ARRIBA A LA IZQUIERDA): LINEA EXTI 2 */
#define SENSOR_STABLE_MS    200U                             /* TIEMPO SIN CAMBIOS PARA ACEPTAR UN CAMBIO */

static volatile bool flame_edge_flag = false;                /* LA LEVANTA LA EXTI CUANDO PB5 CAMBIA */
static volatile uint32_t flame_edge_ms = 0U;                 /* HORA DEL ULTIMO FLANCO DE LA LLAMA (ms) */
static volatile bool rain_edge_flag = false;                 /* LA LEVANTA LA EXTI CUANDO PD2 CAMBIA */
static volatile uint32_t rain_edge_ms = 0U;                  /* HORA DEL ULTIMO FLANCO DE LA LLUVIA (ms) */

static bool sensor_take_change(volatile bool *flag, volatile uint32_t *edge_ms); /* PRIVADA: ANTIRREBOTE COMUN */

/* ================= CONFIGURACION ================= */
/* ---------------------------------------------------------------------------
 * sensors_init()
 * QUE HACE : Deja los dos sensores avisando por interrupcion.
 * COMO     : Prende los relojes de GPIOB, GPIOD y SYSCFG; PB5 y PD2 entradas con
 *            pull-up y EXTI en los dos flancos; habilita sus lineas en el NVIC.
 *            Levanta las dos banderas una vez para que la FSM lea como arrancan.
 * LA LLAMA : app_init(), una sola vez.
 * --------------------------------------------------------------------------- */
void sensors_init(void)                                     /* CONFIGURA LOS SENSORES */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA CONFIGURAR PINES, TODO EN CERO */

    /* 1. RELOJES */
    __HAL_RCC_GPIOB_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOBEN = 1: PUERTO B (LLAMA) */
    __HAL_RCC_GPIOD_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIODEN = 1: PUERTO D (LLUVIA) */
    __HAL_RCC_SYSCFG_CLK_ENABLE();                           /* RCC_APB2ENR, BIT SYSCFGEN = 1: LOS REGISTROS EXTICR ESTAN EN EL SYSCFG */

    /* 2. PB5 (LLAMA) COMO ENTRADA CON INTERRUPCION EN LOS DOS FLANCOS */
    gpio.Pin  = FLAME_PIN;                                   /* PB5 = DO DEL SENSOR DE LLAMA */
    gpio.Mode = GPIO_MODE_IT_RISING_FALLING;                 /* GPIOB_MODER = 00 (ENTRADA) + EXTI_RTSR Y EXTI_FTSR, BIT 5 = 1 + EXTI_IMR, BIT 5 = 1 */
    gpio.Pull = GPIO_PULLUP;                                 /* GPIOB_PUPDR = 01: PULL-UP (EL MODULO YA TRAE UNO, ESTE AYUDA SI SE SUELTA EL CABLE) */
    HAL_GPIO_Init(FLAME_PORT, &gpio);                        /* LA HAL ESCRIBE MODER, PUPDR, SYSCFG_EXTICR2 (EXTI5 = PUERTO B) Y LA EXTI */

    /* 3. PD2 (LLUVIA) IGUAL */
    gpio.Pin  = RAIN_PIN;                                    /* PD2 = DO DEL SENSOR DE LLUVIA */
    HAL_GPIO_Init(RAIN_PORT, &gpio);                         /* MISMO MODO Y PULL-UP; SYSCFG_EXTICR1 (EXTI2 = PUERTO D) */

    /* 4. NVIC: EL FUEGO ES LO MAS IMPORTANTE, LA LLUVIA VA DESPUES */
    HAL_NVIC_SetPriority(EXTI9_5_IRQn, 1, 0);                /* NVIC: PRIORIDAD 1 PARA LA LLAMA (LA MAS ALTA QUE USO) */
    HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);                        /* NVIC_ISER: HABILITO LA LINEA EXTI9_5 (LINEAS 5 A 9) */
    HAL_NVIC_SetPriority(EXTI2_IRQn, 2, 0);                  /* NVIC: PRIORIDAD 2 PARA LA LLUVIA */
    HAL_NVIC_EnableIRQ(EXTI2_IRQn);                          /* NVIC_ISER: HABILITO LA LINEA EXTI2 */

    /* 5. SI AL PRENDER YA HAY FUEGO O LLUEVE NO HABRA FLANCO: PIDO UNA PRIMERA LECTURA */
    flame_edge_ms = HAL_GetTick();                           /* COMO SI HUBIERA HABIDO UN CAMBIO AHORA */
    flame_edge_flag = true;                                  /* EN 200 ms LA FSM LEE EL PIN DE LA LLAMA */
    rain_edge_ms = HAL_GetTick();                            /* LO MISMO PARA LA LLUVIA */
    rain_edge_flag = true;
}

/* ================= LECTURAS ================= */
/* ---------------------------------------------------------------------------
 * sensors_take_flame_change() / sensors_take_rain_change()
 * QUE HACE : Dicen si ese sensor cambio y ya esta quieto (y bajan la bandera).
 * COMO     : Llaman sensor_take_change() con la bandera y la hora de cada sensor.
 * LA LLAMA : get_next_event() (app.c): eventos EV_FLAME_CHANGE y EV_RAIN_CHANGE.
 * --------------------------------------------------------------------------- */
bool sensors_take_flame_change(void)                        /* CAMBIO EN LA LLAMA? */
{
    return sensor_take_change(&flame_edge_flag, &flame_edge_ms);
}

bool sensors_take_rain_change(void)                         /* CAMBIO EN LA LLUVIA? */
{
    return sensor_take_change(&rain_edge_flag, &rain_edge_ms);
}

/* ---------------------------------------------------------------------------
 * sensors_flame_detected() / sensors_rain_detected()
 * QUE HACE : Dicen si en este momento hay fuego / esta lloviendo.
 * COMO     : Leen el pin (GPIOx_IDR): 0 = si, 1 = no.
 * LA LLAMA : STATE_FLAME_CHECK y STATE_RAIN_CHECK (app.c).
 * --------------------------------------------------------------------------- */
bool sensors_flame_detected(void)                           /* HAY FUEGO? */
{
    return (HAL_GPIO_ReadPin(FLAME_PORT, FLAME_PIN) == GPIO_PIN_RESET);  /* GPIOB_IDR, BIT 5 = 0 -> HAY FUEGO */
}

bool sensors_rain_detected(void)                            /* ESTA LLOVIENDO? */
{
    return (HAL_GPIO_ReadPin(RAIN_PORT, RAIN_PIN) == GPIO_PIN_RESET);    /* GPIOD_IDR, BIT 2 = 0 -> PLACA MOJADA */
}

/* ================= CALLBACK DE LA EXTI ================= */
/* ---------------------------------------------------------------------------
 * HAL_GPIO_EXTI_Callback()
 * QUE HACE : Anota que un sensor cambio y a que hora.
 * COMO     : Revisa que pin fue y levanta su bandera con la hora. Nada mas: no
 *            lee el pin ni decide nada.
 * LA LLAMA : La HAL, desde HAL_GPIO_EXTI_IRQHandler (vectores EXTI9_5 y EXTI2).
 * --------------------------------------------------------------------------- */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)              /* LA LLAMA LA HAL CON CADA FLANCO */
{
    if (GPIO_Pin == FLAME_PIN) {                             /* FUE EL SENSOR DE LLAMA (LINEA 5)? */
        flame_edge_ms = HAL_GetTick();                       /* ANOTO LA HORA DEL FLANCO */
        flame_edge_flag = true;                              /* LEVANTO LA BANDERA Y ME VOY */
    }
    else if (GPIO_Pin == RAIN_PIN) {                         /* FUE EL SENSOR DE LLUVIA (LINEA 2)? */
        rain_edge_ms = HAL_GetTick();                        /* ANOTO LA HORA DEL FLANCO */
        rain_edge_flag = true;                               /* LEVANTO LA BANDERA Y ME VOY */
    }
}

/* ================= FUNCIONES PRIVADAS ================= */
/* ---------------------------------------------------------------------------
 * sensor_take_change()
 * QUE HACE : Antirrebote comun para los dos sensores.
 * COMO     : Si hay bandera y ya pasaron 200 ms desde el ultimo flanco, la baja y
 *            devuelve true. Si siguen llegando flancos, la hora se mueve y hay que
 *            esperar otra vez.
 * LA LLAMA : sensors_take_flame_change() y sensors_take_rain_change().
 * --------------------------------------------------------------------------- */
static bool sensor_take_change(volatile bool *flag, volatile uint32_t *edge_ms) /* ANTIRREBOTE */
{
    if (!(*flag)) {                                          /* NO HA HABIDO CAMBIOS? */
        return false;                                        /* NO HAY EVENTO */
    }
    if ((HAL_GetTick() - *edge_ms) < SENSOR_STABLE_MS) {     /* TODAVIA NO PASAN 200 ms DESDE EL ULTIMO FLANCO? */
        return false;                                        /* ESPERO (PUEDE ESTAR REBOTANDO) */
    }
    *flag = false;                                           /* BAJO LA BANDERA: ESTE CAMBIO YA SE ATENDIO */
    return true;                                             /* SI HAY EVENTO */
}
