/*
 * app.c - ETAPA 4: RTC DS1307 (NECESITA LA PILA)
 * CADA SEGUNDO LEO LA FECHA Y HORA Y LA MUESTRO EN LA LCD Y LA TERMINAL.
 * SI EL RTC NO RESPONDE LO AVISO (REVISAR CABLES Y PILA).
 */
#include <stdio.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "serial.h"
#include "lcd.h"
#include "rtc.h"

#define SHOW_PERIOD_MS  1000U                               /* CADA CUANTO MUESTRO LA HORA */

static uint32_t last_ms = 0U;                               /* ULTIMA VEZ QUE LA MOSTRE (ms) */

void app_init(void)                                         /* SE LLAMA UNA VEZ DESDE main() */
{
    serial_init();                                          /* USART2 PARA LOS MENSAJES */
    serial_send("\r\n\r\n===== ETAPA 4: RTC DS1307 =====\r\n"); /* MENSAJE POR LA TERMINAL */
    (void)lcd_init();
    if (rtc_init()) {                                       /* BUSCO EL DS1307 */
        serial_send("RTC ENCONTRADO EN 0x68\r\n");          /* LO ENCONTRE */
        lcd_write_line(0U, "RTC DS1307: OK");               /* AVISO EN LA LCD */
    }
    else {
        serial_send("RTC NO RESPONDE: REVISAR CABLES Y PILA\r\n"); /* NO CONTESTO */
        lcd_write_line(0U, "SIN RTC");                      /* AVISO EN LA LCD */
    }
    last_ms = HAL_GetTick();                                /* GUARDO EL TIEMPO */
}

void app_loop(void)                                         /* SE LLAMA EN CADA VUELTA DEL while(1) */
{
    rtc_time_t t;                                           /* FECHA Y HORA LEIDA */
    char line[LCD_COLS + 1U];                               /* TEXTO DE UNA FILA */
    char msg[64];                                           /* TEXTO PARA LA TERMINAL */

    if ((HAL_GetTick() - last_ms) < SHOW_PERIOD_MS) {       /* TODAVIA NO PASA 1 s? */
        return;                                             /* NO SIGO */
    }
    last_ms = HAL_GetTick();                                /* REARRANCO LA CUENTA */
    if (!rtc_read(&t)) {                                    /* LEO EL RTC; SI FALLA... */
        serial_send("  ERROR DE LECTURA I2C\r\n");          /* MENSAJE POR LA TERMINAL */
        return;                                             /* NO SIGO */
    }
    (void)snprintf(line, sizeof line, "FECHA: %02u/%02u/%02u",
                   (unsigned int)t.day, (unsigned int)t.month, (unsigned int)t.year);
    lcd_write_line(1U, line);                               /* FILA 1: FECHA */
    (void)snprintf(line, sizeof line, "HORA : %02u:%02u:%02u",
                   (unsigned int)t.hour, (unsigned int)t.min, (unsigned int)t.sec);
    lcd_write_line(2U, line);                               /* FILA 2: HORA */
    (void)snprintf(msg, sizeof msg, "  %02u/%02u/20%02u  %02u:%02u:%02u\r\n",
                   (unsigned int)t.day, (unsigned int)t.month, (unsigned int)t.year,
                   (unsigned int)t.hour, (unsigned int)t.min, (unsigned int)t.sec);
    serial_send(msg);                                       /* LO ENVIO POR LA TERMINAL */
}
