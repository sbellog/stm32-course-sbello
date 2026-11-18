/*
 * stm32f4xx_it.c
 * RUTINAS DE SERVICIO DE INTERRUPCION (ISR)
 * Autor: Sara
 *
 * LOS NOMBRES DE ESTAS FUNCIONES NO SON ARBITRARIOS: DEBEN COINCIDIR
 * EXACTAMENTE CON LOS DE LA TABLA DE VECTORES EN startup_stm32f411xx.S.
 * SI ESTE ARCHIVO NO SE COMPILA, EL STARTUP USA Default_Handler
 * (UN LAZO INFINITO) Y EL LED NUNCA PARPADEA.
 */

#include "stm32f4xx_hal.h"

/* HANDLE DE TIM3 — SE DEFINE EN main.c, AQUI SOLO SE DECLARA */
extern TIM_HandleTypeDef htim3;

/* ============================ SYSTICK ============================ */
/* SE EJECUTA CADA 1 ms. HAL LO NECESITA PARA HAL_Delay() Y TIMEOUTS */
void SysTick_Handler(void)
{
    HAL_IncTick();                     /* INCREMENTA EL CONTADOR uwTick DE HAL */
}

/* ============================= TIM3 ============================== */
/* SE EJECUTA CON CADA EVENTO DE ACTUALIZACION (CADA 250 ms) */
void TIM3_IRQHandler(void)
{
    HAL_TIM_IRQHandler(&htim3);        /* HAL LIMPIA LA BANDERA Y LLAMA AL CALLBACK */
}
