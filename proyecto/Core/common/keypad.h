/*
 ==============================================================================
 keypad.h - TECLADO MATRICIAL 4x4 DE MEMBRANA (BARRIDO CON EL TIM9)
 ==============================================================================
   Filas    (salidas drenador abierto): PC0, PC1, PC2, PC3.
   Columnas (entradas con pull-up)    : PB13, PB14, PB15, PB1.
   El TIM9 avisa cada 2 ms; en cada aviso se lee UNA fila y se pasa a la
   siguiente, asi que el teclado completo se revisa cada 8 ms.
   Una tecla se acepta cuando sale igual en 3 barridos seguidos (antirrebote).

 LO INCLUYEN: main.c (keypad_tick_elapsed) y app.c (todo lo demas)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef KEYPAD_H                        /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define KEYPAD_H                        /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t... */

#define KEYPAD_NO_KEY   '\0'            /* LO QUE DEVUELVE keypad_scan_step() SI NO HAY TECLA NUEVA */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void keypad_init(void);                 /* CONFIGURA LOS 8 PINES Y ARRANCA EL TIM9 CADA 2 ms */
void keypad_tick_elapsed(void);         /* LA LLAMA EL CALLBACK DEL TIM9: SOLO LEVANTA LA BANDERA */
bool keypad_take_tick(void);            /* true SI EL TIM9 AVISO (Y BAJA LA BANDERA). LA USA get_next_event() */
char keypad_scan_step(void);            /* LEE UNA FILA Y PASA A LA SIGUIENTE. DEVUELVE LA TECLA NUEVA O KEYPAD_NO_KEY */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
