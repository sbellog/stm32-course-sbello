/*
 ==============================================================================
 leds.h - LEDS INDICADORES DE LA CASA
 ==============================================================================
   Afuera   : LED rojo de incendio (PC10) y LED azul de lluvia (PC11).
   Entrada  : LED RGB de catodo comun para la clave: rojo PC7, verde PC8,
              azul PC6. Mezclando salen amarillo (R + G) y magenta (R + B).
   Adentro  : luces blancas de la sala y las habitaciones (PB6). Como son
              varios LEDs, el pin no los prende directo: mueve un 2N2222.
   Los demas van directo al pin con su resistencia (ver leds.c).

 LO INCLUYEN: app.c

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef LEDS_H                          /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define LEDS_H                          /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */

/* COLORES DEL LED RGB DE LA CLAVE */
typedef enum {                          /* LISTA DE COLORES */
    RGB_OFF = 0,                        /* APAGADO: ESPERANDO LA CLAVE */
    RGB_GREEN,                          /* VERDE: CLAVE CORRECTA */
    RGB_YELLOW,                         /* AMARILLO (ROJO + VERDE): CLAVE INCORRECTA */
    RGB_MAGENTA                         /* MAGENTA (ROJO + AZUL): ALARMA DE 3 INTENTOS */
} rgb_color_t;                          /* NOMBRE DEL TIPO */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void leds_init(void);                   /* CONFIGURA LOS 6 PINES COMO SALIDA, TODO APAGADO */
void leds_fire_set(bool on);            /* LED ROJO DE INCENDIO */
void leds_rain_set(bool on);            /* LED AZUL DE LLUVIA */
void leds_rgb_set(rgb_color_t color);   /* COLOR DEL LED RGB DE LA CLAVE */
void leds_white_set(bool on);           /* LUCES BLANCAS DE ADENTRO (PB6 -> 2N2222) */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
