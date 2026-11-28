/*
 * heartbeat.h
 * EL "LATIDO" DEL SISTEMA: EL LED LD2 PARPADEANDO CON EL TIM2.
 * SI EL LED PARPADEA, SE QUE EL MICRO ESTA VIVO.
 */
#ifndef HEARTBEAT_H
#define HEARTBEAT_H

#include <stdbool.h>
#include <stdint.h>

#define HEARTBEAT_MIN_MS    50U     /* LO MAS RAPIDO QUE DEJO PARPADEAR EL LED */
#define HEARTBEAT_MAX_MS    5000U   /* LO MAS LENTO QUE DEJO PARPADEAR EL LED */

void     heartbeat_init(uint32_t toggle_ms);        /* ARRANCA EL PARPADEO CON EL TIEMPO QUE LE DOY */
bool     heartbeat_set_period(uint32_t toggle_ms);  /* CAMBIA LA VELOCIDAD (LA USA EL COMANDO blink) */
uint32_t heartbeat_get_period(void);                /* DEVUELVE LA VELOCIDAD ACTUAL (LA USA info) */

#endif
