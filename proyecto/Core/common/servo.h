/*
 ==============================================================================
 servo.h - LOS 4 SERVOS DE LA CASA CON PWM DEL TIM3
 ==============================================================================
   Servo 1: puerta principal      PA6 (TIM3_CH1)
   Servo 2: puerta habitacion 1   PA7 (TIM3_CH2)
   Servo 3: puerta habitacion 2   PB0 (TIM3_CH3)
   Servo 4: ventana de la sala    PC9 (TIM3_CH4)
   PWM de 50 Hz (periodo de 20 ms). El ancho del pulso (en microsegundos)
   decide el angulo: ~1000 us en un extremo, ~2000 us en el otro.

 LO INCLUYEN: app.c

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef SERVO_H                         /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define SERVO_H                         /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t... */

#define SERVO_MIN_US    500U            /* PULSO MAS CORTO PERMITIDO (us): NO LO FUERZO MAS ALLA */
#define SERVO_MAX_US    2500U           /* PULSO MAS LARGO PERMITIDO (us) */

/* LOS 4 SERVOS */
typedef enum {                          /* LISTA DE SERVOS */
    SERVO_DOOR_MAIN = 0,                /* 1: PUERTA PRINCIPAL (PA6) */
    SERVO_DOOR_ROOM1,                   /* 2: PUERTA HABITACION 1 (PA7) */
    SERVO_DOOR_ROOM2,                   /* 3: PUERTA HABITACION 2 (PB0) */
    SERVO_WINDOW,                       /* 4: VENTANA DE LA SALA (PC9) */
    NUM_SERVOS                          /* CANTIDAD DE SERVOS (4) */
} servo_t;                              /* NOMBRE DEL TIPO */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void     servo_init(void);                          /* TIM3 A 50 Hz EN LOS 4 CANALES, TODOS EN "CERRADO" */
void     servo_set_us(servo_t servo, uint16_t us);  /* PONE EL PULSO DE UN SERVO (500 A 2500 us) */
uint16_t servo_get_us(servo_t servo);               /* PULSO ACTUAL DE UN SERVO (us) */
void     servo_open(servo_t servo);                 /* LLEVA EL SERVO A SU POSICION "ABIERTO" */
void     servo_close(servo_t servo);                /* LLEVA EL SERVO A SU POSICION "CERRADO" */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
