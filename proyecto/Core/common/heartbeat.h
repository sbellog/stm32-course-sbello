/*
 ==============================================================================
 heartbeat.h - LED DE ESTADO LD2 (PA5) CON EL TIM10
 ==============================================================================
   El "latido" del sistema: el LED cambia cada 250 ms con la interrupcion del TIM10.
   Si el LED parpadea, el micro esta vivo; si se queda quieto, se bloqueo o llego a Error_Handler().

 LO INCLUYEN: main.c (heartbeat_init y heartbeat_toggle)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef HEARTBEAT_H                     /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define HEARTBEAT_H                     /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t, int32_t... */

#define HEARTBEAT_MIN_MS    50U     /* LO MAS RAPIDO QUE DEJO PARPADEAR EL LED */
#define HEARTBEAT_MAX_MS    5000U   /* LO MAS LENTO QUE DEJO PARPADEAR EL LED */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void     heartbeat_init(uint32_t toggle_ms);        /* ARRANCA EL PARPADEO CON EL TIEMPO QUE LE DOY */
bool     heartbeat_set_period(uint32_t toggle_ms);  /* CAMBIA LA VELOCIDAD (POR AHORA NINGUN COMANDO LA USA) */
uint32_t heartbeat_get_period(void);                /* DEVUELVE LA VELOCIDAD ACTUAL */
void     heartbeat_toggle(void);                    /* CAMBIA EL LED (LA LLAMA EL CALLBACK DEL TIM10) */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
