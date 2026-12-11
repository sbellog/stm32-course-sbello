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

   LUCES BLANCAS (PB6): son varios LEDs (sala y habitaciones) y juntos piden
   mas corriente de la que un pin puede dar con seguridad, asi que el pin solo
   mueve la base de un transistor 2N2222 que hace de interruptor, igual que
   con el buzzer:
       +5 V --[150]--|>|--+
       +5 V --[150]--|>|--+--- colector          PB6 --[1 k]--- base
       +5 V --[150]--|>|--+                      emisor ------- GND
   Cada LED blanco lleva su propia resistencia de 150 ohm (prende con unos
   3 V: (5 - 3) / 150 = 13 mA cada uno). PB6 en 1 = transistor conduce =
   luces prendidas; PB6 en 0 = apagadas.

 PERIFERICOS Y REGISTROS
   RCC_AHB1ENR : GPIOCEN y GPIOBEN.
   GPIOC_MODER (PC6, PC7, PC8, PC10, PC11 = 01 salida) y GPIOB_MODER (PB6 = 01),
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
#define WHITE_PORT      GPIOB                                /* LAS LUCES BLANCAS ESTAN EN EL PUERTO B */
#define WHITE_PIN       GPIO_PIN_6                           /* PB6 (D10, CN10 PIN 17): BASE DEL 2N2222 CON 1 kOHM */

/* ================= CONFIGURACION ================= */
/* ---------------------------------------------------------------------------
 * leds_init()
 * QUE HACE : Deja los 6 pines de LEDs como salidas, todo apagado.
 * COMO     : Prende los relojes de GPIOC y GPIOB, pone los pines en 0 y luego
 *            como salidas push-pull.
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

    __HAL_RCC_GPIOB_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOBEN = 1: PUERTO B (LUCES BLANCAS) */
    HAL_GPIO_WritePin(WHITE_PORT, WHITE_PIN, GPIO_PIN_RESET); /* GPIOB_BSRR: PB6 EN 0 = LUCES APAGADAS */
    gpio.Pin   = WHITE_PIN;                                  /* PB6 CON LA MISMA CONFIGURACION (SALIDA PUSH-PULL, VELOCIDAD BAJA) */
    HAL_GPIO_Init(WHITE_PORT, &gpio);                        /* LA HAL ESCRIBE LOS REGISTROS DEL PUERTO B */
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
 * leds_white_set()
 * QUE HACE : Prende o apaga las luces blancas de la sala y las habitaciones.
 * COMO     : Escribe PB6 (GPIOB_BSRR); el 2N2222 conduce cuando PB6 = 1.
 * LA LLAMA : app.c (por la LDR, el menu de luces o el horario).
 * --------------------------------------------------------------------------- */
void leds_white_set(bool on)                                /* LUCES DE ADENTRO */
{
    HAL_GPIO_WritePin(WHITE_PORT, WHITE_PIN, on ? GPIO_PIN_SET : GPIO_PIN_RESET);  /* PB6 = 1 PRENDIDAS, 0 APAGADAS */
}
