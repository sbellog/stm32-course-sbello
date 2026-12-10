/*
 * app.c - ETAPA 5: SENSOR DE LLAMA + BUZZER + LED ROJO DE INCENDIO
 * ORGANIZADO COMO UNA MAQUINA DE ESTADOS FINITOS (FSM), PATRON SWITCH-CASE.
 *
 * QUE SE PRUEBA:
 *   1. QUE LA EXTI DEL SENSOR DE LLAMA (PB5) AVISE CUANDO APARECE Y CUANDO SE
 *      APAGA EL FUEGO (SE PRUEBA CON UN ENCENDEDOR A UNOS 10-20 cm).
 *   2. CON FUEGO: EL BUZZER Y EL LED ROJO PARPADEAN JUNTOS CADA 250 ms
 *      (RITMO DEL TIM11) Y LA LCD Y LA TERMINAL MUESTRAN LA ALERTA.
 *   3. SIN FUEGO (200 ms SEGUIDOS): SE CALLA EL BUZZER Y SE APAGA EL LED.
 *   EL POTENCIOMETRO AZUL DEL MODULO AJUSTA LA SENSIBILIDAD: SI EL LED DEL
 *   MODULO SE QUEDA PRENDIDO SIN FUEGO, GIRARLO HASTA QUE SE APAGUE.
 *
 * TIMERS : TIM10 = LED (heartbeat), TIM11 = RITMO DEL BUZZER (250 ms).
 *
 * ===================== FSM ===================== *
 *
 * LA EXTI Y EL TIM11 SOLO LEVANTAN BANDERAS. EL CAMBIO DEL SENSOR SE ACEPTA
 * CUANDO LLEVA 200 ms QUIETO (sensors.c). EL INCENDIO VA PRIMERO EN
 * get_next_event() PORQUE ES LO MAS IMPORTANTE DE LA CASA.
 *
 *   Estado actual        Evento / condicion        Estado siguiente     Accion [ENTER]
 *   -------------------  ------------------------  -------------------  ------------------------------
 *   STATE_IDLE           EV_FLAME_CHANGE           STATE_FLAME_CHECK    -
 *   STATE_IDLE           EV_BLINK_TICK (fuego)     STATE_BLINK          -
 *   STATE_FLAME_CHECK    hay fuego y no habia      STATE_FIRE_START     leer PB5
 *   STATE_FLAME_CHECK    no hay fuego y habia      STATE_FIRE_END       leer PB5
 *   STATE_FLAME_CHECK    nada cambio               STATE_IDLE           leer PB5
 *   STATE_FIRE_START     (incondicional)           STATE_IDLE           prende buzzer, LED y alerta
 *   STATE_FIRE_END       (incondicional)           STATE_IDLE           apaga buzzer, LED y alerta
 *   STATE_BLINK          (incondicional)           STATE_IDLE           invierte buzzer y LED
 *   STATE_ERROR          (cualquiera)              STATE_IDLE           recuperacion
 */
#include <stdio.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "serial.h"
#include "lcd.h"
#include "sensors.h"
#include "alarm.h"
#include "leds.h"

/* ESTADOS DE LA FSM */
typedef enum {                                              /* LISTA DE ESTADOS */
    STATE_IDLE,             /* REPOSO: ESPERA UN EVENTO SIN HACER NADA MAS (NO BLOQUEA) */
    STATE_FLAME_CHECK,      /* LEE EL SENSOR Y DECIDE SI CAMBIO ALGO */
    STATE_FIRE_START,       /* EMPEZO UN INCENDIO */
    STATE_FIRE_END,         /* SE APAGO EL FUEGO */
    STATE_BLINK,            /* CAMBIA EL BUZZER Y EL LED (PARPADEO) */
    STATE_ERROR,            /* ESTADO INVALIDO (TRAMPA): SE RECUPERA HACIA STATE_IDLE */
    NUM_STATES              /* CENTINELA: CANTIDAD DE ESTADOS, SIRVE PARA VALIDAR EL RANGO */
} State_t;                                                  /* NOMBRE DEL TIPO */

/* EVENTOS DE LA FSM */
typedef enum {                                              /* LISTA DE EVENTOS */
    EV_NONE,                /* NO HA OCURRIDO NADA */
    EV_FLAME_CHANGE,        /* EL SENSOR DE LLAMA CAMBIO Y YA ESTA QUIETO */
    EV_BLINK_TICK           /* EL TIM11 AVISO (CADA 250 ms) */
} Event_t;                                                  /* NOMBRE DEL TIPO */

/* VARIABLES DE LA FSM */
State_t current_state = STATE_IDLE;         /* ESTADO ACTUAL, SIEMPRE INICIA EN REPOSO */
uint8_t state_entry_flag = 1U;              /* VALE 1 AL LLEGAR A UN ESTADO: SU ACCION [ENTER] CORRE UNA SOLA VEZ */

static bool fire_on = false;                /* true MIENTRAS HAY INCENDIO */
static bool blink_on = false;               /* EN QUE PARTE DEL PARPADEO VOY (PRENDIDO O APAGADO) */

static Event_t get_next_event(void);        /* CONVIERTE BANDERAS EN UN EVENTO */

/* ================= INICIO ================= */
/* ---------------------------------------------------------------------------
 * app_init()
 * QUE HACE : Arranca la UART, la LCD, los LEDs, el buzzer y el sensor de llama.
 * COMO     : serial_init(), lcd_init(), leds_init() (todo apagado), alarm_init()
 *            (PA8 + TIM11) y sensors_init() (PB5 con EXTI en los dos flancos).
 * LA LLAMA : main(), una sola vez.
 * --------------------------------------------------------------------------- */
void app_init(void)                                         /* SE LLAMA UNA SOLA VEZ DESDE main() */
{
    serial_init();                                           /* USART2 115200 8N1 PARA LOS MENSAJES */
    serial_send("\r\n\r\n===== ETAPA 5: SENSOR DE LLAMA + BUZZER =====\r\n"); /* MENSAJE DE BIENVENIDA */
    if (!lcd_init()) {                                       /* I2C1 (PB8/PB9) + ARRANQUE DEL HD44780 */
        serial_send("AVISO: LCD NO ENCONTRADA\r\n");        /* SI NO LA ENCUENTRO, AVISO Y SIGO */
    }
    lcd_show_cursor(false);                                  /* SIN CURSOR SUBRAYADO */
    lcd_write_line(0U, "SENSOR DE LLAMA");                   /* TITULO EN LA FILA 0 */
    lcd_write_line(1U, "ESTADO: SIN FUEGO");                 /* FILA 1: COMO ARRANCA */
    leds_init();                                             /* PC6, PC7, PC8, PC10, PC11 SALIDAS APAGADAS */
    alarm_init();                                            /* PA8 (BUZZER) APAGADO Y TIM11 CADA 250 ms */
    sensors_init();                                          /* PB5 CON EXTI EN LOS DOS FLANCOS */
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
    bool flame_now = false;                 /* LO QUE LEE EL SENSOR EN ESTE MOMENTO */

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
        if (current_event == EV_FLAME_CHANGE) {             /* EL SENSOR CAMBIO */
            current_state = STATE_FLAME_CHECK;              /* SIGUIENTE ESTADO: VER QUE PASO */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        else if ((current_event == EV_BLINK_TICK) && fire_on) { /* PASARON 250 ms Y HAY INCENDIO */
            current_state = STATE_BLINK;                    /* SIGUIENTE ESTADO: PARPADEAR */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        break;

    case STATE_FLAME_CHECK: /* LEER EL SENSOR */
        flame_now = sensors_flame_detected();               /* PB5 = 0 -> HAY FUEGO */
        state_entry_flag = 0U;                              /* [ENTER] YA CORRIO */
        if (flame_now && (!fire_on)) {                      /* HAY FUEGO Y ANTES NO HABIA */
            current_state = STATE_FIRE_START;               /* SIGUIENTE ESTADO: EMPEZO EL INCENDIO */
        }
        else if ((!flame_now) && fire_on) {                 /* NO HAY FUEGO Y ANTES HABIA */
            current_state = STATE_FIRE_END;                 /* SIGUIENTE ESTADO: SE APAGO */
        }
        else {                                              /* SIGUE IGUAL (FUE UN REBOTE) */
            current_state = STATE_IDLE;                     /* VUELVO A ESPERAR */
        }
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_FIRE_START: /* EMPEZO EL INCENDIO */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            fire_on = true;                                 /* HAY INCENDIO */
            blink_on = true;                                /* EMPIEZO CON TODO PRENDIDO */
            alarm_buzzer_set(true);                         /* SUENA EL BUZZER */
            leds_fire_set(true);                            /* PRENDE EL LED ROJO */
            lcd_write_line(1U, "!!!  INCENDIO  !!!");       /* FILA 1: ALERTA */
            lcd_write_line(2U, "EVACUAR LA CASA");          /* FILA 2 (DESPUES AQUI SE ABRE LA PUERTA) */
            serial_send("ALERTA: INCENDIO\r\n");            /* AVISO POR LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_FIRE_END: /* SE APAGO EL FUEGO */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            fire_on = false;                                /* YA NO HAY INCENDIO */
            alarm_buzzer_set(false);                        /* CALLO EL BUZZER */
            leds_fire_set(false);                           /* APAGO EL LED ROJO */
            lcd_write_line(1U, "ESTADO: SIN FUEGO");        /* FILA 1: TODO BIEN */
            lcd_write_line(2U, "");                         /* BORRO LA FILA 2 */
            serial_send("FUEGO APAGADO\r\n");               /* AVISO POR LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_BLINK: /* PARPADEO DEL INCENDIO */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            blink_on = !blink_on;                           /* SI ESTABA PRENDIDO LO APAGO Y AL REVES */
            alarm_buzzer_set(blink_on);                     /* EL BUZZER... */
            leds_fire_set(blink_on);                        /* ...Y EL LED ROJO VAN JUNTOS */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_ERROR: /* ESTADO TRAMPA */
    default:          /* CUALQUIER VALOR RARO TAMBIEN CAE AQUI */
        serial_send("ERROR: ESTADO INVALIDO, VUELVO A REPOSO\r\n"); /* AVISO */
        current_state = STATE_FLAME_CHECK;                  /* VUELVO A LEER EL SENSOR PARA QUEDAR EN EL ESTADO CORRECTO */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;
    }
}

/* ================= EVENTOS ================= */
/* ---------------------------------------------------------------------------
 * get_next_event()
 * QUE HACE : Revisa las banderas y devuelve A LO SUMO un evento.
 * COMO     : Primero el sensor de llama (lo mas importante) y despues el ritmo
 *            del TIM11.
 * LA LLAMA : STATE_IDLE en app_loop().
 * --------------------------------------------------------------------------- */
static Event_t get_next_event(void)                         /* CONVIERTE BANDERAS EN UN EVENTO */
{
    if (sensors_take_flame_change()) {                       /* LA EXTI AVISO Y YA PASARON 200 ms QUIETO */
        return EV_FLAME_CHANGE;                             /* PRIORIDAD 1: EL FUEGO */
    }
    if (alarm_take_tick()) {                                 /* LEE Y BAJA LA BANDERA QUE DEJO EL TIM11 */
        return EV_BLINK_TICK;                               /* PRIORIDAD 2 */
    }
    return EV_NONE;                                         /* NO PASO NADA */
}
