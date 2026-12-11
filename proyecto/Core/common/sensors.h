/*
 ==============================================================================
 sensors.h - SENSORES DIGITALES DE LA CASA (SALIDA DO DE UN COMPARADOR LM393)
 ==============================================================================
   Sensor de llama  : PB5 (EXTI9_5). DO = 0 cuando ve fuego.
   Sensor de lluvia : PD2 (EXTI2).   DO = 0 cuando la placa esta mojada.
   Fotoresistencia  : PB10 (EXTI15_10). DO = 1 cuando esta oscuro.
   Cada EXTI avisa en los dos flancos (cuando empieza y cuando se acaba) y el
   cambio solo se acepta si el pin se queda igual 200 ms.

 LO INCLUYEN: app.c

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef SENSORS_H                       /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define SENSORS_H                       /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t... */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void sensors_init(void);                /* CONFIGURA PB5 (LLAMA), PD2 (LLUVIA) Y PB10 (LDR) COMO EXTI EN LOS DOS FLANCOS */
bool sensors_take_flame_change(void);   /* true SI EL SENSOR DE LLAMA CAMBIO Y YA LLEVA 200 ms QUIETO (Y BAJA LA BANDERA) */
bool sensors_flame_detected(void);      /* true SI EN ESTE MOMENTO EL SENSOR VE FUEGO (PB5 = 0) */
bool sensors_take_rain_change(void);    /* true SI EL SENSOR DE LLUVIA CAMBIO Y YA LLEVA 200 ms QUIETO (Y BAJA LA BANDERA) */
bool sensors_rain_detected(void);       /* true SI EN ESTE MOMENTO ESTA LLOVIENDO (PD2 = 0) */
bool sensors_take_light_change(void);   /* true SI LA LDR CAMBIO Y YA LLEVA 1 s QUIETA (Y BAJA LA BANDERA) */
bool sensors_is_dark(void);             /* true SI EN ESTE MOMENTO ESTA OSCURO AFUERA (PB10 = 1) */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
