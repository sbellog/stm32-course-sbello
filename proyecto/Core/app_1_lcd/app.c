/*
 * app.c - ETAPA 1: SOLO LA PANTALLA LCD
 * ESCRIBO TEXTO EN LAS 4 FILAS Y UN CONTADOR QUE SUBE CADA 500 ms.
 * SI PRENDE LA LUZ PERO NO HAY LETRAS: GIRAR EL POTENCIOMETRO AZUL (CONTRASTE).
 *
 * EL LED LD2 DICE COMO VA LA COSA, SIN NECESIDAD DE TERMINAL NI DEPURADOR:
 *   - PARPADEO NORMAL (250 ms)     -> LCD ENCONTRADA Y FUNCIONANDO
 *   - PARPADEO MUY RAPIDO (50 ms)  -> LCD NO ENCONTRADA: LA VUELVO A BUSCAR CADA SEGUNDO,
 *                                     ASI SE PUEDEN REVISAR LOS CABLES CON EL PROGRAMA CORRIENDO
 */
#include <stdio.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "serial.h"
#include "heartbeat.h"
#include "lcd.h"

#define COUNT_PERIOD_MS     500U    /* CADA CUANTO SUBE EL CONTADOR */
#define RETRY_PERIOD_MS     1000U   /* CADA CUANTO VUELVO A BUSCAR LA LCD */
#define LED_OK_MS           250U    /* PARPADEO NORMAL */
#define LED_ERROR_MS        50U     /* PARPADEO RAPIDO = ERROR */

static uint32_t last_ms = 0U;                               /* ULTIMA VEZ QUE HICE ALGO (ms) */
static uint32_t counter = 0U;                               /* CONTADOR QUE SE MUESTRA EN LA FILA 3 */

static void lcd_try_start(void);                            /* PRIVADA: INTENTA ARRANCAR LA LCD */

void app_init(void)                                         /* SE LLAMA UNA VEZ DESDE main() */
{
    serial_init();                                          /* USART2 PARA LOS MENSAJES */
    serial_send("\r\n\r\n===== ETAPA 1: PRUEBA DE LA LCD =====\r\n"); /* MENSAJE POR LA TERMINAL */
    lcd_try_start();                                        /* PRIMER INTENTO */
    last_ms = HAL_GetTick();                                /* GUARDO EL TIEMPO */
}

void app_loop(void)                                         /* SE LLAMA EN CADA VUELTA DEL while(1) */
{
    char line[LCD_COLS + 1U];                               /* TEXTO DE UNA FILA (20 + '\0') */

    /* SIN LCD: REINTENTO CADA SEGUNDO */
    if (!lcd_is_present()) {                                /* TODAVIA NO HAY LCD? */
        if ((HAL_GetTick() - last_ms) >= RETRY_PERIOD_MS) { /* PASO 1 s? */
            last_ms = HAL_GetTick();                        /* REARRANCO LA CUENTA */
            lcd_try_start();                                /* LO VUELVO A INTENTAR */
        }
        return;                                             /* NO SIGO */
    }

    /* CON LCD: EL CONTADOR SUBE CADA 500 ms */
    if ((HAL_GetTick() - last_ms) >= COUNT_PERIOD_MS) {     /* PASO EL PERIODO DEL CONTADOR? */
        last_ms = HAL_GetTick();                            /* REARRANCO LA CUENTA */
        (void)snprintf(line, sizeof line, "FILA 3: CUENTA %4lu", (unsigned long)counter);
        lcd_write_line(3U, line);                           /* ESCRIBO EL CONTADOR EN LA FILA 3 */
        counter++;                                          /* SUMO UNO */
    }
}

/* BUSCA LA LCD. SI LA ENCUENTRA ESCRIBE EL TEXTO Y PONE EL LED NORMAL;
   SI NO, PONE EL LED RAPIDO */
static void lcd_try_start(void)                             /* INTENTA ARRANCAR LA LCD */
{
    char msg[48];                                           /* TEXTO PARA LA TERMINAL */

    if (!lcd_init()) {                                      /* NO CONTESTO? */
        (void)heartbeat_set_period(LED_ERROR_MS);
        serial_send("LCD NO ENCONTRADA. REVISAR SDA->PB9, SCL->PB8, VCC->5V, GND->GND\r\n"); /* MENSAJE POR LA TERMINAL */
        return;                                             /* NO SIGO */
    }
    (void)heartbeat_set_period(LED_OK_MS);
    (void)snprintf(msg, sizeof msg, "LCD ENCONTRADA EN 0x%02X\r\n", (unsigned int)lcd_get_address());
    serial_send(msg);                                       /* LO ENVIO POR LA TERMINAL */
    lcd_write_line(0U, "FILA 0: HOLA SARA");                /* TEXTO DE PRUEBA EN LA FILA 0 */
    lcd_write_line(1U, "FILA 1: 12345678901");              /* TEXTO DE PRUEBA EN LA FILA 1 */
    lcd_write_line(2U, "FILA 2: ABCDEFGHIJK");              /* TEXTO DE PRUEBA EN LA FILA 2 */
}
