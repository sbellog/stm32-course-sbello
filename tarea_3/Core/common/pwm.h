/*
 * pwm.h
 * SALIDA PWM PARA CAMBIAR EL BRILLO DE UN LED.
 * USO EL TIM3 CANAL 1 EN EL PIN PA6 (D12 DEL CONECTOR ARDUINO), A 1 kHz.
 */
#ifndef PWM_H
#define PWM_H

#include <stdbool.h>
#include <stdint.h>

void     pwm_init(void);                    /* ARRANCA EL PWM CON EL LED APAGADO (0 %) */
bool     pwm_set_duty(uint32_t percent);    /* CAMBIA EL BRILLO DE 0 A 100 %; DEVUELVE false SI NO SE PUDO */
uint32_t pwm_get_duty(void);                /* DEVUELVE EL ULTIMO PORCENTAJE QUE PUSE */

#endif
