/*
 ==============================================================================
 rtc.c - RELOJ DE TIEMPO REAL DS1307 (MODULO TINY RTC) POR I2C
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   Lee y escribe la fecha y la hora del DS1307. El DS1307 es un esclavo I2C
   con direccion fija 0x68 que cuenta segundos con su propio cristal de
   32.768 kHz (2^15 oscilaciones = 1 segundo). Tiene una pila CR2032, asi que
   sigue contando aunque se desconecte la tarjeta.

 REGISTROS DEL DS1307 (TODOS EN BCD: 0x27 SIGNIFICA "27", NO 39)
   0x00 SEGUNDOS : bit 7 = CH (clock halt: 1 = oscilador parado), bits 6..0 = 00..59
   0x01 MINUTOS  : 00..59
   0x02 HORAS    : bit 6 = 0 -> modo 24 h, bits 5..0 = 00..23
   0x03 DIA DE LA SEMANA: 1..7 (no se usa)
   0x04 DIA      : 01..31
   0x05 MES      : 01..12
   0x06 ANIO     : 00..99
   El DS1307 avanza solo de registro, asi que se leen o escriben los 7 de una
   vez empezando en 0x00.

 COMO SE LEE (i2c_bus_read_reg)
   START, 0xD0 (0x68 << 1 | escribir), 0x00 (registro), START repetido,
   0xD1 (0x68 << 1 | leer), 7 bytes, STOP.

 QUIEN LO USA EN EL PARCIAL
   app.c: lcd_task() lo lee cada 250 ms; field_change() lo escribe con el
   joystick. commands.c: comandos rtc, rtc estado, hora HH:MM:SS, fecha DD/MM/AA.
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES DE LA HAL */
#include "rtc.h"               /* MIS FUNCIONES PUBLICAS DEL RTC Y LA ESTRUCTURA rtc_time_t */
#include "i2c_bus.h"           /* EL BUS I2C QUE COMPARTO CON LA LCD */

#define RTC_ADDR        0x68U                                /* DIRECCION I2C FIJA DEL DS1307 (1101 000) */
#define RTC_REG_SEC     0x00U                                /* REGISTRO 0x00 (SEGUNDOS): DE AQUI EMPIEZAN LAS LECTURAS Y ESCRITURAS */
#define RTC_BIT_CH      0x80U                                /* BIT 7 DEL REGISTRO DE SEGUNDOS: CH (CLOCK HALT) */

static bool rtc_present = false;                             /* true SI EL DS1307 CONTESTO AL ARRANCAR */

static uint8_t rtc_bcd_to_dec(uint8_t bcd);                  /* PRIVADA: BCD -> DECIMAL */
static uint8_t rtc_dec_to_bcd(uint8_t dec);                  /* PRIVADA: DECIMAL -> BCD */

/* ================= ARRANQUE ================= */
/* ---------------------------------------------------------------------------
 * rtc_init()
 * QUE HACE : Busca el DS1307 en el bus y lo arranca si estaba parado.
 * COMO     : Inicializa el I2C, revisa ACK en 0x68, lee el registro 0x00 y si el
 *            bit CH esta en 1 escribe 00:00:00 01/01/26 (eso pone CH = 0 y arranca
 *            el oscilador).
 * LA LLAMA : app_init().
 * --------------------------------------------------------------------------- */
bool rtc_init(void)                                         /* BUSCA EL DS1307 Y LO ARRANCA SI ESTABA PARADO */
{
    uint8_t sec = 0U;                                        /* AQUI LEO EL REGISTRO 0x00 */
    rtc_time_t start = {0U, 0U, 0U, 1U, 1U, 26U};            /* SEG, MIN, HORA, DIA, MES, ANIO: 00:00:00 DEL 01/01/26 (SOLO SI ESTABA PARADO) */

    i2c_bus_init();                                          /* ME ASEGURO DE QUE EL I2C1 ESTE CONFIGURADO */
    rtc_present = i2c_bus_is_ready(RTC_ADDR);                /* START + 0xD0: SI EL DS1307 DA ACK, ESTA CONECTADO */
    if (!rtc_present) {                                      /* SI NO CONTESTO EN 0x68... */
        return false;                                        /* ...AVISO A app_init (QUE LO DICE POR LA TERMINAL) */
    }

    /* SI EL RELOJ ESTABA PARADO (CH = 1) LE ESCRIBO UNA HORA PARA ARRANCARLO.
       AL ESCRIBIR, EL BIT CH QUEDA EN 0 Y EL OSCILADOR EMPIEZA A CONTAR */
    if (i2c_bus_read_reg(RTC_ADDR, RTC_REG_SEC, &sec, 1U) && ((sec & RTC_BIT_CH) != 0U)) {  /* LEO EL REGISTRO 0x00 Y MIRO EL BIT CH: SI ESTA EN 1 EL OSCILADOR ESTA PARADO */
        (void)rtc_write(&start);                             /* ESCRIBIR LOS SEGUNDOS CON CH = 0 ARRANCA EL OSCILADOR */
    }
    return true;                                             /* RTC LISTO */
}

/* ---------------------------------------------------------------------------
 * rtc_is_present()
 * QUE HACE : Dice si el DS1307 contesto al arrancar.
 * COMO     : Devuelve rtc_present.
 * LA LLAMA : lcd_show_joystick_mode() (titulo) y el comando rtc estado.
 * --------------------------------------------------------------------------- */
bool rtc_is_present(void)                                   /* true SI EL DS1307 CONTESTO */
{
    return rtc_present;                                      /* true SI EL DS1307 CONTESTO AL ARRANCAR */
}

/* ================= OSCILADOR CORRIENDO? ================= */
/* LEO EL BIT CH (CLOCK HALT) DEL REGISTRO DE SEGUNDOS: 0 = CORRIENDO, 1 = PARADO */
/* ---------------------------------------------------------------------------
 * rtc_is_running()
 * QUE HACE : Dice si el oscilador del DS1307 esta contando.
 * COMO     : Lee el registro 0x00 y revisa el bit CH: 0 = corriendo, 1 = parado.
 * LA LLAMA : El comando rtc estado.
 * --------------------------------------------------------------------------- */
bool rtc_is_running(void)                                   /* true SI EL OSCILADOR ESTA CORRIENDO */
{
    uint8_t sec = 0U;                                        /* AQUI LEO EL REGISTRO 0x00 */

    if (!rtc_present) {                                      /* SI NO HAY RTC... */
        return false;                                        /* ...NO HAY OSCILADOR */
    }
    if (!i2c_bus_read_reg(RTC_ADDR, RTC_REG_SEC, &sec, 1U)) {  /* LEO EL REGISTRO 0x00 (SEGUNDOS) */
        return false;                                        /* NO CONTESTO: LO REPORTO COMO PARADO */
    }
    return ((sec & RTC_BIT_CH) == 0U);                       /* BIT CH = 0 -> EL OSCILADOR ESTA CORRIENDO */
}

/* ================= LEER ================= */
/* LEO LOS 7 REGISTROS DE UNA VEZ, EMPEZANDO EN 0x00 */
/* ---------------------------------------------------------------------------
 * rtc_read()
 * QUE HACE : Lee la fecha y la hora del DS1307.
 * COMO     : Lee los 7 registros (0x00 a 0x06) de una vez, quita los bits de
 *            control y pasa cada uno de BCD a decimal.
 * LA LLAMA : lcd_task() cada 250 ms, field_change() y los comandos rtc, hora y
 *            fecha.
 * --------------------------------------------------------------------------- */
bool rtc_read(rtc_time_t *t)                                /* LEE LA FECHA Y LA HORA */
{
    uint8_t b[7];                                            /* LOS 7 BYTES TAL CUAL LLEGAN (EN BCD) */

    if (!rtc_present) {                                      /* SI NO HAY RTC... */
        return false;                                        /* ...NO HAY NADA QUE LEER */
    }
    if (!i2c_bus_read_reg(RTC_ADDR, RTC_REG_SEC, b, 7U)) {   /* START, 0xD0, 0x00, START REPETIDO, 0xD1, 7 BYTES, STOP */
        return false;                                        /* NO CONTESTO */
    }
    t->sec   = rtc_bcd_to_dec(b[0] & 0x7FU);                 /* REGISTRO 0x00: QUITO EL BIT CH (& 0111 1111) Y PASO DE BCD A DECIMAL */
    t->min   = rtc_bcd_to_dec(b[1] & 0x7FU);                 /* REGISTRO 0x01: MINUTOS (EL BIT 7 SIEMPRE ES 0) */
    t->hour  = rtc_bcd_to_dec(b[2] & 0x3FU);                 /* REGISTRO 0x02: & 0011 1111 QUITA EL BIT DE 12/24 h; QUEDA LA HORA 0..23 */
                                               /* b[3] ES EL DIA DE LA SEMANA: NO LO USO */
    t->day   = rtc_bcd_to_dec(b[4] & 0x3FU);                 /* REGISTRO 0x04: DIA DEL MES 1..31 (6 BITS) */
    t->month = rtc_bcd_to_dec(b[5] & 0x1FU);                 /* REGISTRO 0x05: MES 1..12 (5 BITS) */
    t->year  = rtc_bcd_to_dec(b[6]);                         /* REGISTRO 0x06: ANIO 00..99 */
    return true;                                             /* LECTURA BUENA */
}

/* ================= ESCRIBIR ================= */
/* ESCRIBO LOS 7 REGISTROS DE UNA VEZ, EMPEZANDO EN 0x00 */
/* ---------------------------------------------------------------------------
 * rtc_write()
 * QUE HACE : Escribe la fecha y la hora en el DS1307.
 * COMO     : Pasa cada valor a BCD, pone CH = 0 y modo 24 h, y escribe los 7
 *            registros desde 0x00.
 * LA LLAMA : field_change() (joystick), cmd_hora(), cmd_fecha() y rtc_init().
 * --------------------------------------------------------------------------- */
bool rtc_write(const rtc_time_t *t)                         /* ESCRIBE LA FECHA Y LA HORA */
{
    uint8_t b[7];                                            /* LOS 7 BYTES YA CONVERTIDOS A BCD */

    if (!rtc_present) {                                      /* SI NO HAY RTC... */
        return false;                                        /* ...NO HAY DONDE ESCRIBIR */
    }
    b[0] = (uint8_t)(rtc_dec_to_bcd(t->sec) & 0x7FU);        /* REGISTRO 0x00: SEGUNDOS EN BCD CON CH = 0 (OSCILADOR CORRIENDO) */
    b[1] = rtc_dec_to_bcd(t->min);                           /* REGISTRO 0x01: MINUTOS EN BCD */
    b[2] = (uint8_t)(rtc_dec_to_bcd(t->hour) & 0x3FU);       /* REGISTRO 0x02: HORA EN BCD CON EL BIT 6 = 0 (MODO 24 HORAS) */
    b[3] = 1U;                                               /* REGISTRO 0x03: DIA DE LA SEMANA, NO SE USA PERO DEBE ESTAR ENTRE 1 Y 7 */
    b[4] = rtc_dec_to_bcd(t->day);                           /* REGISTRO 0x04: DIA EN BCD */
    b[5] = rtc_dec_to_bcd(t->month);                         /* REGISTRO 0x05: MES EN BCD */
    b[6] = rtc_dec_to_bcd(t->year);                          /* REGISTRO 0x06: ANIO EN BCD */
    return i2c_bus_write_reg(RTC_ADDR, RTC_REG_SEC, b, 7U);  /* START, 0xD0, 0x00, LOS 7 BYTES, STOP: EL DS1307 LOS GUARDA EN 0x00..0x06 */
}

/* ================= DIAS DEL MES ================= */
/* ENTRE 2000 Y 2099 BASTA CON (ANIO % 4 == 0) PARA SABER SI ES BISIESTO */
/* ---------------------------------------------------------------------------
 * rtc_days_in_month()
 * QUE HACE : Dice cuantos dias tiene un mes.
 * COMO     : Busca en una tabla y devuelve 29 para febrero si el anio es multiplo
 *            de 4.
 * LA LLAMA : field_change() y cmd_fecha(), para no aceptar fechas que no existen.
 * --------------------------------------------------------------------------- */
uint8_t rtc_days_in_month(uint8_t month, uint8_t year)      /* CUANTOS DIAS TIENE UN MES */
{
    static const uint8_t days[12] = {31U, 28U, 31U, 30U, 31U, 30U, 31U, 31U, 30U, 31U, 30U, 31U};  /* DIAS DE CADA MES, DE ENERO A DICIEMBRE */

    if ((month < 1U) || (month > 12U)) {                     /* MES QUE NO EXISTE? */
        return 31U;                                          /* DEVUELVO 31 PARA NO ROMPER NADA */
    }
    if ((month == 2U) && ((year % 4U) == 0U)) {              /* FEBRERO DE ANIO BISIESTO? (ENTRE 2000 Y 2099 BASTA CON ANIO % 4 == 0) */
        return 29U;                                          /* FEBRERO BISIESTO TIENE 29 */
    }
    return days[month - 1U];                                 /* EL ARREGLO EMPIEZA EN 0 Y LOS MESES EN 1 */
}

/* ================= FUNCIONES PRIVADAS ================= */

/* 0x27 -> 27: LA DECENA ESTA EN LOS 4 BITS ALTOS Y LA UNIDAD EN LOS 4 BAJOS */
/* ---------------------------------------------------------------------------
 * rtc_bcd_to_dec()
 * QUE HACE : Convierte un numero BCD a decimal (0x27 -> 27).
 * COMO     : Decena (4 bits altos) x 10 + unidad (4 bits bajos).
 * LA LLAMA : rtc_read().
 * --------------------------------------------------------------------------- */
static uint8_t rtc_bcd_to_dec(uint8_t bcd)                  /* BCD -> DECIMAL */
{
    return (uint8_t)(((bcd >> 4) * 10U) + (bcd & 0x0FU));    /* EJ. 0x27 = 0010 0111: DECENA (2) x 10 + UNIDAD (7) = 27 */
}

/* 27 -> 0x27: AL REVES */
/* ---------------------------------------------------------------------------
 * rtc_dec_to_bcd()
 * QUE HACE : Convierte un numero decimal a BCD (27 -> 0x27).
 * COMO     : Pone la decena en los 4 bits altos y la unidad en los 4 bajos.
 * LA LLAMA : rtc_write().
 * --------------------------------------------------------------------------- */
static uint8_t rtc_dec_to_bcd(uint8_t dec)                  /* DECIMAL -> BCD */
{
    return (uint8_t)(((dec / 10U) << 4) | (dec % 10U));      /* EJ. 27: DECENA (2) EN LOS 4 BITS ALTOS, UNIDAD (7) EN LOS BAJOS = 0x27 */
}
