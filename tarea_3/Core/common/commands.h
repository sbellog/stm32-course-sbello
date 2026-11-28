/*
 * commands.h
 * LO QUE HACE CADA COMANDO.
 */
#ifndef COMMANDS_H
#define COMMANDS_H

#include <stddef.h>
#include "cmd_parser.h"

/* EJECUTA EL COMANDO Y ESCRIBE LA RESPUESTA (UNA LINEA, SIN SALTO) EN 'reply' */
void commands_execute(const cmd_t *cmd, char *reply, size_t reply_size);

#endif
