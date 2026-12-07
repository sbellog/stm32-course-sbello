/*
 ==============================================================================
 motor.h - MOTOR DC CON EL PUENTE H DRV8833 (PWM DEL TIM1)
 ==============================================================================
   IN1 -> PA10 (D2) = TIM1_CH3, IN2 -> PA9 (D8) = TIM1_CH2, PWM de 20 kHz (ARR = 4999).
   El valor de la velocidad es el ciclo util y el signo es el sentido de giro.
   !!! EL DRV8833 AGUANTA MAXIMO 10.8 V EN VM: NO CONECTARLE 12 V !!! EEP A 3.3 V, TIERRAS UNIDAS.

 LO INCLUYEN: app.c (campo MOT y pantalla) y commands.c (comandos motor)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef MOTOR_H                         /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define MOTOR_H                         /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t, int32_t... */

#define MOTOR_MAX_SPEED     100     /* PORCENTAJE MAXIMO */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void    motor_init(void);                   /* ARRANCA EL PWM CON EL MOTOR QUIETO */
bool    motor_set_speed(int32_t percent);   /* -100..+100. EL SIGNO ES EL SENTIDO. false SI ESTA FUERA DE RANGO */
int32_t motor_get_speed(void);              /* ULTIMA VELOCIDAD PEDIDA */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
