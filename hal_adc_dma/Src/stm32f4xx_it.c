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
extern UART_HandleTypeDef huart2;   /* DEFINIDO EN main.c */
extern ADC_HandleTypeDef hadc1;     /* DEFINIDO EN main.c */
extern DMA_HandleTypeDef hdma_adc1; /* DEFINIDO EN main.c */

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

/* ============================ USART2 ============================ */
/* SE EJECUTA CUANDO LLEGA UN BYTE (O TERMINA UNA TRANSMISION POR IT) */
void USART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart2);     /* -> HAL_UART_RxCpltCallback() EN main.c */
}

/* ============================== ADC ============================== */
/* PROYECTO 3: YA NO HAY INTERRUPCION POR CADA EOC; SOLO ATIENDE ERRORES (OVERRUN) */
void ADC_IRQHandler(void)
{
    HAL_ADC_IRQHandler(&hadc1);       /* -> HAL_ADC_ConvCpltCallback() EN main.c */
}

/* ========================== DMA2 STREAM0 ========================== */
/* UNA VEZ POR CAPTURA: TRANSFERENCIA COMPLETA (Y MEDIA TRANSFERENCIA) DEL ADC */
void DMA2_Stream0_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_adc1);   /* -> HAL_ADC_ConvCpltCallback() EN main.c */
}
