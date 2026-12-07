/*
 * app.c - ETAPA 3: MOTOR + ENCODER + LCD
 * RAMPA ADELANTE DE 20 EN 20 %, PARADA, RAMPA ATRAS, PARADA, Y SE REPITE.
 * CADA 500 ms MIDO EL ENCODER Y MUESTRO PWM, PULSOS Y RPM EN LA LCD Y LA TERMINAL.
 * HACIA ATRAS LOS PULSOS Y LAS RPM DEBEN SALIR NEGATIVOS.
 * NO USO HAL_Delay(): CUENTO EL TIEMPO CON HAL_GetTick() PARA NO BLOQUEAR EL LAZO.
 */
#include <stdio.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "serial.h"
#include "lcd.h"
#include "motor.h"
#include "encoder.h"

#define MEASURE_MS      500U    /* CADA CUANTO MIDO */
#define STEP_PERCENT    20      /* LA RAMPA SUBE DE 20 EN 20 % */
#define MEASURES_STEP   2U      /* MEDICIONES POR ESCALON (1 s) */
#define MEASURES_STOP   3U      /* MEDICIONES CON EL MOTOR PARADO (1.5 s) */

static uint32_t last_ms = 0U;                               /* ULTIMA MEDIDA (ms) */
static uint32_t measures = 0U;      /* MEDICIONES EN EL ESCALON ACTUAL */
static int32_t step_speed = 0;      /* VELOCIDAD DEL ESCALON (0 = PARADO) */
static int32_t direction = 1;       /* 1 = ADELANTE, -1 = ATRAS */

static void ramp_next(void);                                /* PRIVADA: SIGUIENTE ESCALON DE LA RAMPA */
static void show_values(void);                              /* PRIVADA: MUESTRA PWM, PULSOS Y RPM */

void app_init(void)                                         /* SE LLAMA UNA VEZ DESDE main() */
{
    serial_init();                                          /* USART2 PARA LOS VALORES */
    serial_send("\r\n\r\n===== ETAPA 3: MOTOR (D8, D2) + ENCODER (D12, D11) =====\r\n"); /* MENSAJE POR LA TERMINAL */
    (void)lcd_init();
    lcd_write_line(0U, "ETAPA 3: MOTOR");                   /* TITULO EN LA LCD */
    motor_init();                                           /* PWM DEL TIM1 */
    encoder_init();                                         /* TIM3 EN MODO ENCODER */
    last_ms = HAL_GetTick();                                /* GUARDO EL TIEMPO */
}

void app_loop(void)                                         /* SE LLAMA EN CADA VUELTA DEL while(1) */
{
    if ((HAL_GetTick() - last_ms) >= MEASURE_MS) {          /* PASO EL PERIODO DE MEDIDA? */
        last_ms = HAL_GetTick();                            /* REARRANCO LA CUENTA */
        encoder_update(MEASURE_MS);                         /* CALCULO PULSOS Y RPM */
        show_values();                                      /* LOS MUESTRO */
        measures++;                                         /* UNA MEDIDA MAS EN ESTE ESCALON */
        ramp_next();                                        /* REVISO SI TOCA CAMBIAR DE ESCALON */
    }
}

/* DECIDE SI TOCA PASAR AL SIGUIENTE ESCALON DE LA RAMPA */
static void ramp_next(void)                                 /* RAMPA DE 0 A 100 % EN ESCALONES */
{
    uint32_t limit = (step_speed == 0) ? MEASURES_STOP : MEASURES_STEP; /* CUANTAS MEDIDAS DURA ESTE ESCALON */

    if (measures < limit) {                                 /* TODAVIA NO? */
        return;                                             /* SIGO EN EL MISMO */
    }
    measures = 0U;                                          /* EMPIEZO UN ESCALON NUEVO */
    step_speed += STEP_PERCENT;                             /* SUBO EL PORCENTAJE */
    if (step_speed > MOTOR_MAX_SPEED) {                     /* ME PASE DEL 100 %? */
        step_speed = 0;                 /* TERMINO LA RAMPA: PARO Y CAMBIO DE SENTIDO */
        direction = -direction;                             /* CAMBIO DE SENTIDO */
        serial_send(direction > 0 ? "--- PARADO. SIGUE ADELANTE ---\r\n" : "--- PARADO. SIGUE ATRAS ---\r\n"); /* AVISO EL CAMBIO DE SENTIDO */
    }
    (void)motor_set_speed(step_speed * direction);
}

static void show_values(void)                               /* MUESTRA LOS VALORES DEL MOTOR */
{
    char line[LCD_COLS + 1U];                               /* TEXTO DE UNA FILA */
    char msg[80];                                           /* TEXTO PARA LA TERMINAL */

    (void)snprintf(msg, sizeof msg, "  PWM = %+4ld %%   PULSOS = %+6ld   RPM ~ %+4ld\r\n",
                   (long)motor_get_speed(), (long)encoder_get_pulses(), (long)encoder_get_rpm());
    serial_send(msg);                                       /* LO ENVIO POR LA TERMINAL */
    (void)snprintf(line, sizeof line, "PWM : %+4ld %%", (long)motor_get_speed());
    lcd_write_line(1U, line);                               /* FILA 1 */
    (void)snprintf(line, sizeof line, "PULS: %+6ld", (long)encoder_get_pulses());
    lcd_write_line(2U, line);                               /* FILA 2 */
    (void)snprintf(line, sizeof line, "RPM : %+4ld", (long)encoder_get_rpm());
    lcd_write_line(3U, line);                               /* FILA 3 */
}
