/*
 ==============================================================================
 leds.c - LEDS: INCENDIO, LLUVIA, RGB DE LA CLAVE Y LUCES BLANCAS DE ADENTRO
 ==============================================================================
 COMO SE CONECTAN
   Cada LED va del pin a GND con una resistencia en serie:
       PIN --[R]--|>|-- GND          pin en 1 = prendido, pin en 0 = apagado.
   LEDs de afuera (rojo de incendio y azul de lluvia): 220 ohm.
   RGB: rojo 470 ohm, verde 1 kohm, azul 1 kohm. El rojo prende con unos 2 V
   y el verde y el azul con unos 3 V, y el ojo ve el verde mas brillante;
   con resistencias distintas los tres colores brillan parecido y las mezclas
   (amarillo y magenta) se ven bien.

   El RGB es de catodo comun: son tres LEDs (rojo, verde, azul) en una sola
   capsula, con la pata negativa (la mas larga) compartida y conectada a GND.
   Cada color tiene su pata y su resistencia. Prendiendo dos colores a la vez
   el ojo ve la mezcla:
       rojo + verde = amarillo        rojo + azul = magenta

   LUCES BLANCAS: una por espacio, y cada una con su propio transistor 2N2222
   que hace de interruptor (igual que con el buzzer), para poder prenderlas
   por separado:
       +5 V --[150]--|>|--- colector         PIN --[1 k]--- base
                                             emisor ------- GND
       sala = PB6, habitacion 1 = PA11, habitacion 2 = PA12.
   El LED blanco prende con unos 3 V, asi que se alimenta de 5 V (con 3,3 V
   alumbraria muy poco): (5 - 3) / 150 = 13 mA. El pin solo mueve la base;
   la corriente del LED sale del riel de 5 V. PIN en 1 = transistor conduce =
   luz prendida; PIN en 0 = apagada.

 PERIFERICOS Y REGISTROS
   RCC_AHB1ENR : GPIOCEN, GPIOBEN y GPIOAEN.
   GPIOC_MODER (PC6, PC7, PC8, PC10, PC11 = 01 salida), GPIOB_MODER (PB6 = 01)
   y GPIOA_MODER (PA11, PA12 = 01),
   OTYPER (0 = push-pull), BSRR (prender y apagar sin tocar los demas pines).
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "leds.h"              /* MIS FUNCIONES PUBLICAS DE LOS LEDS */

#define LEDS_PORT       GPIOC                                /* TODOS LOS LEDS ESTAN EN EL PUERTO C */
#define LED_RGB_R       GPIO_PIN_7                           /* PC7: ROJO DEL RGB (CON 470 OHM) */
#define LED_RGB_G       GPIO_PIN_8                           /* PC8: VERDE DEL RGB (CON 1 kOHM) */
#define LED_RGB_B       GPIO_PIN_6                           /* PC6: AZUL DEL RGB (CON 1 kOHM) */
#define LED_FIRE        GPIO_PIN_10                          /* PC10: LED ROJO DE INCENDIO */
#define LED_RAIN        GPIO_PIN_11                          /* PC11: LED AZUL DE LLUVIA */
/* LUCES BLANCAS: PUERTO Y PIN DE CADA UNA (EN EL ORDEN DE light_t) */
static GPIO_TypeDef * const light_port[NUM_LIGHTS] = {GPIOB, GPIOA, GPIOA};                       /* SALA, HAB 1, HAB 2 */
static const uint16_t light_pin[NUM_LIGHTS] = {GPIO_PIN_6, GPIO_PIN_11, GPIO_PIN_12};             /* PB6 (CN10 17), PA11 (CN10 14), PA12 (CN10 12) */

/* ================= CONFIGURACION ================= */
/* ---------------------------------------------------------------------------
 * leds_init()
 * QUE HACE : Deja los 8 pines de LEDs como salidas, todo apagado.
 * COMO     : Prende los relojes de GPIOC, GPIOB y GPIOA, pone los pines en 0 y
 *            luego como salidas push-pull.
 * LA LLAMA : app_init(), una sola vez.
 * --------------------------------------------------------------------------- */
void leds_init(void)                                        /* CONFIGURA LOS LEDS */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA CONFIGURAR PINES, TODO EN CERO */
    uint16_t all = LED_RGB_R | LED_RGB_G | LED_RGB_B | LED_FIRE | LED_RAIN;  /* LOS 5 PINES JUNTOS */

    __HAL_RCC_GPIOC_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOCEN = 1: PUERTO C */
    HAL_GPIO_WritePin(LEDS_PORT, all, GPIO_PIN_RESET);       /* GPIOC_BSRR: TODOS EN 0 ANTES DE VOLVERLOS SALIDA */
    gpio.Pin   = all;                                        /* PC6, PC7, PC8, PC10 Y PC11 */
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;                        /* GPIOC_MODER = 01 (SALIDA) Y OTYPER = 0 (PUSH-PULL) */
    gpio.Pull  = GPIO_NOPULL;                                /* GPIOC_PUPDR = 00 */
    gpio.Speed = GPIO_SPEED_FREQ_LOW;                        /* GPIOC_OSPEEDR = 00: VELOCIDAD BAJA, PARA UN LED SOBRA */
    HAL_GPIO_Init(LEDS_PORT, &gpio);                         /* LA HAL ESCRIBE LOS REGISTROS DEL PUERTO C */

    __HAL_RCC_GPIOB_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOBEN = 1: PUERTO B (LUZ DE LA SALA) */
    __HAL_RCC_GPIOA_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOAEN = 1: PUERTO A (LUCES DE LAS HABITACIONES) */
    for (uint8_t i = 0U; i < (uint8_t)NUM_LIGHTS; i++) {     /* LAS TRES LUCES, UNA POR UNA */
        HAL_GPIO_WritePin(light_port[i], light_pin[i], GPIO_PIN_RESET); /* BSRR: EN 0 = APAGADA */
        gpio.Pin = light_pin[i];                             /* MISMA CONFIGURACION (SALIDA PUSH-PULL, VELOCIDAD BAJA) */
        HAL_GPIO_Init(light_port[i], &gpio);                 /* LA HAL ESCRIBE LOS REGISTROS DE SU PUERTO */
    }
}

/* ================= LEDS DE AFUERA ================= */
/* ---------------------------------------------------------------------------
 * leds_fire_set()
 * QUE HACE : Prende o apaga el LED rojo de incendio.
 * COMO     : Escribe PC10 con HAL_GPIO_WritePin (GPIOC_BSRR).
 * LA LLAMA : app.c (parpadeo del incendio).
 * --------------------------------------------------------------------------- */
void leds_fire_set(bool on)                                 /* LED DE INCENDIO */
{
    HAL_GPIO_WritePin(LEDS_PORT, LED_FIRE, on ? GPIO_PIN_SET : GPIO_PIN_RESET);  /* PC10 = 1 PRENDIDO, 0 APAGADO */
}

/* ---------------------------------------------------------------------------
 * leds_rain_set()
 * QUE HACE : Prende o apaga el LED azul de lluvia.
 * COMO     : Escribe PC11 con HAL_GPIO_WritePin (GPIOC_BSRR).
 * LA LLAMA : app.c (cuando llueve).
 * --------------------------------------------------------------------------- */
void leds_rain_set(bool on)                                 /* LED DE LLUVIA */
{
    HAL_GPIO_WritePin(LEDS_PORT, LED_RAIN, on ? GPIO_PIN_SET : GPIO_PIN_RESET);  /* PC11 = 1 PRENDIDO, 0 APAGADO */
}

/* ================= RGB DE LA CLAVE ================= */
/* ---------------------------------------------------------------------------
 * leds_rgb_set()
 * QUE HACE : Pone el LED RGB en un color.
 * COMO     : Primero apaga los tres colores y despues prende los que forman el
 *            color pedido (amarillo = R + G, magenta = R + B).
 * LA LLAMA : app.c (resultado de la clave).
 * --------------------------------------------------------------------------- */
void leds_rgb_set(rgb_color_t color)                        /* COLOR DEL RGB */
{
    HAL_GPIO_WritePin(LEDS_PORT, LED_RGB_R | LED_RGB_G | LED_RGB_B, GPIO_PIN_RESET);  /* APAGO LOS TRES COLORES */

    switch (color) {                                         /* SEGUN EL COLOR PEDIDO... */
    case RGB_GREEN:                                          /* VERDE */
        HAL_GPIO_WritePin(LEDS_PORT, LED_RGB_G, GPIO_PIN_SET);              /* SOLO EL VERDE (PC8) */
        break;
    case RGB_YELLOW:                                         /* AMARILLO = ROJO + VERDE */
        HAL_GPIO_WritePin(LEDS_PORT, LED_RGB_R | LED_RGB_G, GPIO_PIN_SET);  /* ROJO (PC7) Y VERDE (PC8) */
        break;
    case RGB_MAGENTA:                                        /* MAGENTA = ROJO + AZUL */
        HAL_GPIO_WritePin(LEDS_PORT, LED_RGB_R | LED_RGB_B, GPIO_PIN_SET);  /* ROJO (PC7) Y AZUL (PC6) */
        break;
    case RGB_OFF:                                            /* APAGADO */
    default:                                                 /* CUALQUIER VALOR RARO: APAGADO */
        break;                                               /* YA QUEDARON LOS TRES EN 0 */
    }
}

/* ================= LUCES BLANCAS DE ADENTRO ================= */
/* ---------------------------------------------------------------------------
 * leds_light_set()
 * QUE HACE : Prende o apaga UNA luz blanca (sala, habitacion 1 o habitacion 2).
 * COMO     : Busca su puerto y su pin en las tablas y lo escribe (BSRR); su
 *            2N2222 conduce cuando el pin esta en 1.
 * LA LLAMA : app.c (menu de luces) y leds_white_set().
 * --------------------------------------------------------------------------- */
void leds_light_set(light_t light, bool on)                 /* UNA LUZ */
{
    if (light >= NUM_LIGHTS) {                               /* NUMERO DE LUZ INVALIDO? */
        return;                                              /* NO HAGO NADA */
    }
    HAL_GPIO_WritePin(light_port[light], light_pin[light], on ? GPIO_PIN_SET : GPIO_PIN_RESET); /* 1 = PRENDIDA, 0 = APAGADA */
}

/* ---------------------------------------------------------------------------
 * leds_white_set()
 * QUE HACE : Prende o apaga las tres luces blancas a la vez.
 * COMO     : Llama leds_light_set() con cada una.
 * LA LLAMA : app.c (por la LDR, el horario o "todas" en el menu de luces).
 * --------------------------------------------------------------------------- */
void leds_white_set(bool on)                                /* TODAS LAS LUCES */
{
    for (uint8_t i = 0U; i < (uint8_t)NUM_LIGHTS; i++) {     /* SALA, HABITACION 1, HABITACION 2 */
        leds_light_set((light_t)i, on);                      /* PRENDO O APAGO CADA UNA */
    }
}
