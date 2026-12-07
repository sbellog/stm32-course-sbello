/*
 ==============================================================================
 lcd.c - PANTALLA LCD 20x4 (HD44780) A TRAVES DEL EXPANSOR I2C PCF8574
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   Maneja la pantalla de 20 columnas x 4 filas. El micro no le habla directo
   al controlador HD44780 de la pantalla: le manda bytes por I2C al PCF8574,
   que es un expansor de 8 salidas soldado detras de la LCD. Cada bit del byte
   que recibe el PCF8574 aparece en uno de sus pines:

     SALIDA PCF8574:  P7  P6  P5  P4  P3   P2  P1  P0
     PIN DE LA LCD :  D7  D6  D5  D4  LUZ  EN  RW  RS

   RS = 0 -> el byte es un COMANDO (borrar, mover el cursor...).
   RS = 1 -> el byte es un DATO (una letra que se escribe en la pantalla).
   RW = 0 siempre (solo se escribe). LUZ = 1 deja prendida la luz de fondo.
   EN: la LCD lee D7..D4 en el flanco de bajada de EN (de 1 a 0).

 MODO DE 4 BITS
   Como solo quedan 4 lineas de datos (D7..D4), cada byte se manda en dos
   mitades: primero el nibble alto y luego el bajo. Cada mitad son 2 bytes
   por I2C (uno con EN = 1 y otro con EN = 0), asi que una letra = 4 bytes I2C.

 DIRECCION I2C
   El PCF8574 tiene la direccion 0 1 0 0 A2 A1 A0. Soldar un puente pone ese
   bit en 0. En este modulo A0 y A1 estan soldados y A2 no: 0100 100 = 0x24.

 MEMORIA DE LA PANTALLA (DDRAM)
   Las filas no son seguidas: fila 0 = 0x00, fila 1 = 0x40, fila 2 = 0x14,
   fila 3 = 0x54. Para mover el cursor se manda el comando 0x80 + direccion.

 COMANDOS DEL HD44780 QUE SE USAN
   0x01 borrar   0x06 modo de entrada   0x08 pantalla apagada   0x0C prendida
   0x0E prendida con cursor   0x28 bus de 4 bits, 2 lineas, letra 5x8
   0x80 | dir  posicionar el cursor
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES DE LA HAL (HAL_Delay) */
#include "lcd.h"               /* MIS FUNCIONES PUBLICAS DE LA LCD */
#include "i2c_bus.h"           /* EL BUS I2C QUE COMPARTO CON EL RTC */

#define LCD_ADDR            0x24U                            /* DIRECCION I2C DEL PCF8574 (0100 100), CONFIRMADA CON LA ETAPA scan */

#define LCD_RS              0x01U                            /* BIT P0 DEL PCF8574 -> PIN RS: 0 = COMANDO, 1 = DATO (LETRA) */
#define LCD_EN              0x04U                            /* BIT P2 -> PIN EN: LA LCD LEE LOS DATOS CUANDO EN BAJA DE 1 A 0 */
#define LCD_LIGHT           0x08U                            /* BIT P3 -> TRANSISTOR DE LA LUZ DE FONDO: 1 = PRENDIDA */

#define LCD_CMD_CLEAR       0x01U                            /* COMANDO 0000 0001: BORRA LA DDRAM Y LLEVA EL CURSOR A 0 (TARDA ~1.6 ms) */
#define LCD_CMD_ENTRY       0x06U                            /* COMANDO 0000 0110: ENTRY MODE, I/D = 1 (EL CURSOR AVANZA A LA DERECHA), S = 0 */
#define LCD_CMD_OFF         0x08U                            /* COMANDO 0000 1000: DISPLAY CONTROL, D = 0 (PANTALLA APAGADA) */
#define LCD_CMD_ON          0x0CU                            /* COMANDO 0000 1100: D = 1 (PANTALLA PRENDIDA), C = 0 (SIN CURSOR), B = 0 */
#define LCD_CMD_ON_CURSOR   0x0EU                            /* COMANDO 0000 1110: D = 1, C = 1 (CURSOR SUBRAYADO), B = 0 (SIN PARPADEO) */
#define LCD_CMD_4BITS       0x28U                            /* COMANDO 0010 1000: FUNCTION SET, DL = 0 (4 BITS), N = 1 (VARIAS LINEAS), F = 0 (5x8) */
#define LCD_CMD_DDRAM       0x80U                            /* COMANDO 1xxx xxxx: SET DDRAM ADDRESS (SE HACE OR CON LA DIRECCION) */

static uint8_t lcd_addr = 0U;                                /* DIRECCION EN USO; 0 = NO HAY LCD Y LAS FUNCIONES NO HACEN NADA */

static void lcd_send_nibble(uint8_t nibble);                 /* PRIVADA: MANDA MEDIO BYTE (SOLO EN EL ARRANQUE) */
static void lcd_send(uint8_t value, uint8_t mode);           /* PRIVADA: MANDA UN BYTE EN DOS MITADES CON RS = mode */
static void lcd_command(uint8_t cmd);                        /* PRIVADA: MANDA UN COMANDO (RS = 0) */

/* ================= ARRANQUE ================= */
/* PRIMERO PREGUNTO SI LA LCD CONTESTA Y LUEGO HAGO LA SECUENCIA OFICIAL DEL HD44780:
   TRES VECES "MODO 8 BITS" PARA SINCRONIZAR Y DESPUES "MODO 4 BITS" */
/* ---------------------------------------------------------------------------
 * lcd_init()
 * QUE HACE : Busca la LCD en el bus I2C y la deja lista para escribir.
 * COMO     : Revisa que conteste en 0x24, espera 50 ms, manda 3 veces 0011 y luego
 *            0010 (modo 4 bits) y los comandos 0x28, 0x08, 0x01, 0x06 y 0x0C.
 * LA LLAMA : app_init().
 * --------------------------------------------------------------------------- */
bool lcd_init(void)                                         /* BUSCA LA LCD Y LA CONFIGURA */
{
    i2c_bus_init();                                          /* ME ASEGURO DE QUE EL I2C1 ESTE CONFIGURADO */

    if (!i2c_bus_is_ready(LCD_ADDR)) {                       /* MANDO START + 0x24 + W: SI NADIE DA ACK, NO HAY LCD */
        lcd_addr = 0U;                                       /* NO CONTESTO: LAS FUNCIONES NO VAN A HACER NADA */
        return false;                                        /* AVISO A app_init (QUE LO DICE POR LA TERMINAL) */
    }
    lcd_addr = LCD_ADDR;                                     /* LA ENCONTRE EN 0x24 */

    HAL_Delay(50U);                                          /* LA HOJA DE DATOS PIDE MAS DE 40 ms DESPUES DE ENCENDER */
    lcd_send_nibble(0x30U);                                  /* 1a VEZ FUNCTION SET 8 BITS (0011): SINCRONIZA SIN IMPORTAR EL ESTADO EN QUE ESTABA */
    HAL_Delay(5U);                                           /* LA HOJA DE DATOS PIDE MAS DE 4.1 ms */
    lcd_send_nibble(0x30U);                                  /* 2a VEZ 0011 */
    HAL_Delay(1U);                                           /* MAS DE 100 us */
    lcd_send_nibble(0x30U);                                  /* 3a VEZ 0011: YA ESTA EN MODO 8 BITS CON SEGURIDAD */
    HAL_Delay(1U);                                           /* ESPERO A QUE LA LCD LO PROCESE */
    lcd_send_nibble(0x20U);                                  /* 0010: AHORA SI PASA A MODO 4 BITS (DESDE AQUI TODO VA EN DOS MITADES) */
    HAL_Delay(1U);                                           /* ESPERO A QUE LA LCD LO PROCESE */

    lcd_command(LCD_CMD_4BITS);                              /* 0x28: 4 BITS, VARIAS LINEAS, LETRA 5x8 */
    lcd_command(LCD_CMD_OFF);                                /* 0x08: APAGO LA PANTALLA MIENTRAS CONFIGURO */
    lcd_command(LCD_CMD_CLEAR);                              /* 0x01: BORRO TODO */
    lcd_command(LCD_CMD_ENTRY);                              /* 0x06: CADA LETRA MUEVE EL CURSOR A LA DERECHA */
    lcd_command(LCD_CMD_ON);                                 /* 0x0C: PRENDO LA PANTALLA SIN CURSOR */
    return true;                                             /* LCD LISTA */
}

/* ---------------------------------------------------------------------------
 * lcd_is_present()
 * QUE HACE : Dice si la LCD contesto al arrancar.
 * COMO     : Devuelve true si lcd_addr no es 0.
 * LA LLAMA : Etapas de prueba.
 * --------------------------------------------------------------------------- */
bool lcd_is_present(void)                                   /* true SI LA LCD CONTESTO */
{
    return (lcd_addr != 0U);                                 /* true SI LA ENCONTRE EN EL BUS */
}

/* ---------------------------------------------------------------------------
 * lcd_get_address()
 * QUE HACE : Devuelve la direccion I2C de la LCD.
 * COMO     : Devuelve lcd_addr (0x24, o 0 si no hay LCD).
 * LA LLAMA : Etapas de prueba.
 * --------------------------------------------------------------------------- */
uint8_t lcd_get_address(void)                               /* DEVUELVE LA DIRECCION I2C */
{
    return lcd_addr;                                         /* DIRECCION EN LA QUE CONTESTO (0x24) */
}

/* ---------------------------------------------------------------------------
 * lcd_clear()
 * QUE HACE : Borra toda la pantalla.
 * COMO     : Manda el comando 0x01 y espera 2 ms.
 * LA LLAMA : mode_toggle() (app.c) al cambiar de modo.
 * --------------------------------------------------------------------------- */
void lcd_clear(void)                                        /* BORRA TODA LA PANTALLA */
{
    lcd_command(LCD_CMD_CLEAR);                              /* COMANDO 0x01: BORRA LA PANTALLA Y LLEVA EL CURSOR AL INICIO */
}

/* ================= POSICIONAR EL CURSOR ================= */
/* EN LA 20x4 LAS FILAS NO SON SEGUIDAS EN LA MEMORIA DE LA LCD:
   FILA 0 = 0x00, FILA 1 = 0x40, FILA 2 = 0x14, FILA 3 = 0x54 */
/* ---------------------------------------------------------------------------
 * lcd_set_cursor()
 * QUE HACE : Pone el cursor en una fila y columna.
 * COMO     : Suma el inicio de la fila (0x00, 0x40, 0x14, 0x54) mas la columna y
 *            manda el comando 0x80 | direccion.
 * LA LLAMA : lcd_write_line() y lcd_show_joystick_mode() (app.c).
 * --------------------------------------------------------------------------- */
void lcd_set_cursor(uint8_t row, uint8_t col)               /* MUEVE EL CURSOR A FILA, COLUMNA */
{
    static const uint8_t row_offset[LCD_ROWS] = {0x00U, 0x40U, 0x14U, 0x54U};  /* DIRECCION DE DDRAM DONDE EMPIEZA CADA FILA DE LA 20x4 */

    if (row >= LCD_ROWS) {                                   /* FILA FUERA DE RANGO? */
        row = LCD_ROWS - 1U;                                 /* USO LA ULTIMA FILA */
    }
    if (col >= LCD_COLS) {                                   /* COLUMNA FUERA DE RANGO? */
        col = LCD_COLS - 1U;                                 /* USO LA ULTIMA COLUMNA */
    }
    lcd_command((uint8_t)(LCD_CMD_DDRAM | (row_offset[row] + col)));  /* COMANDO 0x80 | (INICIO DE LA FILA + COLUMNA): EJ. FILA 1 COL 8 -> 0x80 | 0x48 = 0xC8 */
}

/* ---------------------------------------------------------------------------
 * lcd_write_char()
 * QUE HACE : Escribe una letra donde este el cursor.
 * COMO     : Manda el codigo ASCII con RS = 1 (dato).
 * LA LLAMA : lcd_write_line().
 * --------------------------------------------------------------------------- */
void lcd_write_char(char c)                                 /* ESCRIBE UNA LETRA DONDE ESTE EL CURSOR */
{
    lcd_send((uint8_t)c, LCD_RS);                            /* RS = 1: EL BYTE ES EL CODIGO ASCII DE UNA LETRA */
}

/* ================= ESCRIBIR UNA FILA ================= */
/* ESCRIBO LAS 20 POSICIONES (RELLENANDO CON ESPACIOS). ASI NO HACE FALTA
   BORRAR LA PANTALLA CADA VEZ Y NO PARPADEA */
/* ---------------------------------------------------------------------------
 * lcd_write_line()
 * QUE HACE : Escribe una fila completa de 20 posiciones.
 * COMO     : Pone el cursor al inicio de la fila, escribe el texto y rellena con
 *            espacios lo que falte (asi no hay que borrar la pantalla y no
 *            parpadea).
 * LA LLAMA : lcd_task() y sus funciones de dibujo (app.c).
 * --------------------------------------------------------------------------- */
void lcd_write_line(uint8_t row, const char *text)          /* ESCRIBE UNA FILA COMPLETA */
{
    uint8_t i = 0U;                                          /* COLUMNA ACTUAL */

    lcd_set_cursor(row, 0U);                                 /* ME PARO AL INICIO DE LA FILA */
    while ((i < LCD_COLS) && (text[i] != '\0')) {            /* ESCRIBO EL TEXTO HASTA QUE SE ACABE O LLEGUE A 20 */
        lcd_write_char(text[i]);                             /* MANDO ESA LETRA (4 BYTES I2C) */
        i++;                                                 /* PASO A LA SIGUIENTE */
    }
    while (i < LCD_COLS) {                                   /* LO QUE FALTA DE LA FILA LO LLENO CON ESPACIOS (BORRA LO VIEJO SIN PARPADEO) */
        lcd_write_char(' ');                                 /* MANDO UN ESPACIO */
        i++;                                                 /* PASO A LA SIGUIENTE */
    }
}

/* CURSOR SUBRAYADO PRENDIDO (MODO JOYSTICK) O APAGADO (MODO SERIAL) */
/* ---------------------------------------------------------------------------
 * lcd_show_cursor()
 * QUE HACE : Prende o apaga el cursor subrayado.
 * COMO     : Manda 0x0E (con cursor) o 0x0C (sin cursor).
 * LA LLAMA : app_init() y mode_toggle() (app.c).
 * --------------------------------------------------------------------------- */
void lcd_show_cursor(bool on)                               /* PRENDE O APAGA EL CURSOR SUBRAYADO */
{
    lcd_command(on ? LCD_CMD_ON_CURSOR : LCD_CMD_ON);        /* 0x0E CON CURSOR SUBRAYADO (MODO JOYSTICK), 0x0C SIN CURSOR (MODO SERIAL) */
}

/* ================= FUNCIONES PRIVADAS ================= */

/* ENVIA SOLO UNA MITAD (SE USA EN LA SECUENCIA DE ARRANQUE) */
/* ---------------------------------------------------------------------------
 * lcd_send_nibble()
 * QUE HACE : Manda medio byte a la LCD (solo en el arranque).
 * COMO     : Arma 2 bytes para el PCF8574: los 4 bits de datos con LUZ y EN = 1, y
 *            luego con EN = 0 (la LCD lee en esa bajada).
 * LA LLAMA : lcd_init().
 * --------------------------------------------------------------------------- */
static void lcd_send_nibble(uint8_t nibble)                 /* MANDA SOLO MEDIO BYTE */
{
    uint8_t tx[2];                                           /* DOS BYTES I2C: UNO CON EN = 1 Y OTRO CON EN = 0 */

    if (lcd_addr == 0U) {                                    /* SI NO HAY LCD... */
        return;                                              /* ...NO MANDO NADA */
    }
    tx[0] = (uint8_t)((nibble & 0xF0U) | LCD_LIGHT | LCD_EN);  /* D7..D4 = NIBBLE, LUZ = 1, EN = 1 (RS = 0, RW = 0) */
    tx[1] = (uint8_t)((nibble & 0xF0U) | LCD_LIGHT);         /* MISMO DATO CON EN = 0: EN EL FLANCO DE BAJADA LA LCD LEE D7..D4 */
    (void)i2c_bus_write(lcd_addr, tx, 2U);                   /* START + 0x24 + W + LOS 2 BYTES + STOP */
}

/* ENVIA UN BYTE COMPLETO EN DOS MITADES. mode = 0 COMANDO, LCD_RS DATO */
/* ---------------------------------------------------------------------------
 * lcd_send()
 * QUE HACE : Manda un byte completo a la LCD en dos mitades.
 * COMO     : Separa nibble alto y bajo, arma 4 bytes (cada mitad con EN = 1 y luego
 *            EN = 0) con RS segun mode y los manda en una sola transmision I2C.
 * LA LLAMA : lcd_write_char() (dato) y lcd_command() (comando).
 * --------------------------------------------------------------------------- */
static void lcd_send(uint8_t value, uint8_t mode)           /* MANDA UN BYTE EN DOS MITADES */
{
    uint8_t high = (uint8_t)(value & 0xF0U);                 /* NIBBLE ALTO: BITS 7..4 DEL BYTE YA ESTAN EN P7..P4 */
    uint8_t low  = (uint8_t)((value << 4) & 0xF0U);          /* NIBBLE BAJO: CORRO LOS BITS 3..0 A LA POSICION P7..P4 */
    uint8_t tx[4];                                           /* 4 BYTES I2C: 2 POR CADA MITAD */

    if (lcd_addr == 0U) {                                    /* SI NO HAY LCD... */
        return;                                              /* ...NO MANDO NADA */
    }
    tx[0] = (uint8_t)(high | mode | LCD_LIGHT | LCD_EN);     /* MITAD ALTA + RS + LUZ, CON EN = 1 */
    tx[1] = (uint8_t)(high | mode | LCD_LIGHT);              /* MISMO CON EN = 0: LA LCD LEE LA MITAD ALTA */
    tx[2] = (uint8_t)(low | mode | LCD_LIGHT | LCD_EN);      /* MITAD BAJA + RS + LUZ, CON EN = 1 */
    tx[3] = (uint8_t)(low | mode | LCD_LIGHT);               /* MISMO CON EN = 0: LA LCD LEE LA MITAD BAJA Y YA TIENE EL BYTE COMPLETO */
    (void)i2c_bus_write(lcd_addr, tx, 4U);                   /* START + 0x24 + W + LOS 4 BYTES + STOP (UNA SOLA TRANSMISION) */
}

/* ENVIA UN COMANDO. BORRAR Y "HOME" SON LENTOS, POR ESO ESPERO 2 ms */
/* ---------------------------------------------------------------------------
 * lcd_command()
 * QUE HACE : Manda un comando al HD44780.
 * COMO     : Llama lcd_send con RS = 0; si el comando es borrar (0x01) o inicio
 *            (0x02) espera 2 ms porque son lentos.
 * LA LLAMA : lcd_init(), lcd_clear(), lcd_set_cursor() y lcd_show_cursor().
 * --------------------------------------------------------------------------- */
static void lcd_command(uint8_t cmd)                        /* MANDA UN COMANDO A LA LCD */
{
    lcd_send(cmd, 0U);                                       /* RS = 0: ES UN COMANDO */
    if ((cmd == LCD_CMD_CLEAR) || (cmd == 0x02U)) {          /* 0x01 = BORRAR, 0x02 = IR AL INICIO: SON LOS DOS COMANDOS LENTOS */
        HAL_Delay(2U);                                       /* TARDAN ~1.52 ms, ESPERO 2 ms */
    }
}
