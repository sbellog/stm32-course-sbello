/*
 * app.h
 * LAS DOS FUNCIONES QUE TODA ETAPA TIENE QUE TENER.
 * EL main.c LAS LLAMA SIN SABER CUAL ETAPA ES.
 */
#ifndef APP_H
#define APP_H

void app_init(void);   /* SE LLAMA UNA SOLA VEZ AL INICIO, DESPUES DEL RELOJ Y DEL LED */
void app_loop(void);   /* SE LLAMA UNA Y OTRA VEZ DENTRO DEL while (1) DEL main */

#endif
