/*
 * commands.c
 * AQUI DECIDO QUE HACE CADA COMANDO Y ARMO LA RESPUESTA.
 * ESTE ARCHIVO NO ENVIA NADA POR LA UART: SOLO ESCRIBE EL TEXTO DE RESPUESTA,
 * Y EL app.c DE CADA ETAPA SE ENCARGA DE ENVIARLO.
 */
#include <stdio.h>
#include <stdlib.h>
#include "stm32f4xx_hal.h"
#include "commands.h"
#include "heartbeat.h"
#include "pwm.h"

static void cmd_blink(const cmd_t *cmd, char *reply, size_t size);
static void cmd_echo(const cmd_t *cmd, char *reply, size_t size);
static void cmd_pwm(const cmd_t *cmd, char *reply, size_t size);

/* ================= EJECUTAR UN COMANDO ================= */
/* CON UN switch ESCOJO QUE HACER SEGUN EL COMANDO */
void commands_execute(const cmd_t *cmd, char *reply, size_t size)
{
    if (cmd->too_many_args) {
        (void)snprintf(reply, size, "error: too many arguments");   /* ESCRIBIERON DEMASIADAS PALABRAS */
        return;
    }
    switch (cmd->id) {
    case CMD_HELP:                                                  /* LISTA DE COMANDOS */
        (void)snprintf(reply, size,
                       "commands: help, info, blink <ms>, echo <text>, pwm <0..100>");
        break;
    case CMD_INFO:                                                  /* TIEMPO ENCENDIDO Y VELOCIDAD DEL LED */
        (void)snprintf(reply, size, "uptime %lu ms, blink %lu ms",
                       (unsigned long)HAL_GetTick(), (unsigned long)heartbeat_get_period());
        break;
    case CMD_BLINK:
        cmd_blink(cmd, reply, size);
        break;
    case CMD_ECHO:
        cmd_echo(cmd, reply, size);
        break;
    case CMD_PWM:
        cmd_pwm(cmd, reply, size);
        break;
    case CMD_UNKNOWN:
    default:                                                        /* NO CONOZCO ESA PALABRA */
        (void)snprintf(reply, size, "error: unknown command '%s' (type help)", cmd->name);
        break;
    }
}

/* ================= COMANDO blink <ms> ================= */
/* REVISO QUE EL ARGUMENTO SEA UN NUMERO Y QUE ESTE EN EL RANGO PERMITIDO,
   Y DESPUES CAMBIO LA VELOCIDAD DEL LED */
static void cmd_blink(const cmd_t *cmd, char *reply, size_t size)
{
    char *end = NULL;           /* strtol ME DEJA AQUI DONDE TERMINO DE LEER EL NUMERO */
    long period_ms;

    if (cmd->argc != 1U) {
        (void)snprintf(reply, size, "usage: blink <ms>");           /* FALTA EL NUMERO O SOBRAN PALABRAS */
        return;
    }
    period_ms = strtol(cmd->argv[0], &end, 10);                     /* CONVIERTO EL TEXTO A NUMERO (BASE 10) */
    if ((end == cmd->argv[0]) || (*end != '\0')) {
        (void)snprintf(reply, size, "error: '%s' is not a number", cmd->argv[0]);   /* NO ERA UN NUMERO */
    } else if ((period_ms < 0L) || !heartbeat_set_period((uint32_t)period_ms)) {
        (void)snprintf(reply, size, "error: blink accepts %u to %u ms",
                       HEARTBEAT_MIN_MS, HEARTBEAT_MAX_MS);         /* FUERA DEL RANGO 50 A 5000 */
    } else {
        (void)snprintf(reply, size, "ok: blink %ld ms", period_ms); /* CAMBIO HECHO */
    }
}

/* ================= COMANDO echo <texto> ================= */
/* DEVUELVO LAS PALABRAS QUE ESCRIBIERON, SEPARADAS POR UN ESPACIO.
   SI LA RESPUESTA SE LLENA, PARO AHI; EL TEXTO SIEMPRE QUEDA BIEN TERMINADO */
static void cmd_echo(const cmd_t *cmd, char *reply, size_t size)
{
    size_t used = 0U;                       /* CUANTAS LETRAS LLEVO ESCRITAS EN LA RESPUESTA */

    reply[0] = '\0';                        /* SI NO HAY PALABRAS, LA RESPUESTA QUEDA VACIA */
    for (uint8_t i = 0U; i < cmd->argc; i++) {
        /* ESCRIBO UN ESPACIO (MENOS ANTES DE LA PRIMERA PALABRA) Y LUEGO LA PALABRA */
        int written = snprintf(&reply[used], size - used, "%s%s",
                               (i == 0U) ? "" : " ", cmd->argv[i]);
        /* snprintf ME DICE CUANTAS LETRAS ESCRIBIO. SI DA NEGATIVO HUBO ERROR,
           Y SI NO CUPO TODO, PARO PARA NO PASARME DEL ESPACIO */
        if ((written < 0) || ((size_t)written >= (size - used))) {
            break;
        }
        used += (size_t)written;            /* LA SIGUIENTE PALABRA VA JUSTO DESPUES */
    }
}

/* ================= COMANDO pwm <porcentaje> ================= */
/* REVISO QUE EL ARGUMENTO SEA UN NUMERO DE 0 A 100 Y CAMBIO EL BRILLO DEL LED EN D12 */
static void cmd_pwm(const cmd_t *cmd, char *reply, size_t size)
{
    char *end = NULL;           /* DONDE TERMINO DE LEER EL NUMERO */
    long percent;

    if (cmd->argc != 1U) {
        (void)snprintf(reply, size, "usage: pwm <0..100>");         /* FALTA EL NUMERO O SOBRAN PALABRAS */
        return;
    }
    percent = strtol(cmd->argv[0], &end, 10);                       /* CONVIERTO EL TEXTO A NUMERO */
    if ((end == cmd->argv[0]) || (*end != '\0')) {
        (void)snprintf(reply, size, "error: '%s' is not a number", cmd->argv[0]);   /* NO ERA UN NUMERO */
    } else if ((percent < 0L) || (percent > 100L)) {
        (void)snprintf(reply, size, "error: pwm accepts 0 to 100 %%");              /* FUERA DE 0 A 100 */
    } else if (!pwm_set_duty((uint32_t)percent)) {
        (void)snprintf(reply, size, "error: pwm is not started in this application"); /* ESTA ETAPA NO ARRANCO EL PWM */
    } else {
        (void)snprintf(reply, size, "ok: pwm %ld %%", percent);     /* CAMBIO HECHO (%% IMPRIME EL SIMBOLO %) */
    }
}
