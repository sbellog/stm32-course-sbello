/*
 * app.c - ETAPA 0: ESCANER I2C
 * PREGUNTO A LAS 127 DIRECCIONES DEL BUS I2C1 SI ALGUIEN CONTESTA Y LO MUESTRO
 * POR LA TERMINAL. SIRVE PARA REVISAR LOS CABLES ANTES DE PROBAR CADA MODULO.
 * ESPERADO: 0x24 = LCD (0x27 O 0x3F SI NO TIENE PUENTES SOLDADOS), 0x68 = RTC DS1307, 0x50 = EEPROM DEL TINY RTC.
 */
#include <stdio.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "serial.h"
#include "i2c_bus.h"

#define SCAN_PERIOD_MS  3000U   /* CADA CUANTO REPITO EL ESCANEO */

static uint32_t last_scan_ms = 0U;                          /* ULTIMA VEZ QUE ESCANEE (ms) */

static void scan_run(void);                                 /* PRIVADA: PREGUNTA A LAS 127 DIRECCIONES */
static const char *scan_name(uint8_t addr);                 /* PRIVADA: NOMBRE DE LO QUE CONTESTO */

void app_init(void)                                         /* SE LLAMA UNA VEZ DESDE main() */
{
    serial_init();                                          /* USART2 PARA VER EL RESULTADO */
    i2c_bus_init();                                         /* BUS I2C EN PB8/PB9 */
    serial_send("\r\n\r\n===== ETAPA 0: ESCANER I2C (PB8 = SCL, PB9 = SDA) =====\r\n"); /* MENSAJE POR LA TERMINAL */
    scan_run();                                             /* PRIMER ESCANEO */
    last_scan_ms = HAL_GetTick();                           /* GUARDO CUANDO ESCANEE */
}

void app_loop(void)                                         /* SE LLAMA EN CADA VUELTA DEL while(1) */
{
    if ((HAL_GetTick() - last_scan_ms) >= SCAN_PERIOD_MS) { /* PASARON 3 s? */
        last_scan_ms = HAL_GetTick();                       /* REARRANCO LA CUENTA */
        scan_run();                                         /* ESCANEO OTRA VEZ */
    }
}

/* RECORRO TODAS LAS DIRECCIONES DE 7 BITS */
static void scan_run(void)                                  /* PREGUNTA A TODAS LAS DIRECCIONES */
{
    char msg[64];                                           /* TEXTO PARA LA TERMINAL */
    uint32_t found = 0U;                                    /* CUANTOS CONTESTARON */

    serial_send("ESCANEANDO...\r\n");                       /* MENSAJE POR LA TERMINAL */
    for (uint8_t addr = 1U; addr < 128U; addr++) {          /* DIRECCIONES DE 7 BITS: 1 A 127 */
        if (i2c_bus_is_ready(addr)) {                       /* ALGUIEN HIZO ACK EN ESTA DIRECCION? */
            (void)snprintf(msg, sizeof msg, "  ENCONTRADO: 0x%02X  -> %s\r\n",
                           (unsigned int)addr, scan_name(addr));
            serial_send(msg);                               /* LO ENVIO POR LA TERMINAL */
            found++;                                        /* UNO MAS */
        }
    }
    if (found == 0U) {                                      /* NADIE CONTESTO? */
        serial_send("  NADIE CONTESTA. REVISAR SDA/SCL, VCC Y GND\r\n"); /* MENSAJE POR LA TERMINAL */
    }
    serial_send("--- SE REPITE EN 3 s ---\r\n\r\n");        /* MENSAJE POR LA TERMINAL */
}

/* NOMBRE PROBABLE DE CADA DIRECCION CONOCIDA */
static const char *scan_name(uint8_t addr)                  /* NOMBRE SEGUN LA DIRECCION */
{
    switch (addr) {                                         /* SEGUN LA DIRECCION... */
    case 0x24U:                                             /* PCF8574 CON LOS PUENTES A0 Y A1 SOLDADOS (LA MIA) */
    case 0x27U:                                             /* PCF8574 CON A0..A2 SIN SOLDAR */
    case 0x3FU:                                             /* PCF8574A CON A0..A2 SIN SOLDAR */
        return "LCD (PCF8574)";                             /* NO SIGO */
    case 0x68U:                                             /* DIRECCION FIJA DEL DS1307 */
        return "RTC DS1307";                                /* NO SIGO */
    case 0x50U:                                             /* MEMORIA EEPROM QUE TRAE EL MODULO TINY RTC */
        return "EEPROM DEL TINY RTC";                       /* NO SIGO */
    default:
        return "?";                                         /* NO SIGO */
    }
}
