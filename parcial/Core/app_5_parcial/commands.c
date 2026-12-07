/*
 ==============================================================================
 commands.c - COMANDOS DE LA TERMINAL (USART2) DEL PARCIAL
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   Ejecuta los comandos que se escriben en CoolTerm. El camino completo es:
     1. CoolTerm manda los bytes por el USB -> ST-LINK -> PA3 (RX de la USART2).
     2. El DMA1 Stream5 los copia a memoria; la interrupcion IDLE avisa
        (serial.c) y al llegar el Enter queda una linea lista.
     3. get_next_event() (app.c) genera EV_COMMAND y STATE_COMMAND llama
        commands_run(linea).
     4. cmd_parser.c separa la linea en comando + argumentos.
     5. Un switch llama la funcion del comando, que usa el modulo de common/
        que toca el periferico (rtc.c, mco.c, joystick.c, motor.c...).
     6. La respuesta sale con serial_send() por PA2 (TX).
   Los comandos se aceptan en los dos modos y se escriben en minuscula.

 COMANDOS Y QUE PERIFERICO TOCAN
   help                       solo responde la lista
   mco                        lee la configuracion guardada del MCO1
   mco src hsi|lse|pll        RCC_CFGR bits MCO1 (fuente que sale por PA8)
   mco div 1..5               RCC_CFGR bits MCO1PRE (divisor)
   rtc                        I2C: lee los registros 0x00..0x06 del DS1307
   rtc estado                 I2C: ACK en 0x68 y bit CH del registro 0x00
   hora HH:MM:SS              I2C: escribe los 7 registros del DS1307
   fecha DD/MM/AA             I2C: escribe los 7 registros del DS1307
   adc                        ultima lectura que dejo el DMA (last_x, last_y)
   adc rate HZ                TIM2_ARR = 100 MHz / HZ - 1 (100..100000 Hz)
   adc captura                pide al callback del DMA llenar 512 + 512 muestras
   adc datos                  imprime las 512 parejas "x y" (separadas por espacio)
   stream on|off              STATE_STREAM manda una linea cada 200 ms
   motor N (-100..100)        TIM1_CCR2 / TIM1_CCR3 = N% de 5000
   motor stop                 TIM1_CCR2 = TIM1_CCR3 = 0
   motor estado               PWM pedido, RPM y cuentas del TIM3 (encoder)
 ==============================================================================
*/
#include <stdio.h>             /* PARA snprintf() */
#include <stdlib.h>            /* PARA strtol() */
#include <string.h>            /* PARA strcmp() */
#include "commands.h"          /* MIS FUNCIONES PUBLICAS */
#include "cmd_parser.h"        /* SEPARA LA LINEA EN COMANDO + ARGUMENTOS */
#include "serial.h"            /* PARA ENVIAR LAS RESPUESTAS */
#include "rtc.h"               /* FECHA Y HORA */
#include "mco.h"               /* SALIDA DE RELOJ */
#include "joystick.h"          /* ADC */
#include "motor.h"             /* PWM DEL MOTOR */
#include "encoder.h"           /* RPM DEL MOTOR */

static bool capture_pending = false;    /* SE PIDIO "adc captura" Y TODAVIA NO TERMINA */
static bool stream_on = false;          /* ENVIO PERIODICO DE LA LECTURA ADC */

static void cmd_help(void);                         /* help */
static void cmd_mco(const cmd_t *cmd);              /* mco ... */
static void cmd_rtc(const cmd_t *cmd);              /* rtc, rtc estado */
static void cmd_hora(const cmd_t *cmd);             /* hora HH:MM:SS */
static void cmd_fecha(const cmd_t *cmd);            /* fecha DD/MM/AA */
static void cmd_adc(const cmd_t *cmd);              /* adc ... */
static void cmd_stream(const cmd_t *cmd);           /* stream on|off */
static void cmd_motor(const cmd_t *cmd);            /* motor ... */
static void cmd_print_adc_data(void);               /* IMPRIME LAS 512 MUESTRAS */
static bool read_number(const char *text, long *value);                 /* TEXTO -> NUMERO */
static bool read_three(const char *text, char sep, long value[3]);      /* "12:30:05" -> 12, 30, 5 */

/* ================= EJECUTAR UNA LINEA ================= */
/* SEPARO LA LINEA EN PALABRAS Y CON UN switch ESCOJO QUE HACER SEGUN EL COMANDO */
/* ---------------------------------------------------------------------------
 * commands_run()
 * QUE HACE : Ejecuta una linea que llego por la terminal.
 * COMO     : La parte con cmd_parse(); si hay error responde; si no, un switch
 *            llama la funcion del comando.
 * LA LLAMA : STATE_COMMAND (app.c).
 * --------------------------------------------------------------------------- */
void commands_run(char *line)                               /* EJECUTA UNA LINEA RECIBIDA */
{
    cmd_t cmd;                                              /* AQUI QUEDA EL COMANDO YA SEPARADO */

    if (!cmd_parse(line, &cmd)) {                           /* SEPARO LA LINEA; SI ESTABA VACIA... */
        return;                                             /* LINEA VACIA: NO HAGO NADA */
    }
    if (cmd.too_many_args) {                                /* ESCRIBIERON MAS DE 4 PALABRAS DESPUES DEL COMANDO? */
        serial_send("ERROR: DEMASIADAS PALABRAS\r\n");      /* ESCRIBIERON DEMASIADO */
        return;                                             /* NO EJECUTO NADA */
    }
    switch (cmd.id) {                                       /* SEGUN EL COMANDO... */
    case CMD_HELP:   cmd_help();        break;              /* LISTA DE COMANDOS */
    case CMD_MCO:    cmd_mco(&cmd);     break;              /* SALIDA DE RELOJ */
    case CMD_RTC:    cmd_rtc(&cmd);     break;              /* LEER EL RTC */
    case CMD_HORA:   cmd_hora(&cmd);    break;              /* PONER LA HORA */
    case CMD_FECHA:  cmd_fecha(&cmd);   break;              /* PONER LA FECHA */
    case CMD_ADC:    cmd_adc(&cmd);     break;              /* SENSOR */
    case CMD_STREAM: cmd_stream(&cmd);  break;              /* ENVIO CONTINUO */
    case CMD_MOTOR:  cmd_motor(&cmd);   break;              /* SALIDA */
    case CMD_UNKNOWN:                                       /* PALABRA QUE NO ESTA EN LA TABLA */
    default:
        serial_send("COMANDO DESCONOCIDO. ESCRIBA help\r\n");   /* NO CONOZCO ESA PALABRA */
        break;
    }
}

/* true UNA SOLA VEZ CUANDO TERMINA UNA CAPTURA PEDIDA CON "adc captura" (LA USA get_next_event) */
/* ---------------------------------------------------------------------------
 * commands_capture_finished()
 * QUE HACE : Avisa una sola vez que termino la captura pedida.
 * COMO     : Si hay captura pendiente y joystick_capture_ready() es true, baja la
 *            bandera y devuelve true.
 * LA LLAMA : get_next_event() (evento EV_CAPTURE_DONE).
 * --------------------------------------------------------------------------- */
bool commands_capture_finished(void)                        /* true UNA VEZ CUANDO TERMINA LA CAPTURA */
{
    if (capture_pending && joystick_capture_ready()) {      /* SE PIDIO UNA CAPTURA Y EL DMA YA LA TERMINO */
        capture_pending = false;                            /* BAJO LA BANDERA: SOLO AVISO UNA VEZ */
        return true;                                        /* ESTO ES EL EVENTO EV_CAPTURE_DONE */
    }
    return false;                                           /* TODAVIA NO */
}

/* MENSAJE DE CAPTURA LISTA (LO ENVIA EL ESTADO STATE_CAPTURE_DONE) */
/* ---------------------------------------------------------------------------
 * commands_report_capture()
 * QUE HACE : Avisa por la terminal que la captura esta lista.
 * COMO     : Envia el mensaje OK: CAPTURA LISTA.
 * LA LLAMA : STATE_CAPTURE_DONE (app.c).
 * --------------------------------------------------------------------------- */
void commands_report_capture(void)                          /* AVISA QUE LA CAPTURA TERMINO */
{
    serial_send("OK: CAPTURA LISTA (512 MUESTRAS POR CANAL). ESCRIBA: adc datos\r\n"); /* AVISO POR LA TERMINAL */
}

/* ---------------------------------------------------------------------------
 * commands_stream_on()
 * QUE HACE : Dice si el stream esta activo.
 * COMO     : Devuelve stream_on.
 * LA LLAMA : get_next_event() para generar EV_STREAM_TICK.
 * --------------------------------------------------------------------------- */
bool commands_stream_on(void)                               /* true SI EL STREAM ESTA ACTIVO */
{
    return stream_on;                                       /* true SI EL USUARIO ESCRIBIO stream on */
}

/* ================= help ================= */
/* ---------------------------------------------------------------------------
 * cmd_help()
 * QUE HACE : Imprime la lista de comandos.
 * COMO     : Una linea de texto por comando con serial_send.
 * LA LLAMA : commands_run() con help.
 * --------------------------------------------------------------------------- */
static void cmd_help(void)                                  /* IMPRIME LA LISTA DE COMANDOS */
{
    serial_send("\r\n=== COMANDOS ===\r\n");                 /* TITULO; CADA LINEA DE ABAJO ES UN COMANDO */
    serial_send(" help                  ESTA LISTA\r\n");   /* UNA LINEA DE LA LISTA */
    serial_send(" mco                   ESTADO DEL MCO1 (PA8)\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" mco src hsi|lse|pll   SENAL DEL MCO1\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" mco div 1..5          PRESCALER DEL MCO1\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" rtc                   FECHA Y HORA ACTUAL\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" rtc estado            ESTADO DEL DS1307 (I2C Y OSCILADOR)\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" hora HH:MM:SS         PONE LA HORA\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" fecha DD/MM/AA        PONE LA FECHA\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" adc                   LECTURA ACTUAL DE LOS 2 CANALES\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" adc rate HZ           FRECUENCIA DE MUESTREO (100..100000)\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" adc captura           CAPTURA 512 MUESTRAS POR CANAL\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" adc datos             IMPRIME LA ULTIMA CAPTURA (x y)  \r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" stream on|off         ENVIO CONTINUO DE LA LECTURA ADC\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" motor N               VELOCIDAD -100..100 (SIGNO = SENTIDO)\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" motor stop            DETIENE EL MOTOR\r\n"); /* UNA LINEA DE LA LISTA */
    serial_send(" motor estado          PWM Y RPM MEDIDAS POR EL ENCODER\r\n"); /* UNA LINEA DE LA LISTA */
}

/* ================= mco | mco src X | mco div N ================= */
/* ---------------------------------------------------------------------------
 * cmd_mco()
 * QUE HACE : Atiende mco, mco src X y mco div N.
 * COMO     : Cambia la fuente o el divisor con mco.c y siempre responde como quedo
 *            PA8.
 * LA LLAMA : commands_run() con mco.
 * --------------------------------------------------------------------------- */
static void cmd_mco(const cmd_t *cmd)                       /* COMANDOS DEL MCO1 */
{
    char msg[80];                                           /* RESPUESTA QUE VOY A ENVIAR */
    long div;                                               /* NUMERO DESPUES DE "div" */

    if ((cmd->argc == 2U) && (strcmp(cmd->argv[0], "src") == 0)) {         /* "mco src X" */
        bool ok = false;                                                    /* SI SE PUDO CAMBIAR */
        if (strcmp(cmd->argv[1], "hsi") == 0) {             /* ESCRIBIERON hsi? */
            ok = mco_set_source(MCO_SRC_HSI);                /* HSI: RCC_CFGR MCO1 = 00 -> 16 MHz EN PA8 */
        }
        else if (strcmp(cmd->argv[1], "lse") == 0) {        /* ESCRIBIERON lse? */
            ok = mco_set_source(MCO_SRC_LSE);                /* LSE: RCC_CFGR MCO1 = 01 -> 32.768 kHz (SOLO SI ARRANCO) */
        }
        else if (strcmp(cmd->argv[1], "pll") == 0) {        /* ESCRIBIERON pll? */
            ok = mco_set_source(MCO_SRC_PLL);                /* PLL: RCC_CFGR MCO1 = 11 -> 100 MHz ANTES DEL DIVISOR */
        }
        if (!ok) {                                          /* NO SE PUDO CAMBIAR? */
            serial_send("ERROR: USE hsi, lse O pll (LSE SOLO SI EL CRISTAL ARRANCO)\r\n"); /* AVISO EL ERROR */
            return;                                                         /* NO MUESTRO EL ESTADO */
        }
    }
    else if ((cmd->argc == 2U) && (strcmp(cmd->argv[0], "div") == 0)) {    /* "mco div N" */
        if (!read_number(cmd->argv[1], &div) || (div < 1L) || (div > 5L) || /* NO ES UN NUMERO, O ESTA FUERA DE 1..5, O NO SE PUDO APLICAR? */
            !mco_set_prescaler((uint32_t)div)) {             /* ESCRIBE RCC_CFGR MCO1PRE CON EL NUEVO DIVISOR */
            serial_send("ERROR: EL PRESCALER VA DE 1 A 5\r\n"); /* AVISO EL ERROR */
            return;                                         /* NO SIGO */
        }
    }
    else if (cmd->argc != 0U) {                                             /* NO ES NINGUNO DE LOS TRES */
        serial_send("ERROR: USE mco, mco src X O mco div N\r\n"); /* AVISO EL ERROR */
        return;                                             /* NO SIGO */
    }
    /* EN LOS TRES CASOS BUENOS MUESTRO COMO QUEDO */
    (void)snprintf(msg, sizeof msg, "MCO1 (PA8): %s / %lu = %lu Hz  (LSE %s)\r\n",
                   mco_source_name(mco_get_source()), (unsigned long)mco_get_prescaler(),
                   (unsigned long)mco_get_output_hz(), mco_lse_ready() ? "OK" : "NO ARRANCO");
    serial_send(msg);                                       /* ENVIO LA RESPUESTA */
}

/* ================= rtc | rtc estado ================= */
/* ---------------------------------------------------------------------------
 * cmd_rtc()
 * QUE HACE : Atiende rtc y rtc estado.
 * COMO     : rtc: lee y muestra la fecha y la hora; rtc estado: dice si el DS1307
 *            contesta y si el oscilador corre.
 * LA LLAMA : commands_run() con rtc.
 * --------------------------------------------------------------------------- */
static void cmd_rtc(const cmd_t *cmd)                       /* COMANDOS rtc Y rtc estado */
{
    char msg[80];                                           /* RESPUESTA QUE VOY A ENVIAR */
    rtc_time_t t;                                           /* FECHA Y HORA LEIDA */

    if (cmd->argc == 0U) {                                  /* SOLO "rtc": FECHA Y HORA */
        if (!rtc_read(&t)) {                                 /* I2C: START, 0xD0, 0x00, START, 0xD1, 7 BYTES, STOP; SI NO CONTESTA... */
            serial_send("ERROR: NO SE PUDO LEER EL RTC\r\n");   /* NO CONTESTO */
            return;                                         /* NO SIGO */
        }
        (void)snprintf(msg, sizeof msg, "%02u/%02u/20%02u  %02u:%02u:%02u\r\n",    /* EJ: 06/12/2026  16:10:00 */
                       (unsigned int)t.day, (unsigned int)t.month, (unsigned int)t.year,
                       (unsigned int)t.hour, (unsigned int)t.min, (unsigned int)t.sec);
        serial_send(msg);                                   /* ENVIO LA RESPUESTA */
    }
    else if ((cmd->argc == 1U) && (strcmp(cmd->argv[0], "estado") == 0)) {    /* "rtc estado" */
        (void)snprintf(msg, sizeof msg, "RTC: %s | OSCILADOR: %s\r\n",
                       rtc_is_present() ? "DS1307 EN 0x68 (I2C)" : "NO RESPONDE",  /* SI CONTESTO CON ACK EN LA DIRECCION 0x68 */
                       rtc_is_running() ? "CORRIENDO" : "PARADO");  /* Y SI EL BIT CH (BIT 7 DEL REGISTRO 0x00) ESTA EN 0 */
        serial_send(msg);                                   /* ENVIO LA RESPUESTA */
    }
    else {
        serial_send("ERROR: USE rtc O rtc estado\r\n");     /* AVISO EL ERROR */
    }
}

/* ================= hora HH:MM:SS ================= */
/* ---------------------------------------------------------------------------
 * cmd_hora()
 * QUE HACE : Atiende hora HH:MM:SS.
 * COMO     : Lee los 3 numeros, revisa rangos, lee el RTC para no danar la fecha,
 *            cambia la hora y la escribe.
 * LA LLAMA : commands_run() con hora.
 * --------------------------------------------------------------------------- */
static void cmd_hora(const cmd_t *cmd)                      /* COMANDO hora */
{
    rtc_time_t t;                                           /* FECHA Y HORA ACTUAL */
    long v[3];                                              /* HORAS, MINUTOS Y SEGUNDOS */

    if ((cmd->argc != 1U) || !read_three(cmd->argv[0], ':', v)) {          /* DEBE SER UNA SOLA PALABRA HH:MM:SS */
        serial_send("ERROR: USE hora HH:MM:SS\r\n");        /* AVISO EL ERROR */
        return;                                             /* NO SIGO */
    }
    if ((v[0] < 0L) || (v[0] > 23L) || (v[1] < 0L) || (v[1] > 59L) || (v[2] < 0L) || (v[2] > 59L)) { /* ALGUN VALOR FUERA DE RANGO? */
        serial_send("ERROR: HORA FUERA DE RANGO\r\n");      /* REVISO LOS RANGOS */
        return;                                             /* NO SIGO */
    }
    if (!rtc_read(&t)) {                                     /* LEO LOS 7 REGISTROS PARA CONSERVAR LA FECHA */
        serial_send("ERROR: RTC NO RESPONDE\r\n");          /* AVISO EL ERROR */
        return;                                             /* NO SIGO */
    }
    t.hour = (uint8_t)v[0];                                 /* CAMBIO SOLO LA HORA */
    t.min  = (uint8_t)v[1];                                 /* LOS MINUTOS */
    t.sec  = (uint8_t)v[2];                                 /* Y LOS SEGUNDOS */
    serial_send(rtc_write(&t) ? "OK: HORA ACTUALIZADA\r\n" : "ERROR: RTC NO RESPONDE\r\n");  /* I2C: ESCRIBO LOS 7 REGISTROS EN BCD EMPEZANDO EN 0x00 Y RESPONDO */
}

/* ================= fecha DD/MM/AA ================= */
/* ---------------------------------------------------------------------------
 * cmd_fecha()
 * QUE HACE : Atiende fecha DD/MM/AA.
 * COMO     : Lee los 3 numeros, revisa que la fecha exista, lee el RTC para no
 *            danar la hora, cambia la fecha y la escribe.
 * LA LLAMA : commands_run() con fecha.
 * --------------------------------------------------------------------------- */
static void cmd_fecha(const cmd_t *cmd)                     /* COMANDO fecha */
{
    rtc_time_t t;                                           /* FECHA Y HORA ACTUAL */
    long v[3];                                              /* DIA, MES Y ANIO */

    if ((cmd->argc != 1U) || !read_three(cmd->argv[0], '/', v)) {          /* DEBE SER UNA SOLA PALABRA DD/MM/AA */
        serial_send("ERROR: USE fecha DD/MM/AA\r\n");       /* AVISO EL ERROR */
        return;                                             /* NO SIGO */
    }
    if ((v[1] < 1L) || (v[1] > 12L) || (v[2] < 0L) || (v[2] > 99L) || (v[0] < 1L) || /* MES, ANIO O DIA QUE NO EXISTE? */
        (v[0] > (long)rtc_days_in_month((uint8_t)v[1], (uint8_t)v[2]))) {  /* EL DIA DEBE EXISTIR EN ESE MES */
        serial_send("ERROR: FECHA INVALIDA\r\n");           /* AVISO EL ERROR */
        return;                                             /* NO SIGO */
    }
    if (!rtc_read(&t)) {                                     /* LEO LOS 7 REGISTROS PARA CONSERVAR LA HORA */
        serial_send("ERROR: RTC NO RESPONDE\r\n");          /* AVISO EL ERROR */
        return;                                             /* NO SIGO */
    }
    t.day   = (uint8_t)v[0];                                /* CAMBIO SOLO EL DIA */
    t.month = (uint8_t)v[1];                                /* EL MES */
    t.year  = (uint8_t)v[2];                                /* Y EL ANIO */
    serial_send(rtc_write(&t) ? "OK: FECHA ACTUALIZADA\r\n" : "ERROR: RTC NO RESPONDE\r\n");  /* I2C: ESCRIBO LOS 7 REGISTROS EN BCD EMPEZANDO EN 0x00 Y RESPONDO */
}

/* ================= adc | adc rate HZ | adc captura | adc datos ================= */
/* ---------------------------------------------------------------------------
 * cmd_adc()
 * QUE HACE : Atiende adc, adc rate HZ, adc captura y adc datos.
 * COMO     : Muestra la lectura, cambia el ARR del TIM2, pide la captura o imprime
 *            los datos.
 * LA LLAMA : commands_run() con adc.
 * --------------------------------------------------------------------------- */
static void cmd_adc(const cmd_t *cmd)                       /* COMANDOS DEL ADC */
{
    char msg[80];                                           /* RESPUESTA QUE VOY A ENVIAR */
    long rate;                                              /* NUMERO DESPUES DE "rate" */
    uint16_t x = joystick_get_x();                           /* ULTIMA LECTURA DE VRX QUE DEJO EL CALLBACK DEL DMA */
    uint16_t y = joystick_get_y();                           /* ULTIMA LECTURA DE VRY */

    if (cmd->argc == 0U) {                                  /* SOLO "adc": LECTURA ACTUAL */
        (void)snprintf(msg, sizeof msg, "X = %4u (%4lu mV)  Y = %4u (%4lu mV)  FS = %lu Hz\r\n",
                       (unsigned int)x, (unsigned long)joystick_to_mv(x),
                       (unsigned int)y, (unsigned long)joystick_to_mv(y),
                       (unsigned long)joystick_get_rate());
        serial_send(msg);                                   /* ENVIO LA RESPUESTA */
    }
    else if ((cmd->argc == 2U) && (strcmp(cmd->argv[0], "rate") == 0)) {  /* "adc rate HZ" */
        if (read_number(cmd->argv[1], &rate) && (rate > 0L) && joystick_set_rate((uint32_t)rate)) {  /* NUMERO VALIDO Y EN RANGO: TIM2_ARR = 100 MHz / rate - 1 */
            (void)snprintf(msg, sizeof msg, "OK: MUESTREO A %ld Hz\r\n", rate);
            serial_send(msg);                               /* ENVIO LA RESPUESTA */
        }
        else {
            serial_send("ERROR: USE UN VALOR ENTRE 100 Y 100000 Hz\r\n"); /* AVISO EL ERROR */
        }
    }
    else if ((cmd->argc == 1U) && (strcmp(cmd->argv[0], "captura") == 0)) {  /* "adc captura" */
        joystick_capture_start();                            /* capture_request = true: EL CALLBACK TC DEL DMA LLENA LOS DOS ARREGLOS EN LA PROXIMA VUELTA */
        capture_pending = true;                             /* PARA AVISAR CUANDO TERMINE */
        serial_send("CAPTURANDO 512 MUESTRAS POR CANAL...\r\n"); /* AVISO QUE EMPEZO */
    }
    else if ((cmd->argc == 1U) && (strcmp(cmd->argv[0], "datos") == 0)) {    /* "adc datos" */
        cmd_print_adc_data();                               /* IMPRIMO LAS 512 PAREJAS */
    }
    else {
        serial_send("ERROR: USE adc, adc rate HZ, adc captura O adc datos\r\n"); /* AVISO EL ERROR */
    }
}

/* IMPRIME LA CAPTURA COMO "x y" SEPARADOS POR ESPACIO (LA GRAFICA DE COOLTERM LOS LEE) */
/* ---------------------------------------------------------------------------
 * cmd_print_adc_data()
 * QUE HACE : Imprime las 512 parejas de la ultima captura.
 * COMO     : Una linea "x y" por muestra, separados por un espacio (la grafica
 *            de CoolTerm lee cada columna como una serie), con encabezado y FIN.
 * LA LLAMA : cmd_adc() con adc datos.
 * --------------------------------------------------------------------------- */
static void cmd_print_adc_data(void)                        /* IMPRIME LAS 512 MUESTRAS */
{
    char msg[40];                                           /* UNA LINEA "x y" */
    const uint16_t *cx = joystick_capture_x();              /* ARREGLO DE 512 DE VRX */
    const uint16_t *cy = joystick_capture_y();              /* ARREGLO DE 512 DE VRY */

    if (!joystick_capture_ready()) {                        /* TODAVIA NO HAY CAPTURA? */
        serial_send("NO HAY CAPTURA. ESCRIBA PRIMERO: adc captura\r\n");   /* NUNCA SE HA HECHO UNA CAPTURA */
        return;                                             /* NO SIGO */
    }
    serial_send("\r\nCAPTURA ADC\r\n");                   /* ENCABEZADO SIN NUMEROS (PARA QUE LA GRAFICA NO LO TOME COMO DATO) */
    /* LA FRECUENCIA DE MUESTREO SE CONSULTA CON EL COMANDO adc */
    /* CADA LINEA: X Y SEPARADOS POR UN ESPACIO -> DOS SERIES EN LA GRAFICA */
    serial_send("X Y\r\n");                                 /* NOMBRES DE LAS COLUMNAS */
    for (uint32_t i = 0U; i < JOY_CAPTURE_SIZE; i++) {      /* LAS 512 PAREJAS */
        (void)snprintf(msg, sizeof msg, "%u %u\r\n",       /* X, ESPACIO, Y Y FIN DE LINEA */
                       (unsigned int)cx[i], (unsigned int)cy[i]);
        serial_send(msg);                                    /* UNA LINEA POR MUESTRA: 512 LINEAS A 115200 TARDAN CASI 1 s */
    }
    serial_send("FIN\r\n");                                 /* MARCA DE FINAL */
}

/* ================= stream on | stream off ================= */
/* ---------------------------------------------------------------------------
 * cmd_stream()
 * QUE HACE : Atiende stream on y stream off.
 * COMO     : Prende o apaga la bandera stream_on.
 * LA LLAMA : commands_run() con stream.
 * --------------------------------------------------------------------------- */
static void cmd_stream(const cmd_t *cmd)                    /* COMANDO stream */
{
    if ((cmd->argc == 1U) && (strcmp(cmd->argv[0], "on") == 0)) { /* stream on? */
        stream_on = true;                                    /* app.c (STATE_STREAM) EMPIEZA A ENVIAR CADA 200 ms */
        serial_send("OK: STREAM ACTIVO\r\n");               /* CONFIRMO */
    }
    else if ((cmd->argc == 1U) && (strcmp(cmd->argv[0], "off") == 0)) { /* stream off? */
        stream_on = false;                                  /* DEJA DE ENVIAR */
        serial_send("OK: STREAM PAUSADO\r\n");              /* CONFIRMO */
    }
    else {
        serial_send("ERROR: USE stream on O stream off\r\n"); /* AVISO EL ERROR */
    }
}

/* ================= motor N | motor stop | motor estado ================= */
/* ---------------------------------------------------------------------------
 * cmd_motor()
 * QUE HACE : Atiende motor N, motor stop y motor estado.
 * COMO     : Cambia la velocidad (TIM1_CCR2/CCR3), la pone en 0 o muestra PWM, RPM
 *            y cuentas del encoder.
 * LA LLAMA : commands_run() con motor.
 * --------------------------------------------------------------------------- */
static void cmd_motor(const cmd_t *cmd)                     /* COMANDOS DEL MOTOR */
{
    char msg[80];                                           /* RESPUESTA QUE VOY A ENVIAR */
    long value;                                             /* VELOCIDAD PEDIDA */

    if (cmd->argc != 1U) {                                  /* DEBE HABER EXACTAMENTE UNA PALABRA DESPUES DE motor */
        serial_send("ERROR: USE motor N, motor stop O motor estado\r\n");  /* FALTA O SOBRA UNA PALABRA */
    }
    else if (strcmp(cmd->argv[0], "stop") == 0) {          /* "motor stop" */
        (void)motor_set_speed(0);                            /* TIM1_CCR2 = TIM1_CCR3 = 0: LAS DOS ENTRADAS DEL DRV8833 EN 0, MOTOR LIBRE */
        serial_send("OK: MOTOR DETENIDO\r\n");              /* CONFIRMO */
    }
    else if (strcmp(cmd->argv[0], "estado") == 0) {        /* "motor estado" */
        (void)snprintf(msg, sizeof msg, "MOTOR: PWM = %+ld %%  RPM = %+ld  PULSOS = %+ld\r\n",
                       (long)motor_get_speed(), (long)encoder_get_rpm(), (long)encoder_get_pulses());  /* PWM PEDIDO, RPM CALCULADAS Y CUENTAS DEL TIM3_CNT EN LA ULTIMA VENTANA */
        serial_send(msg);                                   /* ENVIO LA RESPUESTA */
    }
    else if (read_number(cmd->argv[0], &value) && motor_set_speed((int32_t)value)) {  /* NUMERO VALIDO DE -100 A 100: ESCRIBE TIM1_CCR2 O TIM1_CCR3 SEGUN EL SIGNO */
        (void)snprintf(msg, sizeof msg, "OK: MOTOR = %+ld %%\r\n", value);
        serial_send(msg);                                   /* ENVIO LA RESPUESTA */
    }
    else {
        serial_send("ERROR: USE UN VALOR ENTRE -100 Y 100\r\n"); /* AVISO EL ERROR */
    }
}

/* ================= FUNCIONES PARA LEER NUMEROS ================= */

/* CONVIERTE EL TEXTO A NUMERO CON strtol. DEVUELVE false SI NO ERA UN NUMERO COMPLETO
   (POR EJEMPLO "12a" O ""). strtol ME DEJA EN end DONDE PARO DE LEER */
/* ---------------------------------------------------------------------------
 * read_number()
 * QUE HACE : Convierte un texto en numero y dice si era un numero valido.
 * COMO     : strtol en base 10; es valido si leyo algo y llego hasta el final del
 *            texto.
 * LA LLAMA : cmd_mco(), cmd_adc() y cmd_motor().
 * --------------------------------------------------------------------------- */
static bool read_number(const char *text, long *value)      /* CONVIERTE UN TEXTO A NUMERO */
{
    char *end = NULL;                                       /* DONDE TERMINO DE LEER EL NUMERO */

    *value = strtol(text, &end, 10);                        /* CONVIERTO EL TEXTO A NUMERO (BASE 10) */
    return (end != text) && (*end == '\0');                 /* LEYO ALGO Y LLEGO HASTA EL FINAL */
}

/* LEE TRES NUMEROS SEPARADOS POR sep: "16:10:05" CON ':' O "06/12/26" CON '/' */
/* ---------------------------------------------------------------------------
 * read_three()
 * QUE HACE : Lee tres numeros separados por : o por /.
 * COMO     : Tres strtol seguidos revisando el separador entre ellos y que no sobre
 *            nada al final.
 * LA LLAMA : cmd_hora() y cmd_fecha().
 * --------------------------------------------------------------------------- */
static bool read_three(const char *text, char sep, long value[3]) /* LEE TRES NUMEROS CON SEPARADOR */
{
    char *end = NULL;                                       /* DONDE PARO strtol CADA VEZ */
    const char *p = text;                                   /* DESDE DONDE LEO EL SIGUIENTE NUMERO */

    for (uint8_t i = 0U; i < 3U; i++) {                     /* LOS TRES NUMEROS */
        value[i] = strtol(p, &end, 10);                     /* LEO UN NUMERO */
        if (end == p) {                                     /* strtol NO AVANZO: NO HABIA NUMERO */
            return false;                                   /* NO HABIA NUMERO */
        }
        if (i < 2U) {                                       /* LOS DOS PRIMEROS VAN SEGUIDOS DEL SEPARADOR */
            if (*end != sep) {                              /* NO ESTA EL SEPARADOR? */
                return false;                               /* DESPUES DE LOS DOS PRIMEROS DEBE IR EL SEPARADOR */
            }
            p = end + 1;                                    /* SALTO EL SEPARADOR */
        }
    }
    return (*end == '\0');                                  /* DESPUES DEL TERCERO NO DEBE HABER NADA */
}
