/*
 ==============================================================================
 lm35.h - SENSOR DE TEMPERATURA LM35 POR EL ADC1 (PA0) CON DMA Y TIM2
 ==============================================================================
   El LM35 entrega 10 mV por cada grado Celsius (25 C -> 0.25 V).
   El TIM2 dispara el ADC 100 veces por segundo y el DMA2 guarda las muestras
   en un arreglo de 50. Cada vez que el arreglo se llena (cada 0.5 s) se
   levanta una bandera para que la FSM calcule el promedio.

 LO INCLUYEN: app.c (leer la temperatura)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef LM35_H                          /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define LM35_H                          /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t, int32_t... */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void     lm35_init(void);               /* CONFIGURA ADC1 + DMA2 + TIM2 Y ARRANCA A MEDIR */
bool     lm35_take_ready(void);         /* true SI YA HAY 50 MUESTRAS NUEVAS (Y BAJA LA BANDERA). LA USA get_next_event() */
uint16_t lm35_get_raw(void);            /* PROMEDIO DE LAS 50 MUESTRAS EN CUENTAS DEL ADC (0..4095) */
int32_t  lm35_get_mv(void);             /* ESE PROMEDIO EN MILIVOLTIOS */
int32_t  lm35_get_celsius_x10(void);    /* TEMPERATURA EN DECIMAS DE GRADO (253 = 25.3 C) */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
