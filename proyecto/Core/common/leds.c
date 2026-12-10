/*
 ==============================================================================
 leds.c - LEDS INDICADORES: INCENDIO, LLUVIA Y RGB DE LA CLAVE
 ==============================================================================
 COMO SE CONECTAN
   Cada LED va del pin a GND con una resistencia de 220 ohm en serie:
       PIN --[220]--|>|-- GND        corriente = (3.3 - 2.0) V / 220 = 6 mA
   Pin en 1 = prendido, pin en 0 = apagado.

   El RGB es de catodo comun: son tres LEDs (rojo, verde, azul) en una sola
   capsula, con la pata negativa (la mas larga) compartida y conectada a GND.
   Cada color tiene su pata y su resistencia. Prendiendo dos colores a la vez
   el ojo ve la mezcla:
       rojo + verde = amarillo        rojo + azul = magenta

 PERIFERICOS Y REGISTROS
   RCC_AHB1ENR : GPIOCEN.
   GPIOC_MODER (PC6, PC7, PC8, PC10, PC11 = 01 salida), GPIOC_OTYPER (0 =
   push-pull), GPIOC_BSRR (prender y apagar sin tocar los demas pines).
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "leds.h"              /* MIS FUNCIONES PUBLICAS DE LOS LEDS */

#define LEDS_PORT       GPIOC                                /* TODOS LOS LEDS ESTAN EN EL PUERTO C */
#define LED_RGB_R       GPIO_PIN_6                           /* PC6: ROJO DEL RGB */
#define LED_RGB_G       GPIO_PIN_7                           /* PC7: VERDE DEL RGB */
#define LED_RGB_B       GPIO_PIN_8                           /* PC8: AZUL DEL RGB */
#define LED_FIRE        GPIO_PIN_10                          /* PC10: LED ROJO DE INCENDIO */
#define LED_RAIN        GPIO_PIN_11                          /* PC11: LED AZUL DE LLUVIA */

/* ================= CONFIGURACION ================= */
/* ---------------------------------------------------------------------------
 * leds_init()
 * QUE HACE : Deja los 5 LEDs como salidas, todos apagados.
 * COMO     : Prende el reloj de GPIOC, pone los pines en 0 y luego como salidas
 *            push-pull.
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
        HAL_GPIO_WritePin(LEDS_PORT, LED_RGB_G, GPIO_PIN_SET);              /* SOLO PC7 */
        break;
    case RGB_YELLOW:                                         /* AMARILLO = ROJO + VERDE */
        HAL_GPIO_WritePin(LEDS_PORT, LED_RGB_R | LED_RGB_G, GPIO_PIN_SET);  /* PC6 Y PC7 */
        break;
    case RGB_MAGENTA:                                        /* MAGENTA = ROJO + AZUL */
        HAL_GPIO_WritePin(LEDS_PORT, LED_RGB_R | LED_RGB_B, GPIO_PIN_SET);  /* PC6 Y PC8 */
        break;
    case RGB_OFF:                                            /* APAGADO */
    default:                                                 /* CUALQUIER VALOR RARO: APAGADO */
        break;                                               /* YA QUEDARON LOS TRES EN 0 */
    }
}
