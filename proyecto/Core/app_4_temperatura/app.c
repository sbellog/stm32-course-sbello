/*
 * app.c - ETAPA 4: TEMPERATURA CON EL LM35 (ADC + DMA + TIM2)
 * ORGANIZADO COMO UNA MAQUINA DE ESTADOS FINITOS (FSM), PATRON SWITCH-CASE.
 *
 * QUE SE PRUEBA:
 *   1. QUE EL LM35 SE LEA BIEN: CADA 0.5 s SALE EN LA LCD Y EN LA TERMINAL LA
 *      TEMPERATURA, LAS CUENTAS DEL ADC Y LOS mV (A 25 C DEBEN SER UNOS 250 mV).
 *   2. LA ALARMA DE TEMPERATURA ALTA: SI PASA DE 30.0 C SE PRENDE, Y SE APAGA
 *      CUANDO BAJA DE 29.0 C. (SE PRUEBA AGARRANDO EL LM35 CON LOS DEDOS.)
 *      SE USAN DOS LIMITES DISTINTOS (HISTERESIS) PARA QUE, SI LA TEMPERATURA
 *      QUEDA JUSTO EN 30.0, LA ALARMA NO SE PRENDA Y APAGUE A CADA RATO.
 *
 * TIMERS : TIM10 = LED (heartbeat), TIM2 = DISPARO DEL ADC (100 Hz, SIN INTERRUPCION).
 *
 * ===================== FSM ===================== *
 *
 * EL DMA LLENA 50 MUESTRAS (0.5 s) Y SU CALLBACK SOLO LEVANTA UNA BANDERA.
 * get_next_event() LA CONVIERTE EN EV_TEMP_READY Y EL CALCULO SE HACE EN
 * STATE_TEMP_UPDATE, DENTRO DEL while(1).
 *
 *   Estado actual        Evento / condicion     Estado siguiente     Accion [ENTER]
 *   -------------------  ---------------------  -------------------  ------------------------------
 *   STATE_IDLE           EV_TEMP_READY          STATE_TEMP_UPDATE    -
 *   STATE_TEMP_UPDATE    pasa de 30.0 C         STATE_TEMP_ALARM     promedio, LCD y terminal
 *   STATE_TEMP_UPDATE    baja de 29.0 C         STATE_TEMP_NORMAL    promedio, LCD y terminal
 *   STATE_TEMP_UPDATE    sin cambio             STATE_IDLE           promedio, LCD y terminal
 *   STATE_TEMP_ALARM     (incondicional)        STATE_IDLE           prende la alarma y avisa
 *   STATE_TEMP_NORMAL    (incondicional)        STATE_IDLE           apaga la alarma y avisa
 *   STATE_ERROR          (cualquiera)           STATE_IDLE           recuperacion
 */
#include <stdio.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "serial.h"
#include "lcd.h"
#include "lm35.h"

#define TEMP_HIGH_X10       300     /* 30.0 C: POR ENCIMA SE PRENDE LA ALARMA */
#define TEMP_NORMAL_X10     290     /* 29.0 C: POR DEBAJO SE APAGA (HISTERESIS DE 1 C) */

/* ESTADOS DE LA FSM */
typedef enum {                                              /* LISTA DE ESTADOS */
    STATE_IDLE,             /* REPOSO: ESPERA UN EVENTO SIN HACER NADA MAS (NO BLOQUEA) */
    STATE_TEMP_UPDATE,      /* CALCULA LA TEMPERATURA Y LA MUESTRA */
    STATE_TEMP_ALARM,       /* LA TEMPERATURA PASO EL LIMITE ALTO */
    STATE_TEMP_NORMAL,      /* LA TEMPERATURA VOLVIO A LO NORMAL */
    STATE_ERROR,            /* ESTADO INVALIDO (TRAMPA): SE RECUPERA HACIA STATE_IDLE */
    NUM_STATES              /* CENTINELA: CANTIDAD DE ESTADOS, SIRVE PARA VALIDAR EL RANGO */
} State_t;                                                  /* NOMBRE DEL TIPO */

/* EVENTOS DE LA FSM */
typedef enum {                                              /* LISTA DE EVENTOS */
    EV_NONE,                /* NO HA OCURRIDO NADA */
    EV_TEMP_READY           /* EL DMA YA LLENO 50 MUESTRAS NUEVAS */
} Event_t;                                                  /* NOMBRE DEL TIPO */

/* VARIABLES DE LA FSM */
State_t current_state = STATE_IDLE;         /* ESTADO ACTUAL, SIEMPRE INICIA EN REPOSO */
uint8_t state_entry_flag = 1U;              /* VALE 1 AL LLEGAR A UN ESTADO: SU ACCION [ENTER] CORRE UNA SOLA VEZ */

static int32_t temp_x10 = 0;                /* ULTIMA TEMPERATURA EN DECIMAS DE GRADO */
static bool temp_alarm = false;             /* true MIENTRAS LA TEMPERATURA ESTA ALTA */

static Event_t get_next_event(void);        /* CONVIERTE BANDERAS EN UN EVENTO */
static void    temp_show(void);             /* MUESTRA LA LECTURA EN LA LCD Y LA TERMINAL */

/* ================= INICIO ================= */
/* ---------------------------------------------------------------------------
 * app_init()
 * QUE HACE : Arranca la UART, la LCD y el LM35.
 * COMO     : serial_init(), lcd_init() (avisa si no esta) y lm35_init()
 *            (ADC + DMA + TIM2). Dibuja el titulo.
 * LA LLAMA : main(), una sola vez.
 * --------------------------------------------------------------------------- */
void app_init(void)                                         /* SE LLAMA UNA SOLA VEZ DESDE main() */
{
    serial_init();                                           /* USART2 115200 8N1 PARA LOS MENSAJES */
    serial_send("\r\n\r\n===== ETAPA 4: TEMPERATURA CON EL LM35 =====\r\n"); /* MENSAJE DE BIENVENIDA */
    if (!lcd_init()) {                                       /* I2C1 (PB8/PB9) + ARRANQUE DEL HD44780 */
        serial_send("AVISO: LCD NO ENCONTRADA\r\n");        /* SI NO LA ENCUENTRO, AVISO Y SIGO */
    }
    lcd_show_cursor(false);                                  /* SIN CURSOR SUBRAYADO */
    lcd_write_line(0U, "TEMPERATURA (LM35)");                /* TITULO EN LA FILA 0 */
    lcd_write_line(1U, "MIDIENDO...");                       /* MIENTRAS LLEGAN LAS PRIMERAS 50 MUESTRAS */
    lm35_init();                                             /* ADC1 (PA0) + DMA2 STREAM0 + TIM2 A 100 Hz */
    current_state = STATE_IDLE;                              /* LA FSM ARRANCA EN REPOSO */
    state_entry_flag = 1U;                                   /* PARA QUE EL [ENTER] DE IDLE CORRA */
}

/* ================= MAQUINA DE ESTADOS ================= */
/* ---------------------------------------------------------------------------
 * app_loop()
 * QUE HACE : Una pasada de la FSM.
 * COMO     : Valida el estado y con un switch hace lo que toca. Solo STATE_IDLE
 *            consume eventos.
 * LA LLAMA : main(), dentro del while(1).
 * --------------------------------------------------------------------------- */
void app_loop(void)                                         /* SE LLAMA EN CADA VUELTA DEL while(1) */
{
    Event_t current_event = EV_NONE;        /* EVENTO QUE SE EVALUA EN ESTA PASADA */

    /* SAFEGUARD: VALIDA EL ESTADO ANTES DE USARLO, SI ESTA FUERA DE RANGO SE RECUPERA CON STATE_ERROR */
    if (current_state >= NUM_STATES) {                      /* ESTADO FUERA DE RANGO (MEMORIA DANADA) */
        current_state = STATE_ERROR;                        /* ME VOY AL ESTADO DE RECUPERACION */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
    }

    switch (current_state) {                                /* SEGUN EL ESTADO ACTUAL HAGO UNA COSA U OTRA */

    case STATE_IDLE: /* ESTADO DE REPOSO */
        if (state_entry_flag) {                             /* [ENTER]: AQUI NO HAY NADA QUE PREPARAR */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_event = get_next_event();                   /* [DO]: LEO LAS BANDERAS, A LO SUMO UN EVENTO */
        if (current_event == EV_TEMP_READY) {               /* LLEGARON 50 MUESTRAS NUEVAS */
            current_state = STATE_TEMP_UPDATE;              /* SIGUIENTE ESTADO: CALCULAR */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        break;

    case STATE_TEMP_UPDATE: /* CALCULAR Y MOSTRAR */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            temp_x10 = lm35_get_celsius_x10();              /* PROMEDIO DE LAS 50 MUESTRAS -> DECIMAS DE GRADO */
            temp_show();                                    /* LCD Y TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        if ((!temp_alarm) && (temp_x10 > TEMP_HIGH_X10)) {  /* NO HABIA ALARMA Y PASO DE 30.0 C? */
            current_state = STATE_TEMP_ALARM;               /* SIGUIENTE ESTADO: PRENDER LA ALARMA */
        }
        else if (temp_alarm && (temp_x10 < TEMP_NORMAL_X10)) { /* HABIA ALARMA Y BAJO DE 29.0 C? */
            current_state = STATE_TEMP_NORMAL;              /* SIGUIENTE ESTADO: APAGARLA */
        }
        else {                                              /* NADA CAMBIO */
            current_state = STATE_IDLE;                     /* VUELVO A ESPERAR */
        }
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_TEMP_ALARM: /* TEMPERATURA ALTA */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            temp_alarm = true;                              /* PRENDO LA ALARMA (DESPUES AQUI SE PRENDE EL VENTILADOR O UN LED) */
            lcd_write_line(3U, "!! TEMPERATURA ALTA");      /* FILA 3: AVISO */
            serial_send("ALARMA: TEMPERATURA ALTA\r\n");    /* AVISO POR LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_TEMP_NORMAL: /* TEMPERATURA NORMAL OTRA VEZ */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            temp_alarm = false;                             /* APAGO LA ALARMA */
            lcd_write_line(3U, "ESTADO: NORMAL");           /* FILA 3: TODO BIEN */
            serial_send("TEMPERATURA NORMAL OTRA VEZ\r\n"); /* AVISO POR LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_ERROR: /* ESTADO TRAMPA */
    default:          /* CUALQUIER VALOR RARO TAMBIEN CAE AQUI */
        serial_send("ERROR: ESTADO INVALIDO, VUELVO A REPOSO\r\n"); /* AVISO */
        current_state = STATE_IDLE;                         /* VUELVO A REPOSO */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;
    }
}

/* ================= EVENTOS ================= */
/* ---------------------------------------------------------------------------
 * get_next_event()
 * QUE HACE : Revisa las banderas y devuelve A LO SUMO un evento.
 * COMO     : Pregunta al LM35 si el DMA ya lleno las 50 muestras.
 * LA LLAMA : STATE_IDLE en app_loop().
 * --------------------------------------------------------------------------- */
static Event_t get_next_event(void)                         /* CONVIERTE BANDERAS EN UN EVENTO */
{
    if (lm35_take_ready()) {                                 /* LEE Y BAJA LA BANDERA QUE DEJO EL CALLBACK DEL DMA */
        return EV_TEMP_READY;                               /* HAY MUESTRAS NUEVAS */
    }
    return EV_NONE;                                         /* NO PASO NADA */
}

/* ================= PANTALLA ================= */
/* ---------------------------------------------------------------------------
 * temp_show()
 * QUE HACE : Muestra la temperatura, las cuentas y los mV.
 * COMO     : Parte las decimas en parte entera (/ 10) y decimal (% 10) para no
 *            usar float, arma las filas con snprintf y las manda a la LCD y a la
 *            terminal.
 * LA LLAMA : STATE_TEMP_UPDATE.
 * --------------------------------------------------------------------------- */
static void temp_show(void)                                 /* MUESTRA LA LECTURA */
{
    char line[LCD_COLS + 1U];                               /* TEXTO DE UNA FILA (20 + '\0') */
    char msg[48];                                           /* TEXTO PARA LA TERMINAL */
    unsigned int raw = (unsigned int)lm35_get_raw();        /* CUENTAS DEL ADC (0..4095) */
    long mv = (long)lm35_get_mv();                          /* MILIVOLTIOS */
    long whole = (long)(temp_x10 / 10);                     /* PARTE ENTERA: 249 / 10 = 24 */
    long tenth = (long)(temp_x10 % 10);                     /* DECIMA: 249 % 10 = 9 */

    (void)snprintf(line, sizeof line, "TEMP: %ld.%ld C", whole, tenth);      /* EJ: "TEMP: 24.9 C" */
    lcd_write_line(1U, line);                               /* FILA 1 */
    (void)snprintf(line, sizeof line, "ADC:%4u  %4ld mV", raw, mv);         /* EJ: "ADC: 310   249 mV" */
    lcd_write_line(2U, line);                               /* FILA 2 */
    if (!temp_alarm) {                                      /* SI NO HAY ALARMA... */
        lcd_write_line(3U, "ESTADO: NORMAL");               /* ...FILA 3 DICE NORMAL */
    }
    (void)snprintf(msg, sizeof msg, "TEMP %ld.%ld C  (ADC %u, %ld mV)\r\n", whole, tenth, raw, mv);
    serial_send(msg);                                       /* LA MISMA LECTURA POR LA TERMINAL */
}
