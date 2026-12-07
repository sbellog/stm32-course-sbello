/*
 ==============================================================================
 joystick.h - JOYSTICK: ADC1 + DMA2 + TIM2 Y BOTONES SW / B1
 ==============================================================================
   VRX -> PA0 (A0, ADC1 canal 0), VRY -> PA1 (A1, canal 1), SW -> PA4 (A2, EXTI4), B1 -> PC13 (EXTI13).
   !!! EL JOYSTICK SE ALIMENTA A 3V3, NO A 5V: LOS PINES DEL ADC NO AGUANTAN 5 V !!!
   El ADC1 convierte los dos canales cada vez que el TIM2 da un pulso TRGO (EXTEN y EXTSEL
   de ADC_CR2); el DMA2 Stream0 guarda los resultados sin usar la CPU. Una captura guarda
   512 muestras de cada canal en su propio arreglo. El SW y B1 generan un evento por EXTI
   con antirrebote del TIM9 (30 ms).

 LO INCLUYEN: app.c, commands.c y main.c (joystick_debounce_elapsed)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef JOYSTICK_H                      /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define JOYSTICK_H                      /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t, int32_t... */

#define JOY_ADC_MAX         4095U       /* RESOLUCION DE 12 BITS */
#define JOY_VREF_MV         3300U       /* REFERENCIA DEL ADC EN mV */
#define JOY_CAPTURE_SIZE    512U        /* MUESTRAS POR CANAL EN UNA CAPTURA */
#define JOY_RATE_MIN_HZ     100U        /* FRECUENCIA DE MUESTREO MINIMA */
#define JOY_RATE_MAX_HZ     100000U     /* FRECUENCIA DE MUESTREO MAXIMA */
#define JOY_RATE_DEFAULT_HZ 20000U      /* 20 kHz: ~7 MUESTRAS POR PERIODO DE UNA SENAL DE 3 kHz */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void     joystick_init(void);               /* ADC + DMA + TIM2 + PIN DEL SW */
uint16_t joystick_get_x(void);              /* ULTIMA LECTURA DE VRX (0..4095) */
uint16_t joystick_get_y(void);              /* ULTIMA LECTURA DE VRY (0..4095) */
int8_t   joystick_get_dir_x(void);          /* -1 IZQUIERDA, 0 CENTRO, +1 DERECHA */
int8_t   joystick_get_dir_y(void);          /* -1 ABAJO, 0 CENTRO, +1 ARRIBA */
bool     joystick_sw_is_pressed(void);      /* true MIENTRAS EL SW ESTE OPRIMIDO */
bool     joystick_take_button_event(void);  /* true UNA VEZ POR CADA PULSACION (SW O B1) */
uint32_t joystick_to_mv(uint16_t counts);   /* PASA CUENTAS DEL ADC A mV */
void     joystick_debounce_elapsed(void);   /* LA LLAMA EL CALLBACK DEL TIM9 A LOS 30 ms */

/* ===== MUESTREO Y CAPTURA (EXAMEN, PUNTO 5) ===== */
bool            joystick_set_rate(uint32_t hz);     /* CAMBIA LA FRECUENCIA DEL TIM2. false SI ESTA FUERA DE RANGO */
uint32_t        joystick_get_rate(void);            /* FRECUENCIA DE MUESTREO ACTUAL EN Hz */
void            joystick_capture_start(void);       /* PIDE UNA CAPTURA NUEVA DE 512 MUESTRAS POR CANAL */
bool            joystick_capture_ready(void);       /* true CUANDO LA CAPTURA YA ESTA COMPLETA */
const uint16_t *joystick_capture_x(void);           /* ARREGLO DE 512 MUESTRAS DE VRX */
const uint16_t *joystick_capture_y(void);           /* ARREGLO DE 512 MUESTRAS DE VRY */
void            joystick_get_debug(uint32_t *blocks, uint32_t *errors);   /* CONTADORES PARA REVISAR QUE EL ADC ESTE VIVO */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
