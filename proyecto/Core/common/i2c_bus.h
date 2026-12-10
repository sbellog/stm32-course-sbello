/*
 ==============================================================================
 i2c_bus.h - BUS I2C1 COMPARTIDO (LCD + RTC)
 ==============================================================================
   PB8 = SCL (D15), PB9 = SDA (D14), AF4, drenador abierto, 100 kHz (el DS1307 no va mas rapido).
   Las direcciones se pasan en 7 bits (0x24 la LCD, 0x68 el RTC); el modulo las corre un bit
   a la izquierda para la HAL (el bit 0 es lectura/escritura).

 LO INCLUYEN: lcd.c y rtc.c

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef I2C_BUS_H                       /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define I2C_BUS_H                       /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t, int32_t... */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void i2c_bus_init(void);                                                        /* CONFIGURA EL I2C1 (SE PUEDE LLAMAR VARIAS VECES) */
bool i2c_bus_is_ready(uint8_t addr);                                            /* true SI ALGUIEN CONTESTA EN ESA DIRECCION */
bool i2c_bus_write(uint8_t addr, const uint8_t *data, uint16_t len);           /* ENVIA BYTES SEGUIDOS */
bool i2c_bus_read_reg(uint8_t addr, uint8_t reg, uint8_t *data, uint16_t len);  /* LEE REGISTROS DESDE reg */
bool i2c_bus_write_reg(uint8_t addr, uint8_t reg, const uint8_t *data, uint16_t len);  /* ESCRIBE REGISTROS DESDE reg */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
