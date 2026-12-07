/*
 * app.c - ETAPA 2: JOYSTICK + LCD
 * FILA 0: X, Y (0..4095) Y EL ESTADO DEL SW.
 * FILAS 1 A 3: UN PUNTICO QUE SE MUEVE CON LA PALANCA.
 * AL OPRIMIR EL SW EL PUNTICO CAMBIA DE '*' A 'O' (CAMBIO DE ESTADO).
 * LA TERMINAL MUESTRA LOS MISMOS VALORES.
 */
#include <stdio.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "serial.h"
#include "lcd.h"
#include "joystick.h"

#define MOVE_PERIOD_MS  150U    /* VELOCIDAD DEL PUNTICO */
#define DOT_ROW_MIN     1U      /* LA FILA 0 ES PARA LOS NUMEROS */
#define DOT_ROW_MAX     3U                                  /* ULTIMA FILA DONDE PUEDE ESTAR EL PUNTO */

static uint32_t last_ms = 0U;                               /* ULTIMA VEZ QUE MOVI EL PUNTO (ms) */
static uint8_t dot_row = 2U;                                /* FILA DEL PUNTO */
static uint8_t dot_col = 10U;                               /* COLUMNA DEL PUNTO */
static char dot_char = '*';                                 /* SIMBOLO DEL PUNTO (CAMBIA CON EL SW) */

static void dot_move(int8_t dx, int8_t dy);                 /* PRIVADA: MUEVE EL PUNTO */
static void show_values(void);                              /* PRIVADA: MUESTRA LOS VALORES */

void app_init(void)                                         /* SE LLAMA UNA VEZ DESDE main() */
{
    serial_init();                                          /* USART2 PARA LOS VALORES */
    serial_send("\r\n\r\n===== ETAPA 2: JOYSTICK + LCD (JOYSTICK A 3V3!) =====\r\n"); /* MENSAJE POR LA TERMINAL */
    if (!lcd_init()) {                                      /* ARRANCO LA LCD; SI NO CONTESTA... */
        serial_send("LCD NO ENCONTRADA: SOLO SE USA LA TERMINAL\r\n"); /* MENSAJE POR LA TERMINAL */
    }
    joystick_init();                                        /* ADC + DMA + TIM2 + BOTON */
    last_ms = HAL_GetTick();                                /* GUARDO EL TIEMPO */
}

void app_loop(void)                                         /* SE LLAMA EN CADA VUELTA DEL while(1) */
{
    if (joystick_take_button_event()) {                     /* HUBO PULSACION CONFIRMADA? */
        dot_char = (dot_char == '*') ? 'O' : '*';           /* CAMBIO EL SIMBOLO ENTRE * Y O */
        serial_send(">> SW OPRIMIDO: CAMBIO DE ESTADO\r\n"); /* MENSAJE POR LA TERMINAL */
    }
    if ((HAL_GetTick() - last_ms) >= MOVE_PERIOD_MS) {      /* PASO EL PERIODO? */
        last_ms = HAL_GetTick();                            /* REARRANCO LA CUENTA */
        dot_move(joystick_get_dir_x(), joystick_get_dir_y()); /* MUEVO EL PUNTO SEGUN LA DIRECCION */
        show_values();                                      /* MUESTRO LOS VALORES */
    }
}

/* BORRO EL PUNTICO, LO MUEVO SIN SALIRME DE LA PANTALLA Y LO DIBUJO */
static void dot_move(int8_t dx, int8_t dy)                  /* MUEVE EL PUNTO UNA POSICION */
{
    lcd_set_cursor(dot_row, dot_col);                       /* VOY A DONDE ESTA EL PUNTO */
    lcd_write_char(' ');                                    /* LO BORRO */

    if ((dx > 0) && (dot_col < (LCD_COLS - 1U))) {          /* DERECHA Y NO ESTOY EN EL BORDE? */
        dot_col++;                                          /* UNA COLUMNA A LA DERECHA */
    }
    if ((dx < 0) && (dot_col > 0U)) {                       /* IZQUIERDA Y NO ESTOY EN EL BORDE? */
        dot_col--;                                          /* UNA COLUMNA A LA IZQUIERDA */
    }
    if ((dy > 0) && (dot_row > DOT_ROW_MIN)) {              /* ARRIBA Y NO ESTOY EN EL BORDE? */
        dot_row--;                      /* ARRIBA = FILA MENOR */
    }
    if ((dy < 0) && (dot_row < DOT_ROW_MAX)) {              /* ABAJO Y NO ESTOY EN EL BORDE? */
        dot_row++;                                          /* UNA FILA ABAJO */
    }
    lcd_set_cursor(dot_row, dot_col);                       /* VOY A LA NUEVA POSICION */
    lcd_write_char(dot_char);                               /* DIBUJO EL PUNTO */
}

/* VALORES EN LA FILA 0 Y EN LA TERMINAL */
static void show_values(void)                               /* MUESTRA X, Y Y EL SW */
{
    char line[LCD_COLS + 1U];                               /* TEXTO DE UNA FILA */
    char msg[100];                                          /* TEXTO PARA LA TERMINAL */
    uint32_t blocks = 0U;                                   /* MITADES DE BUFFER DEL DMA */
    uint32_t errors = 0U;                                   /* ERRORES DEL ADC */
    uint16_t x = joystick_get_x();                          /* LECTURA DE VRX */
    uint16_t y = joystick_get_y();                          /* LECTURA DE VRY */
    unsigned int sw = joystick_sw_is_pressed() ? 1U : 0U;   /* 1 SI EL SW ESTA OPRIMIDO */

    (void)snprintf(line, sizeof line, "X:%4u Y:%4u SW:%u", (unsigned int)x, (unsigned int)y, sw);
    lcd_write_line(0U, line);                               /* LA ESCRIBO EN LA FILA 0 */
    joystick_get_debug(&blocks, &errors);                   /* PIDO LOS DATOS DE DIAGNOSTICO */
    (void)snprintf(msg, sizeof msg, "X=%4u  Y=%4u  SW=%u  DIR=(%+d,%+d)  BLOQUES=%lu  ERRORES=%lu\r\n",
                   (unsigned int)x, (unsigned int)y, sw,
                   (int)joystick_get_dir_x(), (int)joystick_get_dir_y(),
                   (unsigned long)blocks, (unsigned long)errors);
    serial_send(msg);                                       /* LO ENVIO POR LA TERMINAL */
}
