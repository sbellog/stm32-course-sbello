/*
 ==============================================================================
 lcd.h - PANTALLA LCD 20x4 (HD44780) CON MODULO I2C PCF8574
 ==============================================================================
   Conexion: GND, VCC -> 5V, SDA -> PB9 (D14), SCL -> PB8 (D15).
   Direccion I2C 0x24 (0100 A2 A1 A0 con los puentes A0 y A1 soldados).
   Trabaja en modo de 4 bits: cada letra son 4 bytes por I2C.

 LO INCLUYEN: app.c (todo lo que se muestra en la pantalla)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef LCD_H                           /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define LCD_H                           /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t, int32_t... */

#define LCD_COLS    20U     /* COLUMNAS */
#define LCD_ROWS    4U      /* FILAS */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
bool    lcd_init(void);                                 /* ARRANCA LA LCD. false SI NO CONTESTA */
bool    lcd_is_present(void);                           /* true SI lcd_init() LA ENCONTRO */
uint8_t lcd_get_address(void);                          /* DIRECCION EN LA QUE RESPONDIO (0 SI NO HAY) */
void    lcd_clear(void);                                /* BORRA TODA LA PANTALLA */
void    lcd_set_cursor(uint8_t row, uint8_t col);       /* MUEVE EL CURSOR A FILA, COLUMNA (DESDE 0) */
void    lcd_write_char(char c);                         /* ESCRIBE UNA LETRA DONDE ESTE EL CURSOR */
void    lcd_write_line(uint8_t row, const char *text);  /* ESCRIBE UNA FILA COMPLETA Y RELLENA CON ESPACIOS */
void    lcd_show_cursor(bool on);                       /* MUESTRA U OCULTA EL CURSOR SUBRAYADO */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
