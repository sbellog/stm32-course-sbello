/*
 * stm32f4xx_it.c — RUTINAS DE SERVICIO DE INTERRUPCION
 * Autor: Sara
 *
 * LOS NOMBRES DEBEN SER IDENTICOS A LOS DE LA TABLA DE VECTORES
 * (startup_stm32f411xx.S). UN NOMBRE MAL ESCRITO COMPILA SIN AVISOS
 * Y LA INTERRUPCION TERMINA EN Default_Handler (LAZO INFINITO).
 */

#include "stm32f4xx_hal.h"

/* HANDLES DEFINIDOS EN main.c */
extern TIM_HandleTypeDef htim11;

/* ============================ SYSTICK ============================ */
/* CADA 1 ms: CUENTA EL TIEMPO DE HAL (HAL_GetTick, HAL_Delay, TIMEOUTS) */
void SysTick_Handler(void)
{
    HAL_IncTick();
}

/* ============================= TIM11 ============================= */
/* TIM11 COMPARTE VECTOR CON LOS EVENTOS TRG/COM DE TIM1 */
void TIM1_TRG_COM_TIM11_IRQHandler(void)
{
    HAL_TIM_IRQHandler(&htim11);      /* LIMPIA LA BANDERA Y LLAMA AL CALLBACK */
}
