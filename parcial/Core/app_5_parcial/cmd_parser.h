/*
 ==============================================================================
 cmd_parser.h - SEPARA UNA LINEA EN COMANDO Y ARGUMENTOS
 ==============================================================================
   Ejemplo: "mco div 4" -> comando CMD_MCO, argc = 2, argv = {"div", "4"}.
   Solo es manejo de texto en C: no usa ningun periferico del micro.

 LO INCLUYEN: commands.c

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef CMD_PARSER_H                    /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define CMD_PARSER_H                    /* ...LO MARCO COMO INCLUIDO Y SIGO */

#include <stdbool.h>                    /* TIPO bool (true / false) */
#include <stdint.h>                     /* TIPOS uint8_t, uint16_t, uint32_t, int32_t... */

#define CMD_MAX_ARGS  4U        /* MAXIMO DE PALABRAS QUE ACEPTO DESPUES DEL COMANDO */

/* LISTA DE COMANDOS QUE CONOZCO */
typedef enum {                          /* DEFINO UN TIPO NUEVO */
    CMD_HELP,           /* help */
    CMD_MCO,            /* mco, mco src X, mco div N */
    CMD_RTC,            /* rtc, rtc estado */
    CMD_HORA,           /* hora HH:MM:SS */
    CMD_FECHA,          /* fecha DD/MM/AA */
    CMD_ADC,            /* adc, adc rate HZ, adc captura, adc datos */
    CMD_STREAM,         /* stream on, stream off */
    CMD_MOTOR,          /* motor N, motor stop, motor estado */
    CMD_UNKNOWN         /* CUALQUIER PALABRA QUE NO ESTE EN LA LISTA */
} cmd_id_t;

/* AQUI QUEDA GUARDADO EL COMANDO YA SEPARADO */
typedef struct {                        /* DEFINO UN TIPO NUEVO */
    cmd_id_t    id;                     /* CUAL COMANDO ES (O CMD_UNKNOWN SI NO LO CONOZCO) */
    const char *name;                   /* LA PRIMERA PALABRA, TAL CUAL LA ESCRIBIERON */
    uint8_t     argc;                   /* CUANTAS PALABRAS HAY DESPUES DEL COMANDO */
    const char *argv[CMD_MAX_ARGS];     /* ESAS PALABRAS, CADA UNA COMO TEXTO APARTE */
    bool        too_many_args;          /* true SI ESCRIBIERON DEMASIADAS PALABRAS */
} cmd_t;

/* SEPARA 'line' EN PALABRAS (LA MODIFICA: CAMBIA LOS ESPACIOS POR FIN DE TEXTO).
   DEVUELVE false SI LA LINEA ESTA VACIA */
/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
bool cmd_parse(char *line, cmd_t *cmd);

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */
