/*
 * app.c - ETAPA 6: SENSOR DE LLUVIA + LED AZUL DE AFUERA
 * ORGANIZADO COMO UNA MAQUINA DE ESTADOS FINITOS (FSM), PATRON SWITCH-CASE.
 *
 * QUE SE PRUEBA:
 *   1. QUE LA EXTI DEL SENSOR DE LLUVIA (PD2) AVISE CUANDO LA PLACA SE MOJA Y
 *      CUANDO SE SECA (SE PRUEBA CON UNOS DEDOS HUMEDOS O UNAS GOTAS DE AGUA).
 *   2. CON LLUVIA: SE PRENDE EL LED AZUL DE AFUERA (PC11) Y LA LCD Y LA
 *      TERMINAL MUESTRAN LA ALERTA. (EN LA CASA, ADEMAS, SE CIERRAN LA PUERTA
 *      PRINCIPAL Y LA VENTANA.)
 *   3. SIN LLUVIA (200 ms SEGUIDOS): SE APAGA EL LED Y SE QUITA LA ALERTA.
 *   EL POTENCIOMETRO AZUL DEL MODULO AJUSTA LA SENSIBILIDAD: SI EL LED DEL
 *   MODULO SE PRENDE CON LA PLACA SECA, GIRARLO HASTA QUE SE APAGUE.
 *
 * TIMERS : TIM10 = LED LD2 (heartbeat).
 *
 * ===================== FSM ===================== *
 *
 * LA EXTI SOLO LEVANTA UNA BANDERA. EL CAMBIO SE ACEPTA CUANDO LLEVA 200 ms
 * QUIETO (sensors.c), Y LA FSM LEE EL PIN EN STATE_RAIN_CHECK.
 *
 *   Estado actual        Evento / condicion        Estado siguiente     Accion [ENTER]
 *   -------------------  ------------------------  -------------------  ------------------------------
 *   STATE_IDLE           EV_RAIN_CHANGE            STATE_RAIN_CHECK     -
 *   STATE_RAIN_CHECK     llueve y no llovia        STATE_RAIN_START     leer PD2
 *   STATE_RAIN_CHECK     no llueve y llovia        STATE_RAIN_END       leer PD2
 *   STATE_RAIN_CHECK     nada cambio               STATE_IDLE           leer PD2
 *   STATE_RAIN_START     (incondicional)           STATE_IDLE           prende LED azul y alerta
 *   STATE_RAIN_END       (incondicional)           STATE_IDLE           apaga LED azul y alerta
 *   STATE_ERROR          (cualquiera)              STATE_RAIN_CHECK     recuperacion
 */
#include <stdio.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "serial.h"
#include "lcd.h"
#include "sensors.h"
#include "leds.h"

/* ESTADOS DE LA FSM */
typedef enum {                                              /* LISTA DE ESTADOS */
    STATE_IDLE,             /* REPOSO: ESPERA UN EVENTO SIN HACER NADA MAS (NO BLOQUEA) */
    STATE_RAIN_CHECK,       /* LEE EL SENSOR Y DECIDE SI CAMBIO ALGO */
    STATE_RAIN_START,       /* EMPEZO A LLOVER */
    STATE_RAIN_END,         /* DEJO DE LLOVER */
    STATE_ERROR,            /* ESTADO INVALIDO (TRAMPA): SE RECUPERA */
    NUM_STATES              /* CENTINELA: CANTIDAD DE ESTADOS, SIRVE PARA VALIDAR EL RANGO */
} State_t;                                                  /* NOMBRE DEL TIPO */

/* EVENTOS DE LA FSM */
typedef enum {                                              /* LISTA DE EVENTOS */
    EV_NONE,                /* NO HA OCURRIDO NADA */
    EV_RAIN_CHANGE          /* EL SENSOR DE LLUVIA CAMBIO Y YA ESTA QUIETO */
} Event_t;                                                  /* NOMBRE DEL TIPO */

/* VARIABLES DE LA FSM */
State_t current_state = STATE_IDLE;         /* ESTADO ACTUAL, SIEMPRE INICIA EN REPOSO */
uint8_t state_entry_flag = 1U;              /* VALE 1 AL LLEGAR A UN ESTADO: SU ACCION [ENTER] CORRE UNA SOLA VEZ */

static bool rain_on = false;                /* true MIENTRAS ESTA LLOVIENDO */

static Event_t get_next_event(void);        /* CONVIERTE BANDERAS EN UN EVENTO */

/* ================= INICIO ================= */
/* ---------------------------------------------------------------------------
 * app_init()
 * QUE HACE : Arranca la UART, la LCD, los LEDs y los sensores.
 * COMO     : serial_init(), lcd_init(), leds_init() (todo apagado) y
 *            sensors_init() (PD2 y PB5 con EXTI en los dos flancos).
 * LA LLAMA : main(), una sola vez.
 * --------------------------------------------------------------------------- */
void app_init(void)                                         /* SE LLAMA UNA SOLA VEZ DESDE main() */
{
    serial_init();                                           /* USART2 115200 8N1 PARA LOS MENSAJES */
    serial_send("\r\n\r\n===== ETAPA 6: SENSOR DE LLUVIA =====\r\n"); /* MENSAJE DE BIENVENIDA */
    if (!lcd_init()) {                                       /* I2C1 (PB8/PB9) + ARRANQUE DEL HD44780 */
        serial_send("AVISO: LCD NO ENCONTRADA\r\n");        /* SI NO LA ENCUENTRO, AVISO Y SIGO */
    }
    lcd_show_cursor(false);                                  /* SIN CURSOR SUBRAYADO */
    lcd_write_line(0U, "SENSOR DE LLUVIA");                  /* TITULO EN LA FILA 0 */
    lcd_write_line(1U, "ESTADO: SECO");                      /* FILA 1: COMO ARRANCA */
    leds_init();                                             /* LEDS COMO SALIDAS, TODO APAGADO */
    sensors_init();                                          /* PD2 (LLUVIA) Y PB5 (LLAMA) CON EXTI */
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
    bool rain_now = false;                  /* LO QUE LEE EL SENSOR EN ESTE MOMENTO */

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
        if (current_event == EV_RAIN_CHANGE) {              /* EL SENSOR CAMBIO */
            current_state = STATE_RAIN_CHECK;               /* SIGUIENTE ESTADO: VER QUE PASO */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        break;

    case STATE_RAIN_CHECK: /* LEER EL SENSOR */
        rain_now = sensors_rain_detected();                 /* PD2 = 0 -> ESTA LLOVIENDO */
        state_entry_flag = 0U;                              /* [ENTER] YA CORRIO */
        if (rain_now && (!rain_on)) {                       /* LLUEVE Y ANTES NO */
            current_state = STATE_RAIN_START;               /* SIGUIENTE ESTADO: EMPEZO A LLOVER */
        }
        else if ((!rain_now) && rain_on) {                  /* NO LLUEVE Y ANTES SI */
            current_state = STATE_RAIN_END;                 /* SIGUIENTE ESTADO: DEJO DE LLOVER */
        }
        else {                                              /* SIGUE IGUAL (FUE UNA GOTA O UN REBOTE) */
            current_state = STATE_IDLE;                     /* VUELVO A ESPERAR */
        }
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_RAIN_START: /* EMPEZO A LLOVER */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            rain_on = true;                                 /* ESTA LLOVIENDO */
            leds_rain_set(true);                            /* PRENDO EL LED AZUL DE AFUERA */
            lcd_write_line(1U, "!!  LLUVIA  !!");           /* FILA 1: ALERTA */
            lcd_write_line(2U, "CERRAR PUERTA Y VENT");  /* FILA 2 (EN LA CASA SE CIERRAN SOLAS) */
            serial_send("ALERTA: LLUVIA\r\n");              /* AVISO POR LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_RAIN_END: /* DEJO DE LLOVER */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            rain_on = false;                                /* YA NO LLUEVE */
            leds_rain_set(false);                           /* APAGO EL LED AZUL */
            lcd_write_line(1U, "ESTADO: SECO");             /* FILA 1: TODO BIEN */
            lcd_write_line(2U, "");                         /* BORRO LA FILA 2 */
            serial_send("YA NO LLUEVE\r\n");                /* AVISO POR LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_ERROR: /* ESTADO TRAMPA */
    default:          /* CUALQUIER VALOR RARO TAMBIEN CAE AQUI */
        serial_send("ERROR: ESTADO INVALIDO, VUELVO A LEER EL SENSOR\r\n"); /* AVISO */
        current_state = STATE_RAIN_CHECK;                   /* LEO EL SENSOR PARA QUEDAR EN EL ESTADO CORRECTO */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;
    }
}

/* ================= EVENTOS ================= */
/* ---------------------------------------------------------------------------
 * get_next_event()
 * QUE HACE : Revisa las banderas y devuelve A LO SUMO un evento.
 * COMO     : Pregunta al modulo de sensores si la lluvia cambio (ya sin rebote).
 * LA LLAMA : STATE_IDLE en app_loop().
 * --------------------------------------------------------------------------- */
static Event_t get_next_event(void)                         /* CONVIERTE BANDERAS EN UN EVENTO */
{
    if (sensors_take_rain_change()) {                        /* LA EXTI AVISO Y YA PASARON 200 ms QUIETO */
        return EV_RAIN_CHANGE;
    }
    return EV_NONE;                                          /* NO PASO NADA */
}
