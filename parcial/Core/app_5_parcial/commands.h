/*
 ==============================================================================
 commands.h - COMANDOS DE LA TERMINAL DEL PARCIAL
 ==============================================================================
   commands_run() ejecuta una linea que llego por la USART2 (help, mco, rtc, hora, fecha,
   adc, stream, motor). Las otras tres funciones le dan a la FSM la informacion que
   necesita para generar los eventos EV_CAPTURE_DONE y EV_STREAM_TICK.

 LO INCLUYEN: app.c (STATE_COMMAND, STATE_CAPTURE_DONE y get_next_event)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef COMMANDS_H                      /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define COMMANDS_H                      /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void commands_run(char *cmd);       /* EJECUTA UNA LINEA RECIBIDA POR LA UART */
bool commands_capture_finished(void); /* true UNA VEZ CUANDO TERMINA UNA CAPTURA PEDIDA */
void commands_report_capture(void);   /* ENVIA EL AVISO DE CAPTURA LISTA */
bool commands_stream_on(void);      /* true SI EL USUARIO ACTIVO "stream on" */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
