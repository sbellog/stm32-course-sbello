/*
 ==============================================================================
 mco.h - SALIDA DE RELOJ MCO1 EN PA8 (D7)
 ==============================================================================
   Saca por PA8 una copia de un reloj interno para medirla con el osciloscopio.
   Fuente (bits MCO1 de RCC_CFGR): HSI 16 MHz, LSE 32.768 kHz o PLL 100 MHz.
   Divisor (bits MCO1PRE): 1 a 5. Arranca en PLL / 5 = 20 MHz.

 LO INCLUYEN: main.c (mco_init) y commands.c (comandos mco)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef MCO_H                           /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define MCO_H                           /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t, int32_t... */

typedef enum {                          /* DEFINO UN TIPO NUEVO */
    MCO_SRC_HSI = 0,    /* OSCILADOR INTERNO DE 16 MHz */
    MCO_SRC_LSE,        /* CRISTAL DE 32.768 kHz DE LA NUCLEO */
    MCO_SRC_PLL         /* SALIDA DEL PLL: 100 MHz */
} mco_src_t;

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void        mco_init(void);                     /* PRENDE EL LSE Y DEJA EL MCO1 ACTIVO (PLL / 5) */
bool        mco_set_source(mco_src_t src);      /* CAMBIA LA SENAL. false SI ES LSE Y NO ARRANCO */
bool        mco_set_prescaler(uint32_t div);    /* CAMBIA EL PRESCALER (1..5). false SI ESTA FUERA DE RANGO */
mco_src_t   mco_get_source(void);               /* FUENTE ACTUAL DEL MCO1 */
uint32_t    mco_get_prescaler(void);            /* DIVISOR ACTUAL DEL MCO1 */
const char *mco_source_name(mco_src_t src);     /* "HSI", "LSE" O "PLL" */
uint32_t    mco_get_output_hz(void);            /* FRECUENCIA QUE DEBERIA VERSE EN PA8 */
bool        mco_lse_ready(void);                /* true SI EL CRISTAL LSE ESTA FUNCIONANDO */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
