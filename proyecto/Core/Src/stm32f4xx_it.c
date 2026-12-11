/*
 ==============================================================================
 stm32f4xx_it.c - VECTORES DE INTERRUPCION DE LA CASA
 ==============================================================================
 QUE ES UN VECTOR DE INTERRUPCION
   Cuando un periferico levanta una bandera (por ejemplo UIF del TIM10) y su
   interrupcion esta habilitada en el periferico y en el NVIC, la CPU deja lo
   que estaba haciendo, guarda sus registros en la pila y salta a la direccion
   que esta en la tabla de vectores (startup_stm32f411xx.S). Esa direccion es
   una de las funciones de este archivo. Al terminar, la CPU vuelve a donde iba.

 LOS NOMBRES NO SON ARBITRARIOS
   Deben coincidir exactamente con los de la tabla de vectores. Si un nombre
   esta mal escrito, el arranque usa Default_Handler (un ciclo infinito) y el
   programa se cuelga.

 QUE HACE CADA VECTOR
   Solo le pasa el control a la HAL. La HAL lee el registro de estado del
   periferico, mira que bandera se levanto, la limpia (si no se limpia, la
   interrupcion se repite para siempre) y llama al callback que corresponde:
     SysTick          -> HAL_IncTick() (cuenta de ms)
     TIM10/TIM9/TIM11 -> HAL_TIM_PeriodElapsedCallback            (Src/main.c)
     EXTI9_5 / EXTI2 / EXTI15_10 -> HAL_GPIO_EXTI_Callback        (common/sensors.c)
     ADC1 / DMA2 S0   -> callbacks del ADC                        (common/lm35.c)
     USART2 / DMA1 S5 -> HAL_UARTEx_RxEventCallback               (common/serial.c)

 PRIORIDADES EN EL NVIC (NUMERO MAS BAJO = MAS IMPORTANTE)
   Las fija cada modulo con HAL_NVIC_SetPriority en su init. El LED (TIM10)
   tiene la prioridad mas baja (3); el teclado (TIM9) y la UART tienen 2.
 ==============================================================================
*/
#include "stm32f4xx_hal.h"

/* HANDLES DEFINIDOS EN LOS MODULOS DE common/ */
extern UART_HandleTypeDef huart2;                            /* HANDLE DE LA USART2, DEFINIDO EN serial.c */
extern DMA_HandleTypeDef  hdma_usart2_rx;                    /* HANDLE DEL DMA1 STREAM 5 (RX DE LA USART2), EN serial.c */
extern TIM_HandleTypeDef  htim10;                            /* HANDLE DEL TIM10 (LED), EN heartbeat.c */
extern TIM_HandleTypeDef  htim9;                             /* HANDLE DEL TIM9 (BARRIDO DEL TECLADO), EN keypad.c */
extern ADC_HandleTypeDef  hadc1;                             /* HANDLE DEL ADC1 (LM35), EN lm35.c */
extern DMA_HandleTypeDef  hdma_adc1;                         /* HANDLE DEL DMA2 STREAM 0 (MUESTRAS DEL LM35), EN lm35.c */
extern TIM_HandleTypeDef  htim11;                            /* HANDLE DEL TIM11 (RITMO DEL BUZZER), EN alarm.c */

/* SYSTICK CADA 1 ms: BASE DE TIEMPO DE LA HAL (HAL_GetTick, HAL_Delay Y LOS TIMEOUTS) */
/* ---------------------------------------------------------------------------
 * SysTick_Handler()
 * QUE HACE : Cuenta milisegundos: es el reloj de HAL_GetTick().
 * COMO     : Suma 1 a uwTick con HAL_IncTick().
 * LA LLAMA : El SysTick del nucleo, cada 1 ms.
 * --------------------------------------------------------------------------- */
void SysTick_Handler(void)                                   /* EXCEPCION DEL SYSTICK: EL CONTADOR DE 24 BITS DEL NUCLEO LLEGA A 0 CADA 1 ms */
{
    HAL_IncTick();                                           /* uwTick++ : DE AQUI SALE HAL_GetTick() QUE USA LA FSM PARA LOS PERIODOS */
}

/* TIM10: LED CADA 250 ms -> HAL_TIM_PeriodElapsedCallback.
   COMPARTE EL VECTOR CON EL UPDATE DEL TIM1, QUE NO TIENE INTERRUPCIONES PRENDIDAS */
/* ---------------------------------------------------------------------------
 * TIM1_UP_TIM10_IRQHandler()
 * QUE HACE : Atiende el desborde del TIM10 (LED).
 * COMO     : HAL_TIM_IRQHandler revisa UIF, la limpia y llama
 *            HAL_TIM_PeriodElapsedCallback.
 * LA LLAMA : El NVIC, cada 250 ms.
 * --------------------------------------------------------------------------- */
void TIM1_UP_TIM10_IRQHandler(void)                          /* VECTOR 25 DE LA TABLA: LO COMPARTEN EL UPDATE DEL TIM1 Y EL TIM10 */
{
    HAL_TIM_IRQHandler(&htim10);                             /* LEE TIM10_SR: SI UIF = 1 Y UIE = 1, LIMPIA UIF Y LLAMA HAL_TIM_PeriodElapsedCallback */
}

/* TIM9: CADA 2 ms TOCA LEER LA SIGUIENTE FILA DEL TECLADO -> HAL_TIM_PeriodElapsedCallback.
   COMPARTE EL VECTOR CON EL BREAK DEL TIM1, QUE TAMPOCO SE USA */
/* ---------------------------------------------------------------------------
 * TIM1_BRK_TIM9_IRQHandler()
 * QUE HACE : Atiende el desborde del TIM9 (barrido del teclado).
 * COMO     : HAL_TIM_IRQHandler limpia UIF y llama HAL_TIM_PeriodElapsedCallback.
 * LA LLAMA : El NVIC, cada 2 ms.
 * --------------------------------------------------------------------------- */
void TIM1_BRK_TIM9_IRQHandler(void)                          /* VECTOR 24: LO COMPARTEN EL BREAK DEL TIM1 Y EL TIM9 */
{
    HAL_TIM_IRQHandler(&htim9);                              /* LEE TIM9_SR: LIMPIA UIF Y LLAMA HAL_TIM_PeriodElapsedCallback (TECLADO) */
}

/* TIM11: CADA 250 ms (RITMO DEL BUZZER) -> HAL_TIM_PeriodElapsedCallback.
   COMPARTE EL VECTOR CON LOS EVENTOS TRIGGER Y COM DEL TIM1, QUE NO SE USAN */
/* ---------------------------------------------------------------------------
 * TIM1_TRG_COM_TIM11_IRQHandler()
 * QUE HACE : Atiende el desborde del TIM11 (ritmo del buzzer).
 * COMO     : HAL_TIM_IRQHandler limpia UIF y llama HAL_TIM_PeriodElapsedCallback.
 * LA LLAMA : El NVIC, cada 250 ms.
 * --------------------------------------------------------------------------- */
void TIM1_TRG_COM_TIM11_IRQHandler(void)                     /* VECTOR 26: LO COMPARTEN TRIGGER/COM DEL TIM1 Y EL TIM11 */
{
    HAL_TIM_IRQHandler(&htim11);                             /* LEE TIM11_SR: LIMPIA UIF Y LLAMA HAL_TIM_PeriodElapsedCallback (BUZZER) */
}

/* EXTI9_5: SENSOR DE LLAMA EN PB5 (LAS LINEAS 5 A 9 COMPARTEN VECTOR) -> HAL_GPIO_EXTI_Callback */
/* ---------------------------------------------------------------------------
 * EXTI9_5_IRQHandler()
 * QUE HACE : Atiende los dos flancos del sensor de llama (PB5).
 * COMO     : HAL_GPIO_EXTI_IRQHandler revisa el bit 5 de EXTI_PR; si esta en 1
 *            lo limpia y llama HAL_GPIO_EXTI_Callback. Como el vector es
 *            compartido, si despues se usa otra linea de 5 a 9 se agrega aqui.
 * LA LLAMA : El NVIC, cuando aparece o se apaga el fuego.
 * --------------------------------------------------------------------------- */
void EXTI9_5_IRQHandler(void)                                /* VECTOR COMPARTIDO DE LAS LINEAS EXTI 5 A 9 */
{
    HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_5);                    /* LEE EXTI_PR, BIT 5 (PB5): SI ESTA EN 1 LO LIMPIA (ESCRIBIENDO 1) Y LLAMA HAL_GPIO_EXTI_Callback */
}

/* EXTI2: SENSOR DE LLUVIA EN PD2 -> HAL_GPIO_EXTI_Callback */
/* ---------------------------------------------------------------------------
 * EXTI2_IRQHandler()
 * QUE HACE : Atiende los dos flancos del sensor de lluvia (PD2).
 * COMO     : HAL_GPIO_EXTI_IRQHandler limpia el bit 2 de EXTI_PR y llama
 *            HAL_GPIO_EXTI_Callback.
 * LA LLAMA : El NVIC, cuando la placa se moja o se seca.
 * --------------------------------------------------------------------------- */
void EXTI2_IRQHandler(void)                                  /* VECTOR DE LA LINEA EXTI 2 (PD2 = SENSOR DE LLUVIA) */
{
    HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_2);                    /* LEE EXTI_PR, BIT 2: SI ESTA EN 1 LO LIMPIA (ESCRIBIENDO 1) Y LLAMA HAL_GPIO_EXTI_Callback */
}

/* EXTI15_10: FOTORESISTENCIA (LDR) EN PB10 (LAS LINEAS 10 A 15 COMPARTEN VECTOR) -> HAL_GPIO_EXTI_Callback */
/* ---------------------------------------------------------------------------
 * EXTI15_10_IRQHandler()
 * QUE HACE : Atiende los dos flancos de la LDR (PB10).
 * COMO     : HAL_GPIO_EXTI_IRQHandler limpia el bit 10 de EXTI_PR y llama
 *            HAL_GPIO_EXTI_Callback. Las columnas del teclado (PB13, PB14, PB15)
 *            tambien son de este grupo, pero no tienen EXTI: se leen con el TIM9.
 * LA LLAMA : El NVIC, cuando afuera se oscurece o vuelve la luz.
 * --------------------------------------------------------------------------- */
void EXTI15_10_IRQHandler(void)                              /* VECTOR COMPARTIDO DE LAS LINEAS EXTI 10 A 15 */
{
    HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_10);                   /* LEE EXTI_PR, BIT 10 (PB10): SI ESTA EN 1 LO LIMPIA (ESCRIBIENDO 1) Y LLAMA HAL_GPIO_EXTI_Callback */
}

/* ADC1: SOLO PARA ENTERARSE DEL OVERRUN -> HAL_ADC_ErrorCallback */
/* ---------------------------------------------------------------------------
 * ADC_IRQHandler()
 * QUE HACE : Atiende el error de overrun del ADC1.
 * COMO     : HAL_ADC_IRQHandler revisa OVR, la limpia y llama
 *            HAL_ADC_ErrorCallback.
 * LA LLAMA : El NVIC, solo si hay overrun.
 * --------------------------------------------------------------------------- */
void ADC_IRQHandler(void)                                    /* VECTOR DEL ADC1 (SOLO SE USA PARA EL ERROR DE OVERRUN) */
{
    HAL_ADC_IRQHandler(&hadc1);                              /* LEE ADC_SR: SI OVR = 1 LO LIMPIA Y LLAMA HAL_ADC_ErrorCallback */
}

/* DMA2 STREAM 0: EL ARREGLO DE 50 MUESTRAS DEL LM35 SE LLENO -> HAL_ADC_ConvCpltCallback */
/* ---------------------------------------------------------------------------
 * DMA2_Stream0_IRQHandler()
 * QUE HACE : Atiende los avisos del DMA del ADC (mitad y final del arreglo).
 * COMO     : HAL_DMA_IRQHandler revisa HTIF0/TCIF0, las limpia y llama el callback
 *            de mitad (no se usa) o de final.
 * LA LLAMA : El NVIC, cada 0.25 s (mitad) y cada 0.5 s (final).
 * --------------------------------------------------------------------------- */
void DMA2_Stream0_IRQHandler(void)                           /* VECTOR DEL DMA2 STREAM 0 (EL QUE COPIA LAS MUESTRAS DEL ADC) */
{
    HAL_DMA_IRQHandler(&hdma_adc1);                          /* LEE DMA2_LISR: TCIF0 (FINAL) -> ConvCpltCallback; LIMPIA CON DMA2_LIFCR */
}

/* USART2: LINEA EN REPOSO (IDLE) Y ERRORES -> HAL_UARTEx_RxEventCallback */
/* ---------------------------------------------------------------------------
 * USART2_IRQHandler()
 * QUE HACE : Atiende la USART2: linea quieta (IDLE) o errores.
 * COMO     : HAL_UART_IRQHandler revisa IDLE y los errores y llama el callback que
 *            corresponde.
 * LA LLAMA : El NVIC, al terminar de llegar un comando.
 * --------------------------------------------------------------------------- */
void USART2_IRQHandler(void)                                 /* VECTOR DE LA USART2 */
{
    HAL_UART_IRQHandler(&huart2);                            /* LEE USART2_SR: SI IDLE = 1 (LA LINEA RX QUEDO QUIETA) LA LIMPIA Y LLAMA HAL_UARTEx_RxEventCallback */
}

/* DMA1 STREAM 5: RECEPCION DE LA USART2 (BUFFER LLENO) -> HAL_UARTEx_RxEventCallback */
/* ---------------------------------------------------------------------------
 * DMA1_Stream5_IRQHandler()
 * QUE HACE : Atiende el DMA de recepcion de la USART2.
 * COMO     : HAL_DMA_IRQHandler revisa si el buffer de 32 bytes se lleno y avisa a
 *            la UART.
 * LA LLAMA : El NVIC, si llegan 32 bytes seguidos.
 * --------------------------------------------------------------------------- */
void DMA1_Stream5_IRQHandler(void)                           /* VECTOR DEL DMA1 STREAM 5 (RECEPCION DE LA USART2) */
{
    HAL_DMA_IRQHandler(&hdma_usart2_rx);                     /* LEE DMA1_HISR: SI EL BUFFER DE 32 BYTES SE LLENO (TCIF5) AVISA CON HAL_UARTEx_RxEventCallback */
}
