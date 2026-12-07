/*
 ==============================================================================
 serial.h - TERMINAL SERIAL POR LA USART2 (115200 8N1)
 ==============================================================================
   PA2 = TX, PA3 = RX (AF7). Va por el mismo cable USB del ST-LINK (/dev/ttyACM0).
   La recepcion usa DMA1 Stream5 + interrupcion IDLE y arma lineas hasta el Enter.
   El envio es bloqueante (espera a que salga el ultimo byte).

 LO INCLUYEN: app.c (mensajes y get_next_event) y commands.c (respuestas)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef SERIAL_H                        /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define SERIAL_H                        /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stddef.h>                     /* TIPO size_t */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t, int32_t... */

#define SERIAL_LINE_SIZE    64U     /* LARGO MAXIMO DE UN COMANDO (CON EL FIN DE TEXTO) */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void serial_init(void);                             /* CONFIGURA LA UART Y ARRANCA LA RECEPCION */
void serial_send(const char *text);                 /* ENVIA UN TEXTO Y ESPERA A QUE SALGA */
bool serial_get_line(char *line, size_t size);      /* DEVUELVE true SI LLEGO UNA LINEA COMPLETA Y LA COPIA EN line */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
