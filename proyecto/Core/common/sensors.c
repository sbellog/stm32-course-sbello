/*
 ==============================================================================
 sensors.c - SENSOR DE LLAMA CON INTERRUPCION EXTERNA (EXTI)
 ==============================================================================
 COMO FUNCIONA EL MODULO DEL SENSOR DE LLAMA
   Tiene un fototransistor que ve la luz infrarroja de una llama y un
   comparador LM393 que compara esa senal con el voltaje del potenciometro
   azul. La salida DO es digital:
       DO = 1 (3.3 V) -> no hay fuego
       DO = 0 (0 V)   -> hay fuego (tambien se prende el LED del modulo)
   Con el potenciometro se ajusta que tan cerca tiene que estar la llama.

 POR QUE EXTI Y NO PREGUNTAR TODO EL TIEMPO
   El fuego puede aparecer en cualquier momento. En vez de leer el pin en
   cada vuelta del while(1), la EXTI avisa sola cuando el pin cambia. Se
   configura en LOS DOS FLANCOS: bajada (aparece el fuego) y subida (se apaga).

 ANTIRREBOTE CON TIEMPO
   Cuando la llama esta justo en el limite, el comparador puede cambiar varias
   veces seguidas. La interrupcion solo anota "hubo un cambio" y la hora
   (HAL_GetTick). La FSM acepta el cambio cuando ya pasaron 200 ms sin que
   llegue otro flanco, y entonces lee el pin para saber si hay o no fuego.

 PERIFERICOS Y REGISTROS
   RCC_AHB1ENR : GPIOBEN.   RCC_APB2ENR : SYSCFGEN (los EXTICR estan en SYSCFG).
   GPIOB_MODER (PB5 = 00 entrada), GPIOB_PUPDR (01 = pull-up), GPIOB_IDR.
   SYSCFG_EXTICR2 (EXTI5 = puerto B), EXTI_IMR (MR5 = 1), EXTI_RTSR (TR5 = 1),
   EXTI_FTSR (TR5 = 1), EXTI_PR (PR5: se limpia escribiendo 1).
   NVIC: EXTI9_5_IRQn (las lineas 5 a 9 comparten un solo vector).
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "sensors.h"           /* MIS FUNCIONES PUBLICAS DE LOS SENSORES */

#define FLAME_PORT          GPIOB                            /* EL SENSOR DE LLAMA ESTA EN EL PUERTO B */
#define FLAME_PIN           GPIO_PIN_5                       /* PB5 (D4, CN10 PIN 29): LINEA EXTI 5 */
#define SENSOR_STABLE_MS    200U                             /* TIEMPO SIN CAMBIOS PARA ACEPTAR UN CAMBIO */

static volatile bool flame_edge_flag = false;                /* LA LEVANTA LA EXTI CUANDO PB5 CAMBIA */
static volatile uint32_t flame_edge_ms = 0U;                 /* HORA DEL ULTIMO FLANCO (ms) */

/* ================= CONFIGURACION ================= */
/* ---------------------------------------------------------------------------
 * sensors_init()
 * QUE HACE : Deja el sensor de llama avisando por interrupcion.
 * COMO     : Prende los relojes de GPIOB y SYSCFG; PB5 entrada con pull-up y EXTI
 *            en los dos flancos; habilita EXTI9_5 en el NVIC. Levanta la bandera
 *            una vez para que la FSM lea como arranca el sensor.
 * LA LLAMA : app_init(), una sola vez.
 * --------------------------------------------------------------------------- */
void sensors_init(void)                                     /* CONFIGURA EL SENSOR DE LLAMA */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA CONFIGURAR PINES, TODO EN CERO */

    /* 1. RELOJES */
    __HAL_RCC_GPIOB_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOBEN = 1: PUERTO B */
    __HAL_RCC_SYSCFG_CLK_ENABLE();                           /* RCC_APB2ENR, BIT SYSCFGEN = 1: LOS REGISTROS EXTICR ESTAN EN EL SYSCFG */

    /* 2. PB5 COMO ENTRADA CON INTERRUPCION EN LOS DOS FLANCOS */
    gpio.Pin  = FLAME_PIN;                                   /* PB5 = DO DEL SENSOR DE LLAMA */
    gpio.Mode = GPIO_MODE_IT_RISING_FALLING;                 /* GPIOB_MODER = 00 (ENTRADA) + EXTI_RTSR Y EXTI_FTSR, BIT 5 = 1 + EXTI_IMR, BIT 5 = 1 */
    gpio.Pull = GPIO_PULLUP;                                 /* GPIOB_PUPDR = 01: PULL-UP (EL MODULO YA TRAE UNO, ESTE AYUDA SI SE SUELTA EL CABLE) */
    HAL_GPIO_Init(FLAME_PORT, &gpio);                        /* LA HAL ESCRIBE MODER, PUPDR, SYSCFG_EXTICR2 (EXTI5 = PUERTO B) Y LOS REGISTROS DE LA EXTI */

    /* 3. NVIC */
    HAL_NVIC_SetPriority(EXTI9_5_IRQn, 1, 0);                  /* NVIC: PRIORIDAD 1, LA MAS ALTA QUE USO: EL FUEGO ES LO MAS IMPORTANTE */
    HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);                        /* NVIC_ISER: HABILITO LA LINEA EXTI9_5 (LINEAS 5 A 9) */

    /* 4. SI AL PRENDER YA HAY FUEGO NO HABRA FLANCO: PIDO UNA PRIMERA LECTURA */
    flame_edge_ms = HAL_GetTick();                           /* COMO SI HUBIERA HABIDO UN CAMBIO AHORA */
    flame_edge_flag = true;                                  /* EN 200 ms LA FSM LEE EL PIN */
}

/* ================= LECTURAS ================= */
/* ---------------------------------------------------------------------------
 * sensors_take_flame_change()
 * QUE HACE : Dice si el sensor de llama cambio y ya esta quieto.
 * COMO     : Si hay bandera y ya pasaron 200 ms desde el ultimo flanco, la baja y
 *            devuelve true. Si siguen llegando flancos, flame_edge_ms se mueve y
 *            hay que esperar otra vez.
 * LA LLAMA : get_next_event() (app.c): si devuelve true es el evento
 *            EV_FLAME_CHANGE.
 * --------------------------------------------------------------------------- */
bool sensors_take_flame_change(void)                        /* LEE Y BAJA LA BANDERA (CON ANTIRREBOTE) */
{
    if (!flame_edge_flag) {                                  /* NO HA HABIDO CAMBIOS? */
        return false;                                        /* NO HAY EVENTO */
    }
    if ((HAL_GetTick() - flame_edge_ms) < SENSOR_STABLE_MS) {  /* TODAVIA NO PASAN 200 ms DESDE EL ULTIMO FLANCO? */
        return false;                                        /* ESPERO (PUEDE ESTAR REBOTANDO) */
    }
    flame_edge_flag = false;                                 /* BAJO LA BANDERA: ESTE CAMBIO YA SE ATENDIO */
    return true;                                             /* SI HAY EVENTO */
}

/* ---------------------------------------------------------------------------
 * sensors_flame_detected()
 * QUE HACE : Dice si el sensor ve fuego en este momento.
 * COMO     : Lee PB5 (GPIOB_IDR): 0 = fuego, 1 = no hay fuego.
 * LA LLAMA : STATE_FLAME_CHECK (app.c).
 * --------------------------------------------------------------------------- */
bool sensors_flame_detected(void)                           /* HAY FUEGO? */
{
    return (HAL_GPIO_ReadPin(FLAME_PORT, FLAME_PIN) == GPIO_PIN_RESET);  /* GPIOB_IDR, BIT 5 = 0 -> HAY FUEGO */
}

/* ================= CALLBACK DE LA EXTI ================= */
/* ---------------------------------------------------------------------------
 * HAL_GPIO_EXTI_Callback()
 * QUE HACE : Anota que un sensor cambio y a que hora.
 * COMO     : Revisa que pin fue; si es PB5 guarda HAL_GetTick() y levanta la
 *            bandera. Nada mas: no lee el pin ni decide si hay fuego.
 * LA LLAMA : La HAL, desde HAL_GPIO_EXTI_IRQHandler (vector EXTI9_5_IRQHandler).
 * --------------------------------------------------------------------------- */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)              /* LA LLAMA LA HAL CON CADA FLANCO */
{
    if (GPIO_Pin == FLAME_PIN) {                             /* FUE EL SENSOR DE LLAMA (LINEA 5)? */
        flame_edge_ms = HAL_GetTick();                       /* ANOTO LA HORA DEL FLANCO */
        flame_edge_flag = true;                              /* LEVANTO LA BANDERA Y ME VOY */
    }
}
