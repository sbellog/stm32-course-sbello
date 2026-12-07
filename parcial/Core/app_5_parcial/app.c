/*
 * app.c - ETAPA 5: PARCIAL COMPLETO
 * ORGANIZADO COMO UNA MAQUINA DE ESTADOS FINITOS (FSM), PATRON SWITCH-CASE.
 *
 * DOS MODOS. EL SW DEL JOYSTICK (O EL BOTON B1) CAMBIA DE MODO:
 *   MODE_JOYSTICK: UN CURSOR RECORRE LOS CAMPOS DIA, MES, ANIO, HORA, MIN, SEG, MOTOR.
 *                  IZQUIERDA/DERECHA = CAMBIAR DE CAMPO, ARRIBA/ABAJO = SUBIR/BAJAR.
 *                  LA FECHA Y LA HORA SE GUARDAN EN EL RTC DS1307 (I2C).
 *   MODE_SERIAL  : CAPTURA ADC. LA LCD MUESTRA X, Y EN CUENTAS Y EN VOLTIOS.
 * LOS COMANDOS UART (commands.c) FUNCIONAN EN LOS DOS MODOS.
 * EL MODO ES UN DATO QUE CONSULTAN LOS ESTADOS (QUE SE DIBUJA, SI SE LEE EL JOYSTICK).
 *
 * TIMERS : TIM10 = LED (heartbeat), TIM1 = PWM DEL MOTOR, TIM2 = DISPARO DEL ADC,
 *          TIM3 = ENCODER, TIM9 = ANTIRREBOTE DEL SW.
 * RELOJ  : 100 MHz CON EL PLL. MCO1 ACTIVO EN PA8.
 *
 *
 * ===================== FSM ===================== *
 *
 * LA FSM DECIDE QUE PASA (POLITICA), LAS FUNCIONES DE common/ HACEN EL COMO (HARDWARE).
 * LOS CALLBACKS DE LA HAL SOLO LEVANTAN BANDERAS (BOTON, LINEA UART, CAPTURA LISTA),
 * get_next_event() LAS CONVIERTE EN UN EVENTO Y EL while(1) NUNCA SE BLOQUEA ESPERANDO.
 * LOS PERIODOS (JOYSTICK, ENCODER, LCD, STREAM) SE CUENTAN CON HAL_GetTick() (SYSTICK DE 1 ms).
 *
 *   Estado actual       Evento               Estado siguiente     Accion [ENTER]
 *   ------------------  -------------------  -------------------  ------------------------------
 *   STATE_IDLE          EV_BUTTON            STATE_TOGGLE_MODE    -
 *   STATE_IDLE          EV_COMMAND           STATE_COMMAND        -
 *   STATE_IDLE          EV_CAPTURE_DONE      STATE_CAPTURE_DONE   -
 *   STATE_IDLE          EV_JOYSTICK_TICK     STATE_JOYSTICK       -
 *   STATE_IDLE          EV_ENCODER_TICK      STATE_ENCODER        -
 *   STATE_IDLE          EV_LCD_TICK          STATE_LCD            -
 *   STATE_IDLE          EV_STREAM_TICK       STATE_STREAM         -
 *   STATE_TOGGLE_MODE   (incondicional)      STATE_LCD            mode_toggle()
 *   STATE_COMMAND       (incondicional)      STATE_LCD            commands_run()
 *   STATE_CAPTURE_DONE  (incondicional)      STATE_IDLE           commands_report_capture()
 *   STATE_JOYSTICK      hubo cambio          STATE_LCD            joystick_task()
 *   STATE_JOYSTICK      sin cambio           STATE_IDLE           joystick_task()
 *   STATE_ENCODER       (incondicional)      STATE_IDLE           encoder_update()
 *   STATE_LCD           (incondicional)      STATE_IDLE           lcd_task()
 *   STATE_STREAM        (incondicional)      STATE_IDLE           stream_send()
 *   STATE_ERROR         (cualquiera)         STATE_IDLE           recuperacion
 */
#include <stdio.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "serial.h"
#include "lcd.h"
#include "rtc.h"
#include "joystick.h"
#include "motor.h"
#include "encoder.h"
#include "commands.h"

#define T_JOYSTICK_MS   150U    /* LEER EL JOYSTICK (Y REPETIR SI SE MANTIENE) */
#define T_STREAM_MS     200U    /* ENVIAR LA CAPTURA ADC */
#define T_LCD_MS        250U    /* REFRESCAR LA PANTALLA */
#define T_ENCODER_MS    500U    /* MEDIR LA VELOCIDAD DEL MOTOR */
#define MOTOR_STEP      10      /* CADA MOVIMIENTO CAMBIA EL MOTOR 10 % */

/* ESTADOS DE LA FSM (EL QUE) */
typedef enum {                                              /* LISTA DE ESTADOS */
    STATE_IDLE,             /* REPOSO: ESPERA UN EVENTO SIN HACER NADA MAS (NO BLOQUEA) */
    STATE_TOGGLE_MODE,      /* CAMBIA ENTRE MODO JOYSTICK Y MODO SERIAL */
    STATE_COMMAND,          /* EJECUTA LA LINEA QUE LLEGO POR LA UART */
    STATE_CAPTURE_DONE,     /* AVISA POR UART QUE LA CAPTURA DE 512 MUESTRAS TERMINO */
    STATE_JOYSTICK,         /* LEE LA DIRECCION Y MUEVE EL CURSOR O CAMBIA EL CAMPO */
    STATE_ENCODER,          /* CALCULA LAS RPM DEL MOTOR */
    STATE_LCD,              /* REDIBUJA LA PANTALLA SEGUN EL MODO */
    STATE_STREAM,           /* ENVIA UNA LINEA CON LA LECTURA ADC (SI stream on) */
    STATE_ERROR,            /* ESTADO INVALIDO (TRAMPA): SE RECUPERA HACIA STATE_IDLE */
    NUM_STATES              /* CENTINELA: CANTIDAD DE ESTADOS, SIRVE PARA VALIDAR EL RANGO */
} State_t;                                                  /* NOMBRE DEL TIPO */

/* EVENTOS DE LA FSM */
typedef enum {                                              /* LISTA DE EVENTOS */
    EV_NONE,                /* NO HA OCURRIDO NADA */
    EV_BUTTON,              /* PULSACION CONFIRMADA DEL SW O DE B1 (EXTI + TIM9) */
    EV_COMMAND,             /* LLEGO UNA LINEA COMPLETA POR LA USART2 (DMA + IDLE) */
    EV_CAPTURE_DONE,        /* EL DMA TERMINO LA CAPTURA DE 512 MUESTRAS */
    EV_JOYSTICK_TICK,       /* VENCIO EL PERIODO DEL JOYSTICK (SOLO EN MODO JOYSTICK) */
    EV_ENCODER_TICK,        /* VENCIO EL PERIODO DEL ENCODER */
    EV_LCD_TICK,            /* VENCIO EL PERIODO DE LA PANTALLA */
    EV_STREAM_TICK          /* VENCIO EL PERIODO DEL STREAM (SOLO CON stream on) */
} Event_t;                                                  /* NOMBRE DEL TIPO */

/* MODOS DE TRABAJO (LOS CONSULTAN LOS ESTADOS) */
typedef enum {                                              /* LOS DOS MODOS */
    MODE_JOYSTICK = 0,                                      /* EDITO FECHA, HORA Y MOTOR CON EL JOYSTICK */
    MODE_SERIAL                                             /* MUESTRO LA CAPTURA ADC */
} app_mode_t;                                               /* NOMBRE DEL TIPO */

typedef enum {                                              /* LOS CAMPOS QUE SE EDITAN CON EL JOYSTICK */
    FIELD_DAY = 0,                                          /* DIA DEL MES */
    FIELD_MONTH,                                            /* MES */
    FIELD_YEAR,                                             /* ANIO (2 DIGITOS) */
    FIELD_HOUR,                                             /* HORA */
    FIELD_MIN,                                              /* MINUTOS */
    FIELD_SEC,                                              /* SEGUNDOS */
    FIELD_MOTOR,                                            /* VELOCIDAD DEL MOTOR */
    FIELD_COUNT                 /* CANTIDAD DE CAMPOS (SIEMPRE AL FINAL) */
} app_field_t;                                              /* NOMBRE DEL TIPO */

/* VARIABLES DE LA FSM */
State_t current_state = STATE_IDLE;         /* ESTADO ACTUAL, SIEMPRE INICIA EN REPOSO */
uint8_t state_entry_flag = 1U;              /* VALE 1 AL LLEGAR A UN ESTADO: SU ACCION [ENTER] CORRE UNA SOLA VEZ */

static app_mode_t mode = MODE_JOYSTICK;                     /* ARRANCO EN MODO JOYSTICK */
static app_field_t field = FIELD_DAY;                       /* EL CURSOR ARRANCA EN EL DIA */
static rtc_time_t now_time;                 /* ULTIMA FECHA/HORA LEIDA */
static int8_t last_dir_x = 0;               /* PARA MOVER EL CURSOR UNA VEZ POR MOVIMIENTO */
static bool joystick_changed = false;       /* LO PONE joystick_task() SI HAY QUE REDIBUJAR */
static char cmd_line[SERIAL_LINE_SIZE];     /* LINEA RECIBIDA QUE EJECUTA STATE_COMMAND */
static uint32_t t_joy = 0U;                                 /* ULTIMA VEZ QUE LEI EL JOYSTICK (ms) */
static uint32_t t_stream = 0U;                              /* ULTIMO ENVIO DEL STREAM (ms) */
static uint32_t t_lcd = 0U;                                 /* ULTIMO REFRESCO DE LA LCD (ms) */
static uint32_t t_enc = 0U;                                 /* ULTIMA MEDIDA DEL ENCODER (ms) */

/* NOMBRE CORTO DE CADA CAMPO Y SU POSICION {FILA, COLUMNA} EN LA LCD */
static const char *field_name[FIELD_COUNT] = {"DIA", "MES", "ANO", "HOR", "MIN", "SEG", "MOT"}; /* LO QUE SE VE EN LA LINEA 4: ED:DIA, ED:MES... */
static const uint8_t field_pos[FIELD_COUNT][2] = {          /* DONDE QUEDA EL CURSOR EN CADA CAMPO */
    {1U, 8U},  {1U, 11U}, {1U, 14U},        /* "FECHA: 27/11/26"     */
    {2U, 8U},  {2U, 11U}, {2U, 14U},        /* "HORA : 20:49:05"     */
    {3U, 9U}                                /* "MOTOR:+050% ED:DIA"  */
};

static Event_t get_next_event(void);                        /* CONVIERTE BANDERAS Y TIEMPOS EN UN EVENTO */
static bool    timer_expired(uint32_t *last, uint32_t period); /* true SI YA PASO EL PERIODO */
static void    mode_toggle(void);                           /* CAMBIA ENTRE LOS DOS MODOS */
static void    joystick_task(void);                         /* LEE LA DIRECCION Y MUEVE EL CURSOR O EL VALOR */
static void    field_change(int8_t delta);                  /* SUBE O BAJA EL CAMPO SELECCIONADO */
static uint8_t wrap_value(int32_t value, int32_t delta, uint8_t min, uint8_t max); /* SUMA Y DA LA VUELTA EN EL RANGO */
static void    lcd_task(void);                              /* DIBUJA LA LCD SEGUN EL MODO */
static void    lcd_show_joystick_mode(void);                /* PANTALLA DEL MODO JOYSTICK */
static void    lcd_show_serial_mode(void);                  /* PANTALLA DEL MODO SERIAL */
static void    stream_send(void);                           /* UNA LINEA DEL STREAM POR UART */

/*
 ==============================================================================
 PARTES DEL PARCIAL: QUE HACE CADA UNA, DONDE ESTA Y COMO SE USA
 ==============================================================================

 PANTALLA LCD 20x4 (common/lcd.c + common/i2c_bus.c)
   - Va por I2C1: PB8 = SCL, PB9 = SDA, direccion 0x24 (modulo PCF8574).
   - Se configura en app_init() con lcd_init(). Si no responde, se avisa por
     la terminal y el programa sigue.
   - La dibuja lcd_task() cada 250 ms (STATE_LCD) y tambien justo despues de
     un comando, de un cambio de modo o de un movimiento del joystick.
   - MODO JOYSTICK: titulo, FECHA, HORA y MOTOR + el campo que se edita (ED:).
     El cursor subrayado queda sobre el campo elegido.
   - MODO SERIAL  : X y Y del joystick en cuentas y en voltios, y en la ultima
     fila la hora, el % del motor (M) y las RPM (R).

 RELOJ DS1307 (common/rtc.c)
   - Comparte el bus I2C con la LCD, direccion 0x68. Tiene pila CR2032, asi
     que no pierde la hora al desconectar la tarjeta.
   - Se configura en app_init() con rtc_init(). Si el reloj estaba detenido
     (bit CH = 1) lo arranca en 00:00:00 01/01/26.
   - Se lee en lcd_task() y se escribe en field_change() (joystick) o con
     los comandos:   hora HH:MM:SS    fecha DD/MM/AA    rtc    rtc estado

 JOYSTICK (common/joystick.c)
   - VRX -> PA0 (ADC1 canal 0), VRY -> PA1 (ADC1 canal 1), alimentado a 3.3 V.
   - SW -> PA4 (EXTI4) con filtro RC; B1 -> PC13 (EXTI15_10). Los dos hacen
     lo mismo: cambiar de modo. El TIM9 espera 30 ms para el antirrebote.
   - Se configura en app_init() con joystick_init() (ADC + DMA + TIM2 + botones).
   - En MODO JOYSTICK, joystick_task() se ejecuta cada 150 ms (STATE_JOYSTICK):
       izquierda/derecha = cambiar de campo (DIA, MES, ANO, HOR, MIN, SEG, MOT)
       arriba/abajo      = subir o bajar el valor del campo (field_change()).
     Cuenta como movimiento si la lectura pasa de 3000 o baja de 1000.

 ADC (common/joystick.c)
   - 12 bits (0..4095 = 0..3.3 V). Convierte los 2 canales cada vez que el
     TIM2 manda la senal TRGO (EXTSEL = TIM2_TRGO, EXTEN = flanco de subida).
   - El DMA2 Stream0 copia las muestras a memoria en modo circular.
   - Con una captura se llenan dos arreglos de 512 muestras (X y Y).
   - Comandos:   adc    adc rate HZ    adc captura    adc datos    stream on|off
     STATE_CAPTURE_DONE avisa cuando la captura termina y stream_send()
     (STATE_STREAM) manda una linea cada 200 ms si se escribio stream on.

 MOTOR DC + ENCODER (common/motor.c + common/encoder.c)
   - DRV8833: PA10 -> IN1 (TIM1 canal 3) y PA9 -> IN2 (TIM1 canal 2), PWM de
     20 kHz. El signo de la velocidad dice el sentido de giro.
   - Encoder: canal A -> PA6 y canal B -> PA7, TIM3 en modo encoder x4.
   - Se configuran en app_init() con motor_init() y encoder_init().
   - Velocidad con el joystick (campo MOT, de 10 en 10 %) o con los comandos:
       motor N (-100..100)    motor stop    motor estado
   - encoder_update() calcula las RPM cada 500 ms (STATE_ENCODER).

 TERMINAL SERIAL (common/serial.c + commands.c + cmd_parser.c)
   - USART2 (PA2 TX, PA3 RX) por el USB del ST-LINK, 115200 8N1. En CoolTerm
     se escribe el comando en minuscula y Enter. help muestra la lista.
   - La linea llega por DMA + IDLE, get_next_event() la vuelve EV_COMMAND y
     STATE_COMMAND la ejecuta con commands_run(). Funciona en los dos modos.

 MCO1 Y LED (common/mco.c + common/heartbeat.c, se inician en main.c)
   - PA8 saca el reloj elegido: mco    mco src hsi|lse|pll    mco div 1..5
   - El LED LD2 (PA5) cambia cada 250 ms con el TIM10: muestra que el micro
     no se ha bloqueado.
 ==============================================================================
*/

/* ================= INICIO ================= */
/* ---------------------------------------------------------------------------
 * app_init()
 * QUE HACE : Inicializa todos los modulos del parcial y deja la FSM en reposo.
 * COMO     : UART, LCD, RTC, joystick (ADC + DMA + TIM2 + botones), motor (TIM1) y
 *            encoder (TIM3); avisa por la terminal si falta la LCD o el RTC.
 * LA LLAMA : main(), una sola vez.
 * --------------------------------------------------------------------------- */
void app_init(void)                                         /* SE LLAMA UNA SOLA VEZ DESDE main() */
{
    serial_init();                                           /* USART2 115200 8N1 (PA2/PA3 AF7) + DMA1 STREAM5 + IDLE. VA PRIMERO PARA PODER AVISAR ERRORES */
    serial_send("\r\n\r\n===== PARCIAL: RELOJ + JOYSTICK + MOTOR =====\r\n"); /* MENSAJE DE BIENVENIDA */
    if (!lcd_init()) {                                       /* I2C1 (PB8/PB9 AF4, 100 kHz) + ACK EN 0x24 + SECUENCIA DE ARRANQUE DEL HD44780 */
        serial_send("AVISO: LCD NO ENCONTRADA\r\n");        /* SI NO LA ENCUENTRO, AVISO Y SIGO */
    }
    if (!rtc_init()) {                                       /* ACK EN 0x68 Y, SI EL BIT CH ESTA EN 1, ARRANCA EL OSCILADOR DEL DS1307 */
        serial_send("AVISO: RTC NO RESPONDE\r\n");               /* SI NO CONTESTA, AVISO Y SIGO */
    }
    joystick_init();                                         /* ADC1 (PA0/PA1) + DMA2 STREAM0 CIRCULAR + TIM2 TRGO 20 kHz + EXTI4/EXTI13 + TIM9 */
    motor_init();                                            /* TIM1 PWM 20 kHz EN CH3 (PA10 = IN1) Y CH2 (PA9 = IN2), ARRANCA EN 0 % */
    encoder_init();                                          /* TIM3 EN MODO ENCODER x4 (PA6 = A, PA7 = B) */
    lcd_show_cursor(true);                                   /* COMANDO 0x0E AL HD44780: CURSOR SUBRAYADO VISIBLE (MODO JOYSTICK) */
    serial_send("MODO JOYSTICK. OPRIMA EL SW PARA CAMBIAR DE MODO. ESCRIBA help PARA VER LOS COMANDOS.\r\n"); /* INSTRUCCIONES POR LA TERMINAL */
    current_state = STATE_IDLE;                             /* LA FSM ARRANCA EN REPOSO */
    state_entry_flag = 1U;                                  /* PARA QUE EL [ENTER] DE IDLE CORRA */
}

/* ================= FSM ================= */
/* main.c LLAMA ESTA FUNCION DENTRO DE SU while(1): CADA LLAMADA ES UNA PASADA DEL CICLO.
   REGLA DE NO BLOQUEO: NO HAY HAL_Delay(), CADA PASADA PROCESA A LO SUMO UN EVENTO Y UNA TRANSICION */
/* ---------------------------------------------------------------------------
 * app_loop()
 * QUE HACE : Una pasada de la maquina de estados (FSM).
 * COMO     : Valida el estado; en IDLE pide un evento y escoge el siguiente estado;
 *            los demas estados hacen su tarea una sola vez en [ENTER] y vuelven a
 *            IDLE o pasan a STATE_LCD. Nunca se bloquea.
 * LA LLAMA : main(), en cada vuelta del while(1).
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
        /* [ENTER] AQUI NO HAY NADA QUE PREPARAR */
        if (state_entry_flag) {                             /* SOLO LA PRIMERA PASADA EN ESTE ESTADO */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }

        /* [DO] SOLO IDLE CONSUME EVENTOS */
        current_event = get_next_event();                   /* LEO LAS BANDERAS: A LO SUMO UN EVENTO */

        /* TRANSICIONES */
        if (current_event == EV_BUTTON) {                   /* SE OPRIMIO EL SW O B1 */
            current_state = STATE_TOGGLE_MODE;              /* SIGUIENTE ESTADO: STATE_TOGGLE_MODE */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        else if (current_event == EV_COMMAND) {             /* LLEGO UNA LINEA POR LA UART */
            current_state = STATE_COMMAND;                  /* SIGUIENTE ESTADO: STATE_COMMAND */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        else if (current_event == EV_CAPTURE_DONE) {        /* TERMINO LA CAPTURA DE 512 */
            current_state = STATE_CAPTURE_DONE;             /* SIGUIENTE ESTADO: STATE_CAPTURE_DONE */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        else if (current_event == EV_JOYSTICK_TICK) {       /* PASARON 150 ms (MODO JOYSTICK) */
            current_state = STATE_JOYSTICK;                 /* SIGUIENTE ESTADO: STATE_JOYSTICK */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        else if (current_event == EV_ENCODER_TICK) {        /* PASARON 500 ms */
            current_state = STATE_ENCODER;                  /* SIGUIENTE ESTADO: STATE_ENCODER */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        else if (current_event == EV_LCD_TICK) {            /* PASARON 250 ms */
            current_state = STATE_LCD;                      /* SIGUIENTE ESTADO: STATE_LCD */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        else if (current_event == EV_STREAM_TICK) {         /* PASARON 200 ms (CON stream on) */
            current_state = STATE_STREAM;                   /* SIGUIENTE ESTADO: STATE_STREAM */
            state_entry_flag = 1U;                          /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        }
        break;

    case STATE_TOGGLE_MODE: /* CAMBIO DE MODO */
        /* [ENTER] CAMBIA EL MODO Y AVISA POR UART */
        if (state_entry_flag) {                             /* SOLO LA PRIMERA PASADA EN ESTE ESTADO */
            mode_toggle();                                  /* CAMBIO EL MODO Y AVISO POR UART */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        /* TRANSICION INCONDICIONAL: SE REDIBUJA LA PANTALLA DE UNA VEZ */
        current_state = STATE_LCD;                          /* SIGUIENTE ESTADO: STATE_LCD */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_COMMAND: /* COMANDO UART */
        /* [ENTER] EJECUTA LA LINEA (LOS COMANDOS FUNCIONAN EN LOS DOS MODOS) */
        if (state_entry_flag) {                             /* SOLO LA PRIMERA PASADA EN ESTE ESTADO */
            commands_run(cmd_line);                          /* PARSER + switch: EJECUTA EL COMANDO Y RESPONDE POR LA USART2 */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        /* TRANSICION INCONDICIONAL: EL COMANDO PUDO CAMBIAR HORA, FECHA O MOTOR */
        current_state = STATE_LCD;                          /* SIGUIENTE ESTADO: STATE_LCD */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_CAPTURE_DONE: /* CAPTURA TERMINADA */
        /* [ENTER] AVISA UNA SOLA VEZ */
        if (state_entry_flag) {                             /* SOLO LA PRIMERA PASADA EN ESTE ESTADO */
            commands_report_capture();                      /* AVISO QUE YA SE PUEDE USAR adc datos */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* SIGUIENTE ESTADO: STATE_IDLE */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_JOYSTICK: /* LECTURA DEL JOYSTICK */
        /* [ENTER] MUEVE EL CURSOR O CAMBIA EL CAMPO SEGUN LA DIRECCION */
        if (state_entry_flag) {                             /* SOLO LA PRIMERA PASADA EN ESTE ESTADO */
            joystick_task();                                /* LEO EL JOYSTICK Y DEJO joystick_changed */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        /* TRANSICION: SI ALGO CAMBIO SE REDIBUJA DE UNA VEZ, SI NO SE VUELVE AL REPOSO */
        if (joystick_changed) {                             /* SI SE MOVIO EL CURSOR O CAMBIO UN VALOR... */
            current_state = STATE_LCD;                      /* SIGUIENTE ESTADO: STATE_LCD */
        }
        else {
            current_state = STATE_IDLE;                     /* SIGUIENTE ESTADO: STATE_IDLE */
        }
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_ENCODER: /* VELOCIDAD DEL MOTOR */
        /* [ENTER] PULSOS DEL TIM3 EN LOS ULTIMOS 500 ms -> RPM */
        if (state_entry_flag) {                             /* SOLO LA PRIMERA PASADA EN ESTE ESTADO */
            encoder_update(T_ENCODER_MS);                    /* LEE TIM3_CNT, RESTA CON LA LECTURA ANTERIOR Y CALCULA LAS RPM DE ESTOS 500 ms */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* SIGUIENTE ESTADO: STATE_IDLE */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_LCD: /* PANTALLA */
        /* [ENTER] LEE EL RTC Y DIBUJA SEGUN EL MODO */
        if (state_entry_flag) {                             /* SOLO LA PRIMERA PASADA EN ESTE ESTADO */
            lcd_task();                                     /* LEO EL RTC Y DIBUJO LAS 4 FILAS */
            t_lcd = HAL_GetTick();                           /* HAL_GetTick() = ms DESDE EL ARRANQUE (CONTADOS POR EL SYSTICK): EL PROXIMO REFRESCO ES EN 250 ms */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* SIGUIENTE ESTADO: STATE_IDLE */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_STREAM: /* ENVIO CONTINUO */
        /* [ENTER] UNA LINEA CON LA LECTURA ADC, LA FECHA/HORA Y EL MOTOR */
        if (state_entry_flag) {                             /* SOLO LA PRIMERA PASADA EN ESTE ESTADO */
            stream_send();                                  /* ENVIO UNA LINEA CON ADC, HORA Y MOTOR */
            state_entry_flag = 0U;                          /* [ENTER] YA CORRIO */
        }
        current_state = STATE_IDLE;                         /* SIGUIENTE ESTADO: STATE_IDLE */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;

    case STATE_ERROR: /* STATE_ERROR COMPARTE CODIGO CON default PORQUE LA RECUPERACION ES LA MISMA */
    default: /* TRAMPA: CUALQUIER ESTADO DESCONOCIDO SE RECUPERA DE FORMA SEGURA HACIA EL REPOSO */
        current_state = STATE_IDLE;                         /* SIGUIENTE ESTADO: STATE_IDLE */
        state_entry_flag = 1U;                              /* AL LLEGAR, SU [ENTER] CORRE UNA VEZ */
        break;
    }                                                       /* FIN DEL switch */
}

/* ================= FUNCIONES DRIVER DE LA FSM (EL COMO) ================= */

/* CONVIERTE LAS BANDERAS Y LOS PERIODOS VENCIDOS EN UN EVENTO.
   PRIORIDAD: BOTON > COMANDO > CAPTURA > JOYSTICK > ENCODER > LCD > STREAM.
   LOS QUE NO SE ATIENDEN EN ESTA PASADA QUEDAN PENDIENTES PARA LA SIGUIENTE */
/* ---------------------------------------------------------------------------
 * get_next_event()
 * QUE HACE : Convierte las banderas y los periodos vencidos en UN evento.
 * COMO     : Revisa en orden de prioridad: boton, linea UART, captura lista,
 *            joystick (150 ms), encoder (500 ms), LCD (250 ms) y stream (200 ms).
 * LA LLAMA : STATE_IDLE, en app_loop().
 * --------------------------------------------------------------------------- */
static Event_t get_next_event(void)                         /* CONVIERTE BANDERAS EN UN EVENTO */
{
    if (joystick_take_button_event()) {                      /* LEE Y BAJA LA BANDERA QUE DEJO EL TIM9 (PULSACION CONFIRMADA) */
        return EV_BUTTON;                                   /* PRIORIDAD 1 */
    }
    if (serial_get_line(cmd_line, sizeof cmd_line)) {        /* LEE Y BAJA LA BANDERA DE LINEA COMPLETA QUE DEJO EL CALLBACK DE LA UART */
        return EV_COMMAND;                                  /* PRIORIDAD 2 */
    }
    if (commands_capture_finished()) {                       /* LA BANDERA QUE DEJO EL CALLBACK TC DEL DMA DEL ADC */
        return EV_CAPTURE_DONE;                             /* PRIORIDAD 3 */
    }
    if ((mode == MODE_JOYSTICK) && timer_expired(&t_joy, T_JOYSTICK_MS)) { /* SOLO EN MODO JOYSTICK */
        return EV_JOYSTICK_TICK;                            /* PRIORIDAD 4 */
    }
    if (timer_expired(&t_enc, T_ENCODER_MS)) {              /* CADA 500 ms */
        return EV_ENCODER_TICK;                             /* PRIORIDAD 5 */
    }
    if (timer_expired(&t_lcd, T_LCD_MS)) {                  /* CADA 250 ms */
        return EV_LCD_TICK;                                 /* PRIORIDAD 6 */
    }
    if (commands_stream_on() && timer_expired(&t_stream, T_STREAM_MS)) { /* SOLO SI EL USUARIO ESCRIBIO stream on */
        return EV_STREAM_TICK;                              /* PRIORIDAD 7 */
    }
    return EV_NONE;                                         /* NO PASO NADA */
}

/* true SI YA PASO EL PERIODO DESDE LA ULTIMA VEZ (Y REARRANCA LA CUENTA) */
/* ---------------------------------------------------------------------------
 * timer_expired()
 * QUE HACE : Dice si ya paso un periodo, sin bloquear.
 * COMO     : Compara HAL_GetTick() con la ultima vez; si ya paso, guarda la hora
 *            actual y devuelve true.
 * LA LLAMA : get_next_event().
 * --------------------------------------------------------------------------- */
static bool timer_expired(uint32_t *last, uint32_t period)  /* MIDE PERIODOS CON EL SYSTICK */
{
    uint32_t now = HAL_GetTick();                            /* ms DESDE QUE ARRANCO EL MICRO (VARIABLE uwTick QUE SUBE EL SYSTICK) */

    if ((now - *last) < period) {                           /* TODAVIA NO SE CUMPLE EL PERIODO */
        return false;                                       /* NO HAY EVENTO */
    }
    *last = now;                                            /* REARRANCO LA CUENTA DESDE AHORA */
    return true;                                            /* SE CUMPLIO */
}

/* CAMBIA EL MODO. LA PANTALLA LA REDIBUJA STATE_LCD, QUE VIENE JUSTO DESPUES */
/* ---------------------------------------------------------------------------
 * mode_toggle()
 * QUE HACE : Cambia entre modo joystick y modo serial.
 * COMO     : Borra la LCD, cambia la variable mode, prende o apaga el cursor y
 *            avisa por la terminal.
 * LA LLAMA : STATE_TOGGLE_MODE (evento EV_BUTTON).
 * --------------------------------------------------------------------------- */
static void mode_toggle(void)                               /* CAMBIA DE MODO */
{
    lcd_clear();                                             /* COMANDO 0x01 AL HD44780: BORRA LA PANTALLA (TARDA ~1.6 ms) */
    if (mode == MODE_JOYSTICK) {                            /* ESTABA EN MODO JOYSTICK... */
        mode = MODE_SERIAL;                                 /* ...PASO A MODO SERIAL */
        lcd_show_cursor(false);                              /* COMANDO 0x0C: EN MODO SERIAL NO HAY CURSOR */
        serial_send("\r\n>> MODO SERIAL / CAPTURA ADC\r\n"); /* AVISO POR LA TERMINAL */
    }
    else {
        mode = MODE_JOYSTICK;                               /* VUELVO A MODO JOYSTICK */
        lcd_show_cursor(true);                               /* COMANDO 0x0E: CURSOR SUBRAYADO PARA EDITAR */
        serial_send("\r\n>> MODO JOYSTICK\r\n");            /* AVISO POR LA TERMINAL */
    }
}

/* IZQ/DER MUEVE EL CURSOR (UNA VEZ POR MOVIMIENTO). ARRIBA/ABAJO CAMBIA EL CAMPO (SE REPITE).
   DEJA joystick_changed EN true SI HAY QUE REDIBUJAR */
/* ---------------------------------------------------------------------------
 * joystick_task()
 * QUE HACE : Lee el joystick y mueve el cursor o cambia el valor del campo.
 * COMO     : Izquierda/derecha (una vez por movimiento) cambia de campo;
 *            arriba/abajo (se repite cada 150 ms) llama field_change(). Deja
 *            joystick_changed en true si hay que redibujar.
 * LA LLAMA : STATE_JOYSTICK (solo en modo joystick).
 * --------------------------------------------------------------------------- */
static void joystick_task(void)                             /* ATIENDE EL JOYSTICK */
{
    int8_t dx = joystick_get_dir_x();                        /* COMPARA LA LECTURA DEL ADC CON 1000 Y 3000: -1 IZQUIERDA, 0 CENTRO, +1 DERECHA */
    int8_t dy = joystick_get_dir_y();                        /* IGUAL PARA EL OTRO EJE: -1 ABAJO, 0 CENTRO, +1 ARRIBA */

    joystick_changed = false;                               /* EN PRINCIPIO NO CAMBIA NADA */
    if ((dx != 0) && (last_dir_x == 0)) {                   /* SE MOVIO A LOS LADOS Y ANTES ESTABA EN EL CENTRO */
        field = (app_field_t)(((int32_t)field + (int32_t)FIELD_COUNT + dx) % (int32_t)FIELD_COUNT); /* SIGUIENTE O ANTERIOR CAMPO, DANDO LA VUELTA (7 CAMPOS) */
        joystick_changed = true;                            /* HAY QUE REDIBUJAR */
    }
    else if ((dx == 0) && (dy != 0)) {                      /* QUIETO A LOS LADOS PERO ARRIBA O ABAJO */
        field_change(dy);                                   /* SUBO O BAJO EL VALOR (SE REPITE CADA 150 ms) */
        joystick_changed = true;                            /* HAY QUE REDIBUJAR */
    }
    last_dir_x = dx;                                        /* ME ACUERDO DE LA DIRECCION PARA LA PROXIMA VEZ */
}

/* SUBE O BAJA EL CAMPO SELECCIONADO */
/* ---------------------------------------------------------------------------
 * field_change()
 * QUE HACE : Sube o baja el campo seleccionado (fecha, hora o motor).
 * COMO     : Si es MOT cambia la velocidad +-10 %; si no, lee el RTC, cambia el
 *            campo con wrap_value, corrige el dia si el mes es mas corto y escribe
 *            el RTC.
 * LA LLAMA : joystick_task().
 * --------------------------------------------------------------------------- */
static void field_change(int8_t delta)                      /* SUBE O BAJA EL CAMPO ELEGIDO */
{
    int32_t speed;                                          /* NUEVA VELOCIDAD DEL MOTOR */

    if (field == FIELD_MOTOR) {                             /* EL CAMPO SELECCIONADO ES EL MOTOR */
        speed = motor_get_speed() + (delta * MOTOR_STEP);   /* +-10 % POR MOVIMIENTO */
        speed = (speed > MOTOR_MAX_SPEED) ? MOTOR_MAX_SPEED : speed; /* NO PASO DE 100 */
        speed = (speed < -MOTOR_MAX_SPEED) ? -MOTOR_MAX_SPEED : speed; /* NI DE -100 */
        (void)motor_set_speed(speed);                        /* ESCRIBE TIM1_CCR2 O TIM1_CCR3 SEGUN EL SIGNO */
        return;                                             /* EL MOTOR NO TOCA EL RTC */
    }
    if (!rtc_read(&now_time)) {                              /* I2C: LEO LOS 7 REGISTROS DEL DS1307 */
        return;                                             /* SI EL RTC NO CONTESTA, NO HAGO NADA */
    }
    switch (field) {                                        /* SEGUN EL CAMPO, CAMBIO UNO DE LOS VALORES */
    case FIELD_DAY:   now_time.day   = wrap_value(now_time.day, delta, 1U, rtc_days_in_month(now_time.month, now_time.year)); break; /* DIA: DE 1 A LOS DIAS DEL MES */
    case FIELD_MONTH: now_time.month = wrap_value(now_time.month, delta, 1U, 12U); break; /* MES: 1..12 */
    case FIELD_YEAR:  now_time.year  = wrap_value(now_time.year, delta, 0U, 99U); break; /* ANIO: 00..99 */
    case FIELD_HOUR:  now_time.hour  = wrap_value(now_time.hour, delta, 0U, 23U); break; /* HORA: 0..23 */
    case FIELD_MIN:   now_time.min   = wrap_value(now_time.min, delta, 0U, 59U); break; /* MINUTOS: 0..59 */
    case FIELD_SEC:   now_time.sec   = wrap_value(now_time.sec, delta, 0U, 59U); break; /* SEGUNDOS: 0..59 */
    default: break;                                         /* NO DEBERIA PASAR */
    }
    if (now_time.day > rtc_days_in_month(now_time.month, now_time.year)) { /* SI CAMBIE EL MES Y EL DIA YA NO EXISTE... */
        now_time.day = rtc_days_in_month(now_time.month, now_time.year);   /* EJ. 31/01 -> 28/02 */
    }
    (void)rtc_write(&now_time);                              /* I2C: ESCRIBO LOS 7 REGISTROS DEL DS1307 (CON CH = 0 PARA QUE SIGA CONTANDO) */
}

/* SUMA delta Y DA LA VUELTA SI SE SALE DE [min, max] */
/* ---------------------------------------------------------------------------
 * wrap_value()
 * QUE HACE : Suma +1 o -1 y da la vuelta si se sale del rango.
 * COMO     : Si pasa del maximo vuelve al minimo y al reves (ej. minutos 59 -> 0).
 * LA LLAMA : field_change().
 * --------------------------------------------------------------------------- */
static uint8_t wrap_value(int32_t value, int32_t delta, uint8_t min, uint8_t max) /* SUMA CON VUELTA DENTRO DE UN RANGO */
{
    value += delta;                                         /* SUMO +1 O -1 */
    if (value > (int32_t)max) {                             /* ME PASE DEL MAXIMO... */
        value = min;                                        /* ...VUELVO AL MINIMO */
    }
    if (value < (int32_t)min) {                             /* ME PASE DEL MINIMO... */
        value = max;                                        /* ...VUELVO AL MAXIMO */
    }
    return (uint8_t)value;                                  /* VALOR NUEVO */
}

/* REFRESCO DE LA PANTALLA SEGUN EL MODO */
/* ---------------------------------------------------------------------------
 * lcd_task()
 * QUE HACE : Refresca la pantalla segun el modo.
 * COMO     : Lee la hora del RTC y llama el dibujo del modo joystick o del modo
 *            serial.
 * LA LLAMA : STATE_LCD (cada 250 ms y despues de cada cambio).
 * --------------------------------------------------------------------------- */
static void lcd_task(void)                                  /* ACTUALIZA LA LCD */
{
    (void)rtc_read(&now_time);                               /* I2C: LEO LA HORA DEL DS1307 PARA MOSTRARLA */
    if (mode == MODE_JOYSTICK) {                            /* SEGUN EL MODO... */
        lcd_show_joystick_mode();                           /* FECHA, HORA, MOTOR Y CURSOR */
    }
    else {
        lcd_show_serial_mode();                             /* LECTURA ADC, HORA, MOTOR Y RPM */
    }
}

/* ---------------------------------------------------------------------------
 * lcd_show_joystick_mode()
 * QUE HACE : Dibuja la pantalla del modo joystick.
 * COMO     : Fila 0 titulo, fila 1 FECHA, fila 2 HORA, fila 3 MOTOR y el campo que
 *            se edita; deja el cursor sobre ese campo.
 * LA LLAMA : lcd_task().
 * --------------------------------------------------------------------------- */
static void lcd_show_joystick_mode(void)                    /* DIBUJA EL MODO JOYSTICK */
{
    char line[LCD_COLS + 1U];                               /* 20 LETRAS + EL '\0' */

    lcd_write_line(0U, rtc_is_present() ? "== MODO JOYSTICK ==" : "MODO JOYSTICK SINRTC"); /* FILA 0: TITULO (AVISA SI NO HAY RTC) */
    (void)snprintf(line, sizeof line, "FECHA: %02u/%02u/%02u",  /* FILA 1: FECHA */
                   (unsigned int)now_time.day, (unsigned int)now_time.month, (unsigned int)now_time.year);
    lcd_write_line(1U, line);                                /* I2C: CURSOR AL INICIO DE LA FILA 1 (0x80 | 0x40) Y 20 LETRAS */
    (void)snprintf(line, sizeof line, "HORA : %02u:%02u:%02u", /* FILA 2: HORA */
                   (unsigned int)now_time.hour, (unsigned int)now_time.min, (unsigned int)now_time.sec);
    lcd_write_line(2U, line);                                /* I2C: FILA 2 (0x80 | 0x14) Y 20 LETRAS */
    (void)snprintf(line, sizeof line, "MOTOR:%+04ld%% ED:%s", (long)motor_get_speed(), field_name[field]); /* FILA 3: MOTOR Y CAMPO QUE SE ESTA EDITANDO */
    lcd_write_line(3U, line);                                /* I2C: FILA 3 (0x80 | 0x54) Y 20 LETRAS */
    lcd_set_cursor(field_pos[field][0], field_pos[field][1]);  /* COMANDO 0x80 | DIRECCION: EL CURSOR SUBRAYADO QUEDA SOBRE EL CAMPO QUE SE EDITA */
}

/* ---------------------------------------------------------------------------
 * lcd_show_serial_mode()
 * QUE HACE : Dibuja la pantalla del modo serial.
 * COMO     : Fila 0 titulo, filas 1 y 2 X y Y en cuentas y voltios, fila 3 hora, %
 *            del motor y RPM.
 * LA LLAMA : lcd_task().
 * --------------------------------------------------------------------------- */
static void lcd_show_serial_mode(void)                      /* DIBUJA EL MODO SERIAL */
{
    char line[LCD_COLS + 1U];                               /* 20 LETRAS + EL '\0' */
    uint16_t x = joystick_get_x();                           /* ULTIMA LECTURA DE VRX QUE DEJO EL DMA (0..4095) */
    uint16_t y = joystick_get_y();                          /* ULTIMA LECTURA DE VRY */
    uint32_t mvx = joystick_to_mv(x);                        /* VRX EN mV = CUENTAS x 3300 / 4095 */
    uint32_t mvy = joystick_to_mv(y);                       /* VRY EN mV */

    lcd_write_line(0U, "MODO SERIAL - ADC");                /* FILA 0: TITULO */
    (void)snprintf(line, sizeof line, "X:%4u  Vx:%lu.%03luV", (unsigned int)x, /* FILA 1: X EN CUENTAS Y VOLTIOS (mV / 1000 . mV % 1000) */
                   (unsigned long)(mvx / 1000U), (unsigned long)(mvx % 1000U));
    lcd_write_line(1U, line);                                /* I2C: FILA 1 DE LA LCD */
    (void)snprintf(line, sizeof line, "Y:%4u  Vy:%lu.%03luV", (unsigned int)y, /* FILA 2: Y IGUAL */
                   (unsigned long)(mvy / 1000U), (unsigned long)(mvy % 1000U));
    lcd_write_line(2U, line);                                /* I2C: FILA 2 DE LA LCD */
    (void)snprintf(line, sizeof line, "%02u:%02u:%02u M%+04ld R%+04ld", /* FILA 3: HORA, MOTOR Y RPM */
                   (unsigned int)now_time.hour, (unsigned int)now_time.min, (unsigned int)now_time.sec,
                   (long)motor_get_speed(), (long)encoder_get_rpm());
    lcd_write_line(3U, line);                                /* I2C: FILA 3 DE LA LCD */
}

/* UNA LINEA CON LA CAPTURA ADC, LA FECHA/HORA Y EL MOTOR */
/* ---------------------------------------------------------------------------
 * stream_send()
 * QUE HACE : Envia por la terminal una linea con ADC, fecha/hora y motor.
 * COMO     : Arma el texto con snprintf y lo envia con serial_send.
 * LA LLAMA : STATE_STREAM cada 200 ms (solo con stream on).
 * --------------------------------------------------------------------------- */
static void stream_send(void)                               /* ENVIA UNA LINEA DE STREAM */
{
    char msg[128];                                          /* LA LINEA COMPLETA CABE EN 128 */
    uint16_t x = joystick_get_x();                           /* ULTIMA LECTURA DE VRX QUE DEJO EL DMA */
    uint16_t y = joystick_get_y();                          /* ULTIMA LECTURA DE VRY */
    uint32_t mvx = joystick_to_mv(x);                        /* VRX EN mV */
    uint32_t mvy = joystick_to_mv(y);                       /* VRY EN mV */

    (void)snprintf(msg, sizeof msg,                         /* ARMO LA LINEA CON TODO */
                   "[ADC] X=%4u (%lu.%03lu V) Y=%4u (%lu.%03lu V) | %02u/%02u/%02u %02u:%02u:%02u | MOTOR=%+ld%% RPM=%+ld\r\n",
                   (unsigned int)x, (unsigned long)(mvx / 1000U), (unsigned long)(mvx % 1000U),
                   (unsigned int)y, (unsigned long)(mvy / 1000U), (unsigned long)(mvy % 1000U),
                   (unsigned int)now_time.day, (unsigned int)now_time.month, (unsigned int)now_time.year,
                   (unsigned int)now_time.hour, (unsigned int)now_time.min, (unsigned int)now_time.sec,
                   (long)motor_get_speed(), (long)encoder_get_rpm());
    serial_send(msg);                                        /* LA ENVIO POR LA USART2 (PA2), BLOQUEANTE */
}
