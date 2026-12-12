/*
 * app.c - ETAPA 8: SERVOS DE LAS PUERTAS Y LA VENTANA (PWM DEL TIM3)
 * ORGANIZADO COMO UNA MAQUINA DE ESTADOS FINITOS (FSM), PATRON SWITCH-CASE.
 *
 * QUE SE PRUEBA:
 *   1. QUE EL TIM3 SAQUE EL PWM DE 50 Hz Y CADA SERVO SE MUEVA.
 *   2. CALIBRAR CADA SERVO: ENCONTRAR EL PULSO DE "CERRADO" Y DE "ABIERTO" DE
 *      SU PUERTA O VENTANA (LUEGO SE ESCRIBEN EN LAS TABLAS DE servo.c).
 *
 * TECLAS:
 *   1, 2, 3, 4 = ESCOGER SERVO (1 PUERTA PRINCIPAL, 2 HAB 1, 3 HAB 2, 4 VENTANA)
 *   A = ABRIR (PULSO DE "ABIERTO" DE LA TABLA)    B = CERRAR (PULSO DE "CERRADO")
 *   C = +100 us (GIRA UN POQUITO)                 D = -100 us (GIRA AL OTRO LADO)
 *   # = AL CENTRO (1500 us)
 *   LA LCD Y LA TERMINAL MUESTRAN EL PULSO; ESE NUMERO ES EL QUE SE ANOTA.
 *
 * TIMERS : TIM10 = LED LD2, TIM9 = BARRIDO DEL TECLADO (2 ms), TIM3 = PWM DE
 *          LOS SERVOS (50 Hz, SIN INTERRUPCION: LO HACE EL HARDWARE).
 *
 * ===================== FSM ===================== *
 *
 *   Estado actual        Evento / condicion        Estado siguiente     Accion [ENTER]
 *   -------------------  ------------------------  -------------------  ------------------------------
 *   STATE_IDLE           EV_KEYPAD_TICK            STATE_KEYPAD_SCAN    -
 *   STATE_KEYPAD_SCAN    hay tecla nueva           STATE_KEY_PRESSED    un paso del barrido
 *   STATE_KEYPAD_SCAN    no hay tecla              STATE_IDLE           un paso del barrido
 *   STATE_KEY_PRESSED    (incondicional)           STATE_SHOW_SCREEN    escoger / mover el servo
 *   STATE_SHOW_SCREEN    (incondicional)           STATE_IDLE           dibujar servo y pulso
 *   STATE_ERROR          (cualquiera)              STATE_SHOW_SCREEN    recuperacion
 */
#include <stdio.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "serial.h"
#include "lcd.h"
#include "keypad.h"
#include "servo.h"

#define STEP_US         100U        /* CUANTO CAMBIA EL PULSO CON C Y D */
#define CENTER_US       1500U       /* PULSO DEL CENTRO */

/* ESTADOS DE LA FSM */
typedef enum {                                              /* LISTA DE ESTADOS */
    STATE_IDLE,             /* REPOSO: ESPERA UN EVENTO SIN HACER NADA MAS (NO BLOQUEA) */
    STATE_KEYPAD_SCAN,      /* UN PASO DEL BARRIDO DEL TECLADO */
    STATE_KEY_PRESSED,      /* ATIENDE LA TECLA */
    STATE_SHOW_SCREEN,      /* DIBUJA LA PANTALLA */
    STATE_ERROR,            /* ESTADO INVALIDO (TRAMPA): SE RECUPERA */
    NUM_STATES              /* CENTINELA: CANTIDAD DE ESTADOS, SIRVE PARA VALIDAR EL RANGO */
} State_t;                                                  /* NOMBRE DEL TIPO */

/* EVENTOS DE LA FSM */
typedef enum {                                              /* LISTA DE EVENTOS */
    EV_NONE,                /* NO HA OCURRIDO NADA */
    EV_KEYPAD_TICK          /* EL TIM9 AVISO: TOCA LEER UNA FILA DEL TECLADO */
} Event_t;                                                  /* NOMBRE DEL TIPO */

/* VARIABLES DE LA FSM */
State_t current_state = STATE_IDLE;         /* ESTADO ACTUAL, SIEMPRE INICIA EN REPOSO */
uint8_t state_entry_flag = 1U;              /* VALE 1 AL LLEGAR A UN ESTADO: SU ACCION [ENTER] CORRE UNA SOLA VEZ */

static servo_t selected = SERVO_DOOR_MAIN;  /* SERVO QUE SE ESTA PROBANDO */
static char last_key = KEYPAD_NO_KEY;       /* ULTIMA TECLA */
static const char * const servo_name[NUM_SERVOS] = {"PUERTA PRINCIPAL", "PUERTA HAB 1", "PUERTA HAB 2", "VENTANA"}; /* NOMBRES */

static Event_t get_next_event(void);        /* CONVIERTE BANDERAS EN UN EVENTO */
static void    key_handle(char key);        /* HACE LO QUE TOCA CON UNA TECLA */
static void    screen_draw(void);           /* DIBUJA SERVO Y PULSO EN LA LCD Y LA TERMINAL */

/* ================= INICIO ================= */
/* ---------------------------------------------------------------------------
 * app_init()
 * QUE HACE : Arranca la UART, la LCD, el teclado y los servos.
 * COMO     : serial_init(), lcd_init(), keypad_init() (TIM9) y servo_init()
 *            (TIM3 a 50 Hz, los 4 servos en "cerrado"). Deja la FSM en
 *            STATE_SHOW_SCREEN para que dibuje.
 * LA LLAMA : main(), una sola vez.
 * --------------------------------------------------------------------------- */
void app_init(void)                                         /* SE LLAMA UNA SOLA VEZ DESDE main() */
{
    serial_init();                                           /* USART2 115200 8N1 PARA LOS MENSAJES */
    serial_send("\r\n\r\n===== ETAPA 8: SERVOS =====\r\n");  /* MENSAJE DE BIENVENIDA */
    serial_send("1-4 SERVO, A ABRIR, B CERRAR, C +100 us, D -100 us, # CENTRO\r\n"); /* INSTRUCCIONES */
    if (!lcd_init()) {                                       /* I2C1 (PB8/PB9) + ARRANQUE DEL HD44780 */
        serial_send("AVISO: LCD NO ENCONTRADA\r\n");        /* SI NO LA ENCUENTRO, AVISO Y SIGO */
    }
    lcd_show_cursor(false);                                  /* SIN CURSOR SUBRAYADO */
    keypad_init();                                           /* FILAS PC0..PC3, COLUMNAS PB13, PB14, PB15, PB1 Y TIM9 CADA 2 ms */
    servo_init();                                            /* TIM3: PA6, PA7, PB0, PC9 A 50 Hz, TODOS EN "CERRADO" */
    current_state = STATE_SHOW_SCREEN;                       /* LO PRIMERO ES DIBUJAR */
    state_entry_flag = 1U;                                   /* PARA QUE SU [ENTER] CORRA */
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
    char key = KEYPAD_NO_KEY;               /* TECLA QUE DEVUELVE EL BARRIDO */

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
        if (current_event == EV_KEYPAD_TICK) {              /* PASARON 2 ms */
            current_state = STATE_KEYPAD_SCAN;              /* SIGUIENTE ESTADO: LEER UNA FILA */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        break;

    case STATE_KEYPAD_SCAN: /* UN PASO DEL BARRIDO */
        key = keypad_scan_step();                           /* LEO UNA FILA Y PASO A LA SIGUIENTE */
        state_entry_flag = 0U;                              /* [ENTER] YA CORRIO */
        if (key != KEYPAD_NO_KEY) {                         /* SALIO UNA TECLA NUEVA (YA SIN REBOTE)? */
            last_key = key;                                 /* LA GUARDO PARA EL SIGUIENTE ESTADO */
            current_state = STATE_KEY_PRESSED;              /* SIGUIENTE ESTADO: ATENDERLA */
        }
        else {                                              /* NO HAY NADA NUEVO */
            current_state = STATE_IDLE;                     /* VUELVO A ESPERAR */
        }
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_KEY_PRESSED: /* ATENDER LA TECLA */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            key_handle(last_key);                           /* ESCOJO O MUEVO EL SERVO */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_SHOW_SCREEN;                  /* TRANSICION INCONDICIONAL: REDIBUJAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_SHOW_SCREEN: /* DIBUJAR */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            screen_draw();                                  /* SERVO ESCOGIDO Y SU PULSO */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_ERROR: /* ESTADO TRAMPA */
    default:          /* CUALQUIER VALOR RARO TAMBIEN CAE AQUI */
        serial_send("ERROR: ESTADO INVALIDO\r\n");          /* AVISO */
        current_state = STATE_SHOW_SCREEN;                  /* VUELVO A DIBUJAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;
    }
}

/* ================= EVENTOS ================= */
/* ---------------------------------------------------------------------------
 * get_next_event()
 * QUE HACE : Revisa las banderas y devuelve A LO SUMO un evento.
 * COMO     : Solo el teclado (bandera del TIM9). El PWM no necesita eventos.
 * LA LLAMA : STATE_IDLE en app_loop().
 * --------------------------------------------------------------------------- */
static Event_t get_next_event(void)                         /* CONVIERTE BANDERAS EN UN EVENTO */
{
    if (keypad_take_tick()) {                                /* LEE Y BAJA LA BANDERA QUE DEJO EL TIM9 */
        return EV_KEYPAD_TICK;
    }
    return EV_NONE;                                          /* NO PASO NADA */
}

/* ================= TECLAS ================= */
/* ---------------------------------------------------------------------------
 * key_handle()
 * QUE HACE : Hace lo que toca con una tecla.
 * COMO     : 1-4 escoge el servo; A abre y B cierra (valores de la tabla de
 *            servo.c); C y D suman o restan 100 us al pulso; # lo centra.
 * LA LLAMA : STATE_KEY_PRESSED.
 * --------------------------------------------------------------------------- */
static void key_handle(char key)                            /* TECLA */
{
    uint16_t us = servo_get_us(selected);                    /* PULSO ACTUAL DEL SERVO ESCOGIDO */

    if ((key >= '1') && (key <= '4')) {                      /* ESCOGER SERVO */
        selected = (servo_t)(key - '1');                     /* '1' -> 0 (PUERTA PRINCIPAL) ... '4' -> 3 (VENTANA) */
    }
    else if (key == 'A') {                                   /* ABRIR */
        servo_open(selected);
    }
    else if (key == 'B') {                                   /* CERRAR */
        servo_close(selected);
    }
    else if (key == 'C') {                                   /* +100 us */
        servo_set_us(selected, (uint16_t)(us + STEP_US));    /* servo_set_us NO DEJA PASAR DE 2500 */
    }
    else if (key == 'D') {                                   /* -100 us */
        servo_set_us(selected, (us > STEP_US) ? (uint16_t)(us - STEP_US) : 0U); /* servo_set_us NO DEJA BAJAR DE 500 */
    }
    else if (key == '#') {                                   /* CENTRO */
        servo_set_us(selected, CENTER_US);
    }
}

/* ================= PANTALLA ================= */
/* ---------------------------------------------------------------------------
 * screen_draw()
 * QUE HACE : Muestra que servo se esta probando y su pulso.
 * COMO     : Escribe las 4 filas de la LCD y una linea en la terminal.
 * LA LLAMA : STATE_SHOW_SCREEN.
 * --------------------------------------------------------------------------- */
static void screen_draw(void)                               /* DIBUJA */
{
    char line[LCD_COLS + 1U];                                /* TEXTO DE UNA FILA (20 + '\0') */
    char msg[48];                                            /* TEXTO PARA LA TERMINAL */

    (void)snprintf(line, sizeof line, "SERVO %u", (unsigned int)selected + 1U);
    lcd_write_line(0U, line);                                /* FILA 0: NUMERO DEL SERVO */
    lcd_write_line(1U, servo_name[selected]);                /* FILA 1: QUE MUEVE */
    (void)snprintf(line, sizeof line, "PULSO: %u us", (unsigned int)servo_get_us(selected));
    lcd_write_line(2U, line);                                /* FILA 2: PULSO ACTUAL (EJ: "PULSO: 1500 us") */
    lcd_write_line(3U, "A/B=ABR/CER C+ D- #");               /* FILA 3: AYUDA */
    (void)snprintf(msg, sizeof msg, "SERVO %u (%s): %u us\r\n", (unsigned int)selected + 1U,
                   servo_name[selected], (unsigned int)servo_get_us(selected));
    serial_send(msg);                                        /* EJ: "SERVO 1 (PUERTA PRINCIPAL): 1500 us" */
}
