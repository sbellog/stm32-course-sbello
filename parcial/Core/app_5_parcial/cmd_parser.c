/*
 ==============================================================================
 cmd_parser.c - SEPARA UNA LINEA DE LA TERMINAL EN PALABRAS Y RECONOCE EL COMANDO
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   Recibe la linea que llego por la UART (por ejemplo "hora 12:30:05") y la
   parte en palabras: la primera es el comando y las demas los argumentos.
   No usa ningun periferico del micro (es solo manejo de texto en C), asi que
   tambien se podria probar en un computador.

 EJEMPLO
   linea:  "motor -50"
   1. Los espacios se cambian por '\0':  "motor\0-50"
   2. words[0] -> "motor", words[1] -> "-50"
   3. "motor" se busca en cmd_table con strcmp -> id = CMD_MOTOR
   4. argc = 1, argv[0] = "-50"
   commands.c despues hace switch (cmd.id) y llama cmd_motor().

 LIMITES
   Maximo CMD_MAX_ARGS argumentos; si hay mas palabras se marca too_many_args
   y commands.c responde "ERROR: DEMASIADAS PALABRAS".
   Los comandos se escriben en minuscula (strcmp distingue mayusculas).
 ==============================================================================
*/
#include <string.h>            /* PARA strcmp() */
#include "cmd_parser.h"        /* EL enum DE COMANDOS Y LA ESTRUCTURA cmd_t */

/* CADA FILA DE LA TABLA UNE LA PALABRA ESCRITA CON SU COMANDO */
typedef struct {                                            /* UNA FILA DE LA TABLA */
    const char *name;           /* LA PALABRA QUE SE ESCRIBE */
    cmd_id_t    id;             /* EL COMANDO QUE LE CORRESPONDE */
} cmd_entry_t;                                              /* NOMBRE DEL TIPO */

/* TABLA DE COMANDOS: PARA AGREGAR UNO NUEVO, LO PONGO AQUI Y EN EL enum */
static const cmd_entry_t cmd_table[] = {                    /* TABLA DE COMANDOS */
    { "help",   CMD_HELP   },                               /* help */
    { "mco",    CMD_MCO    },                               /* mco */
    { "rtc",    CMD_RTC    },                               /* rtc */
    { "hora",   CMD_HORA   },                               /* hora */
    { "fecha",  CMD_FECHA  },                               /* fecha */
    { "adc",    CMD_ADC    },                               /* adc */
    { "stream", CMD_STREAM },                               /* stream */
    { "motor",  CMD_MOTOR  },                               /* motor */
};

#define CMD_TABLE_LEN  (sizeof cmd_table / sizeof cmd_table[0])    /* CUANTAS FILAS TIENE LA TABLA */

static bool is_separator(char c);                           /* PRIVADA: DICE SI UN CARACTER SEPARA PALABRAS */

/* ================= SEPARAR LA LINEA ================= */
/* ---------------------------------------------------------------------------
 * cmd_parse()
 * QUE HACE : Parte la linea en palabras y reconoce el comando.
 * COMO     : Cambia los espacios por \0, guarda donde empieza cada palabra, busca
 *            la primera en cmd_table con strcmp y deja el resto como argumentos.
 * LA LLAMA : commands_run().
 * --------------------------------------------------------------------------- */
bool cmd_parse(char *line, cmd_t *cmd)                      /* SEPARA LA LINEA EN PALABRAS */
{
    const char *words[CMD_MAX_ARGS + 1U];   /* DONDE EMPIEZA CADA PALABRA (COMANDO + ARGUMENTOS) */
    uint8_t word_count = 0U;                /* CUANTAS PALABRAS LLEVO */
    char *cursor = line;                    /* VOY RECORRIENDO LA LINEA LETRA POR LETRA */

    cmd->too_many_args = false;             /* EN PRINCIPIO NO SOBRAN PALABRAS */

    /* 1. RECORRO LA LINEA: CADA ESPACIO LO CAMBIO POR FIN DE TEXTO ('\0')
          Y ANOTO DONDE EMPIEZA CADA PALABRA */
    while (*cursor != '\0') {                               /* HASTA EL FINAL DE LA LINEA */
        if (is_separator(*cursor)) {                        /* ES UN ESPACIO? */
            *cursor = '\0';                                 /* EL ESPACIO SE VUELVE FIN DE PALABRA */
            cursor++;                                       /* PASO A LA SIGUIENTE LETRA */
        } else if (word_count == (CMD_MAX_ARGS + 1U)) {     /* YA TENGO TODAS LAS PALABRAS QUE CABEN? */
            cmd->too_many_args = true;                      /* YA NO CABEN MAS PALABRAS */
            break;
        } else {
            words[word_count] = cursor;                     /* AQUI EMPIEZA UNA PALABRA NUEVA */
            word_count++;                                   /* UNA PALABRA MAS */
            while ((*cursor != '\0') && !is_separator(*cursor)) { /* MIENTRAS NO SE ACABE LA PALABRA */
                cursor++;                                   /* AVANZO HASTA EL FINAL DE ESA PALABRA */
            }
        }
    }
    if (word_count == 0U) {                                 /* NO HUBO NINGUNA PALABRA? */
        return false;                                       /* LA LINEA ESTABA VACIA */
    }

    /* 2. BUSCO LA PRIMERA PALABRA EN LA TABLA DE COMANDOS */
    cmd->name = words[0];                                   /* GUARDO LA PALABRA TAL CUAL */
    cmd->id = CMD_UNKNOWN;                                  /* SI NO LA ENCUENTRO, QUEDA COMO DESCONOCIDO */
    for (size_t i = 0U; i < CMD_TABLE_LEN; i++) {           /* RECORRO LA TABLA */
        if (strcmp(words[0], cmd_table[i].name) == 0) {     /* strcmp DA 0 CUANDO LOS TEXTOS SON IGUALES */
            cmd->id = cmd_table[i].id;                      /* LA ENCONTRE: GUARDO SU NUMERO */
            break;
        }
    }

    /* 3. LAS DEMAS PALABRAS SON LOS ARGUMENTOS */
    cmd->argc = (uint8_t)(word_count - 1U);                 /* TODAS MENOS EL COMANDO */
    for (uint8_t i = 0U; i < cmd->argc; i++) {              /* RECORRO LOS ARGUMENTOS */
        cmd->argv[i] = words[i + 1U];                       /* argv[0] ES LA SEGUNDA PALABRA */
    }
    return true;
}

/* DEVUELVE true SI EL CARACTER SEPARA PALABRAS: ESPACIO, TAB O FIN DE LINEA */
/* ---------------------------------------------------------------------------
 * is_separator()
 * QUE HACE : Dice si un caracter separa palabras.
 * COMO     : true para espacio, tab, \r y \n.
 * LA LLAMA : cmd_parse().
 * --------------------------------------------------------------------------- */
static bool is_separator(char c)                            /* true SI ES ESPACIO, TAB O FIN DE LINEA */
{
    return (c == ' ') || (c == '\t') || (c == '\r') || (c == '\n'); /* CUALQUIERA DE LOS CUATRO SEPARA */
}
