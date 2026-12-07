/*
 ==============================================================================
 encoder.h - ENCODER HALL DEL MOTOR (TIM3 EN MODO ENCODER)
 ==============================================================================
   Cables: AMARILLO = A -> PA6 (D12, TIM3_CH1), VERDE = B -> PA7 (D11, TIM3_CH2),
   AZUL -> 3V3, NEGRO -> GND. El TIM3 cuenta solo los flancos de A y B (x4) y sube o baja
   segun el sentido de giro. encoder_update() convierte las cuentas en RPM.

 LO INCLUYEN: app.c (STATE_ENCODER, LCD y stream) y commands.c (motor estado)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef ENCODER_H                       /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define ENCODER_H                       /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t, int32_t... */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void    encoder_init(void);                     /* TIM3 EN MODO ENCODER */
void    encoder_update(uint32_t elapsed_ms);    /* LLAMAR CADA CIERTO TIEMPO: CALCULA PULSOS Y RPM */
int32_t encoder_get_pulses(void);               /* PULSOS EN LA ULTIMA VENTANA (CON SIGNO) */
int32_t encoder_get_rpm(void);                  /* RPM DEL EJE DE SALIDA (CON SIGNO) */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
