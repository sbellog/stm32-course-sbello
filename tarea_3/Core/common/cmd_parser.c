/*
 * cmd_parser.c
 * SEPARA LA LINEA EN PALABRAS Y BUSCA EL COMANDO EN UNA TABLA.
 * ESTE ARCHIVO NO USA NADA DEL MICRO, ASI QUE TAMBIEN SE PODRIA PROBAR EN UN PC.
 */
#include <string.h>
#include "cmd_parser.h"

/* CADA FILA DE LA TABLA UNE LA PALABRA ESCRITA CON SU COMANDO */
typedef struct {
    const char *name;           /* LA PALABRA QUE SE ESCRIBE */
    cmd_id_t    id;             /* EL COMANDO QUE LE CORRESPONDE */
} cmd_entry_t;

/* TABLA DE COMANDOS: PARA AGREGAR UNO NUEVO, LO PONGO AQUI Y EN EL enum */
static const cmd_entry_t cmd_table[] = {
    { "help",  CMD_HELP  },
    { "info",  CMD_INFO  },
    { "blink", CMD_BLINK },
    { "echo",  CMD_ECHO  },
    { "pwm",   CMD_PWM   },     /* NUEVO EN LA ETAPA 5 */
};

#define CMD_TABLE_LEN  (sizeof cmd_table / sizeof cmd_table[0])    /* CUANTAS FILAS TIENE LA TABLA */

static bool is_separator(char c);

/* ================= SEPARAR LA LINEA ================= */
bool cmd_parse(char *line, cmd_t *cmd)
{
    const char *words[CMD_MAX_ARGS + 1U];   /* DONDE EMPIEZA CADA PALABRA (COMANDO + ARGUMENTOS) */
    uint8_t word_count = 0U;                /* CUANTAS PALABRAS LLEVO */
    char *cursor = line;                    /* VOY RECORRIENDO LA LINEA LETRA POR LETRA */

    cmd->too_many_args = false;

    /* 1. RECORRO LA LINEA: CADA ESPACIO LO CAMBIO POR FIN DE TEXTO ('\0')
          Y ANOTO DONDE EMPIEZA CADA PALABRA */
    while (*cursor != '\0') {                               /* HASTA EL FINAL DE LA LINEA */
        if (is_separator(*cursor)) {
            *cursor = '\0';                                 /* EL ESPACIO SE VUELVE FIN DE PALABRA */
            cursor++;
        } else if (word_count == (CMD_MAX_ARGS + 1U)) {
            cmd->too_many_args = true;                      /* YA NO CABEN MAS PALABRAS */
            break;
        } else {
            words[word_count] = cursor;                     /* AQUI EMPIEZA UNA PALABRA NUEVA */
            word_count++;
            while ((*cursor != '\0') && !is_separator(*cursor)) {
                cursor++;                                   /* AVANZO HASTA EL FINAL DE ESA PALABRA */
            }
        }
    }
    if (word_count == 0U) {
        return false;                                       /* LA LINEA ESTABA VACIA */
    }

    /* 2. BUSCO LA PRIMERA PALABRA EN LA TABLA DE COMANDOS */
    cmd->name = words[0];
    cmd->id = CMD_UNKNOWN;                                  /* SI NO LA ENCUENTRO, QUEDA COMO DESCONOCIDO */
    for (size_t i = 0U; i < CMD_TABLE_LEN; i++) {
        if (strcmp(words[0], cmd_table[i].name) == 0) {     /* strcmp DA 0 CUANDO LOS TEXTOS SON IGUALES */
            cmd->id = cmd_table[i].id;
            break;
        }
    }

    /* 3. LAS DEMAS PALABRAS SON LOS ARGUMENTOS */
    cmd->argc = (uint8_t)(word_count - 1U);                 /* TODAS MENOS EL COMANDO */
    for (uint8_t i = 0U; i < cmd->argc; i++) {
        cmd->argv[i] = words[i + 1U];
    }
    return true;
}

/* DEVUELVE true SI EL CARACTER SEPARA PALABRAS: ESPACIO, TAB O FIN DE LINEA */
static bool is_separator(char c)
{
    return (c == ' ') || (c == '\t') || (c == '\r') || (c == '\n');
}
