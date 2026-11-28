/*
 * cmd_parser.h
 * SEPARA UNA LINEA DE TEXTO EN EL COMANDO Y SUS ARGUMENTOS.
 * EJEMPLO: "blink 1000" -> COMANDO blink, ARGUMENTO "1000".
 */
#ifndef CMD_PARSER_H
#define CMD_PARSER_H

#include <stdbool.h>
#include <stdint.h>

#define CMD_MAX_ARGS  4U        /* MAXIMO DE PALABRAS QUE ACEPTO DESPUES DEL COMANDO */

/* LISTA DE COMANDOS QUE CONOZCO */
typedef enum {
    CMD_HELP,
    CMD_INFO,
    CMD_BLINK,
    CMD_ECHO,
    CMD_PWM,            /* NUEVO EN LA ETAPA 5 */
    CMD_UNKNOWN         /* CUALQUIER PALABRA QUE NO ESTE EN LA LISTA */
} cmd_id_t;

/* AQUI QUEDA GUARDADO EL COMANDO YA SEPARADO */
typedef struct {
    cmd_id_t    id;                     /* CUAL COMANDO ES (O CMD_UNKNOWN SI NO LO CONOZCO) */
    const char *name;                   /* LA PRIMERA PALABRA, TAL CUAL LA ESCRIBIERON */
    uint8_t     argc;                   /* CUANTAS PALABRAS HAY DESPUES DEL COMANDO */
    const char *argv[CMD_MAX_ARGS];     /* ESAS PALABRAS, CADA UNA COMO TEXTO APARTE */
    bool        too_many_args;          /* true SI ESCRIBIERON DEMASIADAS PALABRAS */
} cmd_t;

/* SEPARA 'line' EN PALABRAS (LA MODIFICA: CAMBIA LOS ESPACIOS POR FIN DE TEXTO).
   DEVUELVE false SI LA LINEA ESTA VACIA */
bool cmd_parse(char *line, cmd_t *cmd);

#endif
