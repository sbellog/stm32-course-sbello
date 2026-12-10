/*
 ==============================================================================
 alarm.h - BUZZER ACTIVO (PA8, CON 2N2222) Y RITMO DE PARPADEO (TIM11)
 ==============================================================================
   El buzzer activo suena solo con prenderlo (trae su propio oscilador).
   El TIM11 avisa cada 250 ms; con ese ritmo la FSM prende y apaga el buzzer
   y los LEDs de alarma para que suenen y parpadeen a la vez.

 LO INCLUYEN: main.c (alarm_tick_elapsed) y app.c (todo lo demas)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef ALARM_H                         /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define ALARM_H                         /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void alarm_init(void);                  /* PA8 SALIDA (BUZZER APAGADO) Y TIM11 CADA 250 ms */
void alarm_tick_elapsed(void);          /* LA LLAMA EL CALLBACK DEL TIM11: SOLO LEVANTA LA BANDERA */
bool alarm_take_tick(void);             /* true SI EL TIM11 AVISO (Y BAJA LA BANDERA). LA USA get_next_event() */
void alarm_buzzer_set(bool on);         /* PRENDE (true) O APAGA (false) EL BUZZER */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
