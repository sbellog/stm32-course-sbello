/*
 ==============================================================================
 system.h - RELOJ DEL MICRO Y MANEJO DE ERRORES
 ==============================================================================
   SystemClock_Config(): HSI 16 MHz -> PLL -> 100 MHz (AHB 100, APB1 50, APB2 100 MHz).
   Error_Handler(): detiene el programa si una funcion de la HAL falla.

 LO INCLUYEN: main.c y todos los modulos de common/ (Error_Handler)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef SYSTEM_H                        /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define SYSTEM_H                        /* ...LO MARCO COMO INCLUIDO Y SIGO */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void SystemClock_Config(void);  /* CONFIGURA EL RELOJ DEL MICRO */
void Error_Handler(void);       /* SE LLAMA SI ALGO FALLA: APAGA LAS INTERRUPCIONES Y SE QUEDA QUIETO */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
