/*
 * app.c - ETAPA 3: TECLADO 4x4 + CLAVE DE LA PUERTA PRINCIPAL
 * ORGANIZADO COMO UNA MAQUINA DE ESTADOS FINITOS (FSM), PATRON SWITCH-CASE.
 *
 * QUE SE PRUEBA:
 *   1. QUE CADA TECLA SE LEA BIEN: LA ULTIMA TECLA SALE EN LA FILA 3 DE LA LCD
 *      Y EN LA TERMINAL (SIRVE PARA REVISAR LOS 8 CABLES).
 *   2. LA CLAVE: SE ESCRIBEN NUMEROS (SALEN COMO ****), * BORRA EL ULTIMO
 *      NUMERO Y # CONFIRMA. LA CLAVE ES DE 4 NUMEROS: 2115. SI SE OPRIMEN
 *      MAS NUMEROS, NO SE AGREGAN (SE QUEDA EN 4 HASTA BORRAR CON *).
 *      - CLAVE BIEN  : "PUERTA ABIERTA" POR 3 s (MAS ADELANTE SE MUEVE EL SERVO).
 *      - CLAVE MAL   : "CLAVE INCORRECTA" Y SUMA UN INTENTO.
 *      - 3 INTENTOS  : SE ACTIVA LA ALARMA. SOLO SE APAGA CON LA CLAVE CORRECTA.
 *   3. EL LED RGB (CATODO COMUN, PC7 = R, PC8 = G, PC6 = B) MUESTRA EL RESULTADO:
 *      - VERDE    : CLAVE CORRECTA (DURANTE LOS 3 s DEL MENSAJE)
 *      - AMARILLO : CLAVE INCORRECTA (DURANTE LOS 3 s DEL MENSAJE)
 *      - MAGENTA  : ALARMA DE 3 INTENTOS (SE QUEDA HASTA PONER LA CLAVE CORRECTA)
 *   4. CON LA ALARMA DE 3 INTENTOS (POSIBLE INTRUSO) EL BUZZER HACE "BIP-BIP...
 *      PAUSA": DOS PITIDOS CORTOS Y 1.5 s DE SILENCIO, UNA Y OTRA VEZ. ES
 *      DISTINTO DEL INCENDIO (PITIDO RAPIDO Y CONTINUO), ASI SE SABE DE OIDO
 *      QUE ALARMA ES. SOLO SE CALLA CON LA CLAVE CORRECTA.
 *      - APAGADO  : ESPERANDO LA CLAVE
 *   LAS LETRAS A, B, C, D SOLO SE MUESTRAN (EL MENU VIENE EN OTRA ETAPA).
 *
 * TIMERS : TIM10 = LED (heartbeat), TIM9 = BARRIDO DEL TECLADO CADA 2 ms,
 *          TIM11 = RITMO DEL BUZZER DE LA ALARMA (250 ms).
 *
 * ===================== FSM ===================== *
 *
 * LA FSM DECIDE QUE PASA (POLITICA), keypad.c Y lcd.c HACEN EL COMO (HARDWARE).
 * LA INTERRUPCION DEL TIM9 SOLO LEVANTA UNA BANDERA, get_next_event() LA
 * CONVIERTE EN EV_KEYPAD_TICK Y EL BARRIDO SE HACE EN STATE_KEYPAD_SCAN.
 * EL TIEMPO DE LOS MENSAJES SE CUENTA CON HAL_GetTick() (SYSTICK DE 1 ms).
 *
 *   Estado actual         Evento / condicion      Estado siguiente       Accion [ENTER]
 *   --------------------  ----------------------  ---------------------  ---------------------------
 *   STATE_IDLE            EV_KEYPAD_TICK          STATE_KEYPAD_SCAN      -
 *   STATE_IDLE            EV_MESSAGE_TIMEOUT      STATE_SHOW_PROMPT      -
 *   STATE_IDLE            EV_BLINK_TICK (alarma)  STATE_ALARM_BEEP       -
 *   STATE_KEYPAD_SCAN     hay tecla nueva         STATE_KEY_PRESSED      keypad_scan_step()
 *   STATE_KEYPAD_SCAN     no hay tecla            STATE_IDLE             keypad_scan_step()
 *   STATE_KEY_PRESSED     tecla = #               STATE_CHECK_PASSWORD   mostrar la tecla
 *   STATE_KEY_PRESSED     otra tecla              STATE_SHOW_PROMPT      mostrar la tecla, editar clave
 *   STATE_CHECK_PASSWORD  clave bien              STATE_DOOR_OPEN        comparar
 *   STATE_CHECK_PASSWORD  clave mal, < 3 veces    STATE_WRONG_PASSWORD   comparar, intentos++
 *   STATE_CHECK_PASSWORD  clave mal, 3 veces      STATE_ALARM            comparar, intentos++
 *   STATE_DOOR_OPEN       (incondicional)         STATE_IDLE             mensaje 3 s, RGB verde, apaga alarma y buzzer
 *   STATE_WRONG_PASSWORD  (incondicional)         STATE_IDLE             mensaje 3 s, RGB amarillo
 *   STATE_ALARM           (incondicional)         STATE_IDLE             mensaje 3 s, RGB magenta, prende alarma y buzzer
 *   STATE_ALARM_BEEP      (incondicional)         STATE_IDLE             siguiente paso del "bip-bip... pausa"
 *   STATE_SHOW_PROMPT     (incondicional)         STATE_IDLE             dibuja la pantalla, RGB apagado o magenta
 *   STATE_ERROR           (cualquiera)            STATE_IDLE             recuperacion
 */
#include <stdio.h>
#include <string.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "serial.h"
#include "lcd.h"
#include "keypad.h"
#include "leds.h"
#include "alarm.h"

#define PASSWORD_LEN        4U      /* LA CLAVE ES DE 4 NUMEROS EXACTOS: NO DEJA ESCRIBIR MAS */
#define MAX_ATTEMPTS        3U      /* INTENTOS FALLIDOS ANTES DE LA ALARMA */
#define T_MESSAGE_MS        3000U   /* CUANTO DURA UN MENSAJE EN LA PANTALLA */

/* ESTADOS DE LA FSM */
typedef enum {                                              /* LISTA DE ESTADOS */
    STATE_IDLE,             /* REPOSO: ESPERA UN EVENTO SIN HACER NADA MAS (NO BLOQUEA) */
    STATE_KEYPAD_SCAN,      /* LEE UNA FILA DEL TECLADO */
    STATE_KEY_PRESSED,      /* ATIENDE LA TECLA QUE SE OPRIMIO */
    STATE_CHECK_PASSWORD,   /* COMPARA LO ESCRITO CON LA CLAVE */
    STATE_DOOR_OPEN,        /* CLAVE CORRECTA */
    STATE_WRONG_PASSWORD,   /* CLAVE INCORRECTA (TODAVIA QUEDAN INTENTOS) */
    STATE_ALARM,            /* SE ACABARON LOS INTENTOS */
    STATE_ALARM_BEEP,       /* AVANZA UN PASO EL RITMO DEL BUZZER MIENTRAS HAY ALARMA */
    STATE_SHOW_PROMPT,      /* DIBUJA LA PANTALLA NORMAL (PEDIR CLAVE) */
    STATE_ERROR,            /* ESTADO INVALIDO (TRAMPA): SE RECUPERA HACIA STATE_IDLE */
    NUM_STATES              /* CENTINELA: CANTIDAD DE ESTADOS, SIRVE PARA VALIDAR EL RANGO */
} State_t;                                                  /* NOMBRE DEL TIPO */

/* EVENTOS DE LA FSM */
typedef enum {                                              /* LISTA DE EVENTOS */
    EV_NONE,                /* NO HA OCURRIDO NADA */
    EV_KEYPAD_TICK,         /* EL TIM9 AVISO: TOCA LEER LA SIGUIENTE FILA */
    EV_MESSAGE_TIMEOUT,     /* YA SE MOSTRO UN MENSAJE POR 3 s */
    EV_BLINK_TICK           /* EL TIM11 AVISO (CADA 250 ms) */
} Event_t;                                                  /* NOMBRE DEL TIPO */

/* VARIABLES DE LA FSM */
State_t current_state = STATE_IDLE;         /* ESTADO ACTUAL, SIEMPRE INICIA EN REPOSO */
uint8_t state_entry_flag = 1U;              /* VALE 1 AL LLEGAR A UN ESTADO: SU ACCION [ENTER] CORRE UNA SOLA VEZ */

static char password[PASSWORD_LEN + 1U] = "2115";          /* CLAVE GUARDADA: 4 NUMEROS (+1 PARA EL '\0' DEL FINAL) */
static char typed[PASSWORD_LEN + 1U];                   /* LO QUE SE VA ESCRIBIENDO */
static uint8_t typed_len = 0U;                              /* CUANTOS NUMEROS SE HAN ESCRITO */
static uint8_t failed_attempts = 0U;                        /* INTENTOS FALLIDOS SEGUIDOS */
static bool alarm_on = false;                               /* true MIENTRAS LA ALARMA ESTA ACTIVA */
/* RITMO DE LA ALARMA DE INTRUSO: CADA CASILLA DURA 250 ms (UN AVISO DEL TIM11).
   1 = SUENA, 0 = CALLADO. EN TOTAL SON 8 CASILLAS = 2 s, Y SE REPITE:
       BIP (250) - SILENCIO (250) - BIP (250) - SILENCIO LARGO (1250)            */
#define INTRUDER_STEPS      8U      /* CASILLAS DEL RITMO */
static const bool intruder_pattern[INTRUDER_STEPS] = {true, false, true, false, false, false, false, false};
static uint8_t beep_step = 0U;                              /* EN QUE CASILLA DEL RITMO VOY */
static char last_key = KEYPAD_NO_KEY;                       /* ULTIMA TECLA QUE SE OPRIMIO */
static bool message_active = false;                         /* true MIENTRAS HAY UN MENSAJE DE 3 s EN PANTALLA */
static uint32_t message_start = 0U;                         /* CUANDO EMPEZO ESE MENSAJE (ms) */

static Event_t get_next_event(void);                        /* CONVIERTE BANDERAS Y TIEMPOS EN UN EVENTO */
static void    key_handle(char key);                        /* EDITA LA CLAVE SEGUN LA TECLA */
static bool    password_is_correct(void);                   /* COMPARA LO ESCRITO CON LA CLAVE */
static void    typed_clear(void);                           /* BORRA LO ESCRITO */
static void    message_show(const char *line1, const char *line2); /* MUESTRA UN MENSAJE POR 3 s */
static void    lcd_show_prompt(void);                       /* DIBUJA LA PANTALLA DE LA CLAVE */
static void    lcd_show_last_key(void);                     /* ESCRIBE LA ULTIMA TECLA EN LA FILA 3 */

/* ================= INICIO ================= */
/* ---------------------------------------------------------------------------
 * app_init()
 * QUE HACE : Arranca la UART, la LCD y el teclado y dibuja la primera pantalla.
 * COMO     : serial_init(), lcd_init() (avisa si no esta), keypad_init() (pines +
 *            TIM9) y deja la FSM en STATE_SHOW_PROMPT para que dibuje.
 * LA LLAMA : main(), una sola vez.
 * --------------------------------------------------------------------------- */
void app_init(void)                                         /* SE LLAMA UNA SOLA VEZ DESDE main() */
{
    serial_init();                                           /* USART2 115200 8N1 PARA LOS MENSAJES */
    serial_send("\r\n\r\n===== ETAPA 3: TECLADO 4x4 + CLAVE =====\r\n"); /* MENSAJE DE BIENVENIDA */
    if (!lcd_init()) {                                       /* I2C1 (PB8/PB9) + ARRANQUE DEL HD44780 */
        serial_send("AVISO: LCD NO ENCONTRADA\r\n");        /* SI NO LA ENCUENTRO, AVISO Y SIGO (LA TERMINAL SIGUE MOSTRANDO LAS TECLAS) */
    }
    lcd_show_cursor(false);                                  /* SIN CURSOR SUBRAYADO */
    keypad_init();                                           /* FILAS PC0..PC3, COLUMNAS PB13, PB14, PB15, PB1 Y TIM9 CADA 2 ms */
    leds_init();                                             /* RGB (PC6, PC7, PC8) Y LEDS DE AFUERA COMO SALIDAS, TODO APAGADO */
    alarm_init();                                            /* PA8 (BUZZER) APAGADO Y TIM11 CADA 250 ms */
    typed_clear();                                           /* EMPIEZO SIN NADA ESCRITO */
    serial_send("CLAVE: 4 NUMEROS. # CONFIRMA, * BORRA.\r\n"); /* INSTRUCCIONES */
    current_state = STATE_SHOW_PROMPT;                       /* LO PRIMERO ES DIBUJAR LA PANTALLA */
    state_entry_flag = 1U;                                   /* PARA QUE SU [ENTER] CORRA */
}

/* ================= MAQUINA DE ESTADOS ================= */
/* ---------------------------------------------------------------------------
 * app_loop()
 * QUE HACE : Una pasada de la FSM.
 * COMO     : Valida el estado, y con un switch hace lo que toca en el estado
 *            actual. Solo STATE_IDLE consume eventos; los demas hacen su [ENTER]
 *            una vez y pasan al siguiente estado.
 * LA LLAMA : main(), dentro del while(1).
 * --------------------------------------------------------------------------- */
void app_loop(void)                                         /* SE LLAMA EN CADA VUELTA DEL while(1) */
{
    Event_t current_event = EV_NONE;        /* EVENTO QUE SE EVALUA EN ESTA PASADA */
    char key = KEYPAD_NO_KEY;               /* TECLA QUE DEVUELVE EL BARRIDO */
    char line[LCD_COLS + 1U];               /* TEXTO DE UNA FILA DE LA LCD (20 + '\0') */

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
        else if (current_event == EV_MESSAGE_TIMEOUT) {     /* SE ACABARON LOS 3 s DEL MENSAJE */
            current_state = STATE_SHOW_PROMPT;              /* SIGUIENTE ESTADO: VOLVER A LA PANTALLA NORMAL */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        else if ((current_event == EV_BLINK_TICK) && alarm_on) { /* PASARON 250 ms Y HAY ALARMA */
            current_state = STATE_ALARM_BEEP;               /* SIGUIENTE ESTADO: CAMBIAR EL BUZZER */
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

    case STATE_KEY_PRESSED: /* SE OPRIMIO UNA TECLA */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            lcd_show_last_key();                            /* LA MUESTRO EN LA FILA 3 Y EN LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        if (last_key == '#') {                              /* # = CONFIRMAR */
            current_state = STATE_CHECK_PASSWORD;           /* SIGUIENTE ESTADO: REVISAR LA CLAVE */
        }
        else {                                              /* NUMERO, *, O LETRA */
            key_handle(last_key);                           /* AGREGO O BORRO SEGUN LA TECLA */
            message_active = false;                         /* SI HABIA UN MENSAJE, LO QUITO: EL USUARIO YA ESTA ESCRIBIENDO */
            current_state = STATE_SHOW_PROMPT;              /* SIGUIENTE ESTADO: REDIBUJAR LA CLAVE */
        }
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_CHECK_PASSWORD: /* COMPARAR LA CLAVE */
        state_entry_flag = 0U;                              /* [ENTER] YA CORRIO */
        if (password_is_correct()) {                        /* ES LA CLAVE? */
            current_state = STATE_DOOR_OPEN;                /* SIGUIENTE ESTADO: ABRIR */
        }
        else {                                              /* NO ES */
            if (failed_attempts < MAX_ATTEMPTS) {           /* NO PASO DE 3 (SI YA HAY ALARMA SE QUEDA EN 3) */
                failed_attempts++;                          /* UN INTENTO FALLIDO MAS */
            }
            if (failed_attempts >= MAX_ATTEMPTS) {          /* YA VAN 3? */
                current_state = STATE_ALARM;                /* SIGUIENTE ESTADO: ALARMA */
            }
            else {                                          /* TODAVIA QUEDAN INTENTOS */
                current_state = STATE_WRONG_PASSWORD;       /* SIGUIENTE ESTADO: AVISAR */
            }
        }
        typed_clear();                                      /* BIEN O MAL, BORRO LO ESCRITO PARA EL SIGUIENTE INTENTO */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_DOOR_OPEN: /* CLAVE CORRECTA */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            failed_attempts = 0U;                           /* REINICIO LOS INTENTOS */
            if (alarm_on) {                                 /* ESTABA SONANDO LA ALARMA? */
                alarm_on = false;                           /* LA APAGO */
                alarm_buzzer_set(false);                    /* CALLO EL BUZZER */
                serial_send("ALARMA APAGADA\r\n");          /* AVISO POR LA TERMINAL */
            }
            message_show("  CLAVE CORRECTA", "  PUERTA ABIERTA"); /* MENSAJE POR 3 s (AQUI DESPUES SE ABRE EL SERVO) */
            leds_rgb_set(RGB_GREEN);                        /* RGB EN VERDE */
            serial_send("CLAVE CORRECTA: PUERTA ABIERTA\r\n");  /* AVISO POR LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_WRONG_PASSWORD: /* CLAVE INCORRECTA */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            (void)snprintf(line, sizeof line, "  INTENTO %u DE %u",
                           (unsigned int)failed_attempts, (unsigned int)MAX_ATTEMPTS); /* EJ: "INTENTO 1 DE 3" */
            message_show(" CLAVE INCORRECTA", line);        /* MENSAJE POR 3 s */
            leds_rgb_set(RGB_YELLOW);                       /* RGB EN AMARILLO (ROJO + VERDE) */
            serial_send("CLAVE INCORRECTA\r\n");            /* AVISO POR LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_ALARM: /* TRES INTENTOS FALLIDOS */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            alarm_on = true;                                /* PRENDO LA ALARMA */
            beep_step = 0U;                                 /* EMPIEZO EN LA PRIMERA CASILLA DEL RITMO */
            alarm_buzzer_set(intruder_pattern[beep_step]);  /* LA PRIMERA CASILLA ES "SUENA" */
            message_show("  !!! ALARMA !!!", " 3 INTENTOS FALLIDOS"); /* MENSAJE POR 3 s */
            leds_rgb_set(RGB_MAGENTA);                      /* RGB EN MAGENTA (ROJO + AZUL) */
            serial_send("ALARMA: 3 INTENTOS FALLIDOS\r\n"); /* AVISO POR LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_ALARM_BEEP: /* PITIDO DE LA ALARMA */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            beep_step++;                                    /* PASO A LA SIGUIENTE CASILLA */
            if (beep_step >= INTRUDER_STEPS) {              /* ME PASE DE LA ULTIMA? */
                beep_step = 0U;                             /* VUELVO A EMPEZAR EL RITMO */
            }
            alarm_buzzer_set(intruder_pattern[beep_step]);  /* SUENA O SE CALLA SEGUN LA CASILLA */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_SHOW_PROMPT: /* PANTALLA NORMAL */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            lcd_show_prompt();                              /* DIBUJO LAS FILAS 0, 1 Y 2 */
            leds_rgb_set(alarm_on ? RGB_MAGENTA : RGB_OFF); /* SI HAY ALARMA SIGUE EN MAGENTA, SI NO SE APAGA */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_ERROR: /* ESTADO TRAMPA */
    default:          /* CUALQUIER VALOR RARO TAMBIEN CAE AQUI */
        serial_send("ERROR: ESTADO INVALIDO, VUELVO A REPOSO\r\n"); /* AVISO */
        typed_clear();                                      /* EMPIEZO LIMPIO */
        current_state = STATE_SHOW_PROMPT;                  /* VUELVO A LA PANTALLA NORMAL */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;
    }
}

/* ================= EVENTOS ================= */
/* ---------------------------------------------------------------------------
 * get_next_event()
 * QUE HACE : Revisa las banderas y los tiempos y devuelve A LO SUMO un evento.
 * COMO     : Primero el teclado (bandera del TIM9), despues si ya se cumplieron
 *            los 3 s de un mensaje (HAL_GetTick) y por ultimo el ritmo del TIM11.
 * LA LLAMA : STATE_IDLE en app_loop().
 * --------------------------------------------------------------------------- */
static Event_t get_next_event(void)                         /* CONVIERTE BANDERAS EN UN EVENTO */
{
    if (keypad_take_tick()) {                                /* LEE Y BAJA LA BANDERA QUE DEJO EL TIM9 */
        return EV_KEYPAD_TICK;                              /* PRIORIDAD 1 */
    }
    if (message_active && ((HAL_GetTick() - message_start) >= T_MESSAGE_MS)) { /* HAY MENSAJE Y YA PASARON 3 s? */
        message_active = false;                             /* EL MENSAJE SE ACABO */
        return EV_MESSAGE_TIMEOUT;                          /* PRIORIDAD 2 */
    }
    if (alarm_take_tick()) {                                 /* LEE Y BAJA LA BANDERA QUE DEJO EL TIM11 */
        return EV_BLINK_TICK;                               /* PRIORIDAD 3 */
    }
    return EV_NONE;                                         /* NO PASO NADA */
}

/* ================= LA CLAVE ================= */
/* ---------------------------------------------------------------------------
 * key_handle()
 * QUE HACE : Cambia lo escrito segun la tecla.
 * COMO     : Numero = lo agrega al final solo si van menos de 4 (el quinto
 *            se ignora); * = borra el ultimo;
 *            letras = no hacen nada en esta etapa.
 * LA LLAMA : STATE_KEY_PRESSED.
 * --------------------------------------------------------------------------- */
static void key_handle(char key)                            /* EDITA LO ESCRITO */
{
    if ((key >= '0') && (key <= '9')) {                     /* ES UN NUMERO? */
        if (typed_len < PASSWORD_LEN) {                     /* VAN MENOS DE 4? (SI YA HAY 4, ESTE NUMERO NO SE AGREGA) */
            typed[typed_len] = key;                         /* LO PONGO AL FINAL */
            typed_len++;                                    /* UNO MAS */
            typed[typed_len] = '\0';                        /* CIERRO EL TEXTO */
        }
    }
    else if (key == '*') {                                  /* * = BORRAR */
        if (typed_len > 0U) {                               /* HAY ALGO QUE BORRAR? */
            typed_len--;                                    /* UNO MENOS */
            typed[typed_len] = '\0';                        /* CIERRO EL TEXTO UNA POSICION ANTES */
        }
    }
    else {                                                  /* A, B, C O D */
        /* EN ESTA ETAPA LAS LETRAS SOLO SE MUESTRAN; EL MENU SE HACE DESPUES */
    }
}

/* ---------------------------------------------------------------------------
 * password_is_correct()
 * QUE HACE : Dice si lo escrito es igual a la clave guardada.
 * COMO     : Revisa que tenga los 4 numeros y compara con strcmp (0 = iguales).
 * LA LLAMA : STATE_CHECK_PASSWORD.
 * --------------------------------------------------------------------------- */
static bool password_is_correct(void)                       /* COMPARA LA CLAVE */
{
    if (typed_len < PASSWORD_LEN) {                         /* FALTAN NUMEROS? */
        return false;                                       /* CUENTA COMO MALA */
    }
    return (strcmp(typed, password) == 0);                  /* strcmp DEVUELVE 0 SI LOS DOS TEXTOS SON IGUALES */
}

/* ---------------------------------------------------------------------------
 * typed_clear()
 * QUE HACE : Borra todo lo escrito.
 * COMO     : Pone la cantidad en 0 y el texto vacio.
 * LA LLAMA : app_init(), STATE_CHECK_PASSWORD y STATE_ERROR.
 * --------------------------------------------------------------------------- */
static void typed_clear(void)                               /* BORRA LO ESCRITO */
{
    typed_len = 0U;                                         /* NADA ESCRITO */
    typed[0] = '\0';                                        /* TEXTO VACIO */
}

/* ================= PANTALLA ================= */
/* ---------------------------------------------------------------------------
 * message_show()
 * QUE HACE : Muestra un mensaje de dos lineas por 3 s.
 * COMO     : Escribe las filas 1 y 2, guarda la hora de inicio y prende
 *            message_active; get_next_event() avisa cuando se cumplen los 3 s.
 * LA LLAMA : STATE_DOOR_OPEN, STATE_WRONG_PASSWORD y STATE_ALARM.
 * --------------------------------------------------------------------------- */
static void message_show(const char *line1, const char *line2) /* MENSAJE TEMPORAL */
{
    lcd_write_line(1U, line1);                              /* FILA 1 */
    lcd_write_line(2U, line2);                              /* FILA 2 */
    message_start = HAL_GetTick();                          /* EMPIEZO A CONTAR LOS 3 s */
    message_active = true;                                  /* HAY UN MENSAJE EN PANTALLA */
}

/* ---------------------------------------------------------------------------
 * lcd_show_prompt()
 * QUE HACE : Dibuja la pantalla normal: titulo, clave en asteriscos e intentos.
 * COMO     : Arma cada fila con snprintf y la escribe con lcd_write_line (que
 *            rellena con espacios, asi no hay que borrar la pantalla).
 * LA LLAMA : STATE_SHOW_PROMPT.
 * --------------------------------------------------------------------------- */
static void lcd_show_prompt(void)                           /* PANTALLA DE LA CLAVE */
{
    char line[LCD_COLS + 1U];                               /* TEXTO DE UNA FILA (20 + '\0') */
    char stars[PASSWORD_LEN + 1U];                      /* LOS ASTERISCOS */
    uint8_t i = 0U;                                         /* CONTADOR */

    for (i = 0U; i < typed_len; i++) {                      /* UN * POR CADA NUMERO ESCRITO */
        stars[i] = '*';                                     /* NO MUESTRO LOS NUMEROS DE VERDAD */
    }
    stars[typed_len] = '\0';                                /* CIERRO EL TEXTO */

    if (alarm_on) {                                         /* SI LA ALARMA ESTA ACTIVA LO DIGO EN EL TITULO */
        lcd_write_line(0U, "** ALARMA ACTIVA **");          /* FILA 0 */
    }
    else {
        lcd_write_line(0U, "CASA: INGRESE CLAVE");          /* FILA 0 */
    }
    (void)snprintf(line, sizeof line, "CLAVE: %s", stars);  /* EJ: "CLAVE: ***" */
    lcd_write_line(1U, line);                               /* FILA 1 */
    (void)snprintf(line, sizeof line, "INTENTOS: %u/%u  #=OK",
                   (unsigned int)failed_attempts, (unsigned int)MAX_ATTEMPTS); /* EJ: "INTENTOS: 1/3  #=OK" */
    lcd_write_line(2U, line);                               /* FILA 2 */
}

/* ---------------------------------------------------------------------------
 * lcd_show_last_key()
 * QUE HACE : Muestra la ultima tecla en la fila 3 y en la terminal.
 * COMO     : snprintf + lcd_write_line y serial_send.
 * LA LLAMA : STATE_KEY_PRESSED.
 * --------------------------------------------------------------------------- */
static void lcd_show_last_key(void)                         /* ULTIMA TECLA */
{
    char line[LCD_COLS + 1U];                               /* TEXTO DE LA FILA 3 */
    char msg[24];                                           /* TEXTO PARA LA TERMINAL */

    (void)snprintf(line, sizeof line, "ULTIMA TECLA: %c", last_key);  /* EJ: "ULTIMA TECLA: 7" */
    lcd_write_line(3U, line);                               /* FILA 3 */
    (void)snprintf(msg, sizeof msg, "TECLA: %c\r\n", last_key);       /* EJ: "TECLA: 7" */
    serial_send(msg);                                       /* LA MANDO POR LA TERMINAL */
}
