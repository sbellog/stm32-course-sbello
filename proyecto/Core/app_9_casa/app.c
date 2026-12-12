/*
 * app.c - CASA AUTOMATIZADA (PROGRAMA COMPLETO, PRIMERA VERSION)
 * ORGANIZADO COMO UNA MAQUINA DE ESTADOS FINITOS (FSM), PATRON SWITCH-CASE.
 *
 * QUE HACE ESTA VERSION
 *   - PANTALLA DE INICIO: FECHA Y HORA (RTC), TEMPERATURA (LM35), ESTADO DE LA
 *     PUERTA PRINCIPAL Y DE LAS LUCES, Y UNA AYUDA DE TECLAS.
 *   - CLAVE: AL OPRIMIR UN NUMERO SE PASA A LA PANTALLA DE LA CLAVE (4 NUMEROS,
 *     # CONFIRMA, * BORRA). RGB: VERDE = CORRECTA, AMARILLO = INCORRECTA,
 *     MAGENTA = 3 INTENTOS (ALARMA DE INTRUSO: BUZZER "BIP-BIP... PAUSA").
 *   - MENUS (SOLO DESPUES DE PONER LA CLAVE; SE CIERRAN SOLOS A LOS 30 s SIN TECLAS):
 *       A = PUERTAS (1 PRINCIPAL, 2 HABITACION 1, 3 HABITACION 2: ABRE O CIERRA)
 *       B = VENTANA (1 ABRIR, 2 CERRAR)
 *       C = LUCES   (1 SALA, 2 HABITACION 1, 3 HABITACION 2: PRENDE O APAGA ESA;
 *                    4 TODAS; 5 AUTOMATICO CON LA LDR; 6 POR HORARIO)
 *       D = CAMBIAR LA CLAVE EN 3 PASOS: CLAVE ACTUAL, CLAVE NUEVA Y REPETIR
 *           LA NUEVA (CADA UNA CON 4 NUMEROS Y #)
 *       * = SALIR A LA PANTALLA DE INICIO
 *     LAS 3 PUERTAS Y LA VENTANA SE MUEVEN CON SERVOS (PWM DEL TIM3): CADA VEZ
 *     QUE CAMBIA SU ESTADO, door_set() O window_set() MUEVEN EL SERVO.
 *   - LUCES BLANCAS: UNA EN LA SALA (PB6), UNA EN LA HABITACION 1 (PA11) Y UNA
 *     EN LA HABITACION 2 (PA12), CADA UNA CON SU 2N2222. EN MODO MANUAL SE
 *     PRENDEN Y APAGAN UNA POR UNA (O TODAS) DESDE EL MENU C; EN MODO
 *     AUTOMATICO LAS TRES SIGUEN A LA FOTORESISTENCIA (LDR, PB10): OSCURO =
 *     PRENDIDAS, CON LUZ = APAGADAS; EN MODO HORARIO LAS TRES SIGUEN LAS
 *     PREGUNTAS DE LAS 6 PM Y LAS 6 AM.
 *   - LUCES POR HORARIO: A LAS 6:00 PM PREGUNTA "PRENDER LAS LUCES?" Y A LAS
 *     6:00 AM "APAGAR LAS LUCES?". SE RESPONDE CON # = SI, * = NO.
 *   - INCENDIO (PRIORIDAD MAS ALTA): TAPA TODO, BUZZER RAPIDO, LED ROJO, ABRE LA
 *     PUERTA PRINCIPAL PARA EVACUAR Y CIERRA LA VENTANA (MAS AIRE AVIVA EL
 *     FUEGO). MIENTRAS DURA NO SE ATIENDE EL TECLADO.
 *   - TEMPERATURA ALTA: > 30.0 C SE MARCA "ALTA" EN LA PANTALLA Y SE ABRE LA
 *     VENTANA PARA VENTILAR (MENOS SI HAY INCENDIO). < 29.0 C SE QUITA LA MARCA
 *     Y, SI LA VENTANA LA HABIA ABIERTO LA TEMPERATURA, SE CIERRA SOLA.
 *   - LLUVIA: SE CIERRAN LA PUERTA PRINCIPAL Y LA VENTANA, SE PRENDE EL LED AZUL
 *     DE AFUERA Y SE AVISA EN LA PANTALLA. MIENTRAS LLUEVE LA VENTANA NO SE
 *     ABRE (NI POR TEMPERATURA NI DESDE EL MENU B). SI AL ESCAMPAR SIGUE
 *     HACIENDO CALOR, LA VENTANA SE VUELVE A ABRIR SOLA.
 *   - PRIORIDADES: INCENDIO > LLUVIA > TEMPERATURA ALTA. CON FUEGO LA PUERTA SE
 *     ABRE AUNQUE LLUEVA.
 *   - TERMINAL: "hora HH:MM:SS" Y "fecha DD/MM/AA" PONEN EL RELOJ DEL RTC.
 *
 * TIMERS : TIM10 = LED LD2, TIM9 = BARRIDO DEL TECLADO (2 ms),
 *          TIM11 = RITMO DEL BUZZER (250 ms), TIM2 = DISPARO DEL ADC (100 Hz),
 *          TIM3 = PWM DE LOS 4 SERVOS (50 Hz, SIN INTERRUPCION).
 *
 * ===================== FSM ===================== *
 *
 * LAS INTERRUPCIONES SOLO LEVANTAN BANDERAS. get_next_event() LAS REVISA EN
 * ORDEN DE IMPORTANCIA Y DEVUELVE A LO SUMO UN EVENTO: PRIMERO EL FUEGO.
 * LO QUE SE VE EN LA LCD DEPENDE DE LA "PANTALLA" ACTUAL (screen), Y LO QUE
 * HACE CADA TECLA TAMBIEN DEPENDE DE ESA PANTALLA (key_handle()).
 *
 *   Estado actual          Evento / condicion           Estado siguiente        Accion [ENTER]
 *   ---------------------  ---------------------------  ----------------------  -------------------------------
 *   STATE_IDLE             EV_FLAME_CHANGE              STATE_FLAME_CHECK       -
 *   STATE_IDLE             EV_RAIN_CHANGE               STATE_RAIN_CHECK        -
 *   STATE_IDLE             EV_SERIAL_LINE               STATE_SERIAL_COMMAND    -
 *   STATE_IDLE             EV_KEYPAD_TICK               STATE_KEYPAD_SCAN       -
 *   STATE_IDLE             EV_BLINK_TICK (alguna alarma) STATE_BUZZER_STEP      -
 *   STATE_IDLE             EV_TEMP_READY                STATE_TEMP_UPDATE       -
 *   STATE_IDLE             EV_LIGHT_CHANGE              STATE_LIGHT_CHECK       -
 *   STATE_IDLE             EV_SECOND_TICK               STATE_CLOCK_UPDATE      -
 *   STATE_IDLE             EV_MESSAGE_TIMEOUT           STATE_SHOW_SCREEN       -
 *   STATE_FLAME_CHECK      hay fuego y no habia         STATE_FIRE_START        leer el sensor
 *   STATE_FLAME_CHECK      no hay fuego y habia         STATE_FIRE_END          leer el sensor
 *   STATE_FLAME_CHECK      nada cambio                  STATE_IDLE              leer el sensor
 *   STATE_FIRE_START       (incondicional)              STATE_SHOW_SCREEN       alarma, LED rojo, abre puerta, cierra ventana
 *   STATE_FIRE_END         (incondicional)              STATE_SHOW_SCREEN       apaga alarma de fuego
 *   STATE_RAIN_CHECK       llueve y no llovia           STATE_RAIN_START        leer el sensor
 *   STATE_RAIN_CHECK       no llueve y llovia           STATE_RAIN_END          leer el sensor
 *   STATE_RAIN_CHECK       nada cambio                  STATE_IDLE              leer el sensor
 *   STATE_RAIN_START       (incondicional)              STATE_IDLE              LED azul, cierra puerta y ventana
 *   STATE_RAIN_END         (incondicional)              STATE_SHOW_SCREEN       apaga LED azul, ventana por calor
 *   STATE_KEYPAD_SCAN      hay tecla nueva (sin fuego)  STATE_KEY_PRESSED       un paso del barrido
 *   STATE_KEYPAD_SCAN      no hay tecla                 STATE_IDLE              un paso del barrido
 *   STATE_KEY_PRESSED      # en la pantalla de clave    STATE_CHECK_PASSWORD    -
 *   STATE_KEY_PRESSED      otra tecla                   STATE_SHOW_SCREEN       key_handle()
 *   STATE_CHECK_PASSWORD   clave bien                   STATE_PASSWORD_OK       comparar
 *   STATE_CHECK_PASSWORD   clave mal, < 3 veces         STATE_PASSWORD_WRONG    comparar, intentos++
 *   STATE_CHECK_PASSWORD   clave mal, 3 veces           STATE_INTRUDER_ALARM    comparar, intentos++
 *   STATE_PASSWORD_OK      (incondicional)              STATE_IDLE              abre puerta, sesion, RGB verde
 *   STATE_PASSWORD_WRONG   (incondicional)              STATE_IDLE              mensaje, RGB amarillo
 *   STATE_INTRUDER_ALARM   (incondicional)              STATE_IDLE              mensaje, RGB magenta, buzzer
 *   STATE_BUZZER_STEP      (incondicional)              STATE_IDLE              siguiente paso del ritmo
 *   STATE_TEMP_UPDATE      (incondicional)              STATE_IDLE              promedio, alarma de 30 C y ventana
 *   STATE_LIGHT_CHECK      en el menu C                 STATE_SHOW_SCREEN       leer la LDR, luces si es automatico
 *   STATE_LIGHT_CHECK      en otra pantalla             STATE_IDLE              leer la LDR, luces si es automatico
 *   STATE_CLOCK_UPDATE     es hora de preguntar         STATE_SHOW_SCREEN       leer RTC, pregunta de luces
 *   STATE_CLOCK_UPDATE     se acabo la sesion           STATE_SHOW_SCREEN       leer RTC, cerrar menus
 *   STATE_CLOCK_UPDATE     nada especial                STATE_IDLE              leer RTC, refrescar inicio
 *   STATE_SHOW_SCREEN      (incondicional)              STATE_IDLE              dibuja la pantalla actual
 *   STATE_SERIAL_COMMAND   (incondicional)              STATE_IDLE              hora / fecha
 *   STATE_ERROR            (cualquiera)                 STATE_SHOW_SCREEN       recuperacion
 */
#include <stdio.h>
#include <string.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "serial.h"
#include "lcd.h"
#include "rtc.h"
#include "keypad.h"
#include "lm35.h"
#include "sensors.h"
#include "alarm.h"
#include "leds.h"
#include "servo.h"

/* ================= CONSTANTES ================= */
#define PASSWORD_LEN        4U      /* LA CLAVE ES DE 4 NUMEROS EXACTOS */
#define MAX_ATTEMPTS        3U      /* INTENTOS FALLIDOS ANTES DE LA ALARMA DE INTRUSO */
#define T_MESSAGE_MS        3000U   /* CUANTO DURA UN MENSAJE EN LA PANTALLA */
#define T_SECOND_MS         1000U   /* CADA CUANTO SE LEE EL RELOJ Y SE REFRESCA LA PANTALLA */
#define T_SESSION_MS        30000U  /* SIN TECLAS POR 30 s SE CIERRAN LOS MENUS (HAY QUE PONER LA CLAVE OTRA VEZ) */
#define TEMP_HIGH_X10       300     /* 30.0 C: TEMPERATURA ALTA */
#define TEMP_NORMAL_X10     290     /* 29.0 C: VUELVE A NORMAL (HISTERESIS) */
#define LIGHTS_ON_HOUR      18U     /* 6:00 PM: PREGUNTA SI PRENDE LAS LUCES */
#define LIGHTS_OFF_HOUR     6U      /* 6:00 AM: PREGUNTA SI APAGA LAS LUCES */
#define NUM_DOORS           3U      /* PUERTA PRINCIPAL, HABITACION 1 Y HABITACION 2 */
#define DOOR_MAIN           0U      /* POSICION DE LA PUERTA PRINCIPAL EN EL ARREGLO */
#define INTRUDER_STEPS      8U      /* CASILLAS DEL RITMO DE LA ALARMA DE INTRUSO */

/* ================= TIPOS ================= */
/* ESTADOS DE LA FSM */
typedef enum {                                              /* LISTA DE ESTADOS */
    STATE_IDLE,             /* REPOSO: ESPERA UN EVENTO SIN HACER NADA MAS (NO BLOQUEA) */
    STATE_FLAME_CHECK,      /* LEE EL SENSOR DE LLAMA */
    STATE_FIRE_START,       /* EMPEZO UN INCENDIO */
    STATE_FIRE_END,         /* SE APAGO EL FUEGO */
    STATE_RAIN_CHECK,       /* LEE EL SENSOR DE LLUVIA */
    STATE_RAIN_START,       /* EMPEZO A LLOVER */
    STATE_RAIN_END,         /* DEJO DE LLOVER */
    STATE_KEYPAD_SCAN,      /* UN PASO DEL BARRIDO DEL TECLADO */
    STATE_KEY_PRESSED,      /* ATIENDE UNA TECLA */
    STATE_CHECK_PASSWORD,   /* COMPARA LA CLAVE */
    STATE_PASSWORD_OK,      /* CLAVE CORRECTA */
    STATE_PASSWORD_WRONG,   /* CLAVE INCORRECTA (QUEDAN INTENTOS) */
    STATE_INTRUDER_ALARM,   /* 3 INTENTOS FALLIDOS */
    STATE_BUZZER_STEP,      /* AVANZA EL RITMO DEL BUZZER */
    STATE_TEMP_UPDATE,      /* PROMEDIO DEL LM35 */
    STATE_LIGHT_CHECK,      /* LEE LA LDR (Y EN MODO AUTOMATICO PRENDE O APAGA LAS LUCES) */
    STATE_CLOCK_UPDATE,     /* CADA SEGUNDO: RELOJ, PREGUNTA DE LUCES Y FIN DE SESION */
    STATE_SHOW_SCREEN,      /* DIBUJA LA PANTALLA ACTUAL */
    STATE_SERIAL_COMMAND,   /* ATIENDE UN COMANDO DE LA TERMINAL */
    STATE_ERROR,            /* ESTADO INVALIDO (TRAMPA): SE RECUPERA */
    NUM_STATES              /* CENTINELA: CANTIDAD DE ESTADOS, SIRVE PARA VALIDAR EL RANGO */
} State_t;                                                  /* NOMBRE DEL TIPO */

/* EVENTOS DE LA FSM (EN ORDEN DE IMPORTANCIA) */
typedef enum {                                              /* LISTA DE EVENTOS */
    EV_NONE,                /* NO HA OCURRIDO NADA */
    EV_FLAME_CHANGE,        /* EL SENSOR DE LLAMA CAMBIO Y YA ESTA QUIETO */
    EV_RAIN_CHANGE,         /* EL SENSOR DE LLUVIA CAMBIO Y YA ESTA QUIETO */
    EV_SERIAL_LINE,         /* LLEGO UNA LINEA POR LA TERMINAL */
    EV_KEYPAD_TICK,         /* EL TIM9 AVISO: TOCA LEER UNA FILA DEL TECLADO */
    EV_BLINK_TICK,          /* EL TIM11 AVISO (250 ms) */
    EV_TEMP_READY,          /* EL DMA LLENO 50 MUESTRAS DEL LM35 */
    EV_LIGHT_CHANGE,        /* LA LDR CAMBIO Y YA LLEVA 1 s QUIETA */
    EV_SECOND_TICK,         /* PASO 1 s (HAL_GetTick) */
    EV_MESSAGE_TIMEOUT      /* SE CUMPLIERON LOS 3 s DE UN MENSAJE */
} Event_t;                                                  /* NOMBRE DEL TIPO */

/* QUE SE ESTA MOSTRANDO EN LA LCD (Y POR LO TANTO QUE HACE CADA TECLA) */
typedef enum {                                              /* LISTA DE PANTALLAS */
    SCREEN_HOME,            /* INICIO: HORA, TEMPERATURA Y ESTADO */
    SCREEN_PASSWORD,        /* ESCRIBIENDO LA CLAVE */
    SCREEN_MENU_DOORS,      /* MENU A: PUERTAS */
    SCREEN_MENU_WINDOW,     /* MENU B: VENTANA */
    SCREEN_MENU_LIGHTS,     /* MENU C: LUCES */
    SCREEN_OLD_PASSWORD,    /* MENU D, PASO 1: CLAVE ACTUAL */
    SCREEN_NEW_PASSWORD,    /* MENU D, PASO 2: CLAVE NUEVA */
    SCREEN_CONFIRM_PASSWORD, /* MENU D, PASO 3: REPETIR LA NUEVA */
    SCREEN_QUESTION         /* PREGUNTA DEL HORARIO: PRENDER O APAGAR LAS LUCES */
} Screen_t;                                                 /* NOMBRE DEL TIPO */

/* COMO SE MANEJAN LAS LUCES */
typedef enum {                                              /* LISTA DE MODOS */
    LIGHTS_MANUAL,          /* SOLO CON EL MENU C */
    LIGHTS_AUTO,            /* CON LA LDR: OSCURO = PRENDIDAS, CON LUZ = APAGADAS */
    LIGHTS_SCHEDULE         /* CON LA HORA DEL RTC: PREGUNTA A LAS 6 PM Y A LAS 6 AM */
} LightsMode_t;                                             /* NOMBRE DEL TIPO */

/* ================= VARIABLES ================= */
/* VARIABLES DE LA FSM */
State_t current_state = STATE_IDLE;         /* ESTADO ACTUAL, SIEMPRE INICIA EN REPOSO */
uint8_t state_entry_flag = 1U;              /* VALE 1 AL LLEGAR A UN ESTADO: SU ACCION [ENTER] CORRE UNA SOLA VEZ */

/* LO QUE SE MUESTRA */
static Screen_t screen = SCREEN_HOME;                       /* PANTALLA ACTUAL */
static bool message_active = false;                         /* true MIENTRAS HAY UN MENSAJE DE 3 s ENCIMA */
static uint32_t message_start = 0U;                         /* CUANDO EMPEZO ESE MENSAJE (ms) */
static uint32_t second_start = 0U;                          /* CUANDO EMPEZO EL SEGUNDO ACTUAL (ms) */

/* LA CLAVE */
static char password[PASSWORD_LEN + 1U] = "2115";           /* CLAVE GUARDADA (+1 PARA EL '\0') */
static char typed[PASSWORD_LEN + 1U];                       /* LO QUE SE VA ESCRIBIENDO */
static char new_password[PASSWORD_LEN + 1U];                /* CLAVE NUEVA DEL PASO 2, PARA COMPARARLA EN EL PASO 3 */
static uint8_t typed_len = 0U;                              /* CUANTOS NUMEROS SE HAN ESCRITO */
static uint8_t failed_attempts = 0U;                        /* INTENTOS FALLIDOS SEGUIDOS */
static bool session_open = false;                           /* true DESPUES DE PONER LA CLAVE: SE PUEDE ENTRAR A LOS MENUS */
static uint32_t last_key_ms = 0U;                           /* HORA DE LA ULTIMA TECLA (PARA CERRAR LA SESION) */
static char last_key = KEYPAD_NO_KEY;                       /* ULTIMA TECLA QUE SE OPRIMIO */

/* ESTADO DE LA CASA */
static bool door_open[NUM_DOORS] = {false, false, false};  /* PRINCIPAL, HABITACION 1, HABITACION 2 */
static bool window_open = false;                            /* LA VENTANA */
static bool window_by_temp = false;                         /* true SI LA VENTANA LA ABRIO LA TEMPERATURA ALTA (PARA CERRARLA SOLA DESPUES) */
static bool lights_on[NUM_LIGHTS] = {false, false, false}; /* LUCES BLANCAS: SALA, HABITACION 1, HABITACION 2 */
static LightsMode_t lights_mode = LIGHTS_SCHEDULE;          /* ARRANCA POR HORARIO (SE CAMBIA EN EL MENU C) */
static bool question_turn_on = true;                        /* LA PREGUNTA ES "PRENDER" (true) O "APAGAR" (false) */
static uint8_t last_question_hour = 0xFFU;                  /* HORA DE LA ULTIMA PREGUNTA (PARA NO REPETIRLA EN ESE MINUTO) */

/* ALARMAS */
static bool fire_on = false;                                /* HAY INCENDIO */
static bool intruder_on = false;                            /* HAY ALARMA DE INTRUSO (3 INTENTOS) */
static bool rain_on = false;                                /* ESTA LLOVIENDO */
static bool beep_on = false;                                /* PARTE DEL PITIDO RAPIDO DEL INCENDIO */
static uint8_t beep_step = 0U;                              /* CASILLA DEL RITMO DEL INTRUSO */
/* RITMO DEL INTRUSO: CADA CASILLA DURA 250 ms. BIP - SILENCIO - BIP - SILENCIO LARGO */
static const bool intruder_pattern[INTRUDER_STEPS] = {true, false, true, false, false, false, false, false};

/* SENSORES */
static int32_t temp_x10 = 0;                                /* ULTIMA TEMPERATURA EN DECIMAS DE GRADO */
static bool temp_high = false;                              /* true SI PASO DE 30 C */
static bool temp_valid = false;                             /* true CUANDO YA HAY UNA PRIMERA LECTURA */
static rtc_time_t now;                                      /* ULTIMA FECHA Y HORA LEIDA DEL RTC */
static bool rtc_ok = false;                                 /* true SI LA ULTIMA LECTURA DEL RTC SALIO BIEN */
static char rx_line[SERIAL_LINE_SIZE];                      /* ULTIMA LINEA QUE LLEGO POR LA TERMINAL */

/* ================= PROTOTIPOS ================= */
static Event_t  get_next_event(void);                       /* CONVIERTE BANDERAS Y TIEMPOS EN UN EVENTO */
static State_t  key_handle(char key);                       /* HACE LO QUE TOCA CON UNA TECLA, SEGUN LA PANTALLA */
static void     typed_clear(void);                          /* BORRA LO ESCRITO */
static bool     typed_add_or_delete(char key);              /* NUMERO = AGREGA, * = BORRA. false SI * CON NADA ESCRITO */
static void     message_show(const char *line1, const char *line2); /* MENSAJE DE 3 s EN LAS FILAS 1 Y 2 */
static void     screen_draw(void);                          /* DIBUJA LA PANTALLA ACTUAL (O LA DEL INCENDIO) */
static void     screen_draw_home(void);                     /* PANTALLA DE INICIO */
static void     screen_draw_password(const char *title, const char *step); /* PANTALLA PARA ESCRIBIR UNA CLAVE */
static void     buzzer_stop_if_idle(void);                  /* CALLA EL BUZZER SI YA NO HAY NINGUNA ALARMA */
static void     lights_set(bool on);                        /* PRENDE O APAGA LAS TRES LUCES (Y LO AVISA) */
static void     light_toggle(light_t light);                /* CAMBIA UNA LUZ: PRENDIDA <-> APAGADA (Y LO AVISA) */
static uint8_t  lights_count(void);                         /* CUANTAS LUCES ESTAN PRENDIDAS (0 A 3) */
static void     door_set(uint8_t door, bool open);          /* ABRE O CIERRA UNA PUERTA (ESTADO + SERVO) */
static void     window_set(bool open);                      /* ABRE O CIERRA LA VENTANA (ESTADO + SERVO) */
static void     serial_command(const char *line);           /* ATIENDE "hora" Y "fecha" */
static const char *open_text(bool open);                    /* "ABIE" O "CERR" */

/* ================= INICIO ================= */
/* ---------------------------------------------------------------------------
 * app_init()
 * QUE HACE : Arranca todos los modulos de la casa y muestra la pantalla de inicio.
 * COMO     : UART, LCD, RTC, LEDs, buzzer (TIM11), teclado (TIM9), LM35 (ADC +
 *            DMA + TIM2) y sensores de llama, lluvia y luz (EXTI). Deja la FSM en
 *            STATE_SHOW_SCREEN para que dibuje.
 * LA LLAMA : main(), una sola vez.
 * --------------------------------------------------------------------------- */
void app_init(void)                                         /* SE LLAMA UNA SOLA VEZ DESDE main() */
{
    serial_init();                                           /* USART2 115200 8N1 (MENSAJES Y COMANDOS) */
    serial_send("\r\n\r\n===== CASA AUTOMATIZADA =====\r\n"); /* MENSAJE DE BIENVENIDA */
    serial_send("COMANDOS: hora HH:MM:SS  |  fecha DD/MM/AA\r\n"); /* LO QUE SE PUEDE ESCRIBIR */
    if (!lcd_init()) {                                       /* I2C1 (PB8/PB9) + ARRANQUE DEL HD44780 */
        serial_send("AVISO: LCD NO ENCONTRADA\r\n");        /* AVISO Y SIGO */
    }
    lcd_show_cursor(false);                                  /* SIN CURSOR SUBRAYADO */
    if (!rtc_init()) {                                       /* DS1307 EN EL MISMO BUS I2C */
        serial_send("AVISO: RTC NO RESPONDE\r\n");          /* AVISO Y SIGO (LA PANTALLA DIRA "SIN RTC") */
    }
    leds_init();                                             /* RGB, LEDS DE AFUERA Y LUCES BLANCAS, TODO APAGADO */
    alarm_init();                                            /* BUZZER APAGADO Y TIM11 CADA 250 ms */
    keypad_init();                                           /* FILAS Y COLUMNAS DEL TECLADO, TIM9 CADA 2 ms */
    lm35_init();                                             /* ADC1 (PA0) + DMA2 + TIM2 A 100 Hz */
    sensors_init();                                          /* LLAMA, LLUVIA Y LDR CON EXTI EN LOS DOS FLANCOS */
    servo_init();                                            /* TIM3 A 50 Hz: LAS 3 PUERTAS Y LA VENTANA ARRANCAN CERRADAS */
    typed_clear();                                           /* NADA ESCRITO */
    rtc_ok = rtc_read(&now);                                 /* PRIMERA LECTURA DEL RELOJ */
    second_start = HAL_GetTick();                            /* EMPIEZO A CONTAR LOS SEGUNDOS */
    screen = SCREEN_HOME;                                    /* ARRANCO EN LA PANTALLA DE INICIO */
    current_state = STATE_SHOW_SCREEN;                       /* LO PRIMERO ES DIBUJARLA */
    state_entry_flag = 1U;                                   /* PARA QUE SU [ENTER] CORRA */
}

/* ================= MAQUINA DE ESTADOS ================= */
/* ---------------------------------------------------------------------------
 * app_loop()
 * QUE HACE : Una pasada de la FSM.
 * COMO     : Valida el estado y con un switch hace lo que toca. Solo STATE_IDLE
 *            consume eventos; los demas hacen su [ENTER] y pasan al siguiente.
 * LA LLAMA : main(), dentro del while(1).
 * --------------------------------------------------------------------------- */
void app_loop(void)                                         /* SE LLAMA EN CADA VUELTA DEL while(1) */
{
    Event_t current_event = EV_NONE;        /* EVENTO QUE SE EVALUA EN ESTA PASADA */
    char key = KEYPAD_NO_KEY;               /* TECLA QUE DEVUELVE EL BARRIDO */
    bool flame_now = false;                 /* LO QUE LEE EL SENSOR DE LLAMA */
    bool rain_now = false;                  /* LO QUE LEE EL SENSOR DE LLUVIA */
    bool dark_now = false;                  /* LO QUE LEE LA LDR (true = OSCURO) */
    char line[LCD_COLS + 1U];               /* TEXTO DE UNA FILA DE LA LCD */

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
        switch (current_event) {                            /* SEGUN EL EVENTO, ESCOJO EL SIGUIENTE ESTADO */
        case EV_FLAME_CHANGE:    current_state = STATE_FLAME_CHECK;    break; /* EL SENSOR DE LLAMA CAMBIO */
        case EV_RAIN_CHANGE:     current_state = STATE_RAIN_CHECK;     break; /* EL SENSOR DE LLUVIA CAMBIO */
        case EV_SERIAL_LINE:     current_state = STATE_SERIAL_COMMAND; break; /* LLEGO UN COMANDO */
        case EV_KEYPAD_TICK:     current_state = STATE_KEYPAD_SCAN;    break; /* TOCA LEER UNA FILA */
        case EV_BLINK_TICK:      current_state = STATE_BUZZER_STEP;    break; /* RITMO DEL BUZZER */
        case EV_TEMP_READY:      current_state = STATE_TEMP_UPDATE;    break; /* TEMPERATURA NUEVA */
        case EV_LIGHT_CHANGE:    current_state = STATE_LIGHT_CHECK;    break; /* LA LUZ DE AFUERA CAMBIO */
        case EV_SECOND_TICK:     current_state = STATE_CLOCK_UPDATE;   break; /* PASO UN SEGUNDO */
        case EV_MESSAGE_TIMEOUT: current_state = STATE_SHOW_SCREEN;    break; /* SE ACABO EL MENSAJE: REDIBUJO */
        case EV_NONE:                                                         /* NO PASO NADA */
        default:                                                     break;  /* ME QUEDO EN REPOSO */
        }
        if (current_state != STATE_IDLE) {                  /* SI CAMBIE DE ESTADO... */
            state_entry_flag = 1U;                          /* ...AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        break;

    /* ---------- INCENDIO (LO MAS IMPORTANTE) ---------- */
    case STATE_FLAME_CHECK: /* LEER EL SENSOR DE LLAMA */
        flame_now = sensors_flame_detected();               /* SALIDA DO EN 0 -> HAY FUEGO */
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
            beep_on = true;                                 /* EMPIEZO SONANDO */
            alarm_buzzer_set(true);                         /* BUZZER (EL TIM11 LO HACE PITAR RAPIDO) */
            leds_fire_set(true);                            /* LED ROJO DE AFUERA */
            door_set(DOOR_MAIN, true);                      /* ABRO LA PUERTA PRINCIPAL PARA EVACUAR (SERVO 1) */
            window_set(false);                              /* CIERRO LA VENTANA: MAS AIRE AVIVA EL FUEGO (SERVO 4) */
            window_by_temp = false;                         /* LA TEMPERATURA YA NO MANDA SOBRE LA VENTANA */
            message_active = false;                         /* CUALQUIER MENSAJE QUEDA TAPADO */
            serial_send("ALERTA: INCENDIO. PUERTA ABIERTA, VENTANA CERRADA\r\n"); /* AVISO POR LA TERMINAL */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_SHOW_SCREEN;                  /* TRANSICION INCONDICIONAL: DIBUJAR LA ALERTA */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_FIRE_END: /* SE APAGO EL FUEGO */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            fire_on = false;                                /* YA NO HAY INCENDIO */
            leds_fire_set(false);                           /* APAGO EL LED ROJO */
            buzzer_stop_if_idle();                          /* CALLO EL BUZZER (SALVO QUE SIGA LA ALARMA DE INTRUSO) */
            serial_send("FUEGO APAGADO\r\n");               /* AVISO (LA PUERTA SE CIERRA DESDE EL MENU A) */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_SHOW_SCREEN;                  /* TRANSICION INCONDICIONAL: VOLVER A LA PANTALLA */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    /* ---------- LLUVIA ---------- */
    case STATE_RAIN_CHECK: /* LEER EL SENSOR DE LLUVIA */
        rain_now = sensors_rain_detected();                 /* SALIDA DO EN 0 -> PLACA MOJADA */
        state_entry_flag = 0U;                              /* [ENTER] YA CORRIO */
        if (rain_now && (!rain_on)) {                       /* LLUEVE Y ANTES NO */
            current_state = STATE_RAIN_START;               /* SIGUIENTE ESTADO: EMPEZO A LLOVER */
        }
        else if ((!rain_now) && rain_on) {                  /* NO LLUEVE Y ANTES SI */
            current_state = STATE_RAIN_END;                 /* SIGUIENTE ESTADO: ESCAMPO */
        }
        else {                                              /* SIGUE IGUAL (UNA GOTA O UN REBOTE) */
            current_state = STATE_IDLE;                     /* VUELVO A ESPERAR */
        }
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_RAIN_START: /* EMPEZO A LLOVER */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            rain_on = true;                                 /* ESTA LLOVIENDO */
            leds_rain_set(true);                            /* LED AZUL DE AFUERA */
            window_set(false);                              /* CIERRO LA VENTANA (SERVO 4) */
            window_by_temp = false;                         /* YA NO LA MANEJA LA TEMPERATURA */
            if (!fire_on) {                                 /* CON INCENDIO LA PUERTA SIGUE ABIERTA PARA EVACUAR */
                door_set(DOOR_MAIN, false);                 /* CIERRO LA PUERTA PRINCIPAL (SERVO 1) */
                message_show("  !!  LLUVIA  !!", "PUERTA Y VENT CERRAD"); /* AVISO POR 3 s */
            }
            serial_send("ALERTA: LLUVIA. PUERTA PRINCIPAL Y VENTANA CERRADAS\r\n"); /* AVISO */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_RAIN_END: /* DEJO DE LLOVER */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            rain_on = false;                                /* YA NO LLUEVE */
            leds_rain_set(false);                           /* APAGO EL LED AZUL */
            serial_send("YA NO LLUEVE\r\n");                /* AVISO */
            if (temp_high && (!fire_on) && (!window_open)) { /* SIGUE HACIENDO CALOR? */
                window_set(true);                           /* VUELVO A ABRIR LA VENTANA PARA VENTILAR (SERVO 4) */
                window_by_temp = true;                      /* LA ABRIO LA TEMPERATURA */
                serial_send("VENTANA ABIERTA PARA VENTILAR\r\n");
            }
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_SHOW_SCREEN;                  /* TRANSICION INCONDICIONAL: REDIBUJAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    /* ---------- TECLADO ---------- */
    case STATE_KEYPAD_SCAN: /* UN PASO DEL BARRIDO */
        key = keypad_scan_step();                           /* LEO UNA FILA Y PASO A LA SIGUIENTE */
        state_entry_flag = 0U;                              /* [ENTER] YA CORRIO */
        if ((key != KEYPAD_NO_KEY) && (!fire_on)) {         /* TECLA NUEVA Y NO HAY INCENDIO (CON FUEGO EL TECLADO NO SE ATIENDE) */
            last_key = key;                                 /* LA GUARDO PARA EL SIGUIENTE ESTADO */
            current_state = STATE_KEY_PRESSED;              /* SIGUIENTE ESTADO: ATENDERLA */
        }
        else {                                              /* NADA NUEVO */
            current_state = STATE_IDLE;                     /* VUELVO A ESPERAR */
        }
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_KEY_PRESSED: /* ATENDER LA TECLA */
        state_entry_flag = 0U;                              /* [ENTER] YA CORRIO */
        last_key_ms = HAL_GetTick();                        /* ANOTO CUANDO SE OPRIMIO (LA SESION SIGUE VIVA) */
        message_active = false;                             /* SI HABIA UN MENSAJE, LO QUITO: EL USUARIO ESTA USANDO EL TECLADO */
        current_state = key_handle(last_key);               /* LA FUNCION DECIDE SEGUN LA PANTALLA Y DEVUELVE EL SIGUIENTE ESTADO */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_CHECK_PASSWORD: /* COMPARAR LA CLAVE */
        state_entry_flag = 0U;                              /* [ENTER] YA CORRIO */
        if ((typed_len == PASSWORD_LEN) && (strcmp(typed, password) == 0)) { /* 4 NUMEROS Y CORRECTA? */
            current_state = STATE_PASSWORD_OK;              /* SIGUIENTE ESTADO: BIENVENIDA */
        }
        else {                                              /* MAL O INCOMPLETA */
            if (failed_attempts < MAX_ATTEMPTS) {           /* NO PASO DE 3 */
                failed_attempts++;                          /* UN INTENTO FALLIDO MAS */
            }
            current_state = (failed_attempts >= MAX_ATTEMPTS) ? STATE_INTRUDER_ALARM : STATE_PASSWORD_WRONG; /* 3 = ALARMA */
        }
        typed_clear();                                      /* BIEN O MAL, BORRO LO ESCRITO */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_PASSWORD_OK: /* CLAVE CORRECTA */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            failed_attempts = 0U;                           /* REINICIO LOS INTENTOS */
            if (intruder_on) {                              /* ESTABA LA ALARMA DE INTRUSO? */
                intruder_on = false;                        /* LA APAGO */
                buzzer_stop_if_idle();                      /* CALLO EL BUZZER */
                serial_send("ALARMA DE INTRUSO APAGADA\r\n"); /* AVISO */
            }
            door_set(DOOR_MAIN, true);                      /* ABRO LA PUERTA PRINCIPAL (SERVO 1) */
            session_open = true;                            /* YA SE PUEDE ENTRAR A LOS MENUS */
            screen = SCREEN_HOME;                           /* VUELVO AL INICIO... */
            screen_draw();                                  /* ...LO DIBUJO Y EL MENSAJE QUEDA ENCIMA (FILAS 1 Y 2) */
            leds_rgb_set(RGB_GREEN);                        /* RGB EN VERDE */
            message_show("    BIENVENIDA", "  PUERTA ABIERTA");  /* MENSAJE POR 3 s (LA AYUDA DEL MENU YA SALE EN LA FILA 3) */
            serial_send("CLAVE CORRECTA: PUERTA PRINCIPAL ABIERTA\r\n"); /* AVISO */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_PASSWORD_WRONG: /* CLAVE INCORRECTA */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            (void)snprintf(line, sizeof line, "  INTENTO %u DE %u",
                           (unsigned int)failed_attempts, (unsigned int)MAX_ATTEMPTS); /* EJ: "INTENTO 1 DE 3" */
            leds_rgb_set(RGB_YELLOW);                       /* RGB EN AMARILLO */
            message_show(" CLAVE INCORRECTA", line);        /* MENSAJE POR 3 s */
            serial_send("CLAVE INCORRECTA\r\n");            /* AVISO */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_INTRUDER_ALARM: /* TRES INTENTOS FALLIDOS */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            intruder_on = true;                             /* PRENDO LA ALARMA DE INTRUSO */
            session_open = false;                           /* POR SI ACASO, CIERRO LOS MENUS */
            screen = SCREEN_HOME;                           /* VUELVO AL INICIO (AHI SE VE LA ALARMA)... */
            typed_clear();                                  /* ...SIN NADA ESCRITO... */
            screen_draw();                                  /* ...LO DIBUJO Y EL MENSAJE QUEDA ENCIMA */
            beep_step = 0U;                                 /* EMPIEZO EL RITMO "BIP-BIP... PAUSA" */
            if (!fire_on) {                                 /* SI HAY INCENDIO, EL BUZZER LO MANEJA EL FUEGO */
                alarm_buzzer_set(intruder_pattern[beep_step]); /* PRIMERA CASILLA: SUENA */
            }
            leds_rgb_set(RGB_MAGENTA);                      /* RGB EN MAGENTA */
            message_show("  !!! ALARMA !!!", " 3 INTENTOS FALLIDOS"); /* MENSAJE POR 3 s */
            serial_send("ALARMA: 3 INTENTOS FALLIDOS (POSIBLE INTRUSO)\r\n"); /* AVISO */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    /* ---------- BUZZER ---------- */
    case STATE_BUZZER_STEP: /* CADA 250 ms */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            if (fire_on) {                                  /* EL INCENDIO MANDA: PITIDO RAPIDO */
                beep_on = !beep_on;                         /* SI SONABA SE CALLA Y AL REVES */
                alarm_buzzer_set(beep_on);                  /* BUZZER... */
                leds_fire_set(beep_on);                     /* ...Y LED ROJO AL MISMO RITMO */
            }
            else if (intruder_on) {                         /* ALARMA DE INTRUSO: "BIP-BIP... PAUSA" */
                beep_step++;                                /* SIGUIENTE CASILLA */
                if (beep_step >= INTRUDER_STEPS) {          /* ME PASE DE LA ULTIMA? */
                    beep_step = 0U;                         /* VUELVO A EMPEZAR */
                }
                alarm_buzzer_set(intruder_pattern[beep_step]); /* SUENA O SE CALLA SEGUN LA CASILLA */
            }
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO (SIN ALARMAS NO HACE NADA) */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    /* ---------- TEMPERATURA ---------- */
    case STATE_TEMP_UPDATE: /* PROMEDIO DEL LM35 */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            temp_x10 = lm35_get_celsius_x10();              /* DECIMAS DE GRADO */
            temp_valid = true;                              /* YA HAY UNA LECTURA */
            if ((!temp_high) && (temp_x10 > TEMP_HIGH_X10)) { /* PASO DE 30.0 C? */
                temp_high = true;                           /* TEMPERATURA ALTA */
                serial_send("ALERTA: TEMPERATURA ALTA\r\n"); /* AVISO (SE VE EN LA PANTALLA DE INICIO) */
                if ((!window_open) && (!fire_on) && (!rain_on)) { /* VENTANA CERRADA, SIN FUEGO Y SIN LLUVIA? */
                    window_set(true);                       /* LA ABRO PARA VENTILAR (SERVO 4) */
                    window_by_temp = true;                  /* ANOTO QUE LA ABRIO LA TEMPERATURA */
                    serial_send("VENTANA ABIERTA PARA VENTILAR\r\n");
                }
            }
            else if (temp_high && (temp_x10 < TEMP_NORMAL_X10)) { /* BAJO DE 29.0 C? */
                temp_high = false;                          /* TEMPERATURA NORMAL */
                serial_send("TEMPERATURA NORMAL\r\n");      /* AVISO */
                if (window_by_temp && (!fire_on)) {         /* LA HABIA ABIERTO LA TEMPERATURA (Y NO HAY FUEGO)? */
                    window_set(false);                      /* LA CIERRO OTRA VEZ (SERVO 4) */
                    window_by_temp = false;                 /* YA NO ESTA ABIERTA POR TEMPERATURA */
                    serial_send("VENTANA CERRADA (TEMPERATURA NORMAL)\r\n");
                }
            }
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* LA PANTALLA SE REFRESCA SOLA CADA SEGUNDO */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    /* ---------- LUZ DE AFUERA (LDR) ---------- */
    case STATE_LIGHT_CHECK: /* LEER LA LDR */
        state_entry_flag = 0U;                              /* [ENTER] YA CORRIO */
        dark_now = sensors_is_dark();                       /* PB10 = 1 -> OSCURO */
        serial_send(dark_now ? "AFUERA: OSCURO\r\n" : "AFUERA: HAY LUZ\r\n"); /* AVISO (SIEMPRE, PARA VER QUE LA LDR FUNCIONA) */
        if ((lights_mode == LIGHTS_AUTO) && (lights_count() != (dark_now ? (uint8_t)NUM_LIGHTS : 0U))) { /* AUTOMATICO Y NO ESTAN TODAS COMO DEBEN? */
            lights_set(dark_now);                           /* OSCURO = PRENDO, LUZ = APAGO */
        }
        if ((screen == SCREEN_MENU_LIGHTS) && (!message_active) && (!fire_on)) { /* ESTOY VIENDO EL MENU C? */
            current_state = STATE_SHOW_SCREEN;              /* LO REDIBUJO PARA QUE SE VEA EL CAMBIO */
        }
        else {                                              /* EN EL INICIO SE VE SOLO (SE REFRESCA CADA SEGUNDO) */
            current_state = STATE_IDLE;                     /* VUELVO A ESPERAR */
        }
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    /* ---------- CADA SEGUNDO ---------- */
    case STATE_CLOCK_UPDATE: /* RELOJ, PREGUNTA DE LUCES Y FIN DE SESION */
        state_entry_flag = 0U;                              /* [ENTER] YA CORRIO */
        current_state = STATE_IDLE;                         /* SI NO PASA NADA ESPECIAL, VUELVO A ESPERAR */
        rtc_ok = rtc_read(&now);                            /* LEO LA FECHA Y LA HORA */

        /* 1. LA SESION SE CIERRA SOLA A LOS 30 s SIN TECLAS */
        if (session_open && ((HAL_GetTick() - last_key_ms) >= T_SESSION_MS)) { /* SE ACABO EL TIEMPO? */
            session_open = false;                           /* CIERRO LA SESION */
            typed_clear();                                  /* BORRO LO QUE HUBIERA A MEDIAS */
            if (screen != SCREEN_QUESTION) {                /* SI NO ESTOY PREGUNTANDO ALGO... */
                screen = SCREEN_HOME;                       /* ...VUELVO AL INICIO */
                current_state = STATE_SHOW_SCREEN;          /* Y LO DIBUJO */
            }
            serial_send("SESION CERRADA (30 s SIN TECLAS)\r\n"); /* AVISO */
        }

        /* 2. LUCES POR HORARIO: A LAS 6:00 PM Y A LAS 6:00 AM SE PREGUNTA */
        if (rtc_ok && (lights_mode == LIGHTS_SCHEDULE) && (now.min == 0U) &&
            ((now.hour == LIGHTS_ON_HOUR) || (now.hour == LIGHTS_OFF_HOUR)) &&
            (last_question_hour != now.hour)) {             /* ES HORA EN PUNTO, TOCA PREGUNTAR Y NO SE HA PREGUNTADO */
            last_question_hour = now.hour;                  /* ANOTO QUE YA PREGUNTE A ESTA HORA */
            question_turn_on = (now.hour == LIGHTS_ON_HOUR); /* 6 PM = PRENDER, 6 AM = APAGAR */
            typed_clear();                                  /* SI HABIA ALGO A MEDIAS, LO BORRO */
            screen = SCREEN_QUESTION;                       /* PANTALLA DE LA PREGUNTA */
            message_active = false;                         /* LA PREGUNTA VA ENCIMA DE CUALQUIER MENSAJE */
            current_state = STATE_SHOW_SCREEN;              /* LA DIBUJO */
            serial_send(question_turn_on ? "SON LAS 6 PM: PRENDER LAS LUCES? (# = SI, * = NO)\r\n"
                                         : "SON LAS 6 AM: APAGAR LAS LUCES? (# = SI, * = NO)\r\n");
        }

        /* 3. LA PANTALLA DE INICIO SE REFRESCA CADA SEGUNDO (HORA Y TEMPERATURA) */
        if ((current_state == STATE_IDLE) && (screen == SCREEN_HOME) && (!message_active) && (!fire_on)) {
            screen_draw_home();                             /* REDIBUJO EL INICIO */
        }
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    /* ---------- PANTALLA ---------- */
    case STATE_SHOW_SCREEN: /* DIBUJAR LO QUE TOCA */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            screen_draw();                                  /* LA PANTALLA ACTUAL (O LA DEL INCENDIO) */
            if (!intruder_on) {                             /* SI NO HAY ALARMA DE INTRUSO... */
                leds_rgb_set(RGB_OFF);                      /* ...EL RGB SE APAGA AL VOLVER A UNA PANTALLA */
            }
            else {
                leds_rgb_set(RGB_MAGENTA);                  /* CON ALARMA SIGUE EN MAGENTA */
            }
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    /* ---------- TERMINAL ---------- */
    case STATE_SERIAL_COMMAND: /* LLEGO UN COMANDO */
        if (state_entry_flag) {                             /* [ENTER]: SOLO LA PRIMERA PASADA */
            serial_command(rx_line);                        /* LO INTERPRETO Y RESPONDO */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* TRANSICION INCONDICIONAL: A ESPERAR */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_ERROR: /* ESTADO TRAMPA */
    default:          /* CUALQUIER VALOR RARO TAMBIEN CAE AQUI */
        serial_send("ERROR: ESTADO INVALIDO, VUELVO AL INICIO\r\n"); /* AVISO */
        typed_clear();                                      /* EMPIEZO LIMPIO */
        screen = SCREEN_HOME;                               /* PANTALLA DE INICIO */
        current_state = STATE_SHOW_SCREEN;                  /* LA DIBUJO */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;
    }
}

/* ================= EVENTOS ================= */
/* ---------------------------------------------------------------------------
 * get_next_event()
 * QUE HACE : Revisa las banderas y los tiempos y devuelve A LO SUMO un evento.
 * COMO     : En orden de importancia: fuego, lluvia, terminal, teclado, buzzer,
 *            temperatura, luz de afuera, segundo y fin de mensaje.
 * LA LLAMA : STATE_IDLE en app_loop().
 * --------------------------------------------------------------------------- */
static Event_t get_next_event(void)                         /* CONVIERTE BANDERAS EN UN EVENTO */
{
    if (sensors_take_flame_change()) {                       /* 1. EL SENSOR DE LLAMA CAMBIO (YA SIN REBOTE) */
        return EV_FLAME_CHANGE;
    }
    if (sensors_take_rain_change()) {                        /* 2. EL SENSOR DE LLUVIA CAMBIO (YA SIN REBOTE) */
        return EV_RAIN_CHANGE;
    }
    if (serial_get_line(rx_line, sizeof rx_line)) {          /* 3. LLEGO UNA LINEA COMPLETA POR LA TERMINAL */
        return EV_SERIAL_LINE;
    }
    if (keypad_take_tick()) {                                /* 4. EL TIM9 AVISO (CADA 2 ms) */
        return EV_KEYPAD_TICK;
    }
    if (alarm_take_tick()) {                                 /* 5. EL TIM11 AVISO (CADA 250 ms) */
        return EV_BLINK_TICK;
    }
    if (lm35_take_ready()) {                                 /* 6. EL DMA LLENO 50 MUESTRAS (CADA 0.5 s) */
        return EV_TEMP_READY;
    }
    if (sensors_take_light_change()) {                       /* 7. LA LDR CAMBIO Y YA LLEVA 1 s QUIETA */
        return EV_LIGHT_CHANGE;
    }
    if ((HAL_GetTick() - second_start) >= T_SECOND_MS) {     /* 8. PASO UN SEGUNDO */
        second_start += T_SECOND_MS;                         /* EL SIGUIENTE SEGUNDO EMPIEZA AQUI */
        return EV_SECOND_TICK;
    }
    if (message_active && ((HAL_GetTick() - message_start) >= T_MESSAGE_MS)) { /* 9. YA PASARON LOS 3 s DEL MENSAJE */
        message_active = false;                              /* EL MENSAJE SE ACABO */
        return EV_MESSAGE_TIMEOUT;
    }
    return EV_NONE;                                          /* NO PASO NADA */
}

/* ================= TECLAS ================= */
/* ---------------------------------------------------------------------------
 * key_handle()
 * QUE HACE : Hace lo que toca con una tecla segun la pantalla en la que estoy.
 * COMO     : Un switch por pantalla. Cambia el estado de la casa o la pantalla y
 *            devuelve el siguiente estado de la FSM (casi siempre
 *            STATE_SHOW_SCREEN para redibujar; STATE_CHECK_PASSWORD con #).
 * LA LLAMA : STATE_KEY_PRESSED.
 * --------------------------------------------------------------------------- */
static State_t key_handle(char key)                         /* LA TECLA SEGUN LA PANTALLA */
{
    bool is_digit = ((key >= '0') && (key <= '9'));          /* ES UN NUMERO? */
    bool is_letter = ((key >= 'A') && (key <= 'D'));         /* ES UNA LETRA DE MENU? */
    uint8_t n = (uint8_t)(key - '0');                        /* EL NUMERO COMO VALOR (SOLO SIRVE SI is_digit) */
    char msg[48];                                            /* TEXTO PARA LA TERMINAL */

    /* LAS LETRAS ABREN LOS MENUS DESDE CUALQUIER PANTALLA, PERO SOLO CON LA SESION ABIERTA */
    if (is_letter && (screen != SCREEN_QUESTION)) {          /* A, B, C O D (MENOS DURANTE LA PREGUNTA) */
        if (!session_open) {                                 /* NO HAN PUESTO LA CLAVE? */
            message_show("PRIMERO PONGA", "    LA CLAVE");   /* AVISO POR 3 s */
            return STATE_IDLE;                               /* NO CAMBIO DE PANTALLA */
        }
        typed_clear();                                       /* POR SI HABIA ALGO A MEDIAS */
        switch (key) {                                       /* QUE MENU */
        case 'A': screen = SCREEN_MENU_DOORS;   break;       /* PUERTAS */
        case 'B': screen = SCREEN_MENU_WINDOW;  break;       /* VENTANA */
        case 'C': screen = SCREEN_MENU_LIGHTS;  break;       /* LUCES */
        default:  screen = SCREEN_OLD_PASSWORD; break;       /* 'D': CAMBIAR LA CLAVE (PASO 1: LA ACTUAL) */
        }
        return STATE_SHOW_SCREEN;                            /* DIBUJO EL MENU */
    }

    switch (screen) {                                        /* SEGUN DONDE ESTOY */

    case SCREEN_HOME: /* INICIO: UN NUMERO EMPIEZA LA CLAVE, * CIERRA LA SESION */
        if (is_digit) {                                      /* EMPIEZA A ESCRIBIR LA CLAVE */
            typed_clear();                                   /* EMPIEZO LIMPIO */
            (void)typed_add_or_delete(key);                  /* ESTE ES EL PRIMER NUMERO */
            screen = SCREEN_PASSWORD;                        /* PASO A LA PANTALLA DE LA CLAVE */
        }
        else if ((key == '*') && session_open) {             /* * = CERRAR LA SESION */
            session_open = false;                            /* YA NO SE PUEDE ENTRAR A LOS MENUS */
            serial_send("SESION CERRADA\r\n");               /* AVISO */
        }
        return STATE_SHOW_SCREEN;                            /* REDIBUJO */

    case SCREEN_PASSWORD: /* ESCRIBIENDO LA CLAVE */
        if (key == '#') {                                    /* # = CONFIRMAR */
            return STATE_CHECK_PASSWORD;                     /* LA FSM LA REVISA */
        }
        if (!typed_add_or_delete(key)) {                     /* * CON NADA ESCRITO = SALIR */
            screen = SCREEN_HOME;                            /* VUELVO AL INICIO */
        }
        return STATE_SHOW_SCREEN;                            /* REDIBUJO */

    case SCREEN_MENU_DOORS: /* A: 1, 2 O 3 ABRE O CIERRA ESA PUERTA */
        if ((key >= '1') && (key <= '3')) {                  /* NUMERO DE PUERTA VALIDO? */
            door_set(n - 1U, !door_open[n - 1U]);            /* SI ESTABA ABIERTA LA CIERRO Y AL REVES (SU SERVO) */
            (void)snprintf(msg, sizeof msg, "PUERTA %u %s\r\n", (unsigned int)n,
                           door_open[n - 1U] ? "ABIERTA" : "CERRADA");
            serial_send(msg);                                /* AVISO */
        }
        else if (key == '*') {                               /* * = SALIR */
            screen = SCREEN_HOME;                            /* VUELVO AL INICIO */
        }
        return STATE_SHOW_SCREEN;                            /* REDIBUJO (SE VE EL ESTADO NUEVO) */

    case SCREEN_MENU_WINDOW: /* B: 1 ABRE, 2 CIERRA */
        if ((key == '1') && rain_on) {                       /* ABRIR MIENTRAS LLUEVE? */
            message_show(" ESTA LLOVIENDO:", " VENTANA BLOQUEADA");   /* NO LA ABRO */
            return STATE_IDLE;
        }
        if (key == '1') {                                    /* ABRIR */
            window_set(true);                                /* SERVO 4 */
            window_by_temp = false;                          /* LA ABRIO LA PERSONA: LA TEMPERATURA YA NO LA CIERRA */
            serial_send("VENTANA ABIERTA\r\n");
        }
        else if (key == '2') {                               /* CERRAR */
            window_set(false);                               /* SERVO 4 */
            window_by_temp = false;                          /* LA CERRO LA PERSONA */
            serial_send("VENTANA CERRADA\r\n");
        }
        else if (key == '*') {                               /* SALIR */
            screen = SCREEN_HOME;
        }
        return STATE_SHOW_SCREEN;                            /* REDIBUJO */

    case SCREEN_MENU_LIGHTS: /* C: 1-3 UNA LUZ, 4 TODAS (MANUAL), 5 AUTOMATICO, 6 HORARIO */
        if ((key >= '1') && (key <= '3')) {                  /* 1 = SALA, 2 = HABITACION 1, 3 = HABITACION 2 */
            lights_mode = LIGHTS_MANUAL;                     /* A MANO: PASA A MANUAL */
            light_toggle((light_t)(key - '1'));              /* '1' -> 0 (SALA), '2' -> 1, '3' -> 2: LA CAMBIO */
        }
        else if (key == '4') {                               /* TODAS */
            lights_mode = LIGHTS_MANUAL;
            lights_set(lights_count() < (uint8_t)NUM_LIGHTS); /* SI FALTA ALGUNA, PRENDO TODAS; SI ESTAN TODAS, LAS APAGO */
        }
        else if (key == '5') {                               /* AUTOMATICO CON LA LDR */
            lights_mode = LIGHTS_AUTO;
            serial_send("LUCES: MODO AUTOMATICO (LDR)\r\n");
            lights_set(sensors_is_dark());                   /* DE UNA VEZ LAS PONGO COMO DICE LA LDR: OSCURO = PRENDIDAS */
        }
        else if (key == '6') {                               /* POR HORARIO CON EL RTC */
            lights_mode = LIGHTS_SCHEDULE;
            serial_send("LUCES: MODO HORARIO (6 PM / 6 AM)\r\n");
        }
        else if (key == '*') {                               /* SALIR */
            screen = SCREEN_HOME;
        }
        return STATE_SHOW_SCREEN;                            /* REDIBUJO */

    case SCREEN_OLD_PASSWORD:     /* D, PASO 1: CLAVE ACTUAL */
    case SCREEN_NEW_PASSWORD:     /* D, PASO 2: CLAVE NUEVA */
    case SCREEN_CONFIRM_PASSWORD: /* D, PASO 3: REPETIR LA NUEVA */
        if (key != '#') {                                    /* NUMERO O * */
            if (!typed_add_or_delete(key)) {                 /* * CON NADA ESCRITO = SALIR SIN CAMBIAR NADA */
                screen = SCREEN_HOME;
            }
            return STATE_SHOW_SCREEN;                        /* REDIBUJO LOS ASTERISCOS */
        }
        if (typed_len < PASSWORD_LEN) {                      /* # SIN LOS 4 NUMEROS */
            message_show(" FALTAN NUMEROS", " (SON 4)");     /* AVISO POR 3 s */
            return STATE_IDLE;
        }
        if (screen == SCREEN_OLD_PASSWORD) {                 /* PASO 1: REVISO LA CLAVE ACTUAL */
            if (strcmp(typed, password) != 0) {              /* NO ES LA ACTUAL? */
                typed_clear();                               /* BORRO Y LA PIDO OTRA VEZ */
                message_show(" CLAVE ACTUAL", " INCORRECTA");
                serial_send("CAMBIO DE CLAVE: LA ACTUAL ES INCORRECTA\r\n");
                return STATE_IDLE;
            }
            typed_clear();                                   /* ERA CORRECTA */
            screen = SCREEN_NEW_PASSWORD;                    /* PASO 2 */
            return STATE_SHOW_SCREEN;
        }
        if (screen == SCREEN_NEW_PASSWORD) {                 /* PASO 2: GUARDO LA NUEVA (TODAVIA NO LA CAMBIO) */
            (void)strcpy(new_password, typed);               /* LA GUARDO APARTE */
            typed_clear();
            screen = SCREEN_CONFIRM_PASSWORD;                /* PASO 3 */
            return STATE_SHOW_SCREEN;
        }
        if (strcmp(typed, new_password) == 0) {              /* PASO 3: COINCIDE CON LA DEL PASO 2? */
            (void)strcpy(password, new_password);            /* AHORA SI CAMBIO LA CLAVE */
            typed_clear();
            screen = SCREEN_HOME;                            /* VUELVO AL INICIO */
            screen_draw();                                   /* LO DIBUJO Y EL MENSAJE QUEDA ENCIMA */
            message_show("  CLAVE CAMBIADA", "");
            serial_send("CLAVE CAMBIADA\r\n");
            return STATE_IDLE;
        }
        typed_clear();                                       /* NO COINCIDEN: VUELVO AL PASO 2 */
        screen = SCREEN_NEW_PASSWORD;
        message_show(" NO COINCIDEN:", " ESCRIBALA DE NUEVO");
        serial_send("CAMBIO DE CLAVE: LAS CLAVES NUEVAS NO COINCIDEN\r\n");
        return STATE_IDLE;

    case SCREEN_QUESTION: /* PREGUNTA DEL HORARIO: # = SI, * = NO */
        if (key == '#') {                                    /* SI */
            lights_set(question_turn_on);                    /* PRENDO O APAGO SEGUN LA PREGUNTA */
            screen = SCREEN_HOME;
        }
        else if (key == '*') {                               /* NO */
            serial_send("LUCES: SIN CAMBIOS\r\n");
            screen = SCREEN_HOME;
        }
        return STATE_SHOW_SCREEN;                            /* REDIBUJO */

    default:                                                 /* PANTALLA RARA */
        screen = SCREEN_HOME;                                /* VUELVO AL INICIO */
        return STATE_SHOW_SCREEN;
    }
}

/* ---------------------------------------------------------------------------
 * typed_add_or_delete()
 * QUE HACE : Edita lo que se esta escribiendo (clave o clave nueva).
 * COMO     : Numero = lo agrega si van menos de 4; * = borra el ultimo. Letras y
 *            # no hacen nada aqui.
 * LA LLAMA : key_handle().
 * DEVUELVE : false si se oprimio * sin nada escrito (para salir); true si no.
 * --------------------------------------------------------------------------- */
static bool typed_add_or_delete(char key)                   /* EDITA LO ESCRITO */
{
    if ((key >= '0') && (key <= '9')) {                     /* NUMERO */
        if (typed_len < PASSWORD_LEN) {                     /* VAN MENOS DE 4? (EL QUINTO SE IGNORA) */
            typed[typed_len] = key;                         /* LO PONGO AL FINAL */
            typed_len++;                                    /* UNO MAS */
            typed[typed_len] = '\0';                        /* CIERRO EL TEXTO */
        }
    }
    else if (key == '*') {                                  /* BORRAR */
        if (typed_len == 0U) {                              /* NO HAY NADA? */
            return false;                                   /* EL QUE LLAMA DECIDE (SALIR) */
        }
        typed_len--;                                        /* UNO MENOS */
        typed[typed_len] = '\0';                            /* CIERRO EL TEXTO */
    }
    return true;                                            /* SIGO EN LA MISMA PANTALLA */
}

/* ---------------------------------------------------------------------------
 * typed_clear()
 * QUE HACE : Borra todo lo escrito.
 * COMO     : Cantidad en 0 y texto vacio.
 * LA LLAMA : Varios estados y key_handle().
 * --------------------------------------------------------------------------- */
static void typed_clear(void)                               /* BORRA LO ESCRITO */
{
    typed_len = 0U;                                         /* NADA ESCRITO */
    typed[0] = '\0';                                        /* TEXTO VACIO */
}

/* ================= CASA ================= */
/* ---------------------------------------------------------------------------
 * lights_set()
 * QUE HACE : Prende o apaga las tres luces blancas a la vez.
 * COMO     : Guarda el estado de cada una, escribe los tres pines (PB6, PA11,
 *            PA12: cada 2N2222 prende su LED) y lo avisa por la terminal.
 * LA LLAMA : key_handle() (menu C "todas", modo automatico y pregunta del
 *            horario) y STATE_LIGHT_CHECK (modo automatico).
 * --------------------------------------------------------------------------- */
static void lights_set(bool on)                             /* LAS TRES LUCES */
{
    for (uint8_t i = 0U; i < (uint8_t)NUM_LIGHTS; i++) {    /* SALA, HABITACION 1, HABITACION 2 */
        lights_on[i] = on;                                  /* GUARDO EL ESTADO DE CADA UNA */
    }
    leds_white_set(on);                                     /* LOS TRES PINES EN 1 (PRENDIDAS) O EN 0 (APAGADAS) */
    serial_send(on ? "LUCES PRENDIDAS (TODAS)\r\n" : "LUCES APAGADAS (TODAS)\r\n"); /* AVISO */
}

/* ---------------------------------------------------------------------------
 * light_toggle()
 * QUE HACE : Cambia una sola luz: si estaba prendida la apaga y al reves.
 * COMO     : Invierte su estado, escribe su pin con leds_light_set() y avisa
 *            cual fue por la terminal.
 * LA LLAMA : key_handle() (menu C, teclas 1, 2 y 3).
 * --------------------------------------------------------------------------- */
static void light_toggle(light_t light)                     /* UNA LUZ */
{
    static const char * const light_name[NUM_LIGHTS] = {"SALA", "HABITACION 1", "HABITACION 2"}; /* NOMBRES PARA LA TERMINAL */
    char msg[40];                                           /* TEXTO DEL AVISO */

    lights_on[light] = !lights_on[light];                   /* PRENDIDA <-> APAGADA */
    leds_light_set(light, lights_on[light]);                /* ESCRIBO SU PIN (SU 2N2222 PRENDE O APAGA EL LED) */
    (void)snprintf(msg, sizeof msg, "LUZ %s: %s\r\n", light_name[light], lights_on[light] ? "PRENDIDA" : "APAGADA");
    serial_send(msg);                                       /* EJ: "LUZ SALA: PRENDIDA" */
}

/* ---------------------------------------------------------------------------
 * lights_count()
 * QUE HACE : Cuenta cuantas luces estan prendidas.
 * COMO     : Recorre el arreglo lights_on[].
 * LA LLAMA : Menu C (tecla 4), STATE_LIGHT_CHECK y las pantallas.
 * DEVUELVE : 0, 1, 2 o 3.
 * --------------------------------------------------------------------------- */
static uint8_t lights_count(void)                           /* CUANTAS PRENDIDAS */
{
    uint8_t count = 0U;                                     /* EMPIEZO EN 0 */
    for (uint8_t i = 0U; i < (uint8_t)NUM_LIGHTS; i++) {    /* LAS TRES LUCES */
        if (lights_on[i]) {                                 /* ESTA PRENDIDA? */
            count++;                                        /* UNA MAS */
        }
    }
    return count;                                           /* RESULTADO */
}

/* ---------------------------------------------------------------------------
 * door_set()
 * QUE HACE : Abre o cierra una puerta.
 * COMO     : Guarda el estado y mueve su servo (puerta 0 = servo 1 principal,
 *            1 = servo 2 habitacion 1, 2 = servo 3 habitacion 2) con
 *            servo_open() o servo_close(), que usan los pulsos calibrados.
 * LA LLAMA : Incendio, lluvia, clave correcta y menu A.
 * --------------------------------------------------------------------------- */
static void door_set(uint8_t door, bool open)               /* UNA PUERTA */
{
    if (door >= NUM_DOORS) {                                /* NUMERO DE PUERTA INVALIDO? */
        return;                                             /* NO HAGO NADA */
    }
    door_open[door] = open;                                 /* GUARDO EL ESTADO (LO MUESTRA LA PANTALLA) */
    if (open) {
        servo_open((servo_t)door);                          /* EL ORDEN DE servo_t ES EL MISMO DE LAS PUERTAS */
    }
    else {
        servo_close((servo_t)door);
    }
}

/* ---------------------------------------------------------------------------
 * window_set()
 * QUE HACE : Abre o cierra la ventana de la sala.
 * COMO     : Guarda el estado y mueve el servo 4.
 * LA LLAMA : Incendio, lluvia, temperatura y menu B.
 * --------------------------------------------------------------------------- */
static void window_set(bool open)                           /* LA VENTANA */
{
    window_open = open;                                     /* GUARDO EL ESTADO */
    if (open) {
        servo_open(SERVO_WINDOW);                           /* SERVO 4 A "ABIERTO" */
    }
    else {
        servo_close(SERVO_WINDOW);                          /* SERVO 4 A "CERRADO" */
    }
}

/* ---------------------------------------------------------------------------
 * buzzer_stop_if_idle()
 * QUE HACE : Calla el buzzer solo si ya no queda ninguna alarma.
 * COMO     : Si sigue la de intruso, el buzzer queda con su ritmo; si no, se apaga.
 * LA LLAMA : STATE_FIRE_END y STATE_PASSWORD_OK.
 * --------------------------------------------------------------------------- */
static void buzzer_stop_if_idle(void)                       /* CALLAR SI NO HAY ALARMAS */
{
    if ((!fire_on) && (!intruder_on)) {                     /* NINGUNA ALARMA? */
        alarm_buzzer_set(false);                            /* SILENCIO */
    }
}

/* ================= PANTALLA ================= */
/* ---------------------------------------------------------------------------
 * message_show()
 * QUE HACE : Muestra un mensaje de dos lineas por 3 s encima de la pantalla.
 * COMO     : Escribe las filas 1 y 2, guarda la hora y prende message_active;
 *            get_next_event() avisa al terminar y la pantalla se redibuja.
 * LA LLAMA : Estados de la clave y key_handle().
 * --------------------------------------------------------------------------- */
static void message_show(const char *line1, const char *line2) /* MENSAJE TEMPORAL */
{
    lcd_write_line(1U, line1);                              /* FILA 1 */
    lcd_write_line(2U, line2);                              /* FILA 2 */
    message_start = HAL_GetTick();                          /* EMPIEZO A CONTAR LOS 3 s */
    message_active = true;                                  /* HAY UN MENSAJE ENCIMA */
}

/* ---------------------------------------------------------------------------
 * screen_draw()
 * QUE HACE : Dibuja la pantalla que toca (las 4 filas).
 * COMO     : Si hay incendio dibuja la alerta (tapa todo); si no, un switch con la
 *            pantalla actual. lcd_write_line rellena con espacios, asi no hay que
 *            borrar la LCD antes.
 * LA LLAMA : STATE_SHOW_SCREEN.
 * --------------------------------------------------------------------------- */
static void screen_draw(void)                               /* DIBUJA LA PANTALLA ACTUAL */
{
    char line[LCD_COLS + 1U];                               /* TEXTO DE UNA FILA */

    if (fire_on) {                                          /* EL INCENDIO TAPA TODO */
        lcd_write_line(0U, "!!!  INCENDIO  !!!");
        lcd_write_line(1U, "EVACUAR LA CASA");
        lcd_write_line(2U, "PUERTA ABIERTA");
        lcd_write_line(3U, "VENTANA CERRADA");
        return;
    }

    switch (screen) {                                       /* SEGUN LA PANTALLA */
    case SCREEN_PASSWORD:                                   /* ESCRIBIENDO LA CLAVE */
        screen_draw_password("INGRESE LA CLAVE", NULL);
        break;

    case SCREEN_OLD_PASSWORD:                               /* MENU D, PASO 1 */
        screen_draw_password("D: CLAVE ACTUAL", "PASO 1 DE 3");
        break;

    case SCREEN_NEW_PASSWORD:                               /* MENU D, PASO 2 */
        screen_draw_password("D: CLAVE NUEVA", "PASO 2 DE 3");
        break;

    case SCREEN_CONFIRM_PASSWORD:                           /* MENU D, PASO 3 */
        screen_draw_password("D: REPITA LA NUEVA", "PASO 3 DE 3");
        break;

    case SCREEN_MENU_DOORS:                                 /* MENU A: UNA FILA POR PUERTA */
        lcd_write_line(0U, "A: PUERTAS   *=SALIR");
        (void)snprintf(line, sizeof line, "1 PRINCIPAL     %s", open_text(door_open[0]));
        lcd_write_line(1U, line);
        (void)snprintf(line, sizeof line, "2 HABITACION 1  %s", open_text(door_open[1]));
        lcd_write_line(2U, line);
        (void)snprintf(line, sizeof line, "3 HABITACION 2  %s", open_text(door_open[2]));
        lcd_write_line(3U, line);
        break;

    case SCREEN_MENU_WINDOW:                                /* MENU B */
        lcd_write_line(0U, "B: VENTANA   *=SALIR");
        lcd_write_line(1U, window_open ? "ESTADO: ABIERTA" : "ESTADO: CERRADA");
        lcd_write_line(2U, "1 = ABRIR");
        lcd_write_line(3U, "2 = CERRAR");
        break;

    case SCREEN_MENU_LIGHTS:                                /* MENU C */
        (void)snprintf(line, sizeof line, "C:LUZ %-7s *SALIR",
                       (lights_mode == LIGHTS_AUTO) ? "AUTO" :
                       (lights_mode == LIGHTS_SCHEDULE) ? "HORARIO" : "MANUAL"); /* EJ: "C:LUZ MANUAL  *SALIR" */
        lcd_write_line(0U, line);                           /* FILA 0: MODO ACTUAL */
        (void)snprintf(line, sizeof line, "S:%-3s H1:%-3s H2:%-3s",
                       lights_on[LIGHT_LIVING] ? "ON" : "OFF",
                       lights_on[LIGHT_ROOM1] ? "ON" : "OFF",
                       lights_on[LIGHT_ROOM2] ? "ON" : "OFF");  /* EJ: "S:ON  H1:OFF H2:OFF" */
        lcd_write_line(1U, line);                           /* FILA 1: COMO ESTA CADA LUZ */
        lcd_write_line(2U, "1=SALA 2=HAB1 3=HAB2");         /* FILA 2: UNA POR UNA */
        lcd_write_line(3U, "4=TODAS 5=AUTO 6=HOR");         /* FILA 3: TODAS Y MODOS */
        break;

    case SCREEN_QUESTION:                                   /* PREGUNTA DEL HORARIO */
        (void)snprintf(line, sizeof line, "SON LAS %s", question_turn_on ? "6:00 PM" : "6:00 AM");
        lcd_write_line(0U, line);
        lcd_write_line(1U, question_turn_on ? "PRENDER LAS LUCES?" : "APAGAR LAS LUCES?");
        lcd_write_line(2U, "");
        lcd_write_line(3U, "#=SI           *=NO");
        break;

    case SCREEN_HOME:                                       /* INICIO */
    default:
        screen_draw_home();
        break;
    }
}

/* ---------------------------------------------------------------------------
 * screen_draw_home()
 * QUE HACE : Dibuja la pantalla de inicio.
 * COMO     : Fila 0 fecha y hora; fila 1 temperatura y luces; fila 2 puerta y ventana;
 *            fila 3 alarma de intruso, lluvia o ayuda de teclas.
 * LA LLAMA : screen_draw() y STATE_CLOCK_UPDATE (cada segundo).
 * --------------------------------------------------------------------------- */
static void screen_draw_home(void)                          /* PANTALLA DE INICIO */
{
    char line[LCD_COLS + 1U];                               /* TEXTO DE UNA FILA */

    if (rtc_ok) {                                           /* HAY HORA? */
        (void)snprintf(line, sizeof line, "%02u/%02u/%02u    %02u:%02u:%02u",
                       (unsigned int)(now.day % 100U), (unsigned int)(now.month % 100U), (unsigned int)(now.year % 100U),
                       (unsigned int)(now.hour % 100U), (unsigned int)(now.min % 100U), (unsigned int)(now.sec % 100U)); /* EJ: "10/12/26    18:05:32" (% 100 = SIEMPRE 2 CIFRAS) */
        lcd_write_line(0U, line);
    }
    else {
        lcd_write_line(0U, "SIN RTC");                      /* NO SE PUDO LEER EL RELOJ */
    }

    if (!temp_valid) {                                      /* TODAVIA NO HAY TEMPERATURA? */
        (void)snprintf(line, sizeof line, "TEMP:----   LUZ:%u/3", (unsigned int)lights_count()); /* LUCES PRENDIDAS DE 3 */
    }
    else if (temp_high) {                                   /* TEMPERATURA ALTA: LO MARCO */
        (void)snprintf(line, sizeof line, "T:%ld.%ldC ALTA LUZ:%u/3",
                       (long)(temp_x10 / 10), (long)(temp_x10 % 10), (unsigned int)lights_count()); /* EJ: "T:31.2C ALTA LUZ:1/3" */
    }
    else {                                                  /* TEMPERATURA NORMAL */
        (void)snprintf(line, sizeof line, "TEMP:%ld.%ldC  LUZ:%u/3",
                       (long)(temp_x10 / 10), (long)(temp_x10 % 10), (unsigned int)lights_count()); /* EJ: "TEMP:27.7C  LUZ:1/3" (PRENDIDAS DE 3) */
    }
    lcd_write_line(1U, line);                               /* FILA 1: TEMPERATURA Y LUCES */

    (void)snprintf(line, sizeof line, "PUERTA:%s VEN:%s",
                   open_text(door_open[DOOR_MAIN]), open_text(window_open)); /* EJ: "PUERTA:CERR VEN:CERR" */
    lcd_write_line(2U, line);                               /* FILA 2: PUERTA PRINCIPAL Y VENTANA */

    if (intruder_on) {                                      /* ALARMA DE INTRUSO? */
        lcd_write_line(3U, "!! ALARMA INTRUSO !!");
    }
    else if (rain_on) {                                     /* LLUEVE */
        lcd_write_line(3U, session_open ? "LLUVIA    A-D=MENU" : "LLUVIA: TODO CERRADO");
    }
    else if (session_open) {                                /* YA PUSO LA CLAVE */
        lcd_write_line(3U, "A-D=MENU    *=SALIR");
    }
    else {
        lcd_write_line(3U, "NUMEROS = CLAVE");
    }
}

/* ---------------------------------------------------------------------------
 * screen_draw_password()
 * QUE HACE : Dibuja la pantalla para escribir una clave (la de entrar o las del menu D).
 * COMO     : Titulo, asteriscos por cada numero, y en la fila 2 los intentos (si
 *            step es NULL, o sea la clave de entrar) o el paso del menu D.
 * LA LLAMA : screen_draw().
 * --------------------------------------------------------------------------- */
static void screen_draw_password(const char *title, const char *step) /* PANTALLA DE CLAVE */
{
    char line[LCD_COLS + 1U];                               /* TEXTO DE UNA FILA */
    char stars[PASSWORD_LEN + 1U];                          /* LOS ASTERISCOS */
    uint8_t i = 0U;                                         /* CONTADOR */

    for (i = 0U; i < typed_len; i++) {                      /* UN * POR NUMERO */
        stars[i] = '*';
    }
    stars[typed_len] = '\0';                                /* CIERRO EL TEXTO */

    lcd_write_line(0U, title);                              /* FILA 0 */
    (void)snprintf(line, sizeof line, "CLAVE: %s", stars);  /* EJ: "CLAVE: ***" */
    lcd_write_line(1U, line);                               /* FILA 1 */
    if (step == NULL) {                                     /* CLAVE DE ENTRAR: MUESTRO LOS INTENTOS */
        (void)snprintf(line, sizeof line, "INTENTOS: %u/%u",
                       (unsigned int)failed_attempts, (unsigned int)MAX_ATTEMPTS);
        lcd_write_line(2U, line);
    }
    else {                                                  /* MENU D: EN QUE PASO VOY */
        lcd_write_line(2U, step);
    }
    lcd_write_line(3U, "#=OK  *=BORRAR");                   /* FILA 3 */
}

/* ---------------------------------------------------------------------------
 * open_text()
 * QUE HACE : Texto corto para una puerta o ventana.
 * COMO     : true -> "ABIE", false -> "CERR".
 * LA LLAMA : Las funciones de dibujo.
 * --------------------------------------------------------------------------- */
static const char *open_text(bool open)                     /* ABIERTA O CERRADA */
{
    return open ? "ABIE" : "CERR";
}

/* ================= TERMINAL ================= */
/* ---------------------------------------------------------------------------
 * serial_command()
 * QUE HACE : Atiende los comandos para poner el reloj.
 * COMO     : sscanf busca "hora HH:MM:SS" o "fecha DD/MM/AA"; revisa rangos y
 *            escribe el RTC con rtc_write().
 * LA LLAMA : STATE_SERIAL_COMMAND.
 * --------------------------------------------------------------------------- */
static void serial_command(const char *cmd)                 /* COMANDO DE LA TERMINAL */
{
    unsigned int a = 0U;                                    /* PRIMER NUMERO */
    unsigned int b = 0U;                                    /* SEGUNDO NUMERO */
    unsigned int c = 0U;                                    /* TERCER NUMERO */
    rtc_time_t t;                                           /* FECHA Y HORA A ESCRIBIR */

    if (!rtc_read(&t)) {                                    /* PARTO DE LO QUE TIENE EL RELOJ */
        serial_send("ERROR: RTC NO RESPONDE\r\n");
        return;
    }
    if (sscanf(cmd, "hora %u:%u:%u", &a, &b, &c) == 3) {    /* "hora 18:00:00"? */
        if ((a > 23U) || (b > 59U) || (c > 59U)) {          /* FUERA DE RANGO? */
            serial_send("ERROR: hora HH:MM:SS (00-23, 00-59, 00-59)\r\n");
            return;
        }
        t.hour = (uint8_t)a;                                /* CAMBIO SOLO LA HORA */
        t.min  = (uint8_t)b;
        t.sec  = (uint8_t)c;
    }
    else if (sscanf(cmd, "fecha %u/%u/%u", &a, &b, &c) == 3) { /* "fecha 10/12/26"? */
        if ((b < 1U) || (b > 12U) || (c > 99U) || (a < 1U) ||
            (a > rtc_days_in_month((uint8_t)b, (uint8_t)c))) { /* FECHA INVALIDA? */
            serial_send("ERROR: fecha DD/MM/AA\r\n");
            return;
        }
        t.day   = (uint8_t)a;                               /* CAMBIO SOLO LA FECHA */
        t.month = (uint8_t)b;
        t.year  = (uint8_t)c;
    }
    else {                                                  /* NO LO ENTENDI */
        serial_send("COMANDOS: hora HH:MM:SS  |  fecha DD/MM/AA\r\n");
        return;
    }
    if (rtc_write(&t)) {                                    /* ESCRIBO EL RTC */
        last_question_hour = 0xFFU;                         /* SI CAMBIO LA HORA, SE PUEDE VOLVER A PREGUNTAR */
        serial_send("OK: RELOJ ACTUALIZADO\r\n");
    }
    else {
        serial_send("ERROR: NO SE PUDO ESCRIBIR EL RTC\r\n");
    }
}
