/*
 ==============================================================================
 rtc.h - RELOJ DE TIEMPO REAL DS1307 (MODULO TINY RTC, I2C 0x68)
 ==============================================================================
   Guarda fecha y hora en 7 registros BCD (0x00 a 0x06) y sigue contando con su pila CR2032.
   rtc_time_t guarda los valores ya convertidos a decimal.
   rtc_is_present() dice si el DS1307 contesto al arrancar.

 LO INCLUYEN: app.c (LCD y joystick) y commands.c (rtc, hora, fecha)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef RTC_H                           /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define RTC_H                           /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t, int32_t... */

typedef struct {                        /* DEFINO UN TIPO NUEVO */
    uint8_t sec;        /* 0..59 */
    uint8_t min;        /* 0..59 */
    uint8_t hour;       /* 0..23 (FORMATO 24 HORAS) */
    uint8_t day;        /* 1..31 */
    uint8_t month;      /* 1..12 */
    uint8_t year;       /* 0..99 (2000..2099) */
} rtc_time_t;

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
bool    rtc_init(void);                                 /* BUSCA EL DS1307. false SI NO CONTESTA */
bool    rtc_is_present(void);                           /* true SI EL DS1307 RESPONDE */
bool    rtc_is_running(void);                           /* true SI EL OSCILADOR DEL DS1307 CORRE (BIT CH = 0) */
bool    rtc_read(rtc_time_t *t);                        /* LEE LA FECHA Y HORA ACTUAL */
bool    rtc_write(const rtc_time_t *t);                 /* PONE LA FECHA Y HORA */
uint8_t rtc_days_in_month(uint8_t month, uint8_t year); /* DIAS QUE TIENE ESE MES */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
