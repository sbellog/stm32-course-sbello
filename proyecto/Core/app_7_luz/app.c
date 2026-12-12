/*
 * app.c - ETAPA 7: FOTORESISTENCIA (LDR) + LUCES BLANCAS DE ADENTRO
 * ORGANIZADO COMO UNA MAQUINA DE ESTADOS FINITOS (FSM), PATRON SWITCH-CASE.
 *
 * QUE SE PRUEBA:
 *   1. QUE LA EXTI DE LA LDR (PB10) AVISE CUANDO SE OSCURECE Y CUANDO VUELVE
 *      LA LUZ (SE PRUEBA TAPANDO LA LDR CON UN DEDO Y DESTAPANDOLA).
 *   2. OSCURO (1 s SEGUIDO): SE PRENDEN LAS TRES LUCES BLANCAS (PB6, PA11 Y
 *      PA12, CADA UNA CON SU 2N2222) Y LA LCD Y LA TERMINAL LO MUESTRAN.
 *   3. CON LUZ (1 s SEGUIDO): SE APAGAN LAS LUCES.
 *   EL POTENCIOMETRO AZUL DEL MODULO AJUSTA CON CUANTA LUZ CAMBIA: CON LA LUZ
 *   DEL CUARTO EL LED DEL MODULO DEBE ESTAR PRENDIDO, Y AL TAPAR LA LDR SE
 *   DEBE APAGAR. SI NO, GIRARLO HASTA QUE PASE.
 *   (EN LA CASA ESTO SOLO MANDA SOBRE LAS LUCES EN EL MODO 3 = AUTOMATICO.)
 *
 * TIMERS : TIM10 = LED LD2 (heartbeat).
 *
 * ===================== FSM ===================== *
 *
 * LA EXTI SOLO LEVANTA UNA BANDERA. EL CAMBIO SE ACEPTA CUANDO LLEVA 1 s
 * QUIETO (sensors.c), Y LA FSM LEE EL PIN EN STATE_LIGHT_CHECK.
 *
 *   Estado actual        Evento / condicion        Estado siguiente     Accion [ENTER]
 *   -------------------  ------------------------  -------------------  ------------------------------
 *   STATE_IDLE           EV_LIGHT_CHANGE           STATE_LIGHT_CHECK    -
 *   STATE_LIGHT_CHECK    oscuro y luces apagadas   STATE_NIGHT          leer PB10
 *   STATE_LIGHT_CHECK    hay luz y luces prendidas STATE_DAY            leer PB10
 *   STATE_LIGHT_CHECK    nada cambio               STATE_IDLE           leer PB10
 *   STATE_NIGHT          (incondicional)           STATE_IDLE           prende las luces blancas
 *   STATE_DAY            (incondicional)           STATE_IDLE           apaga las luces blancas
 *   STATE_ERROR          (cualquiera)              STATE_LIGHT_CHECK    recuperacion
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
    STATE_LIGHT_CHECK,      /* LEE LA LDR Y DECIDE SI CAMBIO ALGO */
    STATE_NIGHT,            /* SE OSCURECIO: PRENDER LUCES */
    STATE_DAY,              /* VOLVIO LA LUZ: APAGAR LUCES */
    STATE_ERROR,            /* ESTADO INVALIDO (TRAMPA): SE RECUPERA */
    NUM_STATES              /* CENTINELA: CANTIDAD DE ESTADOS, SIRVE PARA VALIDAR EL RANGO */
} State_t;                                                  /* NOMBRE DEL TIPO */

/* EVENTOS DE LA FSM */
typedef enum {                                              /* LISTA DE EVENTOS */
    EV_NONE,                /* NO HA OCURRIDO NADA */
    EV_LIGHT_CHANGE         /* LA LDR CAMBIO Y YA ESTA QUIETA */
} Event_t;                                                  /* NOMBRE DEL TIPO */

/* VARIABLES DE LA FSM */
State_t current_state = STATE_IDLE;         /* ESTADO ACTUAL, SIEMPRE INICIA EN REPOSO */
uint8_t state_entry_flag = 1U;              /* VALE 1 AL LLEGAR A UN ESTADO: SU ACCION [ENTER] CORRE UNA SOLA VEZ */

static bool lights_on = false;              /* true MIENTRAS LAS LUCES BLANCAS ESTAN PRENDIDAS */

static Event_t get_next_event(void);        /* CONVIERTE BANDERAS EN UN EVENTO */

/* ================= INICIO ================= */
/* ---------------------------------------------------------------------------
 * app_init()
 * QUE HACE : Arranca la UART, la LCD, los LEDs y los sensores.
 * COMO     : serial_init(), lcd_init(), leds_init() (luces apagadas) y
 *            sensors_init() (PB10 con EXTI en los dos flancos, y los otros dos).
 * LA LLAMA : main(), una sola vez.
 * --------------------------------------------------------------------------- */
void app_init(void)                                         /* SE LLAMA UNA SOLA VEZ DESDE main() */
{
    serial_init();                                           /* USART2 115200 8N1 PARA LOS MENSAJES */
    serial_send("\r\n\r\n===== ETAPA 7: LDR Y LUCES BLANCAS =====\r\n"); /* MENSAJE DE BIENVENIDA */
    if (!lcd_init()) {                                       /* I2C1 (PB8/PB9) + ARRANQUE DEL HD44780 */
        serial_send("AVISO: LCD NO ENCONTRADA\r\n");        /* SI NO LA ENCUENTRO, AVISO Y SIGO */
    }
    lcd_show_cursor(false);                                  /* SIN CURSOR SUBRAYADO */
    lcd_write_line(0U, "LDR Y LUCES");                       /* TITULO EN LA FILA 0 */
    lcd_write_line(1U, "AFUERA: DIA");                       /* FILA 1: COMO ARRANCA (LA PRIMERA LECTURA LLEGA EN 1 s) */
    lcd_write_line(2U, "LUCES: OFF");                        /* FILA 2: LUCES APAGADAS */
    lcd_write_line(3U, "TAPE LA LDR");                       /* FILA 3: QUE HACER PARA PROBAR */
    leds_init();                                             /* LEDS COMO SALIDAS, TODO APAGADO (LUCES EN 0) */
    sensors_init();                                          /* PB10 (LDR), PD2 (LLUVIA) Y PB5 (LLAMA) CON EXTI */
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
    bool dark_now = false;                  /* LO QUE LEE LA LDR EN ESTE MOMENTO */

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
        if (current_event == EV_LIGHT_CHANGE) {             /* LA LDR CAMBIO */
            current_state = STATE_LIGHT_CHECK;              /* SIGUIENTE ESTADO: VER QUE PASO */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        break;

    case STATE_LIGHT_CHECK: /* LEER LA LDR */
        dark_now = sensors_is_dark();                       /* PB10 = 1 -> OSCURO */
        state_entry_flag = 0U;                              /* [ENTER] YA CORRIO */
        if (dark_now && (!lights_on)) {                     /* OSCURO Y LAS LUCES ESTAN APAGADAS */
            current_state = STATE_NIGHT;                    /* SIGUIENTE ESTADO: PRENDER */
        }
        else if ((!dark_now) && lights_on) {                /* HAY LUZ Y LAS LUCES ESTAN PRENDIDAS */
            current_state = STATE_DAY;                      /* SIGUIENTE ESTADO: APAGAR */
        }
        else {                                              /* SIGUE IGUAL (UNA SOMBRA QUE PASO) */
            current_state = STATE_IDLE;                     /* VUELVO A ESPERAR */
        }
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_NIGHT: /* SE OSCURECIO */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            lights_on = true;                               /* LAS LUCES QUEDAN PRENDIDAS */
            leds_white_set(true);                           /* LOS TRES PINES EN 1: CADA 2N2222 CONDUCE Y PRENDE SU LED */
            lcd_write_line(1U, "AFUERA: NOCHE");            /* FILA 1: ESTA OSCURO */
            lcd_write_line(2U, "LUCES: ON");                /* FILA 2: LUCES PRENDIDAS */
            serial_send("OSCURO: LUCES PRENDIDAS\r\n");     /* AVISO POR LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_DAY: /* VOLVIO LA LUZ */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            lights_on = false;                              /* LAS LUCES QUEDAN APAGADAS */
            leds_white_set(false);                          /* LOS TRES PINES EN 0: LOS 2N2222 NO CONDUCEN Y SE APAGAN */
            lcd_write_line(1U, "AFUERA: DIA");              /* FILA 1: HAY LUZ */
            lcd_write_line(2U, "LUCES: OFF");               /* FILA 2: LUCES APAGADAS */
            serial_send("HAY LUZ: LUCES APAGADAS\r\n");     /* AVISO POR LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_ERROR: /* ESTADO TRAMPA */
    default:          /* CUALQUIER VALOR RARO TAMBIEN CAE AQUI */
        serial_send("ERROR: ESTADO INVALIDO, VUELVO A LEER LA LDR\r\n"); /* AVISO */
        current_state = STATE_LIGHT_CHECK;                  /* LEO LA LDR PARA QUEDAR EN EL ESTADO CORRECTO */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;
    }
}

/* ================= EVENTOS ================= */
/* ---------------------------------------------------------------------------
 * get_next_event()
 * QUE HACE : Revisa las banderas y devuelve A LO SUMO un evento.
 * COMO     : Pregunta al modulo de sensores si la LDR cambio (ya quieta 1 s).
 * LA LLAMA : STATE_IDLE en app_loop().
 * --------------------------------------------------------------------------- */
static Event_t get_next_event(void)                         /* CONVIERTE BANDERAS EN UN EVENTO */
{
    if (sensors_take_light_change()) {                       /* LA EXTI AVISO Y YA PASO 1 s QUIETA */
        return EV_LIGHT_CHANGE;
    }
    return EV_NONE;                                          /* NO PASO NADA */
}
