/*
 * main.c
 * TAREA 3 - UART + DMA + COMANDOS CON LIBRERIAS HAL
 *
 * ESTE MAIN ES EL MISMO PARA TODAS LAS ETAPAS Y NO LO VUELVO A CAMBIAR.
 * LO QUE CAMBIA DE UNA ETAPA A OTRA ES EL ARCHIVO app.c QUE SE COMPILA,
 * Y ESO LO ESCOJO CON LA VARIABLE APP EN CMAKE (blinky, polling, interrupt,
 * dma_idle O pingpong).
 */
#include "stm32f4xx_hal.h"
#include "system.h"
#include "heartbeat.h"
#include "app.h"

int main(void)
{
    HAL_Init();                 /* ARRANCO LA HAL: SYSTICK DE 1 ms Y PRIORIDADES */
    SystemClock_Config();       /* PONGO EL RELOJ A 16 MHz CON EL HSI */
    heartbeat_init(250U);       /* EL LED LD2 CAMBIA CADA 250 ms (PARPADEA A 2 Hz) */
    app_init();                 /* CONFIGURACION DE LA ETAPA QUE ESTOY COMPILANDO */

    while (1) {
        app_loop();             /* LO QUE LA ETAPA HACE TODO EL TIEMPO */
    }
}
